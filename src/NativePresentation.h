#pragma once
#include <cstdint>
namespace cs_native_presentation {
bool install() noexcept;
bool uninstall() noexcept;
void setRequested(bool on) noexcept;
void publish(std::uint32_t serial,bool postWake=false) noexcept;
void clear() noexcept;
void prepareSleepFrame(bool prepared) noexcept;
void resetSession() noexcept;
std::uint32_t cameraActive() noexcept;
}
