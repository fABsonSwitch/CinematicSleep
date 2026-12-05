#pragma once
#include <cmath>
#include <string_view>
namespace cs {
inline constexpr bool presentationFrame(bool enabled,bool requested,bool inFrame,bool submitted,bool verified,bool failed,bool orbitActive) noexcept{
 return enabled&&requested&&inFrame&&submitted&&verified&&!failed&&orbitActive;
}
// The stock sleeping fade has this tint and a sleeping-owner flag. Never
// suppress other fades (e.g. FCE or a resource pack /camera fade).
inline bool sleepFadeMatches(bool sleepingOwner,float r,float g,float b,float alpha) noexcept{
 constexpr float tol=.001f;
 return sleepingOwner&&std::isfinite(alpha)&&alpha>0&&alpha<=1.f&&
        std::abs(r-16.f/255.f)<tol&&std::abs(g-16.f/255.f)<tol&&std::abs(b-32.f/255.f)<tol;
}
// Never suppress sleep or menu views here. Leave Bed must stay usable until
// the version-specific Ore UI input and render path is independently established.
inline constexpr bool gameplayHudView(std::string_view name) noexcept{
 return name=="hud_screen"||name=="crosshair_screen"||name=="debug_screen"||name=="toast_screen";
}
}
