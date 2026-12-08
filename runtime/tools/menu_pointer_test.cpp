// SPDX-License-Identifier: MPL-2.0
// menu_pointer.h: the mouse pointer in the game's menus (issue #733).
#include "menu_pointer.h"

#include <cassert>
#include <cstdio>

using namespace menu_pointer;

static In play(bool captured, Device d = Device::kKeyboardMouse) {
    In in;
    in.mouse_camera = true, in.captured = captured, in.focused = true, in.device = d;
    return in;
}
static In menu(bool captured, Device d = Device::kKeyboardMouse) {
    In in = play(captured, d);
    in.menu = true;
    return in;
}

int main() {
    // the device in use: a key or the mouse names the keyboard / mouse, a controller's new press the controller;
    // a held button or a stick resting off centre never takes over again
    {
        LastDevice d;
        assert(d.device == Device::kNone);
        d.keyboard_mouse();
        assert(d.device == Device::kKeyboardMouse);
        d.controller(true);
        assert(d.device == Device::kController);
        d.keyboard_mouse();
        d.controller(true);  // still held
        assert(d.device == Device::kKeyboardMouse);
        d.controller(false), d.controller(true);
        assert(d.device == Device::kController);
    }
    // the issue: play with the mouse camera's capture, the inventory opens -> released, shown, kept shown;
    // it closes -> captured again
    {
        Policy p;
        Out o = p.step(play(true));
        assert(!o.release && !o.capture && o.cursor == Cursor::kAuto);
        o = p.step(menu(true));
        assert(o.release && !o.capture && o.cursor == Cursor::kShow && p.resume() && p.bindings_on());
        o = p.step(menu(false));
        assert(!o.release && !o.capture && o.cursor == Cursor::kShow);  // the idle hide waits
        o = p.step(play(false));
        assert(o.capture && o.cursor == Cursor::kAuto && !p.resume() && !p.bindings_on());
        o = p.step(play(true));
        assert(!o.release && !o.capture && o.cursor == Cursor::kAuto);
    }
    // a controller player whose pointer was captured: released, hidden until the mouse moves; the mouse moving makes it
    // the keyboard / mouse, shown then
    {
        Policy p;
        Out o = p.step(menu(true, Device::kController));
        assert(o.release && o.cursor == Cursor::kHideIdle);
        o = p.step(menu(false, Device::kController));
        assert(!o.release && !o.capture && o.cursor == Cursor::kAuto);
        o = p.step(menu(false, Device::kKeyboardMouse));
        assert(o.cursor == Cursor::kShow);
        assert(p.step(play(false, Device::kController)).capture);  // play: the mouse camera's state as before
    }
    // a free pointer (not captured): the menu shows it for the keyboard / mouse; a controller player's is hidden
    // until the mouse moves; nothing is captured when the menu closes (nothing was released)
    {
        Policy p;
        Out o = p.step(menu(false));
        assert(!o.release && !o.capture && o.cursor == Cursor::kShow);
        assert(p.step(play(false)).cursor == Cursor::kAuto && !p.step(play(false)).capture);
        o = p.step(menu(false, Device::kController));
        assert(o.cursor == Cursor::kHideIdle);
        o = p.step(menu(false, Device::kController));
        assert(o.cursor == Cursor::kAuto);  // once, on opening
        assert(!p.step(play(false, Device::kController)).capture);
    }
    // the mouse camera off: never a capture; the menu still shows the pointer for the keyboard / mouse
    {
        Policy p;
        In in = menu(false);
        in.mouse_camera = false;
        Out o = p.step(in);
        assert(!o.release && !o.capture && o.cursor == Cursor::kShow);
        p.suspended();
        in.menu = false;
        o = p.step(in);
        assert(!o.capture && !p.resume());  // switched off: the pending capture is dropped
    }
    // the settings overlay (F1): opening released a capture (suspended); closing in play captures again, closing in a
    // menu keeps the pointer free until the menu closes (no sticky pointer after it)
    {
        Policy p;
        p.suspended();
        In in = play(false);
        in.overlay = true;
        Out o = p.step(in);
        assert(!o.capture && o.cursor == Cursor::kAuto);  // the overlay has the pointer
        in.overlay = false;
        assert(p.step(in).capture);
        p.suspended();
        in = menu(false);
        in.overlay = true;
        o = p.step(in);
        assert(!o.capture && o.cursor == Cursor::kAuto && !p.menu());  // the overlay over a menu: its own rules
        in.overlay = false;
        o = p.step(in);
        assert(!o.capture && o.cursor == Cursor::kShow && p.bindings_on());
        assert(p.step(play(false)).capture);
    }
    // the player's own release (Esc, a middle click, another app): no capture until the next click
    {
        Policy p;
        assert(p.step(menu(true)).release);
        p.cancel();
        assert(!p.step(play(false)).capture);
    }
    // the window without the keyboard (the GamePad window clicked, another app): the capture waits for it
    {
        Policy p;
        assert(p.step(menu(true)).release);
        In in = play(false);
        in.focused = false;
        assert(!p.step(in).capture && p.resume());
        in.focused = true;
        assert(p.step(in).capture);
    }
    // a capture made in the menu (the hosts never do; a bound click) is released again
    {
        Policy p;
        p.step(menu(false));
        assert(p.step(menu(true)).release);
    }
    // #844: bound mouse buttons press without the mouse camera (as keys); with it only captured or released for a menu
    {
        Policy p;
        assert(p.bindings_apply(false, false) && p.bindings_apply(true, true) && !p.bindings_apply(false, true));
        p.step(menu(false));
        assert(!p.bindings_apply(false, true));
    }
    // the click that brings the window to the front only focuses it; the next press counts, and a late one too
    {
        menu_pointer::FocusClick f;
        assert(!f.press(5000));             // no focus change: a press counts
        f.focus_gained(1000);
        assert(f.press(1100) && !f.press(1150));
        f.focus_gained(2000);
        assert(!f.press(2000 + menu_pointer::FocusClick::kFocusClickMs + 1));  // long after the focus: a real press
        f.focus_gained(3000); f.focus_lost();
        assert(!f.press(3050));
    }
    assert(!menu_pointer::ignored_mouse_press(false, true, false, true));
    assert(menu_pointer::ignored_mouse_press(true, true, false, true) && menu_pointer::ignored_mouse_press(false, false, false, true) &&
           menu_pointer::ignored_mouse_press(false, true, true, true) && menu_pointer::ignored_mouse_press(false, true, false, false));
    puts("menu_pointer_test: device, menu release / capture, cursor, overlay, cancel and focus passed");
}
