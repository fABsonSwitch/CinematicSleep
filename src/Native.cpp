// Native API references: Lamium 0.10.4 (LGPL-3.0-only) setupCamera and player state.
// Playback 0.4.3 used to identify renderer hook/field names; independent implementation.
#include "SleepOrbit.h"
#include "Sunrise.h"
#include "SleepScreen.h"
#include "NativePresentation.h"
#include "PresentationFrame.h"
#include "mc/deps/ecs/gamerefs_entity/EntityContext.h"
#include "mc/deps/minecraft_camera/components/CameraFadeEffectComponent.h"
#include "mc/client/renderer/game/GameRenderer.h"
#include "mc/client/renderer/game/ItemInHandRenderer.h"
#include "mc/client/gui/screens/InGamePlayScreen.h"
#include "mc/deps/ecs/gamerefs_entity/GameRefsEntity.h"
#include "mc/deps/minecraft_camera/CameraRegistry.h"
#include "mc/deps/minecraft_camera/components/CameraComponent.h"
#include "mc/deps/minecraft_camera/components/ActiveCameraComponent.h"
#include "mc/deps/minecraft_camera/components/RenderCameraComponent.h"
#include <glm/gtc/quaternion.hpp>
#include <array>
#include <initializer_list>
#include "ll/api/Versions.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/input/ClientMoveInputHandler.h"
#include "mc/client/input/ClientInputHandler.h"
#include "mc/deps/input/InputHandler.h"
#include "mc/world/gamemode/GameMode.h"
#include "mc/world/gamemode/SurvivalMode.h"
#include "mc/world/gamemode/InteractionResult.h"
#include "mc/entity/components/MoveInputComponent.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/renderer/game/LevelRendererPlayer.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/deps/minecraft_renderer/objects/ViewRenderObject.h"
#include "mc/legacy/ActorRuntimeID.h"
#include <glm/gtc/matrix_transform.hpp>
#include <Windows.h>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <fstream>
#include <filesystem>
#include <optional>
#include <string>
#include <stdexcept>
#include <utility>
#include <nlohmann/json.hpp>
#pragma comment(lib,"version.lib")
namespace cs_native {
std::atomic<bool> enabled=false, probeSleep=true, experiment=false, presentationConfigured=true;
// Cross-thread ABI: server consumers read only this atomic deadline, never client state.
static std::atomic_uint64_t fasterDaysLeaseUntil{0};
static void publishFasterDaysLease(bool active) noexcept {
 fasterDaysLeaseUntil.store(active ? GetTickCount64()+750 : 0,std::memory_order_release);
}
extern "C" __declspec(dllexport) std::uint32_t csFasterDaysLeaseAbi() noexcept {return 1;}
extern "C" __declspec(dllexport) std::uint32_t csFasterDaysLeaseActive() noexcept {
 auto until=fasterDaysLeaseUntil.load(std::memory_order_acquire);
 return enabled.load(std::memory_order_acquire)&&until&&GetTickCount64()<until?1u:0u;
}
constexpr char BuildId[]="CinematicSleep-dev9-stability-r4";
cs::Settings settings{}; // primary render thread after startup
static std::filesystem::path settingsPath;
static std::optional<std::filesystem::file_time_type> settingsStamp;
static double settingsNextCheck{};
static bool settingsReloadWarned=false, runtimeConfigured=false;
static bool smoothSunrise=true;
static double sunriseSeconds=0;
static void readSunriseSettings(nlohmann::json const& j){
 auto on=j.value("smoothSunrise",true);
 auto seconds=cs::sane(j.value("sunriseDuration",0.),0.,0.,60.);
 smoothSunrise=on;sunriseSeconds=seconds;
}
std::atomic<unsigned> generation{0};
static std::atomic_uint32_t presentationSerial{0};
static thread_local std::uint32_t frameSerial=0;
static auto& logger(){return ll::mod::NativeMod::current()->getLogger();}
static double now(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
// Local input lease survives only between successfully matched render frames.
static std::atomic<LocalPlayer const*> inputOwner{nullptr};
static std::atomic<double> inputDeadline{0.};
static std::atomic_bool safetyCancel{false};
static void releaseInput() noexcept {inputDeadline.store(0.);inputOwner.store(nullptr);}
static bool inputLocked(LocalPlayer const* p) noexcept {
 return enabled.load()&&p&&inputOwner.load()==p&&now()<inputDeadline.load()&&!(GetAsyncKeyState(VK_ESCAPE)&0x8000);
}
static void renewInput(LocalPlayer const* p) noexcept {inputOwner.store(p);inputDeadline.store(now()+.25);}
static cs::Settings readCameraSettings(nlohmann::json const& j){
 cs::Settings c;c.radius=j.value("radius",35.);c.height=j.value("height",20.);c.speed=j.value("speed",5.);c.entry=j.value("entry",1.);
 c.clockwise=j.value("clockwise",true);c.targetOffset=j.value("targetOffset",0.);c.postWakeHold=j.value("extendedDuration",0.);c.complete360=j.value("complete360",false);c.normalize();return c;
}
static void refreshCameraSettings(double t,bool readAtWake=false) noexcept {
 if(!readAtWake&&t<settingsNextCheck)return;
 settingsNextCheck=t+.5;
 try {
  std::error_code ec;auto stamp=std::filesystem::last_write_time(settingsPath,ec);if(ec||(!readAtWake&&settingsStamp&&*settingsStamp==stamp))return;
  std::ifstream in(settingsPath);auto j=nlohmann::json::parse(in);
  auto next=readCameraSettings(j);
  bool on=j.value("enabled",false),camera=j.value("experimentalCamera",false),presentation=j.value("cinematicPresentation",true),probe=j.value("probeSleep",true);
  readSunriseSettings(j);
  if(on!=runtimeConfigured||camera!=experiment.load())generation.fetch_add(1);
  if(presentation!=presentationConfigured.load()||on!=runtimeConfigured||camera!=experiment.load())cs_native_presentation::setRequested(on&&camera&&presentation);
  runtimeConfigured=on;experiment=camera;presentationConfigured=presentation;probeSleep=probe;settings=next;settingsStamp=stamp;settingsReloadWarned=false;
  logger().info("Live settings applied: enabled={} camera={} presentation={} extendedDuration={} complete360={} radius={} speed={}",on,camera,presentation,settings.postWakeHold,settings.complete360,settings.radius,settings.speed);
 }catch(...){if(!settingsReloadWarned){settingsReloadWarned=true;try{logger().warn("Live config reload failed; retaining previous valid settings.");}catch(...){}}}
}
static bool versionOK(){
 auto v=ll::getLoaderVersion();
 logger().info("Version guard: loader={}, game={}",v.to_string(),ll::getGameVersion().to_string());
 if(v.major!=26||v.minor!=60||v.patch!=14){logger().warn("Unsupported native ABI; cinematic hooks not installed");return false;}
 wchar_t path[32768];auto n=GetModuleFileNameW(nullptr,path,32768);if(!n||n>=32768)return false;
 DWORD h=0;auto bytes=GetFileVersionInfoSizeW(path,&h);if(!bytes||bytes>1024*1024)return false;
 std::vector<std::byte> data(bytes);if(!GetFileVersionInfoW(path,0,bytes,data.data()))return false;
 VS_FIXEDFILEINFO* f=nullptr;UINT size=0;
 if(!VerQueryValueW(data.data(),L"\\",reinterpret_cast<void**>(&f),&size)||!f||size<sizeof(*f)||f->dwSignature!=0xfeef04bd)return false;
 auto a=HIWORD(f->dwFileVersionMS),b=LOWORD(f->dwFileVersionMS),c=HIWORD(f->dwFileVersionLS),d=LOWORD(f->dwFileVersionLS);
 logger().info("Executable file version: {}.{}.{}.{}",a,b,c,d);
 return a==1&&b==26&&c==60&&d==5;
}

// Per-render-thread state. The camera math is independent of the server or other players.
struct LocalState {
 cs::SleepOrbit orbit; unsigned gen{}; std::uint64_t id{}; int dim{};
 LocalPlayer const* player{}; void const* world{}; cs::ViewRecovery recovery; bool seen{},sleeping{},failed{},firstMatch{},moving{},denied{};
 unsigned missed{},attempts{}; bool viewReached{},viewMatched{},fadeObserved{},fadeMissLogged{},recoveryLogged{}; double started{},wakeObservedAt{}; std::int64_t initialSleepTime{-1}; bool morningSeen{},wakePending{};
 cs::Sunrise sunrise; bool sunriseStarted{},sunrisePending{}; double bedEntered{},lastAwakeAt{-10.}; std::int64_t lastAwakeTime{-1};
 int lastHealth=-1; cs::Vec wakePosition{}; bool wakePositionValid=false;
 void reset(){releaseInput();safetyCancel=false;*this=LocalState{};}
};
thread_local LocalState state;
static thread_local Dimension const* skyDimension=nullptr;
static thread_local int visualSkyTime{},realSkyTime{};
LL_TYPE_INSTANCE_HOOK(SleepSkyTime,ll::memory::HookPriority::Normal,Dimension,
 &Dimension::$getTimeOfDay,float,int time,float partialTick){
 if(skyDimension==this&&time>=0){
  auto distance=std::abs(time%24000-realSkyTime%24000);
  if(distance<=2||distance>=23998)return origin(visualSkyTime,partialTick);
 }
 return origin(time,partialTick);
}
// Native rendering can use the one-argument getter directly rather than
// dispatching through the two-argument virtual. Keep the same render-thread scope.
LL_TYPE_INSTANCE_HOOK(SleepSkyLocalTime,ll::memory::HookPriority::Normal,Dimension,
 ll::memory::unchecked(static_cast<float (Dimension::*)(float) const>(&Dimension::getTimeOfDay)),float,float partialTick){
 if(skyDimension==this)return getTimeOfDay(visualSkyTime,partialTick);
 return origin(partialTick);
}
thread_local std::optional<cs::Pose> submitted;
using CameraComponent=MinecraftCamera::CameraComponent;
static bool validClient(ClientInstance& c) {
 return c.isPrimaryClient()&&c.isWorldActive()&&c.hasLevel()&&!c.isExitingLevel();
}
static bool safeScreen(ClientInstance& c) {
 if(c.isShowingPauseScreen()||c.isShowingDeathScreen()||c.isShowingServerForm()||
    c.isShowingLoadingScreen()||c.isShowingProgressScreen()||c.isShowingWorldProgressScreen()||c.isShowingRealmsProgressScreen())return false;
 return cs::sleepScreenAllows(c.getScreenName())&&cs::sleepScreenAllows(c.getTopScreenName());
}
// Only local input is cleared; player position, damage and server state are unchanged.
static void clearMovement(IClientInstance& c) noexcept {
 try{
  auto* m=ClientMoveInputHandler::getMoveInput(c);if(!m)return;
  m->mInputState->mFlagValues.get()={};m->mRawInputState->mFlagValues.get()={};
  m->mInputState->mAnalogMoveVector.get()={};m->mRawInputState->mAnalogMoveVector.get()={};
  m->mMove.get()={};m->mLookDelta.get()={};
  using F=MoveInputComponent::Flag;
  for(auto flag:{F::Sneaking,F::Sprinting,F::WantUp,F::WantDown,F::Jumping,F::AutoJumpingInWater})
   m->mFlagValues->set(static_cast<unsigned>(flag),false);
 }catch(...){}
}
LL_TYPE_INSTANCE_HOOK(SleepInputTick,ll::memory::HookPriority::Normal,LocalPlayer,
 &LocalPlayer::$normalTick,void){
 auto c=ll::service::getClientInstance();
 bool lock=c&&c->getLocalPlayer()==this&&inputLocked(this);
 int health=lock?getHealth():-1;
 if(lock)clearMovement(*c);
 origin();
 if(lock){
  if(!isAlive()||getHealth()<health){safetyCancel=true;releaseInput();}
  else if(inputLocked(this))clearMovement(*c);
 }
}
LL_TYPE_INSTANCE_HOOK(SleepTurn,ll::memory::HookPriority::Normal,LocalPlayer,
 &LocalPlayer::localPlayerTurn,void,::Vec2 const& delta){
 if(inputLocked(this))return;
 origin(delta);
}
LL_TYPE_INSTANCE_HOOK(SleepTurnDelta,ll::memory::HookPriority::Normal,LocalPlayer,
 &LocalPlayer::_applyTurnDelta,void,::Vec2 const& delta){
 if(inputLocked(this))return;
 origin(delta);
}
// Scope the vanilla gameplay gate to the native input-dispatch call only.
// Never permanently set client flags or intercept menu/escape input.
LL_TYPE_INSTANCE_HOOK(SleepInputDispatch,ll::memory::HookPriority::Highest,InputHandler,
 &InputHandler::tick,void,::IMinecraftGame* game,::IClientInstance& client,
 ::Bedrock::NotNullNonOwnerPtr<::ControllerIDtoClientMap> const& map,bool multiple){
 auto* p=client.getLocalPlayer();
 if(!client.isPrimaryClient()||!inputLocked(p)||!client.isInGameInputEnabled()||
    client.isShowingPauseScreen()||client.isShowingDeathScreen()||client.isExitingLevel()||!client.hasLevel()){
  origin(game,client,map,multiple);return;
 }
 struct Restore {::IClientInstance& c;~Restore() noexcept {try{if(!c.isInGameInputEnabled())c.setInGameInputEnabled(true);}catch(...){}}} restore{client};
 client.setInGameInputEnabled(false);
 clearMovement(client);
 origin(game,client,map,multiple);
 clearMovement(client);
}
static bool lockedGameMode(::GameMode const& gm) noexcept {
 try{auto c=ll::service::getClientInstance();auto* p=c?c->getLocalPlayer():nullptr;
  ::Player const& owner=gm.mPlayer;
  return p&&static_cast<::Player const*>(p)==&owner&&inputLocked(p);
 }catch(...){return false;}
}
LL_TYPE_INSTANCE_HOOK(SleepAttack,ll::memory::HookPriority::Highest,SurvivalMode,
 &SurvivalMode::$attack,bool,::Actor& entity,::Vec3 const& pos){
 return !lockedGameMode(*this)&&origin(entity,pos);
}
LL_TYPE_INSTANCE_HOOK(SleepInteract,ll::memory::HookPriority::Highest,SurvivalMode,
 &SurvivalMode::$interact,bool,::Actor& entity,::Vec3 const& pos,::HandSlot slot){
 return !lockedGameMode(*this)&&origin(entity,pos,slot);
}
LL_TYPE_INSTANCE_HOOK(SleepUse,ll::memory::HookPriority::Highest,SurvivalMode,
 &SurvivalMode::$useItem,bool,::ItemStack& item,::HandSlot slot){
 return !lockedGameMode(*this)&&origin(item,slot);
}
LL_TYPE_INSTANCE_HOOK(SleepUseOn,ll::memory::HookPriority::Highest,SurvivalMode,
 &SurvivalMode::$useItemOn,::InteractionResult,::ItemStack& item,::BlockPos const& at,uchar face,
 ::Vec3 const& hit,::HandSlot slot,::Block const* block,bool first){
 if(lockedGameMode(*this))return {false,false};
 return origin(item,at,face,hit,slot,block,first);
}
LL_TYPE_INSTANCE_HOOK(SleepBreak,ll::memory::HookPriority::Highest,SurvivalMode,
 &SurvivalMode::$startDestroyBlock,bool,::BlockPos const& pos,uchar face,bool& destroyed){
 if(lockedGameMode(*this)){destroyed=false;return false;}
 return origin(pos,face,destroyed);
}
LL_TYPE_INSTANCE_HOOK(SleepBaseUse,ll::memory::HookPriority::Highest,GameMode,
 &GameMode::baseUseItem,bool,::ItemStack const& item,::HandSlot slot){
 return !lockedGameMode(*this)&&origin(item,slot);
}
LL_TYPE_INSTANCE_HOOK(SleepBaseAttack,ll::memory::HookPriority::Highest,GameMode,
 &GameMode::baseUseItemAsAttack,bool,::ItemStack const& item,::Vec3 const& aim,::HandSlot slot){
 return !lockedGameMode(*this)&&origin(item,aim,slot);
}
struct ActionHook {int(*attach)();bool(*detach)();bool attached=false;};
template<class H> static int attachAction(){return H::hook(true);}
template<class H> static bool detachAction(){return H::unhook(true);}
#define CS_ACTION(H) ActionHook{&attachAction<H>,&detachAction<H>,false}
// Do not toggle the client-wide input-enable state inside the dispatch call.
// Keep local GameMode guards; input dispatch remains native, including bed/wake lifecycle.
static std::array actionHooks={CS_ACTION(SleepAttack),CS_ACTION(SleepInteract),
 CS_ACTION(SleepUse),CS_ACTION(SleepUseOn),CS_ACTION(SleepBreak),CS_ACTION(SleepBaseUse),CS_ACTION(SleepBaseAttack)};
#undef CS_ACTION
static unsigned installActions() noexcept {
 unsigned n=0;for(auto& h:actionHooks){try{if(!h.attached)h.attached=h.attach()==0;if(h.attached)++n;}catch(...){}}
 return n;
}
static bool uninstallActions() noexcept {
 bool ok=true;for(auto it=actionHooks.rbegin();it!=actionHooks.rend();++it)if(it->attached){
  try{if(it->detach())it->attached=false;else ok=false;}catch(...){ok=false;}
 }return ok;
}
static CameraComponent* gameCamera(ClientInstance& client){
 auto registry=client.getCameraRegistry();if(!registry)return nullptr;
 auto& entity=registry->mGameCamera.get();
 return entity?entity->tryGetComponent<CameraComponent>().as_ptr():nullptr;
}
static cs::Pose readPose(CameraComponent& c){
 auto eye=c.mPosition.get();auto q=c.mOrientation.get();
 auto n=glm::dot(q,q);
 if(!std::isfinite(n)||n<1.e-6f)return {{eye.x,eye.y,eye.z},0,0,0};
 auto forward=glm::normalize(q)*glm::vec3{0,0,-1};
 constexpr double degrees=180./std::numbers::pi;
 return {{eye.x,eye.y,eye.z},std::atan2(-double(forward.x),double(forward.z))*degrees,
         -std::atan2(double(forward.y),std::hypot(double(forward.x),double(forward.z)))*degrees,65.};
}
// Only camera entities used by the local game's render path are visited, and only
// during a sleep shot. Never visit world entities or alter the actual player.
template<class F> static void visitCameras(ClientInstance& client,bool activeOnly,F&& fn){
 auto registry=client.getCameraRegistry();if(!registry)return;
 auto& game=registry->mGameCamera.get();
 if(game)if(auto* c=game->tryGetComponent<CameraComponent>().as_ptr())fn(*c);
 for(auto& entity:registry->mCameraEntities.get()){
  if(!entity||(activeOnly&&!entity->hasComponent<MinecraftCamera::ActiveCameraComponent>()&&
              !entity->hasComponent<MinecraftCamera::RenderCameraComponent>()))continue;
  if(auto* c=entity->tryGetComponent<CameraComponent>().as_ptr())fn(*c);
 }
}
// Scope camera-component writes around GameRenderer::renderCurrentFrame, earlier
// than view-object construction. Restore only live fields still owned by us.
// Do not retain engine pointers between frames or modify player-follow rigs/options.
struct FrameCameraScope {
 struct Snapshot {
  CameraComponent* identity{};glm::vec3 position{};glm::quat orientation{};glm::mat4 matrix{1.f};
 };
 std::array<Snapshot,16> previous{};std::size_t count{};
 LocalPlayer* player{};void const* world{};std::uint64_t id{};int dim{};
 glm::vec3 position{};glm::quat orientation{};glm::mat4 matrix{1.f};
 FrameCameraScope(LocalPlayer* p,std::uint64_t i,int d):player(p),world(&p->getLevel()),id(i),dim(d){}
 FrameCameraScope(FrameCameraScope const&)=delete;
 FrameCameraScope& operator=(FrameCameraScope const&)=delete;
 bool apply(ClientInstance& client,cs::Pose const& pose){
  constexpr double rad=std::numbers::pi/180.;
  position={float(pose.eye.x),float(pose.eye.y),float(pose.eye.z)};
  glm::vec3 direction{float(-std::sin(pose.yaw*rad)*std::cos(pose.pitch*rad)),
                      float(-std::sin(pose.pitch*rad)),
                      float(std::cos(pose.yaw*rad)*std::cos(pose.pitch*rad))};
  if(std::abs(direction.y)>.9999f)return false;
  auto right=glm::normalize(glm::cross(direction,glm::vec3{0,1,0}));
  auto up=glm::cross(right,direction);
  orientation=glm::normalize(glm::quat_cast(glm::mat3{right,up,-direction}));
  matrix=glm::lookAtRH(position,position+direction,up);
  return refresh(client);
 }
 bool refresh(ClientInstance& client){
  bool overflow=false;std::size_t targets=0;
  visitCameras(client,true,[&](CameraComponent& c){
   ++targets;
   Snapshot* saved=nullptr;
   for(std::size_t i=0;i<count;++i)if(previous[i].identity==&c){saved=&previous[i];break;}
   if(!saved){
    if(count==previous.size()){overflow=true;return;}
    saved=&previous[count++];*saved={&c,c.mPosition.get(),c.mOrientation.get(),c.mSavedModelView->_m.get()};
   }else{
    // Preserve intervening owner changes if vanilla has rebuilt the rig since this frame began.
    if(c.mPosition.get()!=position)saved->position=c.mPosition.get();
    if(c.mOrientation.get()!=orientation)saved->orientation=c.mOrientation.get();
    if(c.mSavedModelView->_m.get()!=matrix)saved->matrix=c.mSavedModelView->_m.get();
   }
   c.mPosition=position;c.mOrientation=orientation;c.mSavedModelView->_m=matrix;
  });
  return targets!=0&&!overflow;
 }
 ~FrameCameraScope() noexcept {restore();}
 void restore() noexcept {
  if(!count)return;
  try{
   auto client=ll::service::getClientInstance();
   if(!client||client->getLocalPlayer()!=player||!player->hasRuntimeID()||!player->mLevel||&player->getLevel()!=world||
      static_cast<std::uint64_t>(player->getRuntimeID().rawID)!=id||
      static_cast<int>(player->getDimensionId())!=dim)return;
   // Include cameras that became inactive during the original render call.
   visitCameras(*client,false,[&](CameraComponent& c){
    for(std::size_t i=0;i<count;++i)if(previous[i].identity==&c){
     auto& s=previous[i];
     if(c.mPosition.get()==position)c.mPosition=s.position;
     if(c.mOrientation.get()==orientation)c.mOrientation=s.orientation;
     if(c.mSavedModelView->_m.get()==matrix)c.mSavedModelView->_m=s.matrix;
     s.identity=nullptr;break;
    }
   });
  }catch(...){try{logger().warn("Render frame cleanup failed; native camera owner will rebuild its view.");}catch(...){}}
  count=0;
 }
};
// Stock camera fade is a registry context singleton, distinct from the bed UI
// background. Never modify keyframes, sleep timers, player state or gamma.
// Read the camera registry first, then the local player registry if distinct.
using FadeComponent=MinecraftCamera::CameraFadeEffectComponent;
template<class Registry> static FadeComponent* contextFade(Registry& registry){
 if constexpr(requires{registry.ctx().template find<FadeComponent>();})
  return registry.ctx().template find<FadeComponent>();
 else return nullptr;
}
static FadeComponent* sleepFade(ClientInstance& client,LocalPlayer& player){
 if(auto registry=client.getCameraRegistry()){
  auto& game=registry->mGameCamera.get();
  if(game)if(auto* fade=contextFade(game->getRegistry()))return fade;
 }
 return contextFade(player.getEntityContext().getRegistry());
}
class FrameSleepFade {
 LocalPlayer* owner{};void const* world{};FadeComponent* identity{};float alpha{},elapsed{},red{},green{},blue{},tintAlpha{};
 std::uint64_t id{};int dim{};
public:
 FrameSleepFade()=default;
 FrameSleepFade(FrameSleepFade const&)=delete;
 FrameSleepFade& operator=(FrameSleepFade const&)=delete;
 bool apply(bool verifiedScope){
  if(!verifiedScope&&!cs_native_presentation::cameraActive())return false;
  if(identity){restore();}
  auto client=ll::service::getClientInstance();auto* p=client?client->getLocalPlayer():nullptr;
  if(!p||p!=state.player||!p->mLevel||&p->getLevel()!=state.world||!p->isSleeping()||!p->hasRuntimeID())return false;
  auto* c=sleepFade(*client,*p);if(!c)return false;
  auto color=c->mColor.get();float a=c->mFadeAnimation->mCurrentValue;
  if(!c->mPlayerWasSleeping||!std::isfinite(a)||a<0.f||a>1.f||
     !std::isfinite(color.a)||color.a<0.f||color.a>1.f||(a==0.f&&color.a==0.f))return false;
  owner=p;world=&p->getLevel();identity=c;id=state.id;dim=state.dim;alpha=a;elapsed=c->mFadeAnimation->mElapsedTime;red=color.r;green=color.g;blue=color.b;
  tintAlpha=color.a;
  c->mColor.get().a=0.f;
  c->mFadeAnimation->mCurrentValue=0.f;
  return true;
 }
 ~FrameSleepFade() noexcept {restore();}
 void restore() noexcept {
  if(!identity)return;
  auto* expected=identity;identity=nullptr;
  try{
   auto client=ll::service::getClientInstance();auto* p=client?client->getLocalPlayer():nullptr;
   if(!p||p!=owner||!p->mLevel||&p->getLevel()!=world||!p->hasRuntimeID()||static_cast<std::uint64_t>(p->getRuntimeID().rawID)!=id||
      static_cast<int>(p->getDimensionId())!=dim)return;
   auto* c=sleepFade(*client,*p);if(c!=expected)return;
   auto color=c->mColor.get();
   if(!c->mPlayerWasSleeping||color.r!=red||color.g!=green||color.b!=blue)return;
   if(color.a==0.f)c->mColor.get().a=tintAlpha;
   if(static_cast<float>(c->mFadeAnimation->mCurrentValue)==0.f&&elapsed==static_cast<float>(c->mFadeAnimation->mElapsedTime))
    c->mFadeAnimation->mCurrentValue=alpha;
  }catch(...){}
 }
};
thread_local FrameSleepFade* activeFade=nullptr;
static void suppressSleepFade(bool verifiedScope=false) noexcept {
 if(!activeFade)return;
 try{
  if(activeFade->apply(verifiedScope)){
   if(!state.fadeObserved){state.fadeObserved=true;logger().info("Dev7 stock sleep camera fade suppressed for render.");}
  }else if(!state.fadeObserved&&!state.fadeMissLogged&&state.started>0&&now()-state.started>2.0){
   state.fadeMissLogged=true;logger().warn("Dev7 stock fade component/tint not found; native fade retained.");
  }
 }catch(...){if(!state.fadeMissLogged){state.fadeMissLogged=true;try{logger().warn("Dev7 fade unavailable; camera retained.");}catch(...){}}}
}
thread_local FrameCameraScope* activeScope=nullptr;
static bool hideFirstPerson(IClientInstance& client){
 return activeScope&&submitted&&enabled.load()&&presentationConfigured.load()&&client.isPrimaryClient()&&client.getLocalPlayer()==state.player;
}
LL_TYPE_INSTANCE_HOOK(SleepFirstPersonPass,ll::memory::HookPriority::Lowest,InGamePlayScreen,
 &InGamePlayScreen::$_shouldRenderFirstPersonObjects,bool,::LevelRenderer& renderer){
 Bedrock::NotNullNonOwnerPtr<IClientInstance> const& client=mClient;
 if(hideFirstPerson(*client))return false;
 return origin(renderer);
}
// Only the first-person pass, not world actors or items in other players' hands.
// The active scope is cleared even if the frame fails or the shot is cancelled.
LL_TYPE_INSTANCE_HOOK(SleepFirstPerson,ll::memory::HookPriority::Lowest,ItemInHandRenderer,
 &ItemInHandRenderer::renderFirstPerson,void,::BaseActorRenderContext& context,::Matrix const& prevProj,::ItemContextFlags flags){
 IClientInstance& client=mClient;
 if(hideFirstPerson(client))return;
 origin(context,prevProj,flags);
}
thread_local bool frameInProgress=false;
struct FrameGuard {
 bool completed=false;
 FrameGuard(){frameInProgress=true;}
 ~FrameGuard(){skyDimension=nullptr;if(!completed){cs_native_presentation::clear();publishFasterDaysLease(false);}submitted.reset();activeScope=nullptr;activeFade=nullptr;frameInProgress=false;}
};
LL_TYPE_INSTANCE_HOOK(SleepFrame,ll::memory::HookPriority::Lowest,GameRenderer,
 &GameRenderer::renderCurrentFrame,void,float partialTick){
 if(!enabled.load(std::memory_order_acquire)||frameInProgress) {origin(partialTick);return;}
 refreshCameraSettings(now());
 if(!runtimeConfigured||!experiment.load()){publishFasterDaysLease(false);state.reset();cs_native_presentation::clear();origin(partialTick);return;}
 std::optional<FrameCameraScope> scope;
 FrameGuard guard;
 submitted.reset();state.viewReached=false;state.viewMatched=false;cs_native_presentation::clear();
 frameSerial=++presentationSerial;if(!frameSerial)frameSerial=++presentationSerial;
 try{
  auto client=ll::service::getClientInstance();auto* p=client?client->getLocalPlayer():nullptr;
  if(!client||!validClient(*client)||!p||!p->mLevel||!p->isAlive()||!p->hasRuntimeID()){state.reset();cs_native_presentation::resetSession();}
  else{
   auto id=static_cast<std::uint64_t>(p->getRuntimeID().rawID);auto dim=static_cast<int>(p->getDimensionId());auto gen=generation.load();
   if(state.gen!=gen||state.player!=p||state.world!=&p->getLevel()||state.id!=id||state.dim!=dim){state.reset();cs_native_presentation::resetSession();state.gen=gen;state.player=p;state.world=&p->getLevel();state.id=id;state.dim=dim;}
   bool sleeping=p->isSleeping();
    auto health=p->getHealth();
    bool const hurt=state.lastHealth>=0&&health<state.lastHealth;
    state.lastHealth=health;
   bool waking=state.seen&&state.sleeping&&!sleeping;
   auto const clockNow=now();
   bool const rememberAwake=!sleeping&&!waking&&clockNow-state.lastAwakeAt>=1.;
   auto const sampleTime=(sleeping||waking||state.wakePending||state.sunrisePending||state.sunrise.active()||rememberAwake)?p->getLevel().getTime():-1;
   if(rememberAwake){state.lastAwakeTime=sampleTime;state.lastAwakeAt=clockNow;}
   if(sleeping&&state.initialSleepTime>=0&&cs::morningAfter(state.initialSleepTime,sampleTime))state.morningSeen=true;
   if(waking){
      auto at=p->getPosition();state.wakePosition={at.x,at.y,at.z};state.wakePositionValid=true;
     refreshCameraSettings(now(),true);
     state.wakeObservedAt=now();state.wakePending=settings.postWakeHold>0&&!state.failed&&state.orbit.ownsShot();
     state.sunrisePending=smoothSunrise&&dim==0&&!state.sunriseStarted;
    if(probeSleep)logger().info("Wake sample: initial={} current={} duration={} morningSeen={}",state.initialSleepTime,sampleTime,settings.postWakeHold,state.morningSeen);
   }
   bool naturalWake=state.wakePending&&(state.morningSeen||cs::morningAfter(state.initialSleepTime,sampleTime));
    if(state.wakePending&&(naturalWake||now()-state.wakeObservedAt>2.0))state.wakePending=false;
   if(!state.seen||state.sleeping!=sleeping){
    cs_native_presentation::resetSession();state.fadeObserved=false;state.fadeMissLogged=false;
    if(sleeping||!state.seen){
     state.recoveryLogged=false;state.recovery={};state.failed=false;state.firstMatch=false;state.moving=false;state.denied=false;state.missed=0;state.attempts=0;state.started=0;
     state.initialSleepTime=sleeping?sampleTime:-1;state.morningSeen=false;state.wakePending=false;
     if(sleeping){
      state.bedEntered=clockNow;state.sunrise.stop();state.sunriseStarted=false;state.sunrisePending=false;
      if(clockNow-state.lastAwakeAt<=2.&&cs::morningAfter(state.lastAwakeTime,sampleTime)){
       state.initialSleepTime=state.lastAwakeTime;state.morningSeen=true;
      }
     }
    }
    state.seen=true;state.sleeping=sleeping;
    if(probeSleep)logger().info("Frame sleep state: sleeping={} dimension={}",sleeping,dim);
   }
   auto* camera=gameCamera(*client);auto t=now();
   bool escape=(sleeping||waking||state.wakePending||state.orbit.postWake())&&(GetAsyncKeyState(VK_ESCAPE)&0x8000);
   bool danger=safetyCancel.exchange(false)||(hurt&&(sleeping||waking||state.orbit.postWake()||state.wakePending));
    if(!sleeping&&state.wakePositionValid&&(state.orbit.postWake()||state.wakePending)){
     auto at=p->getPosition();auto a=state.wakePosition;
     danger=danger||std::hypot(double(at.x)-a.x,double(at.z)-a.z)>2.0||std::abs(double(at.y)-a.y)>2.0;
    }
    if(danger){state.wakePending=false;state.orbit.cancel();state.failed=true;releaseInput();cs_native_presentation::clear();logger().warn("Cinematic cancelled: local player hurt or displaced; normal controls restored.");}
    if(escape){state.wakePending=false;state.orbit.cancel();state.failed=true;releaseInput();cs_native_presentation::clear();}
   bool const shot=sleeping||waking||state.wakePending||state.orbit.postWake();
   bool screenOK=!shot||safeScreen(*client);
   if(!smoothSunrise||dim!=0||escape||state.failed||(!screenOK&&shot)){
    state.sunrise.stop();state.sunrisePending=false;
   }else{
    if((sleeping||state.sunrisePending)&&!state.sunriseStarted&&cs::morningAfter(state.initialSleepTime,sampleTime)){
     state.sunrise.begin(state.initialSleepTime,sampleTime,clockNow,sunriseSeconds,clockNow-state.bedEntered);
     state.sunriseStarted=true;state.sunrisePending=false;
    }
    if(state.sunrisePending&&clockNow-state.wakeObservedAt>2.)state.sunrisePending=false;
    if(auto skyTime=state.sunrise.sample(sampleTime,clockNow);skyTime&&(shot||safeScreen(*client))){
     skyDimension=&p->getDimension();realSkyTime=sampleTime;visualSkyTime=*skyTime;
    }
   }
   if(sleeping&&!screenOK){state.orbit.suspend(t);state.recovery.interrupted();}
   if(!camera){
    if(sleeping){state.orbit.suspend(t);if(screenOK&&state.recovery.allowed(t))state.recovery.missed(t);}
    else state.orbit.reset();
   }else{
    auto pos=p->getPosition();
    bool allowed=!state.failed&&screenOK&&state.recovery.allowed(t);
    auto pose=state.orbit.frame(t,1,sleeping,allowed,{pos.x,pos.y,pos.z},readPose(*camera),settings,
                                screenOK&&!state.failed&&!escape&&!danger, sleeping&&client->isInBedScreen(),naturalWake,state.wakePending);
    if(pose){
     scope.emplace(p,id,dim);
     if(!scope->apply(*client,*pose)){scope.reset();state.orbit.suspend(t);state.recovery.missed(t);}
     else {submitted=pose;activeScope=&*scope;++state.attempts;if(state.attempts==1){state.started=t;logger().info("Cinematic sleep view submitted to early camera components.");}}
    }
   }
   if(state.recovery.failed()){state.failed=true;state.orbit.cancel();}
   if(state.failed&&!escape&&!state.recoveryLogged){state.recoveryLogged=true;logger().warn("Dev8 camera recovery exhausted; vanilla retained until wake.");}
  }
 }catch(...){activeScope=nullptr;scope.reset();submitted.reset();state.orbit.cancel();if(!state.failed){state.failed=true;logger().warn("Early camera application failed; vanilla retained.");}}
 if(!submitted||state.failed){releaseInput();cs_native_presentation::clear();}
 // A single original render call. Fade scope is independent of camera ownership
 // and restores on every exit; it never changes the underlying sleep animation.
 {
  FrameSleepFade fade;activeFade=&fade;
  // Native UI may run before the final view. The companion serial is still
  // published only after the view matches the submitted local camera pose.
  if(submitted&&!state.failed&&presentationConfigured.load()){
   cs_native_presentation::prepareFrame(state.sleeping,state.orbit.postWake()||state.wakePending);
   if(state.sleeping)suppressSleepFade(true);
  }
  origin(partialTick);
  activeFade=nullptr;
 }
 if(submitted){if(state.viewMatched&&!state.failed){state.recovery.matched();renewInput(state.player);}else{releaseInput();state.recovery.missed(now());state.orbit.suspend(now());if(state.recovery.failed()){state.failed=true;state.orbit.cancel();}}}
 // Publish after the matched frame; visual sunrise may outlive the camera orbit.
 publishFasterDaysLease(!state.failed&&(skyDimension!=nullptr||(submitted&&state.viewMatched)||(state.wakePending&&state.orbit.ownsShot())||state.sunrisePending));
 // End the current frame's authority even after a previously successful orbit.
 cs_native_presentation::clear();
 submitted.reset();activeScope=nullptr;scope.reset();guard.completed=true;
}
// Check the returned view, rather than rewriting matrices late (which can drop geometry).
LL_TYPE_INSTANCE_HOOK(SleepView,ll::memory::HookPriority::Lowest,LevelRendererPlayer,
 ll::memory::unchecked(&LevelRendererPlayer::createViewRenderObject),::ViewRenderObject*,::ViewRenderObject* renderObject,::ScreenContext& screenContext,::SubClientId clientSubId){
 if(activeScope&&submitted&&state.sleeping&&presentationConfigured.load())suppressSleepFade(true);
 auto* result=origin(renderObject,screenContext,clientSubId);
 if(!submitted||!result||!enabled.load()||!state.player||!mClientInstance.isPrimaryClient()||mClientInstance.getLocalPlayer()!=state.player)return result;
 try{
  if((!state.player->isSleeping()&&!state.orbit.postWake()&&!state.wakePending)||!state.player->mLevel|| &state.player->getLevel()!=state.world){state.viewMatched=false;cs_native_presentation::clear();if(activeFade)activeFade->restore();return result;}
  state.viewReached=true;
  auto actual=result->mViewData.get().mCameraPos.get();auto expected=submitted->eye;
  bool match=std::isfinite(actual.x)&&std::isfinite(actual.y)&&std::isfinite(actual.z)&&
             std::abs(actual.x-expected.x)<.25&&std::abs(actual.y-expected.y)<.25&&std::abs(actual.z-expected.z)<.25;
  if(match){
   state.missed=0;state.viewMatched=true;
   cs_native_presentation::publish(frameSerial,state.orbit.postWake()||state.wakePending);
   suppressSleepFade();
   if(!state.firstMatch){state.firstMatch=true;logger().info("Final view matched camera sample; visual verification required.");}
   auto pos=state.player->getPosition();
   if(!state.moving&&std::hypot(expected.x-pos.x,expected.z-pos.z)>10.){state.moving=true;logger().info("Aerial displacement reached final view: ({},{},{}).",actual.x,actual.y,actual.z);}
  }else {
   state.viewMatched=false;
   if(activeFade)activeFade->restore();
   cs_native_presentation::clear();
   // Other view callbacks may follow; count one miss at frame end.
  }
 }catch(...){state.viewMatched=false;if(activeFade)activeFade->restore();cs_native_presentation::clear();state.failed=true;state.orbit.cancel();}
 return result;
}
// Keep the sleep-observation path already validated in the previous in-game test.
LL_TYPE_INSTANCE_HOOK(SleepObserver,ll::memory::HookPriority::Normal,LevelRendererPlayer,
 &LevelRendererPlayer::setupCamera,void,mce::Camera& camera,float alpha){
 // Refresh before vanilla builds the view, not after its matrices/culling are calculated.
 if(activeScope&&submitted&&enabled.load()){
  try{
   auto client=ll::service::getClientInstance();
   if(client&&mClientInstance.isPrimaryClient()&&mClientInstance.getLocalPlayer()==state.player&&client->getLocalPlayer()==state.player&&state.player->mLevel&& &state.player->getLevel()==state.world){
    if(!activeScope->refresh(*client))throw std::runtime_error("camera target changed");
   }
  }catch(...){
   cs_native_presentation::clear();if(activeFade)activeFade->restore();activeScope->restore();activeScope=nullptr;submitted.reset();state.orbit.suspend(now());state.recovery.missed(now());
  }
 }
 origin(camera,alpha);
 if(activeScope&&submitted&&state.sleeping&&presentationConfigured.load())suppressSleepFade(true);
 if(!enabled.load()||!runtimeConfigured||!probeSleep.load())return;
 struct Observation{unsigned gen{};std::uint64_t id{};int dim{},perspective{};bool seen{},sleeping{};};
 static thread_local Observation obs;
 try{
  auto* p=mClientInstance.getLocalPlayer();if(!p||!p->isAlive()||!p->hasRuntimeID()){obs={};return;}
  auto gen=generation.load();auto id=static_cast<std::uint64_t>(p->getRuntimeID().rawID);auto dim=static_cast<int>(p->getDimensionId());auto sleeping=p->isSleeping();auto perspective=mClientInstance.getOptions().getPlayerViewPerspective();
  if(!obs.seen||obs.gen!=gen||obs.id!=id||obs.dim!=dim){obs={gen,id,dim,perspective,true,sleeping};logger().info("Sleep observer ready: sleeping={} perspective={}",sleeping,perspective);}
  else if(obs.sleeping!=sleeping){logger().info("Sleep observer: sleeping={} previousAwakePerspective={} currentPerspective={}",sleeping,obs.perspective,perspective);obs.sleeping=sleeping;}
  if(!sleeping)obs.perspective=perspective;
 }catch(...){obs={};}
}
class Mod{
  ll::mod::NativeMod& mod=*ll::mod::NativeMod::current();bool configured=false,frameInstalled=false,viewInstalled=false,observerInstalled=false,handInstalled=false,firstPersonPassInstalled=false,skyInstalled=false,skyLocalInstalled=false,presentationRequested=true,inputTickInstalled=false,turnInstalled=false,turnDeltaInstalled=false;
public:
 static Mod& instance(){static Mod m;return m;}
 bool load(){mod.getLogger().info("Build identity: {}",BuildId);try{auto path=mod.getConfigDir()/"settings.json";settingsPath=path;if(std::filesystem::exists(path)){
  std::ifstream in(path);auto j=nlohmann::json::parse(in);in.close();configured=j.value("enabled",false);probeSleep=j.value("probeSleep",true);experiment=j.value("experimentalCamera",false);presentationRequested=j.value("cinematicPresentation",true);presentationConfigured=presentationRequested;
  settings=readCameraSettings(j);readSunriseSettings(j);
  nlohmann::json defaults={{"enabled",false},{"probeSleep",true},{"experimentalCamera",false},{"cinematicPresentation",true},{"radius",35.},{"height",20.},{"speed",5.},{"entry",1.},{"clockwise",true},{"targetOffset",0.},{"extendedDuration",0.},{"complete360",false},{"smoothSunrise",true},{"sunriseDuration",0.}};
  bool migrate=false;for(auto i=defaults.begin();i!=defaults.end();++i)if(!j.contains(i.key())){j[i.key()]=i.value();migrate=true;}
  if(migrate){
   std::error_code ec;auto backup=path;backup+=L".pre-dev9.bak";
   if(!std::filesystem::exists(backup,ec)&&!ec)std::filesystem::copy_file(path,backup,std::filesystem::copy_options::none,ec);
   if(!ec){
    auto tmp=path;tmp+=L".dev9.tmp";std::ofstream out(tmp);out<<j.dump(2);out.close();
    if(!out){std::filesystem::remove(tmp,ec);mod.getLogger().warn("Settings migration temporary write failed; existing file preserved.");}
    else if(!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){auto error=GetLastError();std::filesystem::remove(tmp,ec);mod.getLogger().warn("Settings migration replace failed (Win32 error {}); existing file preserved.",error);}
    else mod.getLogger().info("Settings migration saved; duration slider key available.");
   }else mod.getLogger().warn("Settings backup failed; existing file preserved.");
  }
 }else{std::filesystem::create_directories(path.parent_path());std::ofstream out(path);out<<nlohmann::json{{"enabled",false},{"probeSleep",true},{"experimentalCamera",false},{"cinematicPresentation",true},{"radius",35.},{"height",20.},{"speed",5.},{"entry",1.},{"clockwise",true},{"targetOffset",0.},{"extendedDuration",0.},{"complete360",false},{"smoothSunrise",true},{"sunriseDuration",0.}}.dump(2);}
 runtimeConfigured=configured;{std::error_code ec;auto stamp=std::filesystem::last_write_time(path,ec);if(!ec)settingsStamp=stamp;settingsNextCheck=0;}
 mod.getLogger().info("Settings: path={} enabled={} probeSleep={} experimentalCamera={}",path.string(),configured,probeSleep.load(),experiment.load());
 }catch(...){configured=false;mod.getLogger().warn("Invalid settings; hooks disabled. Existing config preserved.");}return true;}
 bool enable(){try{
  if(!versionOK()){mod.getLogger().warn("Unsupported executable or loader: no hooks installed.");return true;}
  if(SleepObserver::hook(true)!=0){mod.getLogger().error("Sleep observer hook unavailable; disabled.");return true;}observerInstalled=true;
  {
   if(SleepView::hook(true)!=0){disable();mod.getLogger().error("Final view hook unavailable; disabled.");return true;}viewInstalled=true;
   handInstalled=SleepFirstPerson::hook(true)==0;
   firstPersonPassInstalled=SleepFirstPersonPass::hook(true)==0;
   skyInstalled=SleepSkyTime::hook(true)==0;
   // Keep the previously tested explicit-time sky hook only; no overloaded getter recursion.
   skyLocalInstalled=false;
   try{inputTickInstalled=SleepInputTick::hook(true)==0;}catch(...){}
   try{turnInstalled=SleepTurn::hook(true)==0;}catch(...){}
   try{turnDeltaInstalled=SleepTurnDelta::hook(true)==0;}catch(...){}
   mod.getLogger().info("Cinematic local input hooks: movement={} turn={} turnDelta={}",inputTickInstalled,turnInstalled,turnDeltaInstalled);
   mod.getLogger().info("Cinematic gameplay input/action hooks: {}/{}",installActions(),actionHooks.size());
   mod.getLogger().info("Local sunrise renderer hooks: explicitTime={} localTime={}",skyInstalled,skyLocalInstalled);
   mod.getLogger().info("Cinematic first-person suppression hook={} parent pass={}",handInstalled,firstPersonPassInstalled);
   if(SleepFrame::hook(true)!=0){disable();mod.getLogger().error("Frame camera hook unavailable; disabled.");return true;}frameInstalled=true;
  }
  {
   cs_native_presentation::setRequested(runtimeConfigured&&experiment.load()&&presentationRequested);
   if(!cs_native_presentation::install()){mod.getLogger().warn("Dev7 bed UI guards unavailable; vanilla UI retained. Camera-state ABI and scoped fade remain independent.");}
   else mod.getLogger().info("Cinematic presentation hooks installed; live sleep UI verification required.");
  }
  generation.fetch_add(1);enabled=true;
  mod.getLogger().info("Cinematic camera: camera={} presentationRequested={} extendedDuration={} complete360={}; visual sunrise is renderer-only; vanilla world time retained.",experiment.load(),presentationRequested,settings.postWakeHold,settings.complete360);return true;
 }catch(...){disable();return false;}}
 bool disable(){enabled=false;publishFasterDaysLease(false);releaseInput();safetyCancel=false;generation.fetch_add(1);cs_native_presentation::setRequested(false);bool ok=cs_native_presentation::uninstall();if(!uninstallActions())ok=false;
  if(turnDeltaInstalled){if(SleepTurnDelta::unhook(true))turnDeltaInstalled=false;else ok=false;}
  if(turnInstalled){if(SleepTurn::unhook(true))turnInstalled=false;else ok=false;}
  if(inputTickInstalled){if(SleepInputTick::unhook(true))inputTickInstalled=false;else ok=false;}
  if(skyLocalInstalled){if(SleepSkyLocalTime::unhook(true))skyLocalInstalled=false;else ok=false;}
  if(skyInstalled){if(SleepSkyTime::unhook(true))skyInstalled=false;else ok=false;}
  if(firstPersonPassInstalled){if(SleepFirstPersonPass::unhook(true))firstPersonPassInstalled=false;else ok=false;}
  if(handInstalled){if(SleepFirstPerson::unhook(true))handInstalled=false;else ok=false;}
  if(frameInstalled){if(SleepFrame::unhook(true))frameInstalled=false;else ok=false;}
  if(viewInstalled){if(SleepView::unhook(true))viewInstalled=false;else ok=false;}
  if(observerInstalled){if(SleepObserver::unhook(true))observerInstalled=false;else ok=false;}
  return ok;}
};
}
LL_REGISTER_MOD(cs_native::Mod,cs_native::Mod::instance());
