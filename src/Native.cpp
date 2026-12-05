// Native API references: Lamium 0.10.4 (LGPL-3.0-only) setupCamera and player state.
// Playback 0.4.3 used to identify renderer hook/field names; independent implementation.
#include "SleepOrbit.h"
#include "SleepScreen.h"
#include "FramePresentationPolicy.h"
#include "mc/deps/ecs/gamerefs_entity/EntityContext.h"
#include "mc/deps/minecraft_camera/components/CameraFadeEffectComponent.h"
#include "mc/client/gui/VisibilityFlag.h"
#include "mc/client/gui/controls/UIControl.h"
#include "mc/client/gui/controls/VisualTree.h"
#include "mc/client/gui/screens/ScreenView.h"
#include <memory>
#include <string_view>
#include "mc/client/renderer/game/GameRenderer.h"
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
std::atomic<bool> enabled=false, probeSleep=true, experiment=false;
constexpr char BuildId[]="CinematicSleep-dev6-presentation-20261205";
std::atomic<bool> presentationEnabled=true, suppressSleepFade=true, hideGameplayHud=true;
cs::Settings settings{}; // configured before installing hooks; never changed while enabled
std::atomic<unsigned> generation{0};
static auto& logger(){return ll::mod::NativeMod::current()->getLogger();}
static double now(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
static bool versionOK(){
 auto v=ll::getLoaderVersion();
 logger().info("Version guard: loader={}, game={}",v.to_string(),ll::getGameVersion().to_string());
 if(v.major!=26||v.minor!=60||v.patch!=13)return false;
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
 LocalPlayer const* player{}; bool seen{},sleeping{},failed{},firstMatch{},moving{},denied{};
 unsigned missed{},attempts{}; bool viewReached{}; double started{};
 bool fadeObserved{},fadeMissLogged{},hudObserved{},screenObserved{},presentationObserved{};
 void reset(){*this=LocalState{};}
};
thread_local LocalState state;
thread_local std::optional<cs::Pose> submitted;
using CameraComponent=MinecraftCamera::CameraComponent;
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
 LocalPlayer* player{};std::uint64_t id{};int dim{};
 glm::vec3 position{};glm::quat orientation{};glm::mat4 matrix{1.f};
 FrameCameraScope(LocalPlayer* p,std::uint64_t i,int d):player(p),id(i),dim(d){}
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
   if(!client||client->getLocalPlayer()!=player||!player->hasRuntimeID()||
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
thread_local FrameCameraScope* activeScope=nullptr;
thread_local bool frameInProgress=false;

// This is a query of the existing render transaction, not a new camera state.
// It is valid only on the render thread, while the verified orbit owns this frame.
// Companions call with a held DLL reference; no callbacks or pointers cross DLLs.
static bool presentationFrameActive() noexcept {
 return cs::presentationFrame(enabled.load(std::memory_order_acquire),presentationEnabled.load(),
    frameInProgress,submitted.has_value(),state.firstMatch,state.failed,state.orbit.active());
}
extern "C" __declspec(dllexport) std::uint32_t csSleepPresentationFrameV1() noexcept {
 return presentationFrameActive()?1u:0u;
}
using FadeComponent=MinecraftCamera::CameraFadeEffectComponent;
template<class Registry> static FadeComponent* registrySleepFade(Registry& registry) {
 if constexpr(requires{registry.ctx().template find<FadeComponent>();}){
  return registry.ctx().template find<FadeComponent>();
 }else return nullptr;
}
static FadeComponent* sleepFade(LocalPlayer& player){
 auto& registry=player.getEntityContext().getRegistry();
 return registrySleepFade(registry);
}
// A presentation-only render scope. Do not edit the fade keyframes or the
// sleeping owner bit, because the real wake system still owns that animation.
class FrameSleepFade {
 LocalPlayer* owner{};FadeComponent* identity{};float oldAlpha{};
 std::uint64_t id{};int dim{};
public:
 FrameSleepFade()=default;
 FrameSleepFade(FrameSleepFade const&)=delete;
 FrameSleepFade& operator=(FrameSleepFade const&)=delete;
 bool apply(){
  if(!presentationFrameActive()||!suppressSleepFade.load())return false;
  auto client=ll::service::getClientInstance();auto* player=client?client->getLocalPlayer():nullptr;
  if(!player||player!=state.player||!player->isSleeping()||!player->hasRuntimeID())return false;
  auto* component=sleepFade(*player);if(!component)return false;
  auto color=component->mColor.get();float alpha=component->mFadeAnimation->mCurrentValue.get();
  if(!cs::sleepFadeMatches(component->mPlayerWasSleeping.get(),color.r,color.g,color.b,alpha))return false;
  owner=player;identity=component;id=state.id;dim=state.dim;oldAlpha=alpha;
  component->mFadeAnimation->mCurrentValue=0.f;
  return true;
 }
 ~FrameSleepFade() noexcept {
  if(!identity)return;
  try{
   auto client=ll::service::getClientInstance();auto* p=client?client->getLocalPlayer():nullptr;
   if(p!=owner||!p||!p->hasRuntimeID()||
      static_cast<std::uint64_t>(p->getRuntimeID().rawID)!=id||
      static_cast<int>(p->getDimensionId())!=dim)return;
   auto* live=sleepFade(*p);
   // Compare ownership and the exact value we wrote. If wake/tick changed
   // the animation, leave its newer state alone.
   if(live==identity&&p->isSleeping()&&live->mPlayerWasSleeping.get()&&
      live->mFadeAnimation->mCurrentValue.get()==0.f){
     auto color=live->mColor.get();
     if(cs::sleepFadeMatches(true,color.r,color.g,color.b,oldAlpha))live->mFadeAnimation->mCurrentValue=oldAlpha;
   }
  }catch(...){}
 }
};
// Suppress only the stock gameplay view's root for this draw; never return
// early from ScreenView::render, so the LL UI event bus and companion draws
// can still run. No change to F1, saved HUD state or screen stack.
LL_TYPE_INSTANCE_HOOK(CinematicGameplayHud,ll::memory::HookPriority::Lowest,ScreenView,
 &ScreenView::render,void,UIRenderContext& context){
 if(!presentationFrameActive()||!hideGameplayHud.load())return origin(context);
 auto const& tree=mVisualTree;
 if(!tree||!tree->mRootControl||!cs::gameplayHudView(getScreenName()))return origin(context);
 // Root identity must match the exact gameplay view. Never hide the bed
 // scene or a menu, even if its name merely contains "hud".
 auto const& name=*tree->mRootControlName;
 if(name!="hud.hud_screen"&&name!="hud.crosshair_screen"&&name!="hud.debug_screen"&&name!="hud.toast_screen"&&
    name!="crosshair.crosshair_screen"&&name!="debug_screen.debug_screen"&&name!="toast_screen.toast_screen")return origin(context);
 struct Restore{
  std::shared_ptr<UIControl> root;::ui::VisibilityFlag previous;
  ~Restore(){if(root&&static_cast<::ui::VisibilityFlag>(root->mVisible)==::ui::VisibilityFlag::None)root->mVisible=previous;}
 };
 auto root=tree->mRootControl.get();Restore restore{root,static_cast<::ui::VisibilityFlag>(root->mVisible)};
 root->mVisible=::ui::VisibilityFlag::None;
 if(!state.hudObserved){state.hudObserved=true;logger().info("Cinematic gameplay HUD render suppressed: {}",name);}
 origin(context);
}

struct FrameGuard {
 FrameGuard(){frameInProgress=true;}
 ~FrameGuard(){submitted.reset();activeScope=nullptr;frameInProgress=false;}
};
LL_TYPE_INSTANCE_HOOK(SleepFrame,ll::memory::HookPriority::Lowest,GameRenderer,
 &GameRenderer::renderCurrentFrame,void,float partialTick){
 if(!enabled.load(std::memory_order_acquire)||!experiment.load()||frameInProgress) {origin(partialTick);return;}
 std::optional<FrameCameraScope> scope;
 FrameGuard guard;
 submitted.reset();state.viewReached=false;
 try{
  auto client=ll::service::getClientInstance();auto* p=client?client->getLocalPlayer():nullptr;
  if(!p||!p->isAlive()||!p->hasRuntimeID()){state.reset();}
  else{
   auto id=static_cast<std::uint64_t>(p->getRuntimeID().rawID);auto dim=static_cast<int>(p->getDimensionId());auto gen=generation.load();
   if(state.gen!=gen||state.player!=p||state.id!=id||state.dim!=dim){state.reset();state.gen=gen;state.player=p;state.id=id;state.dim=dim;}
   bool sleeping=p->isSleeping();
   if(!state.seen||state.sleeping!=sleeping){
    state.seen=true;state.sleeping=sleeping;state.failed=false;state.firstMatch=false;state.moving=false;state.denied=false;state.missed=0;state.attempts=0;state.started=0;
    state.fadeObserved=false;state.fadeMissLogged=false;state.hudObserved=false;state.screenObserved=false;state.presentationObserved=false;
    if(probeSleep)logger().info("Frame sleep state: sleeping={} dimension={}",sleeping,dim);
   }
   auto* camera=gameCamera(*client);
   if(!camera){if(sleeping)state.orbit.cancel();else state.orbit.reset();if(sleeping&&!state.failed){state.failed=true;logger().warn("Game camera component unavailable; skipping sleep shot.");}}
   else{
    auto pos=p->getPosition();bool allowed=!state.failed;
    if(sleeping&&allowed){
     auto screen=client->getScreenName();
     allowed=cs::sleepScreenAllows(screen)&&!(GetAsyncKeyState(VK_ESCAPE)&0x8000);
     if(!allowed&&!state.denied){state.denied=true;logger().info("Sleep camera cancelled for screen={} or Escape",screen);}
    }
    auto pose=state.orbit.frame(now(),1,sleeping,allowed,{pos.x,pos.y,pos.z},readPose(*camera),settings);
    if(pose){
     scope.emplace(p,id,dim);
     if(!scope->apply(*client,*pose)){scope.reset();state.failed=true;state.orbit.cancel();logger().warn("No safe camera component target; sleep shot cancelled.");}
     else {submitted=pose;activeScope=&*scope;++state.attempts;if(state.attempts==1){state.started=now();logger().info("Experimental sleep view submitted to early camera components.");}}
    }
   }
  }
 }catch(...){activeScope=nullptr;scope.reset();submitted.reset();state.orbit.cancel();if(!state.failed){state.failed=true;logger().warn("Early camera application failed; vanilla retained.");}}
 // Presentation is independent of the existing camera transaction. Keep the
 // exact Dev5 camera call and cleanup order. Never fail the orbit for an
 // unavailable presentation field.
 {
  FrameSleepFade fade;
  if(presentationFrameActive()){
   try{
    if(!state.presentationObserved){state.presentationObserved=true;logger().info("Dev6 presentation active on verified camera frame.");}
    if(!state.screenObserved){state.screenObserved=true;auto client=ll::service::getClientInstance();if(client)logger().info("Dev6 sleep screen name: {}",client->getScreenName());}
    if(fade.apply()){
     if(!state.fadeObserved){state.fadeObserved=true;logger().info("Dev6 stock sleep fade alpha suppressed for render.");}
    }else if(suppressSleepFade.load()&&!state.fadeObserved&&!state.fadeMissLogged&&now()-state.started>2.0){
     state.fadeMissLogged=true;logger().warn("Sleep fade component/tint not identified; native fade retained.");
    }
   }catch(...){if(!state.fadeMissLogged){state.fadeMissLogged=true;logger().warn("Sleep fade presentation unavailable; camera retained.");}}
  }
  // A single call to the original renderer, as in Dev5.
  origin(partialTick);
 }
 if(submitted&&!state.viewReached&&now()-state.started>1.5&&!state.moving){state.failed=true;state.orbit.cancel();logger().warn("Final view hook did not observe the orbit; returning to vanilla.");}
 submitted.reset();activeScope=nullptr;scope.reset();
}
// Check the returned view, rather than rewriting matrices late (which can drop geometry).
LL_TYPE_INSTANCE_HOOK(SleepView,ll::memory::HookPriority::Lowest,LevelRendererPlayer,
 ll::memory::unchecked(&LevelRendererPlayer::createViewRenderObject),::ViewRenderObject*,::ViewRenderObject* renderObject,::ScreenContext& screenContext,::SubClientId clientSubId){
 auto* result=origin(renderObject,screenContext,clientSubId);
 if(!submitted||!result||!enabled.load()||!state.player||state.viewReached||mClientInstance.getLocalPlayer()!=state.player)return result;
 try{
  state.viewReached=true;
  auto actual=result->mViewData.get().mCameraPos.get();auto expected=submitted->eye;
  bool match=std::isfinite(actual.x)&&std::isfinite(actual.y)&&std::isfinite(actual.z)&&
             std::abs(actual.x-expected.x)<.25&&std::abs(actual.y-expected.y)<.25&&std::abs(actual.z-expected.z)<.25;
  if(match){
   state.missed=0;
   if(!state.firstMatch){state.firstMatch=true;logger().info("Final view matched camera sample; visual verification required.");}
   auto pos=state.player->getPosition();
   if(!state.moving&&std::hypot(expected.x-pos.x,expected.z-pos.z)>10.){state.moving=true;logger().info("Aerial displacement reached final view: ({},{},{}).",actual.x,actual.y,actual.z);}
  }else if(++state.missed>=15&&now()-state.started>1.25&&!state.failed){
   state.failed=true;state.orbit.cancel();
   logger().warn("Renderer rejected repeated orbit samples: requested=({},{},{}) actual=({},{},{}); vanilla retained next frame.",expected.x,expected.y,expected.z,actual.x,actual.y,actual.z);
  }
 }catch(...){state.failed=true;state.orbit.cancel();}
 return result;
}
// Keep the sleep-observation path already validated in the previous in-game test.
LL_TYPE_INSTANCE_HOOK(SleepObserver,ll::memory::HookPriority::Normal,LevelRendererPlayer,
 &LevelRendererPlayer::setupCamera,void,mce::Camera& camera,float alpha){
 // Refresh before vanilla builds the view, not after its matrices/culling are calculated.
 if(activeScope&&submitted&&enabled.load()){
  try{
   auto client=ll::service::getClientInstance();
   if(client&&mClientInstance.getLocalPlayer()==state.player&&client->getLocalPlayer()==state.player){
    if(!activeScope->refresh(*client))throw std::runtime_error("camera target changed");
   }
  }catch(...){
   activeScope->restore();activeScope=nullptr;submitted.reset();state.failed=true;state.orbit.cancel();
  }
 }
 origin(camera,alpha);
 if(!enabled.load()||!probeSleep.load())return;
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
 ll::mod::NativeMod& mod=*ll::mod::NativeMod::current();bool configured=false,frameInstalled=false,viewInstalled=false,observerInstalled=false,hudInstalled=false;
public:
 static Mod& instance(){static Mod m;return m;}
 bool load(){mod.getLogger().info("Build identity: {}",BuildId);try{auto path=mod.getConfigDir()/"settings.json";if(std::filesystem::exists(path)){
  std::ifstream in(path);auto j=nlohmann::json::parse(in);configured=j.value("enabled",false);probeSleep=j.value("probeSleep",true);experiment=j.value("experimentalCamera",false);
  presentationEnabled=j.value("presentation",true);suppressSleepFade=j.value("suppressSleepFade",true);hideGameplayHud=j.value("hideGameplayHud",true);
  settings.radius=j.value("radius",35.);settings.height=j.value("height",20.);settings.speed=j.value("speed",5.);settings.entry=j.value("entry",1.);settings.clockwise=j.value("clockwise",true);settings.targetOffset=j.value("targetOffset",0.);settings.normalize();
 }else{std::filesystem::create_directories(path.parent_path());std::ofstream out(path);out<<nlohmann::json{{"enabled",false},{"probeSleep",true},{"experimentalCamera",false},{"presentation",true},{"suppressSleepFade",true},{"hideGameplayHud",true}}.dump(2);}
 mod.getLogger().info("Settings: path={} enabled={} probeSleep={} experimentalCamera={}",path.string(),configured,probeSleep.load(),experiment.load());
 }catch(...){configured=false;mod.getLogger().warn("Invalid settings; hooks disabled. Existing config preserved.");}return true;}
 bool enable(){if(!configured){mod.getLogger().info("Cinematic Sleep disabled in settings.");return true;}try{
  if(!versionOK()){mod.getLogger().warn("Unsupported executable or loader: no hooks installed.");return true;}
  if(SleepObserver::hook(true)!=0){mod.getLogger().error("Sleep observer hook unavailable; disabled.");return true;}observerInstalled=true;
  if(experiment.load()){
   if(SleepView::hook(true)!=0){disable();mod.getLogger().error("Final view hook unavailable; disabled.");return true;}viewInstalled=true;
   if(SleepFrame::hook(true)!=0){disable();mod.getLogger().error("Frame camera hook unavailable; disabled.");return true;}frameInstalled=true;
   if(presentationEnabled.load()&&hideGameplayHud.load()){
    try{hudInstalled=CinematicGameplayHud::hook(true)==0;}catch(...){hudInstalled=false;}
    if(!hudInstalled)mod.getLogger().warn("Gameplay HUD hook unavailable; native HUD retained.");
   }
  }
  generation.fetch_add(1);enabled=true;
  mod.getLogger().warn("Dev6 camera={} presentation={} hudHook={} fade={} (sleep scene/input not overridden).",experiment.load(),presentationEnabled.load(),hudInstalled,suppressSleepFade.load());return true;
 }catch(...){disable();return false;}}
 bool disable(){enabled=false;generation.fetch_add(1);bool ok=true;
  if(hudInstalled){if(CinematicGameplayHud::unhook(true))hudInstalled=false;else ok=false;}
  if(frameInstalled){if(SleepFrame::unhook(true))frameInstalled=false;else ok=false;}
  if(viewInstalled){if(SleepView::unhook(true))viewInstalled=false;else ok=false;}
  if(observerInstalled){if(SleepObserver::unhook(true))observerInstalled=false;else ok=false;}
  return ok;}
};
}
LL_REGISTER_MOD(cs_native::Mod,cs_native::Mod::instance());
