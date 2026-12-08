// Mouse capture for the mouse camera (macOS). With the mod on, a click into the TV window captures
// the pointer: it is hidden and detached from the cursor position, and its movement goes to the
// camera (camera.cpp). Esc, a middle click, switching the mod off or leaving the window releases it.
// The mouse wheel (Mouse wheel: First person or Zoom, issue #696) works whenever the TV window is the key window.
// WWHD_NO_HOST_INPUT ignores the real mouse (test runs; WWHD_TEST_MOUSE injects movement); with WWHD_TEST_POST_MOUSE
// the clicks a test posts (gfx/overlay_appkit.mm) take this path, and a capture leaves the real pointer alone.
// Issue #733 (menu_pointer.h): a game menu the mouse can use releases the capture and shows the pointer, play gets
// the capture back; so does closing the settings overlay. update_mouse() runs it from the input timer.
#import <AppKit/AppKit.h>
#include "../overlay/overlay.h"
#include <Carbon/Carbon.h>  // kVK_Escape

#include <atomic>
#include <set>
#include <string>
#import <QuartzCore/QuartzCore.h>
#include "../input_map.h"

#include "mods.h"
#include "runtime.h"
#include "../motion/motion.h"
#include "../menu_pointer.h"
#include "../tv_pointer.h"
#include "../gfx/display_modes.h"

namespace gfx {
bool drc_overlay_hit(void* window, double x, double y);  // gfx/display.mm
bool posted_test_mouse(NSEvent* e);                      // gfx/overlay_appkit.mm
}

namespace mods {
namespace {
NSWindow* __weak g_tv;
menu_pointer::FocusClick g_focus_click;  // main thread
// a press of a bound mouse button that pressed no game button: said once per reason (#844)
void note_ignored_mouse(int button, const char* why) {
    static std::set<std::string> told;
    if (why && told.insert(why).second) LOG("[input] mouse button %d is bound but pressed nothing: %s (said once)", button + 1, why);
}
std::atomic<bool> g_captured{false};
bool g_test_only = false;  // a test run: only posted events, the real pointer untouched
// issue #733: main thread only
menu_pointer::Policy g_menu;
menu_pointer::LastDevice g_device;
std::atomic<int> g_cursor{int(menu_pointer::Cursor::kAuto)};

bool in_tv(NSEvent* e) { return g_tv && e.window == g_tv; }

bool gyro_capture_active();
void capture() {
    if (g_captured.exchange(true)) return;
    if (!gyro_capture_active() && !g_test_only) {  // else the pointer is captured and hidden already
        CGAssociateMouseAndMouseCursorPosition(false);
        [NSCursor hide];
    }
    LOG("[mods] mouse captured (Esc releases; unbound middle click also releases)");
}
void release_now(bool resume = false) {
    if (!g_captured.exchange(false)) return;
    if (resume) g_menu.suspended();  // the overlay or a menu: it comes back (menu_pointer.h)
    else g_menu.cancel();
    if (!gyro_capture_active() && !g_test_only) {  // else the gyro's capture keeps the pointer until the aim ends
        CGAssociateMouseAndMouseCursorPosition(true);
        [NSCursor unhide];
    }
    input::release_mouse_bindings();
    mouse_button(0, false);
    mouse_button(1, false);
    LOG(resume ? "[mods] mouse released (captured again back in play)" : "[mods] mouse released");
}
}  // namespace

bool mouse_captured() { return g_captured.load(std::memory_order_relaxed); }

// the mouse as a gyro (motion/motion.h): while the game aims the pointer is captured, so that Steam
// Input's gyro-to-mouse (or the mouse) never stops at the screen's edge; released when the aim ends.
// Main thread, from the input timer (gfx/input.mm).
static bool g_gyro_capture = false;
namespace { bool gyro_capture_active() { return g_gyro_capture; } }
void update_gyro_mouse() {
    const bool want = g_tv && motion::mouse_drives_gyro() && !overlay::captures() && g_tv.isKeyWindow && NSApp.isActive &&
                      !getenv("WWHD_NO_HOST_INPUT");
    if (want && !g_gyro_capture) {
        g_gyro_capture = true;
        if (!g_captured.load()) {
            CGAssociateMouseAndMouseCursorPosition(false);
            [NSCursor hide];
            LOG("[gyro] mouse captured while the game aims");
        }
    } else if (!want && g_gyro_capture) {
        g_gyro_capture = false;
        if (!g_captured.load()) {
            CGAssociateMouseAndMouseCursorPosition(true);
            [NSCursor unhide];
        }
    }
}

void mouse_release() {
    if ([NSThread isMainThread]) release_now();
    else dispatch_async(dispatch_get_main_queue(), ^{ release_now(); });
}
void mouse_suspend() {
    if ([NSThread isMainThread]) release_now(true);
    else dispatch_async(dispatch_get_main_queue(), ^{ release_now(true); });
}
bool mouse_bindings_on() { return g_menu.bindings_apply(mouse_captured(), mouse_camera()); }  // #844: also without the mouse camera
menu_pointer::Cursor mouse_menu_cursor() { return menu_pointer::Cursor(g_cursor.load(std::memory_order_relaxed)); }
void note_controller_input(bool active) { g_device.controller(active); }

// issue #733: the game's menus and the pointer (menu_pointer.h), main thread, from the input timer (gfx/input.mm)
static void update_menu_mouse() {
    if (!g_tv) return;
    if (getenv("WWHD_NO_HOST_INPUT") && !g_test_only) return;
    gfx::display_watch_menus(true);  // the GamePad's menu state is read at every swap then
    menu_pointer::In in;
    in.mouse_camera = mouse_camera();
    in.captured = mouse_captured();
    in.menu = gfx::gamepad_menu_clickable() || tv_pointer::wanted(tv_pointer::kOwnerPage);
    in.overlay = overlay::is_open() || overlay::pointer_layer_active();
    in.focused = g_test_only || (g_tv.isKeyWindow && NSApp.isActive);
    in.device = g_device.device;
    static bool was_menu = false;
    if (in.menu != was_menu) LOG("[mods] mouse: game menu %s", (was_menu = in.menu) ? "open" : "closed");
    const menu_pointer::Out o = g_menu.step(in);
    if (o.release) release_now(true);
    if (o.capture) {
        // the pointer is held where it is: put it on the game picture first if it is elsewhere (over the GamePad
        // window after a drag there), so that the camera gets its movement (events go to the window under it)
        if (!g_test_only) {
            const NSRect r = [g_tv convertRectToScreen:g_tv.contentView.frame];
            if (!NSMouseInRect(NSEvent.mouseLocation, r, NO) && NSScreen.screens.count) {
                const CGFloat top = NSScreen.screens[0].frame.size.height;  // CG: from the main screen's top left
                CGWarpMouseCursorPosition(CGPointMake(NSMidX(r), top - NSMidY(r)));
            }
        }
        capture();
        LOG("[mods] mouse: captured again for play");
    }
    const auto before = menu_pointer::Cursor(g_cursor.exchange(int(o.cursor == menu_pointer::Cursor::kShow ? o.cursor : menu_pointer::Cursor::kAuto)));
    if (o.cursor == menu_pointer::Cursor::kHideIdle) {
        if (!g_test_only) [NSCursor setHiddenUntilMouseMoves:YES];
        LOG("[mods] mouse: pointer %s", menu_pointer::cursor_name(o.cursor));
    } else if (o.cursor != before) {
        if (o.cursor == menu_pointer::Cursor::kShow && !g_test_only) [NSCursor setHiddenUntilMouseMoves:NO];
        LOG("[mods] mouse: pointer %s", menu_pointer::cursor_name(o.cursor));
    }
}
void update_mouse() {
    update_menu_mouse();
    update_gyro_mouse();
}

bool host_key_down(uint16_t code) {
    g_device.keyboard_mouse();  // a key in the game (main thread)
    if (code == kVK_Escape && mouse_captured()) {
        mouse_release();
        return true;
    }
    return false;
}

void mouse_init(void* tv_window) {
    g_tv = (__bridge NSWindow*)tv_window;
    // the game window coming to the front: its first click only focuses it (#844)
    [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowDidBecomeKeyNotification object:g_tv queue:nil usingBlock:^(NSNotification*) {
        g_focus_click.focus_gained(uint64_t(CACurrentMediaTime() * 1000));
    }];
    [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowDidResignKeyNotification object:g_tv queue:nil usingBlock:^(NSNotification*) {
        g_focus_click.focus_lost();
    }];
    if (getenv("WWHD_NO_HOST_INPUT")) {
        if (!getenv("WWHD_TEST_POST_MOUSE")) return;
        g_test_only = true;
    }
    g_tv.acceptsMouseMovedEvents = YES;
    NSEventMask mask = NSEventMaskMouseMoved | NSEventMaskLeftMouseDragged | NSEventMaskRightMouseDragged |
                       NSEventMaskOtherMouseDragged | NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp |
                       NSEventMaskRightMouseDown | NSEventMaskRightMouseUp | NSEventMaskOtherMouseDown | NSEventMaskOtherMouseUp | NSEventMaskScrollWheel;
    [NSEvent addLocalMonitorForEventsMatchingMask:mask handler:^NSEvent*(NSEvent* e) {
        if (g_test_only && !gfx::posted_test_mouse(e)) return e;
        g_device.keyboard_mouse();  // the mouse in use, in any of the game's windows (issue #733)
        // a capture released for a game menu keeps the mouse buttons bound to game buttons (menu_pointer.h)
        const bool settings = overlay::captures() || overlay::layer_takes_pointer();
        // on the GamePad picture a left click is its touch, unless the left button's binding owns it (tv_pointer.h, #844);
        // the other buttons are no touch
        const bool left = e.type == NSEventTypeLeftMouseDown || e.type == NSEventTypeLeftMouseUp;
        const bool pip = gfx::drc_overlay_hit((__bridge void*)g_tv, e.locationInWindow.x, e.locationInWindow.y);
        const bool picture = in_tv(e) && (!pip || (e.type != NSEventTypeScrollWheel && !left) ||
                                          (left && tv_pointer::left_binding_owns_click(mouse_captured(), mouse_camera(), gfx::gamepad_ui_menu())));
        bool eligible = picture && mouse_bindings_on() && !settings;
        if (e.type == NSEventTypeLeftMouseDown || e.type == NSEventTypeRightMouseDown || e.type == NSEventTypeOtherMouseDown ||
            e.type == NSEventTypeLeftMouseUp || e.type == NSEventTypeRightMouseUp || e.type == NSEventTypeOtherMouseUp) {
            const bool down = e.type == NSEventTypeLeftMouseDown || e.type == NSEventTypeRightMouseDown || e.type == NSEventTypeOtherMouseDown;
            // the click that brought the game window to the front only focuses it (menu_pointer::FocusClick, #844)
            const bool focusing = down && in_tv(e) && g_focus_click.press(uint64_t(CACurrentMediaTime() * 1000));
            eligible = eligible && !focusing;
            input::mouse_binding_button(0, (int)e.buttonNumber, down, eligible);
            const int b = (int)e.buttonNumber;
            if (down && !eligible && b >= 0 && b < 5 && !input_map::key_users(input_map::current(), input_map::kMouse1 + b).empty())
                note_ignored_mouse(b, menu_pointer::ignored_mouse_press(settings, picture, focusing, mouse_bindings_on()));
        }
        if (e.type == NSEventTypeScrollWheel) {
            float dy = (float)e.scrollingDeltaY; if (e.hasPreciseScrollingDeltas) dy /= 10.f;
            input::mouse_binding_wheel(dy, eligible && !mouse_wheel_owned());
        }
        if (overlay::captures() || overlay::layer_takes_pointer()) return e;  // the settings overlay, the text prompt or the editor's overlays have the mouse (gfx/overlay_appkit.mm)
        if (e.type == NSEventTypeScrollWheel) {
            if (mouse_wheel_owned() && (in_tv(e) || mouse_captured())) {
                // a wheel notch is about 1 line; trackpads send many small precise deltas
                float dy = (float)e.scrollingDeltaY;
                if (e.hasPreciseScrollingDeltas) dy /= 10.0f;
                mouse_wheel(dy);
                return nil;
            }
            return e;
        }
        // the mouse as a gyro: movement in the game window (motion.h keeps it only while the game aims)
        if ((e.type == NSEventTypeMouseMoved || e.type == NSEventTypeLeftMouseDragged || e.type == NSEventTypeRightMouseDragged ||
             e.type == NSEventTypeOtherMouseDragged) && (in_tv(e) || mouse_captured() || g_gyro_capture)) {
            motion::mouse_motion((float)e.deltaX, (float)e.deltaY);
            if (motion::mouse_drives_gyro()) return nil;
        }
        if (!mouse_camera()) return e;
        if (!mouse_captured()) {
            // a click into the game picture captures the pointer (the title bar stays usable)
            // (except on the GamePad picture-in-picture, where a click is a touch, and in a game menu the mouse can
            // use, where the pointer stays free for it: issue #733)
            if (e.type == NSEventTypeLeftMouseDown && !g_menu.menu() && in_tv(e) && NSPointInRect(e.locationInWindow, g_tv.contentView.frame) &&
                !gfx::drc_overlay_hit((__bridge void*)g_tv, e.locationInWindow.x, e.locationInWindow.y)) {
                capture();
                return nil;
            }
            return e;
        }
        if (!in_tv(e)) return e;
        switch (e.type) {
        case NSEventTypeMouseMoved:
        case NSEventTypeLeftMouseDragged:
        case NSEventTypeRightMouseDragged:
        case NSEventTypeOtherMouseDragged:
            mouse_add((float)e.deltaX, (float)e.deltaY);  // deltaY > 0: down
            break;
        case NSEventTypeLeftMouseDown: mouse_button(0, true); break;
        case NSEventTypeLeftMouseUp: mouse_button(0, false); break;
        case NSEventTypeRightMouseDown: mouse_button(1, true); break;
        case NSEventTypeRightMouseUp: mouse_button(1, false); break;
        case NSEventTypeOtherMouseDown:
            // Cocoa previously released for every "other" button. Keep that when unbound.
            if (e.buttonNumber >= 5 || input_map::key_users(input_map::current(), input_map::kMouse1+(int)e.buttonNumber).empty()) release_now();
            break;
        default: break;
        }
        return nil;
    }];
    // leaving the game (other app, other window) releases the pointer (a test run's hidden window is never the key one)
    if (g_test_only) return;
    [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationDidResignActiveNotification
                                                      object:nil queue:nil usingBlock:^(NSNotification*) { release_now(); }];
    [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowDidResignKeyNotification
                                                      object:g_tv queue:nil usingBlock:^(NSNotification*) { release_now(); }];
}

}  // namespace mods
