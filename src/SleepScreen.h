#pragma once
#include <string_view>
#include <initializer_list>
namespace cs {
// Local sleeping state is authoritative; screen name is only an interruption check.
// Unknown names are accepted in this camera-only experiment, because Bedrock and
// resource packs can name the sleep screen differently. Normal controls stay visible.
inline bool sleepScreenAllows(std::string_view screen) noexcept {
 for (auto blocked : {"pause", "chat", "inventory", "container", "settings",
                       "death", "disconnect", "loading", "form",
                       "start_screen", "title_screen", "marketplace", "crafting"})
  if(screen.find(blocked)!=std::string_view::npos) return false;
 return screen!="progress_screen";
}
}
