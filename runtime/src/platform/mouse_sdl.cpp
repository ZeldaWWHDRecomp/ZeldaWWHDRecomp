#include "mouse_sdl.h"
#include "keycodes.h"
#include "../mods/mods.h"
#include "../motion/motion.h"
#include "../overlay/overlay.h"
#include "../runtime.h"
#include <atomic>
#include "../input_map.h"
#include "../menu_pointer.h"
#include <cmath>
#include <cstdlib>

namespace mods {
namespace {
SDL_Window* tv = nullptr;
std::atomic<bool> captured{false};
std::atomic<bool> release_requested{false}, suspend_requested{false};
// Issue #733: the game's menus and the pointer (menu_pointer.h); main thread
menu_pointer::Policy menu;
menu_pointer::LastDevice device;
std::atomic<bool> menu_open{false}, hide_requested{false};
std::atomic<int> cursor{int(menu_pointer::Cursor::kAuto)};
void release_now(bool resume = false) {
    release_requested.store(false);
    if (!captured.exchange(false)) return;
    if (resume) menu.suspended();  // the overlay or a menu: it comes back
    else menu.cancel();
    if (tv) SDL_SetWindowRelativeMouseMode(tv, false);
    input::release_mouse_bindings();
    mouse_button(0, false);
    mouse_button(1, false);
    LOG(resume ? "[mods] mouse released (captured again back in play)" : "[mods] mouse released");
}
bool capture_now() {
    if (!tv || !SDL_SetWindowRelativeMouseMode(tv, true)) return false;
    captured.store(true);
    LOG("[mods] mouse captured (Esc releases; unbound middle click also releases)");
    return true;
}
void update_menu_mouse() {
    if (!tv || getenv("WWHD_NO_HOST_INPUT")) return;
    menu_pointer::In in;
    in.mouse_camera = mouse_camera();
    in.captured = captured.load();
    in.menu = menu_open.load();
    in.overlay = overlay::captures();
    in.focused = SDL_GetKeyboardFocus() == tv;
    in.device = device.device;
    static bool was_menu = false;
    if (in.menu != was_menu) LOG("[mods] mouse: game menu %s", (was_menu = in.menu) ? "open" : "closed");
    const menu_pointer::Out o = menu.step(in);
    if (o.release) release_now(true);
    if (o.capture && capture_now()) LOG("[mods] mouse: captured again for play");
    const auto level = o.cursor == menu_pointer::Cursor::kShow ? o.cursor : menu_pointer::Cursor::kAuto;
    if (int(level) != cursor.exchange(int(level)) || o.cursor == menu_pointer::Cursor::kHideIdle)
        LOG("[mods] mouse: pointer %s", menu_pointer::cursor_name(o.cursor));
    if (o.cursor == menu_pointer::Cursor::kHideIdle) hide_requested.store(true);
}
}
bool mouse_captured() { return captured.load(); }
void mouse_release() { release_requested.store(true); }
void mouse_suspend() { suspend_requested.store(true); }
bool mouse_bindings_on() { return menu.bindings_apply(captured.load(), mouse_camera()); }  // #844: also without the mouse camera
menu_pointer::Cursor mouse_menu_cursor() { return menu_pointer::Cursor(cursor.load(std::memory_order_relaxed)); }
void note_controller_input(bool active) { device.controller(active); }
void set_mouse_menu(bool open) { menu_open.store(open, std::memory_order_relaxed); }
bool take_mouse_menu_hide() { return hide_requested.exchange(false); }
void mouse_init(void* window) { release_now(); tv = static_cast<SDL_Window*>(window); }
bool host_key_down(uint16_t code) {
    device.keyboard_mouse();
    if (code == kVK_Escape && mouse_captured()) { mouse_release(); return true; }
    return false;
}
// the mouse as a gyro (motion.h): while the game aims the pointer is captured, so that Steam Input's
// gyro-to-mouse (or the mouse) never stops at the screen's edge; it is released when the aim ends
static bool gyro_capture = false;
static void update_gyro_capture() {
    const bool want = tv && motion::mouse_drives_gyro() && !overlay::captures() && SDL_GetKeyboardFocus() == tv &&
                      !getenv("WWHD_NO_HOST_INPUT");
    if (want && !gyro_capture) {
        gyro_capture = true;
        if (!captured.load() && SDL_SetWindowRelativeMouseMode(tv, true)) LOG("[gyro] mouse captured while the game aims");
    } else if (!want && gyro_capture) {
        gyro_capture = false;
        if (!captured.load() && tv) SDL_SetWindowRelativeMouseMode(tv, false);
    }
}
void update_mouse() {
    if (suspend_requested.exchange(false)) release_now(true);
    if (release_requested.load() || (captured.load() && !mouse_camera())) release_now();
    update_menu_mouse();
    update_gyro_capture();
}
bool handle_mouse_event(const SDL_Event& event) {
    update_mouse();
    if (!tv || getenv("WWHD_NO_HOST_INPUT")) return false;
    const SDL_WindowID id = SDL_GetWindowID(tv);
    // the device in use (issue #733): keys and the mouse in the game, a controller's press; a mouse movement of no
    // distance (a warp when the capture ends) and the touch screen's mouse events never count
    if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_MOUSE_WHEEL ||
        (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.which != SDL_TOUCH_MOUSEID) ||
        (event.type == SDL_EVENT_MOUSE_MOTION && event.motion.which != SDL_TOUCH_MOUSEID &&
         std::fabs(event.motion.xrel) + std::fabs(event.motion.yrel) >= 1.0f))
        device.keyboard_mouse();
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) device.controller(true), device.controller(false);
    if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) device.controller(std::abs(int(event.gaxis.value)) > 16384);
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST && event.window.windowID == id) release_now();
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == id &&
        event.key.scancode == SDL_SCANCODE_ESCAPE && captured.load()) {
        release_now(); return true;
    }
    // the mouse as a gyro: every movement in the game window (motion.h keeps it only while the game aims)
    if (event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == id) {
        motion::mouse_motion(event.motion.xrel, event.motion.yrel);
        if (motion::mouse_drives_gyro()) return true;
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.windowID == id && mouse_wheel_owned()) {
        float y = event.wheel.y;
        if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) y = -y;
        mouse_wheel(y); return true;
    }
    if (!mouse_camera()) return false;
    // a click captures the pointer, except in a game menu the mouse can use: it is the menu's then (issue #733)
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.windowID == id &&
        event.button.button == SDL_BUTTON_LEFT && !captured.load() && !menu.menu())
        return capture_now();
    if (!captured.load()) return false;
    if (event.type == SDL_EVENT_MOUSE_MOTION && event.motion.windowID == id) {
        mouse_add(event.motion.xrel, event.motion.yrel); return true;
    }
    if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) && event.button.windowID == id) {
        const bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (event.button.button == SDL_BUTTON_LEFT) mouse_button(0, down);
        else if (event.button.button == SDL_BUTTON_RIGHT) mouse_button(1, down);
        else if (event.button.button == SDL_BUTTON_MIDDLE && down && input_map::key_users(input_map::current(), input_map::kMouse3).empty()) release_now();
        return true;
    }
    return false;
}
}
