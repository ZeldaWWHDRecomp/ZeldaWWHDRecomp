#pragma once
// Steam's menus over the game in Steam's Gaming Mode (gamescope, Steam Deck): issue #757.
//
// In Gaming Mode Steam draws its menus (the Steam menu / Home button, the Quick Access menu, the overlay
// and its on-screen keyboard) with gamescope over the game. The game's window keeps its X11 focus there:
// gamescope moves the input focus to Steam's window on Steam's own Xwayland server, while the game runs on
// a second one (STEAM_GAME_DISPLAY_0), so no focus-lost event ever reaches the game and the "Controller
// input in the background" rule (window_focus.h) never applied. Since #566 the game also reads the Deck's
// built-in controller directly (its gyro, motion/deck_gyro.h), which Steam cannot hold back.
//
// gamescope publishes the focus for Steam on the root window of its first Xwayland server (gamescope
// src/steamcompmgr.cpp, "Backchannel to Steam"):
//   GAMESCOPE_FOCUSED_APP      the app id of the window with the input focus (empty when none)
//   GAMESCOPE_FOCUSED_APP_GFX  the app id of the window shown as the base layer (the game)
//   GAMESCOPE_FOCUSABLE_APPS   the focusable app ids (always written: marks gamescope's root window)
// Steam's own windows have app id 769. The Steam menu / Home make Steam's window the focus (both 769);
// the Quick Access menu and the overlay take the input focus over the game (FOCUSED_APP is Steam's or
// empty while FOCUSED_APP_GFX stays the game's). Either way Steam has the controller, not the game.
//
// The watcher reads these properties a few times a second over its own X connection (libxcb, loaded at
// run time: no build dependency, no Xlib error handlers touched). It only runs on Linux under gamescope
// (gaming_mode.h); elsewhere open() is always false. WWHD_STEAM_OVERLAY=0 turns it off.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace steam_overlay {
constexpr uint32_t kSteamAppId = 769;  // gamescope: Steam's own windows (Big Picture, overlay)

// What gamescope says about the focus. 0 = the property is empty or missing.
struct Focus {
    bool gamescope = false;  // a gamescope root window (GAMESCOPE_FOCUSABLE_APPS is there)
    uint32_t app = 0;        // GAMESCOPE_FOCUSED_APP
    uint32_t app_gfx = 0;    // GAMESCOPE_FOCUSED_APP_GFX
};
// Steam has the input: its menu / Home is in front, or its overlay / Quick Access menu took the input
// focus from the app shown. Nothing known (no gamescope, no focus yet, nested gamescope without Steam): no.
constexpr bool steam_has_input(const Focus& f) {
    if (!f.gamescope || (f.app == 0 && f.app_gfx == 0)) return false;
    if (f.app == kSteamAppId) return true;
    return f.app_gfx != 0 && f.app != f.app_gfx;
}

// A root window property as 32-bit items: nullopt when the property (or its atom) does not exist.
using PropertyReader = std::function<std::optional<std::vector<uint32_t>>(const char* name)>;
Focus read_focus(const PropertyReader& property);

// The X displays to look at, in order, without repeats: WWHD_GAMESCOPE_DISPLAY, then DISPLAY (Steam gives
// the game its second Xwayland server there), then :0 .. :2 (gamescope's first server, Steam's).
std::vector<std::string> candidate_displays(const char* override_display, const char* display);
// The watcher should run: Linux under gamescope, WWHD_STEAM_OVERLAY (`env`, may be null) not 0/off/false
bool wanted(bool gamescope, const char* env);

// Starts the watcher thread when wanted (once; later calls do nothing). Any thread.
void start();
// Steam's menu, Quick Access menu or overlay has the input now (false when not watching). Any thread.
bool open();

#ifdef WWHD_TEST_STEAM_OVERLAY
// input_sdl_test: stands for the watcher (what gamescope says now), without an X server
void test_set_focus(const Focus& focus);
#endif
}  // namespace steam_overlay
