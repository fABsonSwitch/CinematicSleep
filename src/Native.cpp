// Native setupCamera hook signature adapted from Lamium 0.10.4
// (LGPL-3.0-only), src/features/camera/CameraSessions.cpp.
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
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/client/gui/controls/UIControl.h"
#include "mc/client/gui/controls/VisualTree.h"
#include "mc/client/gui/controls/TextComponent.h"
#include "mc/client/gui/controls/SpriteComponent.h"
#include "mc/client/gui/screens/ScreenView.h"
#include "mc/client/renderer/screen/MinecraftUIRenderContext.h"
#include <Windows.h>
#include <atomic>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <fstream>
#include <filesystem>
#include <string_view>
#include <utility>
#include <nlohmann/json.hpp>
#pragma comment(lib,"version.lib")
namespace cs_native {
std::atomic<bool> enabled=false, probeSleep=true;

bool versionOK(){auto v=ll::getLoaderVersion();if(v.major!=26||v.minor!=60||v.patch!=13)return false;wchar_t path[32768];auto n=GetModuleFileNameW(nullptr,path,32768);if(!n||n>=32768)return false;DWORD h=0;auto bytes=GetFileVersionInfoSizeW(path,&h);if(!bytes||bytes>1024*1024)return false;std::vector<std::byte> data(bytes);if(!GetFileVersionInfoW(path,0,bytes,data.data()))return false;VS_FIXEDFILEINFO* f=nullptr;UINT size=0;if(!VerQueryValueW(data.data(),L"\\",reinterpret_cast<void**>(&f),&size)||!f||size<sizeof(*f)||f->dwSignature!=0xfeef04bd)return false;return HIWORD(f->dwFileVersionMS)==1&&LOWORD(f->dwFileVersionMS)==26&&HIWORD(f->dwFileVersionLS)==60&&LOWORD(f->dwFileVersionLS)==5;}
// Read-only diagnostic: the last awake perspective is reported, never written.
// State is thread-local to avoid sharing renderer objects or storing pointers.
LL_TYPE_INSTANCE_HOOK(SleepProbe,ll::memory::HookPriority::Normal,LevelRendererPlayer,&LevelRendererPlayer::setupCamera,void,mce::Camera& camera,float alpha){
    origin(camera,alpha);
    if(!enabled.load()||!probeSleep.load())return;
    struct State{bool seen=false,sleeping=false;std::uint64_t id=0;int dimension=0,awakePerspective=-1;float x=0,y=0,z=0;};
    static thread_local State state;
    try{auto* player=mClientInstance.getLocalPlayer();if(!player||!player->isAlive()||!player->hasRuntimeID()){state={};return;}
        auto id=static_cast<std::uint64_t>(player->getRuntimeID().rawID);auto dim=static_cast<int>(player->getDimensionId());bool sleeping=player->isSleeping();
        if(!state.seen||state.id!=id||state.dimension!=dim){state={true,sleeping,id,dim,-1};}
        auto perspective=mClientInstance.getOptions().getPlayerViewPerspective();
        if(sleeping!=state.sleeping){ll::mod::NativeMod::current()->getLogger().info("Sleep probe: sleeping={} previousAwakePerspective={} currentPerspective={} dimension={} lastAwakeEye=({},{},{}) currentEye=({},{},{})",sleeping,state.awakePerspective,perspective,dim,state.x,state.y,state.z,mCameraPos->x,mCameraPos->y,mCameraPos->z);state.sleeping=sleeping;}
        if(!sleeping){state.awakePerspective=perspective;auto pos=mCameraPos.get();state.x=pos.x;state.y=pos.y;state.z=pos.z;}
    }catch(...){state={};}
}
struct Entry{int(*hook)(bool);bool(*unhook)(bool);bool installed=false;};
Entry entries[]={{SleepProbe::hook,SleepProbe::unhook}};
class Mod{ll::mod::NativeMod& mod=*ll::mod::NativeMod::current();bool configured=false;public:static Mod& instance(){static Mod m;return m;}bool load(){try{auto path=mod.getConfigDir()/"settings.json";if(std::filesystem::exists(path)){std::ifstream in(path);auto j=nlohmann::json::parse(in);configured=j.value("enabled",false);probeSleep=j.value("probeSleep",true);}else{std::filesystem::create_directories(path.parent_path());std::ofstream out(path);out<<nlohmann::json{{"enabled",false},{"probeSleep",true}}.dump(2);}}catch(...){configured=false;mod.getLogger().warn("Invalid settings; hooks disabled. Existing config preserved.");}return true;}bool enable(){if(!configured)return true;try{if(!versionOK()){mod.getLogger().warn("Unsupported executable or loader: no hooks installed.");return true;}for(auto& e:entries){if(e.installed)continue;if(e.hook(true)!=0){disable();mod.getLogger().error("Read-only camera probe hook unavailable; disabled.");return true;}e.installed=true;}enabled=true;mod.getLogger().warn("Diagnostic only: read-only sleep probe; camera and HUD overrides are unavailable.");return true;}catch(...){disable();return false;}}bool disable(){enabled=false;bool ok=true;for(auto it=std::rbegin(entries);it!=std::rend(entries);++it)if(it->installed){if(it->unhook(true))it->installed=false;else ok=false;}return ok;}};
}
LL_REGISTER_MOD(cs_native::Mod, cs_native::Mod::instance());
