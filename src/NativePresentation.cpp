// SDK signatures audited against LiteLDev/LeviLamina v26.60.13.
// Do not write game options, remove screen controllers, alter sleeping, or edit camera matrices.
#include "NativePresentation.h"
#include "PresentationFrame.h"
#include "SleepScreen.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/memory/Symbol.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/gui/screens/ScreenView.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/gui/ScreenRenderer.h"
#include "mc/client/gui/GuiData.h"
#include "mc/deps/core/math/Color.h"
#include "mc/client/gui/controls/renderers/HudVignetteRenderer.h"
#include "mc/client/gui/controls/renderers/HudCursorRenderer.h"
#include "mc/client/gui/controls/renderers/HudHungerRenderer.h"
#include "mc/client/gui/controls/renderers/HudHeartRenderer.h"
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
static std::atomic_bool requested{false},legacyReady{false},oreReady{false};
static std::atomic_bool revealed{false},inputArmed{false},postWakeFrame{false};
static thread_local bool preparedSleep=false,preparedAfterWake=false;
static thread_local bool sleepSceneLogged=false;
static bool vignetteInstalled=false,coverInstalled=false,legacyDrawInstalled=false,oreDrawInstalled=false,cursorInstalled=false,hungerInstalled=false,heartInstalled=false;
static std::atomic_uint32_t revealTime{0};
static std::uint32_t clockMs() noexcept {
 return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
  std::chrono::steady_clock::now().time_since_epoch()).count());
}
void clear() noexcept {gate.clear();postWakeFrame.store(false,std::memory_order_release);preparedSleep=false;preparedAfterWake=false;}
void prepareFrame(bool asleep,bool afterWake) noexcept {preparedSleep=asleep;preparedAfterWake=afterWake;}
void resetSession() noexcept {clear();revealed=false;inputArmed=false;revealTime=0;sleepSceneLogged=false;}
void setRequested(bool on) noexcept {requested=on;if(!on)resetSession();}
void publish(std::uint32_t serial,bool postWake) noexcept {
 if(requested.load(std::memory_order_relaxed)){
  postWakeFrame.store(postWake,std::memory_order_release);gate.publish(serial,clockMs());
 }
}
std::uint32_t cameraActive() noexcept {
 if(!requested.load(std::memory_order_relaxed))return 0;
 auto serial=gate.at(clockMs());if(!serial)return 0;
 if(GetAsyncKeyState(VK_ESCAPE)&0x8000){clear();return 0;}
 try {
  auto client=ll::service::getClientInstance();
  auto* p=client?client->getLocalPlayer():nullptr;
  if(!p||!p->isAlive()||(!p->isSleeping()&&!postWakeFrame.load(std::memory_order_acquire))||!client->isWorldActive()||
     !client->isPrimaryClient()||!client->hasLevel()||client->isExitingLevel()||client->isShowingPauseScreen()||
     client->isShowingDeathScreen()||client->isShowingServerForm()||client->isShowingLoadingScreen()||client->isShowingProgressScreen()||client->isShowingWorldProgressScreen()||client->isShowingRealmsProgressScreen()){
    clear();return 0;
  }
  if(!cs::sleepScreenAllows(client->getScreenName())||!cs::sleepScreenAllows(client->getTopScreenName())){clear();return 0;}
  return serial;
 }catch(...){clear();return 0;}
}
// Require an exact known bed screen alias, or native isInBedScreen() plus
// exact current screen identity. Never suppress an arbitrary sleep-named overlay.
static bool bedName(std::string_view name) noexcept {return cs::exactBedScreen(name);}
static bool localSleeping() noexcept {try{auto c=ll::service::getClientInstance();auto* p=c?c->getLocalPlayer():nullptr;return p&&p->isSleeping();}catch(...){return false;}}
static bool preparedOrMatched() noexcept {
 if(!requested.load(std::memory_order_acquire)||(GetAsyncKeyState(VK_ESCAPE)&0x8000))return false;
 if(!preparedSleep&&!gate.at(clockMs()))return false;
 try {
  auto c=ll::service::getClientInstance();auto* p=c?c->getLocalPlayer():nullptr;
  return p&&p->isAlive()&&p->isSleeping()&&c->isPrimaryClient()&&c->isWorldActive()&&c->hasLevel()&&!c->isExitingLevel()&&
   !c->isShowingPauseScreen()&&!c->isShowingDeathScreen()&&!c->isShowingServerForm()&&!c->isShowingLoadingScreen()&&!c->isShowingProgressScreen()&&!c->isShowingWorldProgressScreen()&&!c->isShowingRealmsProgressScreen()&&
   cs::sleepScreenAllows(c->getScreenName())&&cs::sleepScreenAllows(c->getTopScreenName());
 }catch(...){return false;}
}
static bool uiActive() noexcept {
 if(!preparedOrMatched())return false;
 bool held=(GetAsyncKeyState(VK_LBUTTON)&0x8000)||(GetAsyncKeyState(VK_RBUTTON)&0x8000)||(GetAsyncKeyState(VK_TAB)&0x8000);
 if(!held)inputArmed.store(true,std::memory_order_release);
 else if(cs::revealAfterRelease(inputArmed.load(std::memory_order_acquire),held)&&!revealed.load()){
  revealTime=clockMs();revealed.store(true,std::memory_order_release);
 }
 return !revealed.load(std::memory_order_acquire);
}
static bool postWakeHudActive() noexcept {
 if(preparedAfterWake)return requested.load(std::memory_order_relaxed)&&!(GetAsyncKeyState(VK_ESCAPE)&0x8000);
 return postWakeFrame.load(std::memory_order_acquire)&&cameraActive();
}
// Outermost hunger/heart hooks prevent downstream independent overlays
// (including native hunger-preview/saturation hooks) during the local cinematic.
LL_TYPE_INSTANCE_HOOK(SleepHunger,ll::memory::HookPriority::Highest,HudHungerRenderer,
 &HudHungerRenderer::$render,void,::MinecraftUIRenderContext& ctx,::IClientInstance& client,::UIControl& owner,int pass){
 if(client.isPrimaryClient()&&(preparedOrMatched()||postWakeHudActive()))return;
 origin(ctx,client,owner,pass);
}
LL_TYPE_INSTANCE_HOOK(SleepHeart,ll::memory::HookPriority::Highest,HudHeartRenderer,
 &HudHeartRenderer::$render,void,::MinecraftUIRenderContext& ctx,::IClientInstance& client,::UIControl& owner,int pass){
 if(client.isPrimaryClient()&&(preparedOrMatched()||postWakeHudActive()))return;
 origin(ctx,client,owner,pass);
}
// Hide only the dedicated vanilla cursor on a scoped local cinematic frame.
LL_TYPE_INSTANCE_HOOK(SleepCursor,ll::memory::HookPriority::Lowest,HudCursorRenderer,
 &HudCursorRenderer::$render,void,::MinecraftUIRenderContext& ctx,::IClientInstance& client,::UIControl& owner,int pass){
 if(client.isPrimaryClient()&&(preparedOrMatched()||postWakeHudActive()))return;
 origin(ctx,client,owner,pass);
}
LL_TYPE_INSTANCE_HOOK(SleepVignette,ll::memory::HookPriority::Lowest,HudVignetteRenderer,
 &HudVignetteRenderer::$render,void,::MinecraftUIRenderContext& ctx,::IClientInstance& client,::UIControl& owner,int pass){
 if(client.isPrimaryClient()&&preparedOrMatched())return;
 origin(ctx,client,owner,pass);
}
LL_TYPE_INSTANCE_HOOK(SleepCover,ll::memory::HookPriority::Lowest,ScreenRenderer,
 &ScreenRenderer::fill,void,::ScreenContext& ctx,float x0,float y0,float x1,float y1,::mce::Color const& color){
 if(preparedSleep&&!ctx.isCapturingPanorama){
  Bedrock::NotNullNonOwnerPtr<GuiData> const& guiRef=ctx.guiData;
  GuiData const& gui=*guiRef;
  ScreenSizeData const& sizes=gui.mScreenSizeData;
  Vec2 const& size=sizes.clientUIScreenSize;
  if(gui.mScreenSizeDataValid&&cs::sleepCover(x0,y0,x1,y1,size.x,size.y,color.r,color.g,color.b,color.a)&&preparedOrMatched())return;
 }
 origin(ctx,x0,y0,x1,y1,color);
}
template<class Scene> static bool isBedScene(Scene const& scene) noexcept {
 try {
  auto name=scene.getScreenName();
  if(!localSleeping())return false;
  if(bedName(name))return true;
  // Bedrock 26.60.5 reports the actual sleep surface as HBUI gameplay,
  // even with isInBedScreen()==false. Restrict this alias to local sleep.
  if(cs::hbuiSleepSurface(name))return true;
  auto client=ll::service::getClientInstance();
  return client&&client->isInBedScreen()&&!name.empty()&&name!="hud_screen"&&cs::sleepScreenAllows(name)&&name==client->getScreenName();
 }catch(...){return false;}
}
// Lowest priority leaves LeviLamina's Normal-priority Before/AfterUIRenderEvent
// hooks outside the suppressed vanilla draw. Companion callbacks can still render.
LL_TYPE_INSTANCE_HOOK(SleepLegacyView,ll::memory::HookPriority::Lowest,ScreenView,
 &ScreenView::render,void,::UIRenderContext& context){
 // Keep the Outer AfterUIRender event for independent overlays in both phases.
 if(postWakeHudActive()&&cs::cinematicHud(getScreenName())){
  auto& ctx=reinterpret_cast<MinecraftUIRenderContext&>(context);
  if(ctx.mClient.isPrimaryClient())return;
 }
 if(uiActive()){
  try{
   auto& ctx=reinterpret_cast<MinecraftUIRenderContext&>(context);
   if(ctx.mClient.isPrimaryClient()&&legacyDrawInstalled&&(cs::cinematicHud(getScreenName())||isBedScene(*this)))return;
  }catch(...){clear();}
 }
 origin(context);
}
// Ore UI has a separate scene render method. Keep the scene/controller alive;
// skip only drawing and prevent hidden bed controls receiving new activation input.
LL_TYPE_INSTANCE_HOOK(SleepOreView,ll::memory::HookPriority::Lowest,OreUI::Scene,
 &OreUI::Scene::$render,void,::ScreenContext& context,::FrameRenderObject const& object){
 if(postWakeHudActive()&&cs::cinematicHud(getScreenName()))return;
 // HBUI gameplay is a shared live compositor, not a disposable sleep-only scene.
 // Always execute its render path; skipping it caused a reproducible crash regression.
 if(oreDrawInstalled&&uiActive()&&!cs::hbuiSleepSurface(getScreenName())&&(cs::cinematicHud(getScreenName())||isBedScene(*this))){
  if(!sleepSceneLogged){sleepSceneLogged=true;ll::mod::NativeMod::current()->getLogger().info("Cinematic sleep native OreUI draw suppressed: {}",getScreenName());}
  return;
 }
 origin(context,object);
}
// The SDK declares $ thunks for these virtual methods but does not export them
// in its Windows import library. Resolve the original decorated engine symbols
// at runtime instead. If any cannot be attached, install() rolls back the entire
// presentation set and Native.cpp retains the Dev5 camera and vanilla controls.
// First activation reveals the controls for the remainder of this sleep
// session without forwarding the invisible click. Escape already passes through
// cameraActive(); controller/touch can then use the restored native controls.
// A short debounce also consumes the matching release/raw event.
template<class Scene> static bool consumeHiddenInput(Scene const& scene,bool backendReady,bool activation) noexcept {
 if(!backendReady||!localSleeping()||!preparedOrMatched()||!isBedScene(scene))return false;
 if(revealed.load(std::memory_order_acquire))
  return std::uint32_t(clockMs()-revealTime.load(std::memory_order_relaxed))<250u;
 if(activation&&inputArmed.load(std::memory_order_acquire)){revealTime=clockMs();revealed.store(true,std::memory_order_release);}
 return true;
}
LL_TYPE_INSTANCE_HOOK(SleepLegacyPress,ll::memory::HookPriority::Lowest,UIScene,
 ::ll::memory::SymbolView{"?handleButtonPress@UIScene@@UEAAXIW4FocusImpact@@@Z"},void,uint button,::FocusImpact impact){
 if(!consumeHiddenInput(*this,legacyReady.load(),true))origin(button,impact);
}
LL_TYPE_INSTANCE_HOOK(SleepLegacyRelease,ll::memory::HookPriority::Lowest,UIScene,
 ::ll::memory::SymbolView{"?handleButtonRelease@UIScene@@UEAAXIW4FocusImpact@@@Z"},void,uint button,::FocusImpact impact){
 if(!consumeHiddenInput(*this,legacyReady.load(),false))origin(button,impact);
}
LL_TYPE_INSTANCE_HOOK(SleepLegacyPointer,ll::memory::HookPriority::Lowest,UIScene,
 ::ll::memory::SymbolView{"?handlePointerPressed@UIScene@@UEAAX_N@Z"},void,bool pressed){
 if(!consumeHiddenInput(*this,legacyReady.load(),pressed))origin(pressed);
}
LL_TYPE_INSTANCE_HOOK(SleepLegacyRaw,ll::memory::HookPriority::Lowest,UIScene,
 ::ll::memory::SymbolView{"?handleRawInputEvent@UIScene@@UEAAXHW4RawInputType@@W4ButtonState@@_N@Z"},void,int id,::RawInputType kind,::ButtonState state,bool remap){
 if(!consumeHiddenInput(*this,legacyReady.load(),state==ButtonState::Down))origin(id,kind,state,remap);
}
LL_TYPE_INSTANCE_HOOK(SleepOrePress,ll::memory::HookPriority::Lowest,OreUI::Scene,
 ::ll::memory::SymbolView{"?handleButtonPress@Scene@OreUI@@UEAAXIW4FocusImpact@@@Z"},void,uint button,::FocusImpact impact){
 if(!consumeHiddenInput(*this,oreReady.load(),true))origin(button,impact);
}
LL_TYPE_INSTANCE_HOOK(SleepOreRelease,ll::memory::HookPriority::Lowest,OreUI::Scene,
 ::ll::memory::SymbolView{"?handleButtonRelease@Scene@OreUI@@UEAAXIW4FocusImpact@@@Z"},void,uint button,::FocusImpact impact){
 if(!consumeHiddenInput(*this,oreReady.load(),false))origin(button,impact);
}
LL_TYPE_INSTANCE_HOOK(SleepOrePointer,ll::memory::HookPriority::Lowest,OreUI::Scene,
 ::ll::memory::SymbolView{"?handlePointerPressed@Scene@OreUI@@UEAAX_N@Z"},void,bool pressed){
 if(!consumeHiddenInput(*this,oreReady.load(),pressed))origin(pressed);
}
LL_TYPE_INSTANCE_HOOK(SleepOreRaw,ll::memory::HookPriority::Lowest,OreUI::Scene,
 ::ll::memory::SymbolView{"?handleRawInputEvent@Scene@OreUI@@UEAAXHW4RawInputType@@W4ButtonState@@_N@Z"},void,int id,::RawInputType kind,::ButtonState state,bool remap){
 if(!consumeHiddenInput(*this,oreReady.load(),state==ButtonState::Down))origin(id,kind,state,remap);
}
struct HookEntry{int(*attach)();bool(*detach)();bool installed=false;};
template<class H> int attach(){return H::hook(true);}
template<class H> bool detach(){return H::unhook(true);}
#define CS_ENTRY(H) HookEntry{&attach<H>,&detach<H>,false}
static std::array legacyEntries={CS_ENTRY(SleepLegacyPress),CS_ENTRY(SleepLegacyRelease),CS_ENTRY(SleepLegacyPointer),CS_ENTRY(SleepLegacyRaw)};
static std::array oreEntries={CS_ENTRY(SleepOrePress),CS_ENTRY(SleepOreRelease),CS_ENTRY(SleepOrePointer),CS_ENTRY(SleepOreRaw)};
#undef CS_ENTRY
template<class Entries> static bool detachAll(Entries& entries) noexcept {
 bool ok=true;
 for(auto it=entries.rbegin();it!=entries.rend();++it)if(it->installed){
  try{if(it->detach())it->installed=false;else ok=false;}catch(...){ok=false;}
 }
 return ok;
}
bool uninstall() noexcept {
 legacyReady=false;oreReady=false;resetSession();
 bool a=detachAll(legacyEntries),b=detachAll(oreEntries);bool v=true,l=true,o=true,c=true,h=true;
 if(hungerInstalled){if(SleepHunger::unhook(true))hungerInstalled=false;else h=false;}
 if(heartInstalled){if(SleepHeart::unhook(true))heartInstalled=false;else h=false;}
 if(cursorInstalled){bool cursorOk=SleepCursor::unhook(true);if(cursorOk)cursorInstalled=false;h=h&&cursorOk;}
 if(coverInstalled){c=SleepCover::unhook(true);if(c)coverInstalled=false;}
 if(vignetteInstalled){v=SleepVignette::unhook(true);if(v)vignetteInstalled=false;}
 if(legacyDrawInstalled){l=SleepLegacyView::unhook(true);if(l)legacyDrawInstalled=false;}
 if(oreDrawInstalled){o=SleepOreView::unhook(true);if(o)oreDrawInstalled=false;}return a&&b&&v&&l&&o&&c&&h;
}
static constexpr std::array legacySymbols={
 ::ll::memory::SymbolView{"?handleButtonPress@UIScene@@UEAAXIW4FocusImpact@@@Z"},
 ::ll::memory::SymbolView{"?handleButtonRelease@UIScene@@UEAAXIW4FocusImpact@@@Z"},
 ::ll::memory::SymbolView{"?handlePointerPressed@UIScene@@UEAAX_N@Z"},
 ::ll::memory::SymbolView{"?handleRawInputEvent@UIScene@@UEAAXHW4RawInputType@@W4ButtonState@@_N@Z"}
};
static constexpr std::array oreSymbols={
 ::ll::memory::SymbolView{"?handleButtonPress@Scene@OreUI@@UEAAXIW4FocusImpact@@@Z"},
 ::ll::memory::SymbolView{"?handleButtonRelease@Scene@OreUI@@UEAAXIW4FocusImpact@@@Z"},
 ::ll::memory::SymbolView{"?handlePointerPressed@Scene@OreUI@@UEAAX_N@Z"},
 ::ll::memory::SymbolView{"?handleRawInputEvent@Scene@OreUI@@UEAAXHW4RawInputType@@W4ButtonState@@_N@Z"}
};
template<class Symbols> static bool resolveUnique(Symbols const& symbols,std::array<void*,4>& addresses) {
 for(std::size_t i=0;i<symbols.size();++i){
  auto* target=symbols[i].resolve();if(!target){ll::mod::NativeMod::current()->getLogger().warn("Dev8 input symbol missing at group index {}",i);return false;}
  for(std::size_t j=0;j<i;++j)if(addresses[j]==target){ll::mod::NativeMod::current()->getLogger().warn("Dev8 aliased input symbols at group indices {} and {}",j,i);return false;}
  addresses[i]=target;
 }
 return true;
}
template<class Entries> static bool attachAll(Entries& entries) noexcept {
 try{for(auto& e:entries){if(e.installed)continue;if(e.attach()!=0){detachAll(entries);return false;}e.installed=true;}return true;}
 catch(...){detachAll(entries);return false;}
}
bool install() noexcept {
 if(legacyReady.load()||oreReady.load()||vignetteInstalled||coverInstalled||legacyDrawInstalled||oreDrawInstalled||cursorInstalled)return true;
 try{
  std::array<void*,4> legacy{},ore{};
  bool l=resolveUnique(legacySymbols,legacy),o=resolveUnique(oreSymbols,ore);
  if(l&&o)for(auto* a:legacy)for(auto* b:ore)if(a==b){l=false;o=false;}
  try{vignetteInstalled=SleepVignette::hook(true)==0;}catch(...){}
  try{cursorInstalled=SleepCursor::hook(true)==0;}catch(...){}
  try{hungerInstalled=SleepHunger::hook(true)==0;}catch(...){}
  try{heartInstalled=SleepHeart::hook(true)==0;}catch(...){}
  ll::mod::NativeMod::current()->getLogger().info("Cinematic hunger/heart outer hooks: hunger={} heart={}; HBUI shared compositor preserved.",hungerInstalled,heartInstalled);
  ll::mod::NativeMod::current()->getLogger().info("Dedicated cinematic HUD cursor hook={}",cursorInstalled);
   try{coverInstalled=SleepCover::hook(true)==0;}catch(...){}
  try{legacyDrawInstalled=SleepLegacyView::hook(true)==0;}catch(...){}
  try{oreDrawInstalled=SleepOreView::hook(true)==0;}catch(...){}
  legacyReady=l&&attachAll(legacyEntries);
  oreReady=o&&attachAll(oreEntries);
  ll::mod::NativeMod::current()->getLogger().info("Dev8 presentation: legacy bed UI={} OreUI bed UI={}; camera ABI independent.",legacyReady.load(),oreReady.load());
   ll::mod::NativeMod::current()->getLogger().info("Sleep HUD vignette hook={} screen fill={}",vignetteInstalled,coverInstalled);
  ll::mod::NativeMod::current()->getLogger().info("Independent bed draw hooks: legacy={} OreUI={}",legacyDrawInstalled,oreDrawInstalled);
   return legacyReady.load()||oreReady.load()||vignetteInstalled||coverInstalled||legacyDrawInstalled||oreDrawInstalled||cursorInstalled;
 }catch(...){uninstall();return false;}
}
// Stable ABI 1: optional consumer calls on the primary client render thread,
// holding the module reference; no native pointers cross the DLL boundary.
extern "C" __declspec(dllexport) std::uint32_t csCinematicPresentationAbi() noexcept {return 1;}
extern "C" __declspec(dllexport) std::uint32_t csCinematicPresentationFrame() noexcept {return cameraActive();}
}
