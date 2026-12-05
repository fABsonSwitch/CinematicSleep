// Native API references: Lamium 0.10.4 (LGPL-3.0-only) setupCamera and player state.
// Playback 0.4.3 used to identify renderer hook/field names; independent implementation.
#include "SleepOrbit.h"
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
struct LocalState {
 cs::SleepOrbit orbit; unsigned gen{}; std::uint64_t id{},context{}; int dim{};
 void const* renderer{}; void const* playerIdentity{}; bool seen{},sleeping{},firstFrameLogged{},failed{};
 void reset(){*this=LocalState{};}
};
// Only the primary local client's view is sampled; no remote player iteration.
thread_local LocalState state;
static cs::Pose readPose(LevelRendererPlayer& level){
 auto eye=level.mCameraPos.get(); auto f=level.mCameraForward.get();
 constexpr double rad=std::numbers::pi/180.;
 return {{eye.x,eye.y,eye.z},std::atan2(-double(f.x),double(f.z))/rad,-std::atan2(double(f.y),std::hypot(double(f.x),double(f.z)))/rad,65.};
}
// Restore every modified value before returning from the renderer's view-construction call.
// This deliberately does NOT change camera ECS, player position, options, or server state.
struct CameraScope {
 mce::Camera& camera; glm::mat4 matrix; glm::vec3 pos,right,up,forward;
 explicit CameraScope(mce::Camera& c):camera(c),matrix(*c.viewMatrixStack->top()._m),pos(c.mPosition.get()),right(c.mRight.get()),up(c.mUp.get()),forward(c.mForward.get()){}
 CameraScope(CameraScope const&)=delete; CameraScope& operator=(CameraScope const&)=delete;
 void set(glm::vec3 eye,glm::vec3 dir){
  camera.viewMatrixStack->getTop()._m=glm::lookAtRH(eye,eye+dir,glm::vec3{0,1,0});
  camera.viewMatrixStack->_isDirty=true;camera.updateViewMatrixDependencies();
  camera.mPosition=eye;camera.mForward=dir;camera.mRight=glm::normalize(glm::cross(dir,glm::vec3{0,1,0}));camera.mUp=glm::cross(camera.mRight.get(),dir);
 }
 ~CameraScope() noexcept {camera.viewMatrixStack->getTop()._m=matrix;camera.viewMatrixStack->_isDirty=true;camera.updateViewMatrixDependencies();camera.mPosition=pos;camera.mRight=right;camera.mUp=up;camera.mForward=forward;}
};
struct LevelScope {
 LevelRendererPlayer& level; Vec3 pos,target,forward,up;
 explicit LevelScope(LevelRendererPlayer& l):level(l),pos(l.mCameraPos.get()),target(l.mCameraTargetPos.get()),forward(l.mCameraForward.get()),up(l.mCameraUp.get()){}
 LevelScope(LevelScope const&)=delete;
 void set(glm::vec3 eye,glm::vec3 direction){auto right=glm::normalize(glm::cross(direction,glm::vec3{0,1,0}));auto u=glm::cross(right,direction);level.mCameraPos=Vec3{eye.x,eye.y,eye.z};level.mCameraTargetPos=Vec3{eye.x,eye.y,eye.z};level.mCameraForward=Vec3{direction.x,direction.y,direction.z};level.mCameraUp=Vec3{u.x,u.y,u.z};}
 ~LevelScope() noexcept {level.mCameraPos=pos;level.mCameraTargetPos=target;level.mCameraForward=forward;level.mCameraUp=up;}
};
static bool cameraReady(mce::Camera& c){return !c.viewMatrixStack->stack->empty();}
// Verified source signature; Windows link and runtime dispatch remain release gates.
LL_TYPE_INSTANCE_HOOK(SleepView,ll::memory::HookPriority::Lowest,LevelRendererPlayer,
 ll::memory::unchecked(&LevelRendererPlayer::createViewRenderObject),::ViewRenderObject*,::ViewRenderObject* renderObject,::ScreenContext& screenContext,::SubClientId clientSubId){
 if(!enabled.load(std::memory_order_acquire))return origin(renderObject,screenContext,clientSubId);
 auto& level=*static_cast<LevelRendererPlayer*>(this);
 std::optional<CameraScope> worldScope,localScope;
 std::optional<LevelScope> levelScope;
 std::optional<cs::Pose> applied;
 try{
  auto current=ll::service::getClientInstance();auto* player=mClientInstance.getLocalPlayer();
  if(!current||!player||current->getLocalPlayer()!=player||!player->isAlive()||!player->hasRuntimeID()){state.reset();}else{
  auto id=static_cast<std::uint64_t>(player->getRuntimeID().rawID);auto dim=static_cast<int>(player->getDimensionId());auto gen=generation.load();
  if(state.gen!=gen||state.renderer!=this||state.playerIdentity!=player||state.id!=id||state.dim!=dim){state.reset();state.gen=gen;state.renderer=this;state.playerIdentity=player;state.id=id;state.dim=dim;state.context=1;}
  bool sleeping=player->isSleeping();
  if(!state.seen){state.seen=true;state.sleeping=sleeping;if(probeSleep)logger().info("Primary render view reached: sleeping={}",sleeping);}
  else if(state.sleeping!=sleeping){state.sleeping=sleeping;state.firstFrameLogged=false;state.failed=false;if(probeSleep)logger().info("Sleep transition: sleeping={} perspective={} dimension={}",sleeping,mClientInstance.getOptions().getPlayerViewPerspective(),dim);}
  // The current sleeping player position is used as the one-time anchor. No authoritative bed-coordinate accessor is assumed.
  auto position=player->getPosition();auto live=readPose(level);bool allowed=experiment.load()&&!state.failed;
  if(sleeping&&allowed){auto screen=current->getScreenName();allowed=(screen.starts_with("hud_screen")||screen.find("sleep")!=std::string::npos||screen.find("bed")!=std::string::npos)&&!(GetAsyncKeyState(VK_ESCAPE)&0x8000);}
  applied=state.orbit.frame(now(),state.context,sleeping,allowed,{position.x,position.y,position.z},live,settings);
  if(applied){
   auto& world=level.mWorldSpaceCamera.get();auto& local=current->getCamera();
   if(!cameraReady(world)||(&world!=&local&&!cameraReady(local)))throw std::runtime_error("Camera matrix stack unavailable");
   constexpr double rad=std::numbers::pi/180.;auto p=*applied;glm::vec3 eye{float(p.eye.x),float(p.eye.y),float(p.eye.z)};
   glm::vec3 direction{float(-std::sin(p.yaw*rad)*std::cos(p.pitch*rad)),float(-std::sin(p.pitch*rad)),float(std::cos(p.yaw*rad)*std::cos(p.pitch*rad))};
   if(std::abs(direction.y)>0.9999f)throw std::runtime_error("Degenerate camera basis");
   // Scope construction completes before any write; restore on exception or normal return.
   worldScope.emplace(world);if(&local!=&world)localScope.emplace(local);levelScope.emplace(level);
   worldScope->set(eye,direction);if(localScope)localScope->set(glm::vec3{},direction);levelScope->set(eye,direction);
  }
  }
 }catch(...){levelScope.reset();localScope.reset();worldScope.reset();state.orbit.cancel();applied.reset();if(!state.failed){state.failed=true;logger().warn("Experimental view unavailable; native camera retained for this sleep.");}}
 auto* result=origin(renderObject,screenContext,clientSubId);
 // No writes survive this function, even if the renderer did not consume the sample.
 levelScope.reset();localScope.reset();worldScope.reset();
 if(applied&&!state.firstFrameLogged){state.firstFrameLogged=true;logger().info("Experimental sleep view submitted; visual verification required.");}
 if(applied&&result){auto const& v=result->mViewData.get();auto actual=v.mCameraPos.get();auto expected=applied->eye;
  if(std::abs(actual.x-expected.x)>.25||std::abs(actual.y-expected.y)>.25||std::abs(actual.z-expected.z)>.25){state.failed=true;state.orbit.cancel();logger().warn("Renderer did not retain requested camera position; stopping experiment for this sleep.");}
 }
 return result;
}
class Mod{
 ll::mod::NativeMod& mod=*ll::mod::NativeMod::current();bool configured=false,installed=false;
public:
 static Mod& instance(){static Mod m;return m;}
 bool load(){try{auto path=mod.getConfigDir()/"settings.json";if(std::filesystem::exists(path)){
  std::ifstream in(path);auto j=nlohmann::json::parse(in);configured=j.value("enabled",false);probeSleep=j.value("probeSleep",true);experiment=j.value("experimentalCamera",false);
  settings.radius=j.value("radius",35.);settings.height=j.value("height",20.);settings.speed=j.value("speed",5.);settings.entry=j.value("entry",1.);settings.clockwise=j.value("clockwise",true);settings.targetOffset=j.value("targetOffset",0.);settings.normalize();
 }else{std::filesystem::create_directories(path.parent_path());std::ofstream out(path);out<<nlohmann::json{{"enabled",false},{"probeSleep",true},{"experimentalCamera",false}}.dump(2);}
 mod.getLogger().info("Settings: path={} enabled={} probeSleep={} experimentalCamera={}",path.string(),configured,probeSleep.load(),experiment.load());
 }catch(...){configured=false;mod.getLogger().warn("Invalid settings; hooks disabled. Existing config preserved.");}return true;}
 bool enable(){if(!configured){mod.getLogger().info("Cinematic Sleep disabled in settings.");return true;}try{
  if(!versionOK()){mod.getLogger().warn("Unsupported executable or loader: no hooks installed.");return true;}
  if(SleepView::hook(true)!=0){mod.getLogger().error("Native view hook unavailable; disabled.");return true;}installed=true;generation.fetch_add(1);enabled=true;
  mod.getLogger().warn("Experimental camera build: camera={} (HUD unchanged; no companion integrations).",experiment.load());return true;
 }catch(...){disable();return false;}}
 bool disable(){enabled=false;generation.fetch_add(1);if(installed){if(!SleepView::unhook(true))return false;installed=false;}return true;}
};
}
LL_REGISTER_MOD(cs_native::Mod,cs_native::Mod::instance());
