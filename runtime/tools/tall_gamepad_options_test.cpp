#include "gfx/tall_gamepad_options.h"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>

namespace {
std::map<std::string, std::string> preferences;
unsigned writes = 0;

void test_env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value ? value : "");
#else
    if (value)
        setenv(name, value, 1);
    else
        unsetenv(name);
#endif
}
}
namespace hostui {
bool get(const char* key, std::string& value) {
    auto found = preferences.find(key);
    if (found == preferences.end()) return false;
    value = found->second;
    return true;
}
void set(const char* key, const std::string& value) {
    preferences[key] = value;
    ++writes;
}
}
int main() {
    using namespace tall_gamepad;

    // Aspect-ratio gate: only 31:27-class tall displays activate Vert+ layout rules.
    constexpr float kTallKy = 48.0f / 31.0f;
    assert(std::fabs(compute_vert_ky(1240, 1080) - kTallKy) < 0.0005f);
    assert(std::fabs(compute_vert_ky(620, 540) - kTallKy) < 0.0005f);
    assert(compute_vert_ky(1920, 1080) == 1.0f);  // 16:9
    assert(compute_vert_ky(854, 480) == 1.0f);    // 16:9 DRC
    assert(compute_vert_ky(1920, 1200) == 1.0f);  // 16:10 (ky=1.11)
    assert(compute_vert_ky(1440, 960) == 1.0f);   // 3:2 (ky=1.19)
    assert(compute_vert_ky(1024, 768) == 1.0f);   // 4:3 (ky=1.33)
    assert(compute_vert_ky(1080, 2400) == 1.0f);  // portrait phone (ky=3.95)
    assert(compute_vert_ky(0, 540) == 1.0f);
    assert(compute_vert_ky(620, 0) == 1.0f);

    // Preference persistence and WWHD_GAMEPAD_NATIVE_LAYOUT launch override.
    test_env("WWHD_GAMEPAD_NATIVE_LAYOUT", nullptr);
    set_enabled(false);
    load_options();
    assert(enabled() && writes == 0);
    set_runtime_drc_size(1240, 1080);
    assert(active() && wants_gamepad_ui_state() && fill_drc_viewport());
    assert(std::fabs(drc_ky() - kTallKy) < 0.0005f);

    set_option(false);
    assert(!enabled() && !active() && !wants_gamepad_ui_state() && !fill_drc_viewport());
    assert(drc_ky() == 1.0f && preferences.at(kSettingKey) == "0" && writes == 1);

    set_enabled(true);
    load_options();
    assert(!enabled() && writes == 1);

    test_env("WWHD_GAMEPAD_NATIVE_LAYOUT", "1");
    load_options();
    assert(enabled() && writes == 1 && preferences.at(kSettingKey) == "0");

    test_env("WWHD_GAMEPAD_NATIVE_LAYOUT", "0");
    set_option(true);
    assert(enabled() && preferences.at(kSettingKey) == "1" && writes == 2);
    load_options();
    assert(!enabled() && writes == 2);
    test_env("WWHD_GAMEPAD_NATIVE_LAYOUT", nullptr);
    load_options();
    assert(enabled());

    // Off-TV Play: fall back to 16:9 letterbox (drc_ky=1, active=false) while keeping
    // wants_gamepad_ui_state() true so leaving Off-TV Play is detected on swap.
    set_drc_off_tv(true);
    assert(drc_ky() == 1.0f && !active() && !fill_drc_viewport());
    assert(wants_gamepad_ui_state());
    set_drc_off_tv(false);
    assert(active() && fill_drc_viewport());

    // Swapped Android dual displays: GamePad is on the 16:9 main screen -> inactive.
    set_drc_swapped(true);
    assert(drc_ky() == 1.0f && !active() && !fill_drc_viewport() && !wants_gamepad_ui_state());
    set_drc_swapped(false);
    assert(active() && fill_drc_viewport());

    // Non-layout DRC frame (Title screen / cutscene): keep active() true for next frame,
    // but do not fill/stretch the viewport.
    set_drc_has_layout(false);
    assert(active() && !fill_drc_viewport());
    set_drc_has_layout(true);
    assert(fill_drc_viewport());

    // Detaching secondary display resets cleanly.
    set_runtime_drc_size(0, 0);
    assert(!active() && !wants_gamepad_ui_state() && drc_ky() == 1.0f);
    return 0;
}
