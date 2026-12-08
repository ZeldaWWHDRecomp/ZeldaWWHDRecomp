// SPDX-License-Identifier: MPL-2.0
// The mouse pointer in the game's own menus (issue #733). The mouse camera (mods/mouse.mm, platform/mouse_sdl.cpp)
// captures the pointer in play: hidden and held in the window. The menus the mouse can use (the item menu on the
// GamePad's touch screen with its drags onto X / Y / R, the map, the bottles, the item menu's settings page on the
// TV: tv_pointer.h) need it free and shown. These rules are pure (menu_pointer_test); the hosts feed them once per
// input tick and do what they say:
//
// - A mouse menu opens while the pointer is captured: the capture is released for it, to come back when the menu
//   closes. The pointer shows unless a controller was used last (then it hides until the mouse moves).
// - A mouse menu opens while the pointer is free (no mouse camera, or not captured): it shows when the keyboard /
//   mouse was used last, else it stays as it is (hidden for a controller player after the 2 s idle hide, #109).
// - While a mouse menu is open and the keyboard / mouse is in use, the idle hide waits.
// - The settings overlay releases a capture too (overlay.cpp set_open, mods::mouse_suspend): after it closes, play
//   gets the capture back, a mouse menu keeps the pointer free until it closes.
// - Esc, a middle click, leaving the app or switching the mouse camera off end the capture for good (as before):
//   the next click in play captures again.
// - A click in a mouse menu never captures (it is the menu's); mouse buttons bound to game buttons still work then
//   (they apply to the captured pointer, mouse_bindings.h, and to one released for a menu: bindings_on()).
#pragma once
#include <cstdint>

namespace menu_pointer {

// The device used last: a new press (or a mouse movement) names it. Hosts: keys and mouse events in the game window
// are keyboard_mouse(); a controller's state each tick is controller(any button, trigger or stick past half way):
// only its press counts, so a stick resting off centre or a held button never takes over from the mouse.
enum class Device : uint8_t { kNone, kController, kKeyboardMouse };
struct LastDevice {
    Device device = Device::kNone;
    bool pad_held = false;
    void keyboard_mouse() { device = Device::kKeyboardMouse; }
    void controller(bool active) {
        if (active && !pad_held) device = Device::kController;
        pad_held = active;
    }
};

struct In {
    bool mouse_camera = false;  // the mod is on
    bool captured = false;      // the mouse camera holds the pointer now
    bool menu = false;          // a game menu the mouse can use is open
    bool overlay = false;       // the settings overlay (or a text prompt, an editor layer) has the pointer
    bool focused = false;       // the game window has the keyboard and the app is active
    Device device = Device::kNone;
};
enum class Cursor : uint8_t {
    kAuto,      // the hosts' own rules (shown, hidden after 2 s idle, the capture's hide)
    kShow,      // shown now and kept shown (no idle hide)
    kHideIdle,  // hidden now until the mouse moves
};
struct Out {
    bool release = false;  // release the capture (it comes back: resume())
    bool capture = false;  // capture again
    Cursor cursor = Cursor::kAuto;
};

class Policy {
public:
    // the settings overlay released a capture: it comes back once play has the window again
    void suspended() { resume_ = true; }
    // the player released it (Esc, middle click, focus lost to another app, the mod off): no automatic capture
    void cancel() { resume_ = false; }
    bool resume() const { return resume_; }
    // the capture is released for an open menu: the mouse buttons bound to game buttons keep working
    bool bindings_on() const { return resume_ && menu_; }
    // Mouse buttons bound to game buttons press them (#844): while the mouse camera holds the pointer, when its capture is
    // released for a game menu (bindings_on), and always without the mouse camera, as the keyboard's keys do. With the
    // mouse camera the first click into the game picture only captures the pointer.
    bool bindings_apply(bool captured, bool mouse_camera) const { return captured || bindings_on() || !mouse_camera; }
    bool menu() const { return menu_; }
    Out step(const In& in) {
        Out o;
        if (!in.mouse_camera) resume_ = false;
        const bool menu = in.menu && !in.overlay;
        const bool opened = menu && !menu_;
        menu_ = menu;
        if (menu && in.captured) {
            o.release = resume_ = true;
            o.cursor = in.device == Device::kController ? Cursor::kHideIdle : Cursor::kShow;
            return o;
        }
        if (!in.captured && resume_ && in.mouse_camera && in.focused && !in.menu && !in.overlay) {
            o.capture = true;
            resume_ = false;
            return o;
        }
        if (menu && in.device == Device::kKeyboardMouse) o.cursor = Cursor::kShow;
        else if (opened && in.device == Device::kController && !in.captured) o.cursor = Cursor::kHideIdle;
        return o;
    }

private:
    bool resume_ = false, menu_ = false;
};

// The click that brings the game window to the front only focuses it (#844), as a key pressed while another app is in
// front never reaches the game: a mouse press that comes within kFocusClickMs of the window getting the focus, the first
// one after it, presses no bound game button.
class FocusClick {
public:
    static constexpr uint64_t kFocusClickMs = 300;
    void focus_gained(uint64_t ms) { gained_ = ms; pending_ = true; }
    void focus_lost() { pending_ = false; }
    // a mouse press in the game window at `ms`: true when it is the click that focused it
    bool press(uint64_t ms) {
        const bool focusing = pending_ && ms >= gained_ && ms - gained_ <= kFocusClickMs;
        pending_ = false;
        return focusing;
    }

private:
    uint64_t gained_ = 0;
    bool pending_ = false;
};
// Why a press of a bound mouse button pressed no game button (the hosts log it once per reason, #844); null: it did
inline const char* ignored_mouse_press(bool settings, bool game_window, bool focus_click, bool bindings_apply) {
    if (settings) return "Settings (or a port page) has the pointer";
    if (!game_window) return "not in the game picture";
    if (focus_click) return "the click that focused the game window";
    if (!bindings_apply) return "the mouse camera's click captures the pointer first (or a game menu has it)";
    return nullptr;
}

inline const char* cursor_name(Cursor c) {
    return c == Cursor::kShow ? "shown" : c == Cursor::kHideIdle ? "hidden until the mouse moves" : "auto";
}

}  // namespace menu_pointer
