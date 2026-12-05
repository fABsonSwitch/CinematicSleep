// SDK signatures audited against LiteLDev/LeviLamina v26.60.13.
// Do not write game options, remove screen controllers, alter sleeping, or edit camera matrices.
#include "NativePresentation.h"
#include "PresentationFrame.h"
#include "SleepScreen.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/gui/screens/ScreenView.h"
#include "mc/client/gui/screens/UIScene.h"
#include "mc/client/gui/oreui/Scene.h"
#include "mc/client/renderer/screen/MinecraftUIRenderContext.h"
#include "mc/deps/input/enums/RawInputType.h"
#include "mc/deps/input/enums/ButtonState.h"
#include "mc/deps/input/enums/FocusImpact.h"
#include <Windows.h>
#include <chrono>
#include <string_view>
#include <atomic>
#include <array>
namespace cs_native_presentation {
static cs::PresentationFrame gate;
static std::atomic_bool requested{false},ready{false};
static std::uint32_t clockMs() noexcept {
 return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
  std::chrono::steady_clock::now().time_since_epoch()).count());
}
void clear() noexcept {gate.clear();}
void setRequested(bool on) noexcept {requested=on;if(!on)clear();}
void publish(std::uint32_t serial) noexcept {
 if(requested.load(std::memory_order_relaxed)&&ready.load(std::memory_order_acquire))
  gate.publish(serial,clockMs());
}
static std::uint32_t active() noexcept {
 if(!requested.load(std::memory_order_relaxed)||!ready.load(std::memory_order_acquire))return 0;
 auto serial=gate.at(clockMs());if(!serial)return 0;
 if(GetAsyncKeyState(VK_ESCAPE)&0x8000){clear();return 0;}
 try {
  auto client=ll::service::getClientInstance();
  auto* p=client?client->getLocalPlayer():nullptr;
  if(!p||!p->isAlive()||!p->isSleeping()||!client->isWorldActive()||
     !client->isPrimaryClient()||!client->isInBedScreen()||client->isShowingPauseScreen()||
     client->isShowingDeathScreen()||client->isShowingServerForm()||client->isShowingLoadingScreen()){
    clear();return 0;
  }
  return serial;
 }catch(...){clear();return 0;}
}
// The native isInBedScreen() predicate is mandatory. Require the same scene name as
// the client's current screen, or an exact known bed-screen alias. Never hide an
// arbitrary overlay merely because its name contains "sleep".
static bool bedName(std::string_view name) noexcept {
 return name=="in_bed_screen"||name=="sleep_screen"||name=="bed_screen";
}
template<class Scene> static bool isBedScene(Scene const& scene) noexcept {
 if(!active())return false;
 try {
  auto name=scene.getScreenName();
  if(bedName(name))return true;
  auto client=ll::service::getClientInstance();
  return client&&!name.empty()&&name!="hud_screen"&&cs::sleepScreenAllows(name)&&name==client->getScreenName();
 }catch(...){return false;}
}
// Lowest priority leaves LeviLamina's Normal-priority Before/AfterUIRenderEvent
// hooks outside the suppressed vanilla draw. Companion callbacks can still render.
LL_TYPE_INSTANCE_HOOK(SleepLegacyView,ll::memory::HookPriority::Lowest,ScreenView,
 &ScreenView::render,void,::UIRenderContext& context){
 if(active()){
  try{
   auto& ctx=reinterpret_cast<MinecraftUIRenderContext&>(context);
   if(ctx.mClient.isPrimaryClient()&&(getScreenName()=="hud_screen"||isBedScene(*this)))return;
  }catch(...){clear();}
 }
 origin(context);
}
// Ore UI has a separate scene render method. Keep the scene/controller alive;
// skip only drawing and prevent hidden bed controls receiving new activation input.
LL_TYPE_INSTANCE_HOOK(SleepOreView,ll::memory::HookPriority::Lowest,OreUI::Scene,
 &OreUI::Scene::$render,void,::ScreenContext& context,::FrameRenderObject const& object){
 if(isBedScene(*this))return;
 origin(context,object);
}
// The SDK declares $ thunks for these virtual methods but does not export them
// in its Windows import library. Resolve the original decorated engine symbols
// at runtime instead. If any cannot be attached, install() rolls back the entire
// presentation set and Native.cpp retains the Dev5 camera and vanilla controls.
LL_TYPE_INSTANCE_HOOK(SleepOreInputEnabled,ll::memory::HookPriority::Lowest,OreUI::Scene,
 "?isInputEnabled@Scene@OreUI@@QEBA_NXZ",bool){
 if(isBedScene(*this))return false;
 return origin();
}
LL_TYPE_INSTANCE_HOOK(SleepLegacyPress,ll::memory::HookPriority::Lowest,UIScene,
 "?handleButtonPress@UIScene@@QEAAXIW4FocusImpact@@@Z",void,uint button,::FocusImpact impact){
 if(!isBedScene(*this))origin(button,impact);
}
LL_TYPE_INSTANCE_HOOK(SleepLegacyRelease,ll::memory::HookPriority::Lowest,UIScene,
 "?handleButtonRelease@UIScene@@QEAAXIW4FocusImpact@@@Z",void,uint button,::FocusImpact impact){
 if(!isBedScene(*this))origin(button,impact);
}
LL_TYPE_INSTANCE_HOOK(SleepLegacyPointer,ll::memory::HookPriority::Lowest,UIScene,
 "?handlePointerPressed@UIScene@@QEAAX_N@Z",void,bool pressed){
 if(!isBedScene(*this))origin(pressed);
}
LL_TYPE_INSTANCE_HOOK(SleepLegacyRaw,ll::memory::HookPriority::Lowest,UIScene,
 "?handleRawInputEvent@UIScene@@QEAAXHW4RawInputType@@W4ButtonState@@_N@Z",void,int id,::RawInputType kind,::ButtonState state,bool remap){
 if(!isBedScene(*this))origin(id,kind,state,remap);
}
LL_TYPE_INSTANCE_HOOK(SleepOrePress,ll::memory::HookPriority::Lowest,OreUI::Scene,
 "?handleButtonPress@Scene@OreUI@@QEAAXIW4FocusImpact@@@Z",void,uint button,::FocusImpact impact){
 if(!isBedScene(*this))origin(button,impact);
}
LL_TYPE_INSTANCE_HOOK(SleepOreRelease,ll::memory::HookPriority::Lowest,OreUI::Scene,
 "?handleButtonRelease@Scene@OreUI@@QEAAXIW4FocusImpact@@@Z",void,uint button,::FocusImpact impact){
 if(!isBedScene(*this))origin(button,impact);
}
LL_TYPE_INSTANCE_HOOK(SleepOrePointer,ll::memory::HookPriority::Lowest,OreUI::Scene,
 "?handlePointerPressed@Scene@OreUI@@QEAAX_N@Z",void,bool pressed){
 if(!isBedScene(*this))origin(pressed);
}
LL_TYPE_INSTANCE_HOOK(SleepOreRaw,ll::memory::HookPriority::Lowest,OreUI::Scene,
 "?handleRawInputEvent@Scene@OreUI@@QEAAXHW4RawInputType@@W4ButtonState@@_N@Z",void,int id,::RawInputType kind,::ButtonState state,bool remap){
 if(!isBedScene(*this))origin(id,kind,state,remap);
}
struct HookEntry{int(*attach)();bool(*detach)();bool installed=false;};
template<class H> int attach(){return H::hook(true);}
template<class H> bool detach(){return H::unhook(true);}
#define CS_ENTRY(H) HookEntry{&attach<H>,&detach<H>,false}
static std::array entries={
 CS_ENTRY(SleepLegacyPress),CS_ENTRY(SleepLegacyRelease),CS_ENTRY(SleepLegacyPointer),CS_ENTRY(SleepLegacyRaw),
 CS_ENTRY(SleepOrePress),CS_ENTRY(SleepOreRelease),CS_ENTRY(SleepOrePointer),CS_ENTRY(SleepOreRaw),
 CS_ENTRY(SleepOreInputEnabled),CS_ENTRY(SleepLegacyView),CS_ENTRY(SleepOreView)
};
#undef CS_ENTRY
bool uninstall() noexcept {
 ready=false;clear();bool ok=true;
 for(auto it=entries.rbegin();it!=entries.rend();++it)if(it->installed){
  try{if(it->detach())it->installed=false;else ok=false;}catch(...){ok=false;}
 }
 return ok;
}
bool install() noexcept {
 if(ready.load())return true;
 try{
  for(auto& e:entries){if(e.installed)continue;if(e.attach()!=0){uninstall();return false;}e.installed=true;}
  ready=true;return true;
 }catch(...){uninstall();return false;}
}
// ABI contains only a fixed-width scalar, not an engine pointer. Active state is
// revalidated against the local player and expires automatically if frames stop.
extern "C" __declspec(dllexport) std::uint32_t csCinematicPresentationAbi() noexcept {return 1;}
extern "C" __declspec(dllexport) std::uint32_t csCinematicPresentationFrame() noexcept {return active();}
}
