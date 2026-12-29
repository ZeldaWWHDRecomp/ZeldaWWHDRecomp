// Display > GamePad screen > Native tall GamePad layout (31:27).
// Saved through hostui (display.plist / settings.ini); WWHD_GAMEPAD_NATIVE_LAYOUT=0|1
// overrides it for one launch without changing the saved preference.
#pragma once
#include "ayn_thor.h"
#include "../overlay/hostui.h"
#include <cstdlib>
#include <string>

namespace ayn_thor {
inline constexpr const char* kSettingKey = "gamepad-native-layout";
inline void load_options() {
    std::string saved;
    bool on = !hostui::get(kSettingKey, saved) || saved != "0";
    if (const char* e = std::getenv("WWHD_GAMEPAD_NATIVE_LAYOUT"); e && *e) on = std::atoi(e) != 0;
    set_enabled(on);
}
inline void set_option(bool on) {
    set_enabled(on);
    hostui::set(kSettingKey, on ? "1" : "0");
}
}  // namespace ayn_thor
