#pragma once
#include <atomic>
#include <cstdint>
#include <cmath>
#include <string_view>
namespace cs {
// Single render producer. Consumers observe a short-lived frame serial, never pointers
// or persisted options. The deadline protects against suspended rendering and unload.
class PresentationFrame {
 std::atomic<std::uint64_t> sample{0};
public:
 static constexpr std::uint32_t ttl=250;
 void publish(std::uint32_t serial,std::uint32_t now) noexcept {
  if(!serial){clear();return;}
  sample.store((std::uint64_t(serial)<<32)|std::uint32_t(now+ttl),std::memory_order_release);
 }
 void clear() noexcept {sample.store(0,std::memory_order_release);}
 std::uint32_t at(std::uint32_t now) const noexcept {
  auto v=sample.load(std::memory_order_acquire);
  if(!v)return 0;
  auto remaining=std::uint32_t(v)-now;
  return remaining&&remaining<=ttl?std::uint32_t(v>>32):0;
 }
};
inline bool sleepOwnedFade(bool owner,float alpha) noexcept {return owner&&std::isfinite(alpha)&&alpha>0.f&&alpha<=1.f;}
inline bool stockSleepFade(bool owner,float r,float g,float b,float alpha) noexcept {
 constexpr float tol=.001f;
 return owner&&std::isfinite(alpha)&&alpha>0&&alpha<=1.f&&
        std::abs(r-16.f/255.f)<tol&&std::abs(g-16.f/255.f)<tol&&std::abs(b-32.f/255.f)<tol;
}
inline bool restoreSleepFade(bool owner,float r,float g,float b,float previous,float current,float previousElapsed,float currentElapsed) noexcept {
 return current==0.f&&previousElapsed==currentElapsed&&stockSleepFade(owner,r,g,b,previous);
}
inline constexpr bool hbuiSleepSurface(std::string_view s) noexcept {return s=="ui://./hbui/gameplay.html";}
inline constexpr bool exactBedScreen(std::string_view s) noexcept {
 return s=="in_bed_screen"||s=="sleep_screen"||s=="bed_screen"||s=="bed.in_bed_screen"||s=="bed.sleep_screen";
}
inline constexpr bool cinematicHud(std::string_view name) noexcept {
 return name=="hud_screen"||name=="hud.hud_screen"||name=="hud_crosshair_overlay"||name=="hud_crosshair_overlay_screen";
}
inline bool sleepCover(float x0,float y0,float x1,float y1,float w,float h,float r,float g,float b,float a) noexcept {
 if(!(w>0&&h>0&&x0<=1&&y0<=1&&x1>=w-1&&y1>=h-1&&a>0&&a<=1))return false;
 return (r==0.f&&g==0.f&&b==0.f)||stockSleepFade(true,r,g,b,a);
}
// Wait for the input used to enter bed to be released before it can reveal controls.
inline constexpr bool revealAfterRelease(bool armed,bool held) noexcept {return armed&&held;}
inline bool presentationAllowed(bool configured,bool poseApplied,bool matched,bool failed,
 bool localSleeping,bool safeScreen,bool escape) noexcept {
 return configured&&poseApplied&&matched&&!failed&&localSleeping&&safeScreen&&!escape;
}
}
