// Unit tests for the controls mapping (runtime/src/input_map.cpp).
//   make -C build/cmake input_map_test && ./build/cmake/input_map_test
#include "platform/keycodes.h"
#include <tuple>
#include <algorithm>
#include <array>
#include <filesystem>
#include <chrono>
#include <barrier>
#include <thread>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

#include "input_map.h"
#include "platform/gaming_mode.h"
#include "mouse_bindings.h"
#include "camera_invert.h"
#include "controller_selection.h"
#include "file_select_quit.h"
#include "platform/touch_face.h"
#include "overlay/settings_shortcut.h"
#if WWHD_ONLINE
#include "mods/coop_emotes.h"
#endif
#include "overlay/binding_capture.h"
#include "platform/android_controller.h"
#include "platform/touch_buttons.h"
#include "overlay/mobile_ui.h"

using namespace input_map;

static int g_fail = 0, g_pass = 0;
#define CHECK(x)                                                              \
    do {                                                                      \
        if (x) g_pass++;                                                      \
        else { g_fail++; fprintf(stderr, "%s:%d: FAILED: %s\n", __FILE__, __LINE__, #x); } \
    } while (0)

static input::PadState press(const Mapping& m, std::initializer_list<int> codes) {
    bool keys[256] = {};
    for (int c : codes) keys[c] = true;
    return keyboard_state(m, keys);
}

static void test_mouse() {
    auto m = Mapping::defaults();
    const auto old = to_json(m);
    for (const auto& slots : m.keys) for (int code : slots) CHECK(code < kMouse1);
    const char* ids[] = {"Mouse1", "Mouse2", "Mouse3", "Mouse4", "Mouse5", "WheelUp", "WheelDown"};
    for (int i=0;i<7;++i) {
        CHECK(key_id(kMouse1+i) == ids[i]); CHECK(key_from_id(ids[i]) == kMouse1+i);
        CHECK(!key_label(kMouse1+i).empty()); CHECK(!key_short_label(kMouse1+i).empty());
        m.keys[kA][0] = kMouse1+i;
        Mapping out; CHECK(from_json(to_json(m),out)); CHECK(out == m);
        bool raw[kInputCount]{}; raw[kMouse1+i] = true;
        CHECK(keyboard_state(m,raw,kInputCount).buttons == input::kA);
        CHECK(keyboard_state(m,raw).buttons == 0); // legacy keyboard callers never read mouse slots
    }
    Mapping legacy; CHECK(from_json(old,legacy)); CHECK(legacy == Mapping::defaults());
    m.keys[kA] = {kMouse1,kNoKey}; m.keys[kB] = {kMouse1,kNoKey};
    CHECK(has_conflict(m,kA)); CHECK(conflict_count(m) == 1);
    m.keys[kB] = {kMouse2,kNoKey}; m.keys[kX] = {kWheelUp,kNoKey}; m.keys[kY] = {kWheelDown,kNoKey};
    input::MouseBindings mouse;
    mouse.button(1,0,true,false); CHECK(mouse.read(m,true).buttons == 0); // capture-only click
    mouse.button(1,0,false,true); mouse.button(1,0,true,true);
    CHECK(mouse.read(m,true).buttons == input::kA);
    mouse.consume(); CHECK(mouse.read(m,true).buttons == 0); // overlay transition without a read
    mouse.button(2,1,true,true); CHECK(mouse.read(m,true).buttons == input::kB); // other device works
    mouse.button(1,0,false,true); mouse.button(1,0,true,true);
    CHECK(mouse.read(m,true).buttons == (input::kA|input::kB));
    CHECK(mouse.read(m,false).buttons == 0); CHECK(mouse.read(m,true).buttons == 0); // text prompt
    mouse.button(1,0,false,true); mouse.button(2,1,false,true);
    mouse.wheel(2,true); CHECK(mouse.read(m,true).buttons == input::kX);
    CHECK(mouse.read(m,true).buttons == 0); CHECK(mouse.read(m,true).buttons == input::kX);
    CHECK(mouse.read(m,true).buttons == 0); CHECK(mouse.read(m,true).buttons == 0);
    mouse.wheel(-1,false); CHECK(mouse.read(m,true).buttons == 0);
    mouse.wheel(-0.5f,true); CHECK(mouse.read(m,true).buttons == 0);
    mouse.wheel(-0.5f,true); CHECK(mouse.read(m,true).buttons == input::kY);
    mouse.consume(); CHECK(mouse.read(m,true).buttons == 0);
    mouse.wheel(1,true); mouse.wheel(-1,true); mouse.wheel(1,true);
    CHECK(mouse.read(m,true).buttons == input::kX); CHECK(mouse.read(m,true).buttons == 0);
    CHECK(mouse.read(m,true).buttons == input::kY); CHECK(mouse.read(m,true).buttons == 0);
    CHECK(mouse.read(m,true).buttons == input::kX); CHECK(mouse.read(m,true).buttons == 0);
    mouse.wheel(2,true); CHECK(mouse.read(m,true,nullptr,nullptr,false).buttons == 0);
    CHECK(mouse.read(m,true).buttons == 0); // wheel option drops queued bindings
    m.keys[kLUp]={kMouse1,kNoKey}; m.keys[kA].fill(kNoKey);
    bool keyboard[256]{}; keyboard[kVK_ANSI_D]=true;
    mouse.button(1,0,true,true);
    auto combined=mouse.read(m,true,keyboard);
    CHECK(std::fabs(combined.lx-0.70710678f)<0.0001f && std::fabs(combined.ly-0.70710678f)<0.0001f);
    mouse.remove_device(1); CHECK(mouse.read(m,true,keyboard).lx == 1 && mouse.read(m,true,keyboard).ly == 0);
    CHECK(mouse.read(m,false,keyboard).lx == 1); // consuming the mouse preserves keyboard input
}

static void test_defaults() {
    Mapping m = Mapping::defaults();
    // the hard-coded keyboard layout this replaces
    struct { int code; uint32_t bit; } old[] = {
        {kVK_ANSI_K, input::kA}, {kVK_Space, input::kA}, {kVK_ANSI_J, input::kB}, {kVK_ANSI_L, input::kX},
        {kVK_ANSI_I, input::kY}, {kVK_ANSI_Q, input::kL}, {kVK_ANSI_E, input::kR}, {kVK_Shift, input::kZL},
        {kVK_ANSI_C, input::kZR}, {kVK_Return, input::kPlus}, {kVK_Tab, input::kMinus}, {kVK_ANSI_H, input::kHome},
        {kVK_ANSI_1, input::kUp}, {kVK_ANSI_2, input::kDown}, {kVK_ANSI_3, input::kLeft}, {kVK_ANSI_4, input::kRight},
        {kVK_ANSI_X, input::kStickL}, {kVK_ANSI_V, input::kStickR},
    };
    for (auto& o : old) CHECK(press(m, {o.code}).buttons == o.bit);
    auto s = press(m, {kVK_ANSI_W, kVK_ANSI_D});
    CHECK(std::fabs(s.lx - 0.7071f) < 1e-4 && std::fabs(s.ly - 0.7071f) < 1e-4);
    s = press(m, {kVK_ANSI_A});
    CHECK(s.lx == -1 && s.ly == 0);
    s = press(m, {kVK_ANSI_S});
    CHECK(s.ly == -1);
    s = press(m, {kVK_UpArrow, kVK_RightArrow});
    CHECK(s.rx == 1 && s.ry == 1);  // right stick: no diagonal scaling (as before)
    CHECK(press(m, {kVK_ANSI_Z}).buttons == 0);
    // the Screenshot app action: F10, no controller input, never a GamePad button or stick
    CHECK(m.keys[kScreenshot][0] == kVK_F10 && m.pad[kScreenshot] == kPadNone);
    CHECK(press(m, {kVK_F10}).buttons == 0 && press(m, {kVK_F10}).lx == 0);
    CHECK(action_bit(kScreenshot) == 0 && action_from_id("Screenshot") == kScreenshot);
    // no default key is reserved; no key is used twice, except Q / L1 by L, Jump and the moon jump
    // (virtual inputs share the Wii U's L: in play L leaves while they act, play_buttons)
    for (int a = 0; a < kActionCount; a++)
        for (int k : m.keys[a]) {
            CHECK(k == kNoKey || !reserved_key(k));
            CHECK(k == kNoKey || key_users(m, k, a).empty() || (k == kVK_ANSI_Q && (a == kL || is_virtual(a))));
            CHECK(!has_conflict(m, a));
        }
    CHECK(conflict_count(m) == 0);
    CHECK(key_users(m, kVK_ANSI_Q).size() == 3 && pad_users(m, kPadLB).size() == 3);

    // controllers by position: Xbox A (bottom) = Wii U B, Xbox B (right) = Wii U A
    float v[kPadCount] = {};
    v[kPadA] = 1;
    CHECK(controller_state(m, v).buttons == input::kB);
    v[kPadA] = 0; v[kPadB] = 1;
    CHECK(controller_state(m, v).buttons == input::kA);
    v[kPadB] = 0; v[kPadLT] = 0.4f;
    CHECK(controller_state(m, v).buttons == 0);  // half-pulled trigger below threshold
    v[kPadLT] = 0.8f;
    CHECK(controller_state(m, v).buttons == input::kZL);
    v[kPadLT] = 0; v[kPadLSLeft] = 0.6f; v[kPadRSUp] = 0.3f;
    m.deadzone = 0;  // check axis bindings independently of the default dead zone
    s = controller_state(m, v);
    CHECK(std::fabs(s.lx + 0.6f) < 1e-6 && std::fabs(s.ry - 0.3f) < 1e-6);
}

// a controller known only by its names (the iPhone GamePad's: remote_pad kControllerInfo)
static void test_named_face_labels() {
    using FL = FaceLabel;
    FL l[4];
    // PlayStation shapes from GameController's SF Symbol names: the PlayStation family
    const char* ps[4] = {"xmark.circle", "circle.circle", "square.circle", "triangle.circle"};
    named_face_labels("Backbone One - PlayStation Edition", "Backbone", ps, l);
    CHECK(l[0] == FL::kCross && l[1] == FL::kCircle && l[2] == FL::kSquare && l[3] == FL::kTriangle);
    CHECK(pad_family_from_labels(l) == PadFamily::kPlayStation);
    // localized names
    const char* xbox[4] = {"Button A", "Button B", "Button X", "Button Y"};
    named_face_labels("Xbox Wireless Controller", "Xbox One", xbox, l);
    CHECK(l[0] == FL::kA && l[3] == FL::kY && pad_family_from_labels(l) == PadFamily::kXbox);
    // Nintendo's buttonA is its east button: letters by position
    const char* nin[4] = {"a.circle", "b.circle", "x.circle", "y.circle"};
    named_face_labels("Pro Controller", "Switch Pro Controller", nin, l);
    CHECK(l[0] == FL::kB && l[1] == FL::kA && l[2] == FL::kY && l[3] == FL::kX);
    CHECK(pad_family_from_labels(l) == PadFamily::kNintendo);
    // no button names: the family from what it says it is
    const char* none[4] = {"", "", "", nullptr};
    named_face_labels("DualSense Wireless Controller", "DualSense", none, l);
    CHECK(l[0] == FL::kCross && pad_family_from_labels(l) == PadFamily::kPlayStation);
    CHECK(gamecube_named("Nintendo", "GameCube Controller") && !gamecube_named("Sony", "DualSense"));
}

// GameController element names (GCInputNames.h values, checked against the macOS SDK) for the pads macOS
// lists without the extended gamepad profile, e.g. a GameCube adapter (issue #556)
static void test_apple_element_names() {
    CHECK(apple_button_input("Button A") == kPadA && apple_button_input("Button B") == kPadB);
    CHECK(apple_button_input("Button X") == kPadX && apple_button_input("Button Y") == kPadY);
    CHECK(apple_button_input("Left Shoulder") == kPadLB && apple_button_input("Right Bumper") == kPadRB);
    CHECK(apple_button_input("Left Trigger") == kPadLT && apple_button_input("Right Trigger") == kPadRT);
    CHECK(apple_button_input("Trigger") == kPadRT);
    CHECK(apple_button_input("Button Menu") == kPadMenu && apple_button_input("Button Home") == kPadHome);
    CHECK(apple_button_input("Button Options") == kPadOptions && apple_button_input("Button Share") == kPadCapture);
    CHECK(apple_button_input("Left Thumbstick Button") == kPadL3 && apple_button_input("Right Thumbstick Button") == kPadR3);
    for (const char* unknown : {"Button 1", "Arcade Button 0, 0", "Grip", "button a", "", static_cast<const char*>(nullptr)})
        CHECK(apple_button_input(unknown) == kPadNone);
    CHECK(apple_dpad_kind("Direction Pad") == AppleDpad::kDpad);
    CHECK(apple_dpad_kind("Left Thumbstick") == AppleDpad::kLeftStick && apple_dpad_kind("Thumbstick") == AppleDpad::kLeftStick);
    CHECK(apple_dpad_kind("Right Thumbstick") == AppleDpad::kRightStick);
    CHECK(apple_dpad_kind("Cardinal Direction Pad") == AppleDpad::kNone && apple_dpad_kind(nullptr) == AppleDpad::kNone);
    // the faces are raw letters, put in place by the layout as for an extended pad
    CHECK(apple_face_input(apple_face_layout("", "GameCube Controller Adapter"), apple_button_input("Button A")) == kPadA);
}

static void test_apple_face_normalization() {
    using AL = AppleFaceLayout;
    using FL = FaceLabel;
    for (const char* name : {"Switch Pro Controller", "Nintendo Switch Pro Controller",
                            "Nintendo Switch Joy-Con (L/R)", "JoyCon Pair", "Nintendo SNES Controller",
                            "SNES Controller", "Super Famicom Controller", "Nintendo Switch Online SNES"}) {
        CHECK(apple_face_layout(name, nullptr) == AL::kNintendo);
        CHECK(apple_face_layout(nullptr, name) == AL::kNintendo);
    }
    CHECK(apple_face_layout("sWiTcH pRo CoNtRoLlEr", "") == AL::kNintendo);
    CHECK(apple_face_layout("Wireless Controller", "Nintendo") == AL::kNintendo);
    for (const char* name : {"Nintendo Switch Joy-Con (L)", "Nintendo Switch Joy-Con (R)", "JoyCon (L)"})
        CHECK(apple_face_layout(name, nullptr) == AL::kJoyConSingle);
    for (const char* name : {"Xbox One", "DualSense", "DualShock 4", "Wireless Controller", "Switcheroo",
                            "Nintendo N64 Controller", "Nintendo NES Controller", "Nintendo Genesis Controller", ""})
        CHECK(apple_face_layout(name, nullptr) == AL::kStandard);
    CHECK(apple_face_layout(nullptr, nullptr) == AL::kStandard);
    CHECK(apple_face_layout("Xbox One", "Nintendo SNES-style pad") == AL::kStandard);
    CHECK(apple_face_layout("Nintendo GameCube Controller", nullptr) == AL::kStandard);
    CHECK(apple_face_layout("Nintendo Switch Joy-Con  (L / R)", nullptr) == AL::kNintendo);
    const FL raw[] = {FL::kA, FL::kB, FL::kX, FL::kY};
    const FL expected[] = {FL::kB, FL::kA, FL::kY, FL::kX};
    for (AL layout : {AL::kStandard, AL::kNintendo, AL::kJoyConSingle}) {
        FL labels[] = {raw[0], raw[1], raw[2], raw[3]};
        apple_face_labels(layout, labels);
        const int destinations[3][4] = {{kPadA, kPadB, kPadX, kPadY},
                                       {kPadB, kPadA, kPadY, kPadX},
                                       {kPadA, kPadX, kPadB, kPadY}};
        for (int i = 0; i < 4; ++i) {
            const int dest = destinations[int(layout)][i];
            CHECK(apple_face_input(layout, kPadA + i) == dest);
            CHECK(labels[dest - kPadA] == raw[i]);
            float values[kPadCount]{};
            values[apple_face_input(layout, kPadA + i)] = 0.73f;
            CHECK(values[dest] == 0.73f);
            Mapping m = Mapping::defaults();
            CHECK(controller_state(m, values).buttons == action_bit(
                dest == kPadB ? kA : dest == kPadA ? kB : dest == kPadY ? kX : kY));
        }
        for (int p = kPadLB; p < kPadCount; ++p) CHECK(apple_face_input(layout, p) == p);
        CHECK(apple_face_input(layout, kPadNone) == kPadNone);
        if (layout == AL::kNintendo) {
            for (int i = 0; i < 4; ++i) CHECK(labels[i] == expected[i]);
            CHECK(pad_family_from_labels(labels) == PadFamily::kNintendo);
            note_face_labels(labels);
            Mapping automatic = Mapping::defaults();
            set_face_auto(automatic, true);
            CHECK(automatic.face_auto && face_layout(automatic) == FaceLayout::kPosition);
            const auto style = prompt_style(automatic, pad_family_from_labels(labels));
            CHECK(style.face == FaceStyle::kOriginal && !style.positions && !style.active());
        }
    }
    // Parse representative framework SF Symbols and localized names before routing them.
    for (bool symbols : {false, true}) {
        const char* names[4] = {symbols ? "a.circle" : "Button A", symbols ? "b.circle.fill" : "Button B",
                                symbols ? "x.circle" : "Button X", symbols ? "y.circle.fill" : "Button Y"};
        FL labels[4];
        for (int i = 0; i < 4; ++i) labels[i] = face_label_from_text(names[i]);
        apple_face_labels(AL::kNintendo, labels);
        for (int i = 0; i < 4; ++i) CHECK(labels[i] == expected[i]);
        Mapping m = Mapping::defaults();
        note_face_labels(labels);
        set_face_auto(m, true);
        CHECK(face_layout(m) == FaceLayout::kPosition);
        CHECK(prompt_style(m, pad_family()).face == FaceStyle::kOriginal);
        for (int i = 0; i < 4; ++i) {
            float values[kPadCount]{};
            values[apple_face_input(AL::kNintendo, kPadA + i)] = 1;
            CHECK(controller_state(m, values).buttons == action_bit(kA + i));
            Mapping by_label = m;
            apply_face_layout(by_label, FaceLayout::kLabels);
            CHECK(controller_state(by_label, values).buttons == action_bit(
                i == 0 ? kB : i == 1 ? kA : i == 2 ? kY : kX));
        }
    }
    FL partial[] = {FL::kA, FL::kUnknown, FL::kX, FL::kUnknown};
    apple_face_labels(AL::kNintendo, partial);
    CHECK(partial[0] == FL::kUnknown && partial[1] == FL::kA &&
          partial[2] == FL::kUnknown && partial[3] == FL::kX);
    FL missing[4]{};
    apple_face_labels(AL::kNintendo, missing);
    for (FL label : missing) CHECK(label == FL::kUnknown);
    Mapping m = Mapping::defaults(), saved;
    CHECK(!apple_face_workaround(m, AL::kNintendo));
    apply_face_layout(m, FaceLayout::kLabels);
    CHECK(from_json(to_json(m), saved) && saved == m);
    CHECK(apple_face_workaround(saved, AL::kNintendo));
    CHECK(!apple_face_workaround(saved, AL::kStandard));
    CHECK(!apple_face_workaround(saved, AL::kJoyConSingle));
    // Detection never mutates a deliberate mapping, including non-face customizations.
    saved.pad[kL] = kPadRT;
    const Mapping before = saved;
    CHECK(apple_face_workaround(saved, AL::kNintendo) && saved == before);
    saved.face_auto = true;
    CHECK(!apple_face_workaround(saved, AL::kNintendo));
    saved.face_auto = false;
    for (int a = kA; a <= kY; ++a) {
        Mapping custom = saved;
        custom.pad[a] = kPadLB;
        CHECK(face_layout(custom) == FaceLayout::kCustom);
        CHECK(!apple_face_workaround(custom, AL::kNintendo));
    }
}

static void test_face_layout() {
    Mapping m = Mapping::defaults();
    // the default is the by-position (Nintendo) preset
    CHECK(face_layout(m) == FaceLayout::kPosition);
    CHECK(m.pad[kA] == kPadB && m.pad[kB] == kPadA && m.pad[kX] == kPadY && m.pad[kY] == kPadX);
    // by label (Xbox): A accepts/acts, B goes back (issue #78)
    apply_face_layout(m, FaceLayout::kLabels);
    CHECK(face_layout(m) == FaceLayout::kLabels);
    CHECK(m.pad[kA] == kPadA && m.pad[kB] == kPadB && m.pad[kX] == kPadX && m.pad[kY] == kPadY);
    float v[kPadCount] = {};
    v[kPadA] = 1;
    CHECK(controller_state(m, v).buttons == input::kA);
    v[kPadA] = 0; v[kPadB] = 1;
    CHECK(controller_state(m, v).buttons == input::kB);
    v[kPadB] = 0; v[kPadX] = 1;
    CHECK(controller_state(m, v).buttons == input::kX);
    // keyboard keys and the non-face controller bindings are not rewritten by the preset
    CHECK(m.keys[kA] == Mapping::defaults().keys[kA]);
    CHECK(m.keys[kB] == Mapping::defaults().keys[kB]);
    CHECK(m.keys[kX] == Mapping::defaults().keys[kX]);
    CHECK(m.keys[kY] == Mapping::defaults().keys[kY]);
    CHECK(m.pad[kL] == Mapping::defaults().pad[kL]);
    CHECK(m.pad[kZL] == Mapping::defaults().pad[kZL]);
    CHECK(m.pad[kPlus] == Mapping::defaults().pad[kPlus]);
    CHECK(m.pad[kStickLClick] == Mapping::defaults().pad[kStickLClick]);
    CHECK(m.pad[kLUp] == Mapping::defaults().pad[kLUp]);
    CHECK(m.pad[kScreenshot] == Mapping::defaults().pad[kScreenshot]);
    // one face binding by hand: neither preset
    m.pad[kX] = kPadLB;
    CHECK(face_layout(m) == FaceLayout::kCustom);
    // a preset restores all four; kCustom is a no-op
    apply_face_layout(m, FaceLayout::kPosition);
    CHECK(face_layout(m) == FaceLayout::kPosition);
    apply_face_layout(m, FaceLayout::kCustom);
    CHECK(face_layout(m) == FaceLayout::kPosition);
    // the labels are for the UI: present and distinct (the wording is free to change)
    CHECK(face_layout_label(FaceLayout::kPosition) && *face_layout_label(FaceLayout::kPosition));
    CHECK(face_layout_label(FaceLayout::kLabels) && *face_layout_label(FaceLayout::kLabels));
    CHECK(std::string(face_layout_label(FaceLayout::kPosition)) != face_layout_label(FaceLayout::kLabels));
}

// #88: the on-screen A B X Y act as the Wii U button drawn on them with either face preset
static void test_touch_face() {
    const uint32_t wiiu[4] = {input::kA, input::kB, input::kX, input::kY};
    for (FaceLayout layout : {FaceLayout::kPosition, FaceLayout::kLabels}) {
        Mapping m = Mapping::defaults();
        apply_face_layout(m, layout);
        for (int i = 0; i < 4; i++) {
            const uint32_t sdl = touch_face::buttons(1u << i, m);
            // the virtual pad's buttons as input_sdl.cpp reads them, then through the mapping
            float v[kPadCount] = {};
            for (int p = 0; p < kPadCount; p++)
                if (touch_face::sdl_button(p) >= 0 && (sdl >> touch_face::sdl_button(p) & 1)) v[p] = 1;
            CHECK(controller_state(m, v).buttons == wiiu[i]);
        }
    }
    Mapping m = Mapping::defaults();
    // the drawn A by position is the pad's east button (SDL 1), by label its south button (SDL 0)
    CHECK(touch_face::buttons(1, m) == 1u << 1);
    apply_face_layout(m, FaceLayout::kLabels);
    CHECK(touch_face::buttons(1, m) == 1u << 0);
    // a Wii U A bound to a trigger (custom) can't be pressed by a button bit; unbound neither
    set_pad_binding(m, kA, kPadLT);
    CHECK(touch_face::buttons(1, m) == 0);
    m.pad[kB] = kPadNone;
    CHECK(touch_face::buttons(2, m) == 0);
    CHECK(touch_face::buttons(0, Mapping::defaults()) == 0);
}

static void test_face_auto() {
    using FL = FaceLabel;
    // the four labels of a pad, south (kPadA), east (kPadB), west (kPadX), north (kPadY)
    const FL xbox[4] = {FL::kA, FL::kB, FL::kX, FL::kY};
    const FL ps[4] = {FL::kCross, FL::kCircle, FL::kSquare, FL::kTriangle};
    const FL nintendo[4] = {FL::kB, FL::kA, FL::kY, FL::kX};  // Switch Pro prints B A Y X
    const FL gc[4] = {FL::kA, FL::kX, FL::kB, FL::kY};        // GameCube prints A X B Y
    const FL none[4] = {FL::kUnknown, FL::kUnknown, FL::kUnknown, FL::kUnknown};
    int out[4] = {};

    // an Xbox pad (and a PlayStation one, whose Cross sits under the Xbox A): the by-label preset
    CHECK(face_bindings_from_labels(xbox, out));
    CHECK(out[0] == kPadA && out[1] == kPadB && out[2] == kPadX && out[3] == kPadY);
    CHECK(face_bindings_from_labels(ps, out));
    CHECK(out[0] == kPadA && out[1] == kPadB && out[2] == kPadX && out[3] == kPadY);
    // a Nintendo pad: the by-position preset, where the labels and the positions agree
    CHECK(face_bindings_from_labels(nintendo, out));
    CHECK(out[0] == kPadB && out[1] == kPadA && out[2] == kPadY && out[3] == kPadX);
    // a GameCube pad: a third shape, which reads back as custom
    CHECK(face_bindings_from_labels(gc, out));
    CHECK(out[0] == kPadA && out[1] == kPadX && out[2] == kPadB && out[3] == kPadY);
    // nothing printed: there is nothing to follow
    out[0] = out[1] = out[2] = out[3] = kPadNone;
    CHECK(!face_bindings_from_labels(none, out));
    CHECK(out[0] == kPadNone && out[3] == kPadNone);
    // one label only: the printed letter wins and the rest go to free buttons
    const FL one[4] = {FL::kA, FL::kUnknown, FL::kUnknown, FL::kUnknown};
    CHECK(face_bindings_from_labels(one, out));
    CHECK(out[0] == kPadA && out[1] != kPadA && out[2] != kPadA && out[3] != kPadA);
    CHECK(out[1] != out[2] && out[2] != out[3] && out[1] != out[3]);
    // every mapping stays free of double binds
    const FL* pads[] = {xbox, ps, nintendo, gc, one};
    for (const FL* labels : pads) {
        CHECK(face_bindings_from_labels(labels, out));
        for (int i = 0; i < 4; i++)
            for (int j = i + 1; j < 4; j++) CHECK(out[i] != out[j]);
    }

    // the Automatic preset follows the noted labels
    Mapping m = Mapping::defaults();
    CHECK(!m.face_auto && face_layout(m) == FaceLayout::kPosition);
    note_face_labels(nintendo);
    CHECK(std::string(pad_label(kPadA)) == "B (bottom)");
    CHECK(std::string(pad_label(kPadB)) == "A (right)");
    CHECK(std::string(pad_short_label(kPadX)) == "Y");
    CHECK(std::string(pad_short_label(kPadY)) == "X");
    set_face_auto(m, true);
    CHECK(m.face_auto && face_layout(m) == FaceLayout::kPosition);
    note_face_labels(xbox);
    set_face_auto(m, true);
    CHECK(m.face_auto && face_layout(m) == FaceLayout::kLabels);
    note_face_labels(gc);
    set_face_auto(m, true);
    CHECK(m.face_auto && face_layout(m) == FaceLayout::kCustom);
    // keyboard keys and the non-face controller bindings are left alone
    CHECK(m.keys[kA] == Mapping::defaults().keys[kA]);
    CHECK(m.keys[kY] == Mapping::defaults().keys[kY]);
    CHECK(m.pad[kL] == Mapping::defaults().pad[kL]);
    CHECK(m.pad[kZL] == Mapping::defaults().pad[kZL]);
    CHECK(m.pad[kPlus] == Mapping::defaults().pad[kPlus]);
    CHECK(m.pad[kLUp] == Mapping::defaults().pad[kLUp]);
    CHECK(m.pad[kScreenshot] == Mapping::defaults().pad[kScreenshot]);
    // turning it off leaves the bindings as they resolved
    set_face_auto(m, false);
    CHECK(!m.face_auto && face_layout(m) == FaceLayout::kCustom);
    // a hand-edited face binding drops the preset; a hand-edited one elsewhere does not
    note_face_labels(xbox);
    set_face_auto(m, true);
    CHECK(m.face_auto);
    set_pad_binding(m, kZL, kPadRT);
    CHECK(m.face_auto && m.pad[kZL] == kPadRT);
    set_pad_binding(m, kX, kPadLB);
    CHECK(!m.face_auto && face_layout(m) == FaceLayout::kCustom);
    // a preset is a choice of its own
    note_face_labels(xbox);
    set_face_auto(m, true);
    CHECK(m.face_auto);
    apply_face_layout(m, FaceLayout::kPosition);
    CHECK(!m.face_auto && face_layout(m) == FaceLayout::kPosition);

    // the live mapping follows the dominant pad's labels while Automatic is on
    std::string dir = (std::filesystem::temp_directory_path() /
                       ("input_map_auto." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
                          .string();
    std::error_code ec;
    CHECK(std::filesystem::create_directory(dir, ec));
    std::string path = dir + "/controls.json";
#ifdef _WIN32
    _putenv_s("WWHD_CONTROLS", path.c_str());
#else
    setenv("WWHD_CONTROLS", path.c_str(), 1);
#endif
    Mapping live = Mapping::defaults();
    note_face_labels(xbox);
    set_face_auto(live, true);
    set_current(live);
    CHECK(face_layout(current()) == FaceLayout::kLabels);
    note_face_labels(nintendo);  // the pad changed: the bindings follow
    CHECK(face_layout(current()) == FaceLayout::kPosition);
    uint32_t g = generation();
    note_face_labels(nintendo);  // the same pad again: nothing to do
    CHECK(generation() == g);
    note_face_labels(none);  // unplugged: the choice stands
    CHECK(face_layout(current()) == FaceLayout::kPosition && generation() == g);
    // and it comes back from the file with the preset
    Mapping r;
    CHECK(load_file(path, r) && r.face_auto && face_layout(r) == FaceLayout::kPosition);
    std::filesystem::remove_all(dir, ec);
}

// In-game button prompts (#143): the resolved style and the controls.json round trip
static void test_prompts() {
    using FL = FaceLabel;
    const FL xbox[4] = {FL::kA, FL::kB, FL::kX, FL::kY};
    const FL ps[4] = {FL::kCross, FL::kCircle, FL::kSquare, FL::kTriangle};
    const FL nintendo[4] = {FL::kB, FL::kA, FL::kY, FL::kX};
    const FL none[4] = {FL::kUnknown, FL::kUnknown, FL::kUnknown, FL::kUnknown};
    CHECK(pad_family_from_labels(xbox) == PadFamily::kXbox);
    CHECK(pad_family_from_labels(ps) == PadFamily::kPlayStation);
    CHECK(pad_family_from_labels(nintendo) == PadFamily::kNintendo);
    CHECK(pad_family_from_labels(none) == PadFamily::kUnknown);

    Mapping m = Mapping::defaults();
    CHECK(m.prompts == Mapping::Prompts::kAuto && m.shoulder_names == Mapping::ShoulderNames::kAuto && m.face_colours == Mapping::FaceColours::kXbox &&
          m.prompt_text_colours);
    // Full layout x appearance x family matrix. Automatic layout is resolved from labels.
    for (int layout = 0; layout < 4; ++layout)
        for (auto prompts : {Mapping::Prompts::kAuto, Mapping::Prompts::kOriginal,
                             Mapping::Prompts::kXbox, Mapping::Prompts::kPlayStation, Mapping::Prompts::kGameCube})
            for (auto family : {PadFamily::kXbox, PadFamily::kPlayStation, PadFamily::kNintendo, PadFamily::kUnknown}) {
                Mapping candidate = Mapping::defaults();
                if (layout == 1) apply_face_layout(candidate, FaceLayout::kLabels);
                if (layout == 2) {
                    note_face_labels(family == PadFamily::kXbox ? xbox : family == PadFamily::kPlayStation ? ps
                                     : family == PadFamily::kNintendo ? nintendo : none);
                    set_face_auto(candidate, true);
                }
                if (layout == 3) {
                    candidate.pad[kA] = kPadX; candidate.pad[kB] = kPadY;
                    candidate.pad[kX] = kPadA; candidate.pad[kY] = kPadB;
                }
                candidate.prompts = prompts;
                const bool labels = face_layout(candidate) == FaceLayout::kLabels;
                const FaceStyle expected = prompts == Mapping::Prompts::kOriginal ? FaceStyle::kOriginal
                    : prompts == Mapping::Prompts::kXbox ? FaceStyle::kXbox
                    : prompts == Mapping::Prompts::kPlayStation ? FaceStyle::kPlayStation
                    : prompts == Mapping::Prompts::kGameCube ? FaceStyle::kGameCube
                    : family == PadFamily::kPlayStation ? FaceStyle::kPlayStation
                    : labels || family == PadFamily::kXbox ? FaceStyle::kXbox : FaceStyle::kOriginal;
                const auto actual = prompt_style(candidate, family);
                CHECK(actual.face == expected);
                CHECK(actual.positions == (labels && expected != FaceStyle::kOriginal));
                CHECK(actual.colours == (expected != FaceStyle::kOriginal));
                for (int i = 0; i < 4; ++i) {
                    CHECK(actual.buttons[i] == (expected == FaceStyle::kOriginal || expected == FaceStyle::kGameCube ? i : candidate.pad[kA+i] - kPadA));
                    // the HUD cluster: by label swaps each pair, by position stays, any other
                    // face set puts each button on its pad button's spot
                    CHECK(actual.spots[i] == (expected == FaceStyle::kOriginal || expected == FaceStyle::kGameCube ? i : (candidate.pad[kA+i] - kPadA) ^ 1));
                    if (labels && expected != FaceStyle::kOriginal && expected != FaceStyle::kGameCube) CHECK(actual.spots[i] == (i ^ 1));
                }
                // An ambiguous face set falls back together to the game's own complete icon set,
                // whatever Button prompts says (it cannot describe a four-button picture).
                for (int invalid : {int(kPadNone), int(kPadLB), candidate.pad[kB]}) {
                    auto bad = candidate; bad.pad[kA] = invalid;
                    for (auto choice : {Mapping::Prompts::kAuto, Mapping::Prompts::kOriginal, Mapping::Prompts::kXbox,
                                        Mapping::Prompts::kPlayStation, Mapping::Prompts::kGameCube}) {
                        bad.prompts = choice;
                        const auto style = prompt_style(bad, family);
                        CHECK(style.face == FaceStyle::kOriginal && !style.positions);
                        CHECK(style.buttons == (std::array<int, 4>{0, 1, 2, 3}));
                    }
                }
            }
    // hud_spots: the game draws A east, B south, X north, Y west
    {
        using Spots = std::array<int, 4>;
        Mapping h = Mapping::defaults();
        apply_face_layout(h, FaceLayout::kPosition);
        CHECK(hud_spots(h) == (Spots{0, 1, 2, 3}));
        apply_face_layout(h, FaceLayout::kLabels);
        CHECK(hud_spots(h) == (Spots{1, 0, 3, 2}));
        // Xbox A does A (south), X sword (west), Y item X (north), B item Y (east)
        h.pad[kA] = kPadA; h.pad[kB] = kPadX; h.pad[kX] = kPadY; h.pad[kY] = kPadB;
        CHECK(hud_spots(h) == (Spots{1, 3, 2, 0}));
        // Y on RB: its own spot (west) is the sword's, so it takes the free east spot
        h.pad[kY] = kPadRB;
        CHECK(hud_spots(h) == (Spots{1, 3, 2, 0}));
        // two off the face buttons: X keeps its free own spot, Y takes the last one
        h.pad[kX] = kPadLB;
        CHECK(hud_spots(h) == (Spots{1, 3, 2, 0}));
        h.pad[kB] = kPadRT;  // only A on a face button: the rest keep their own free spots, then fill
        CHECK(hud_spots(h) == (Spots{1, 0, 2, 3}));
        // the same face button twice: the first action takes its spot, the second a free one
        apply_face_layout(h, FaceLayout::kPosition);
        h.pad[kY] = h.pad[kX];  // both on Xbox Y (north): X there, Y keeps its own free west spot
        CHECK(hud_spots(h) == (Spots{0, 1, 2, 3}));
        h.pad[kA] = h.pad[kB];  // both on Xbox A (south): A there, B to the free east spot
        CHECK(hud_spots(h) == (Spots{1, 0, 2, 3}));
    }
    // by label, automatic: Xbox look (LB/RB/LT/RT) unless the pad is a PlayStation one (L1/R1/L2/R2)
    apply_face_layout(m, FaceLayout::kLabels);
    PromptStyle s = prompt_style(m, PadFamily::kXbox);
    CHECK(s.face == FaceStyle::kXbox && s.colours && s.positions && s.shoulders == ShoulderStyle::kXbox);
    CHECK(prompt_style(m, PadFamily::kUnknown) == s);
    CHECK(prompt_style(m, PadFamily::kNintendo) == s);
    s = prompt_style(m, PadFamily::kPlayStation);
    CHECK(s.face == FaceStyle::kPlayStation && s.colours && s.positions && s.shoulders == ShoulderStyle::kNumbered);
    // white buttons at the Xbox positions (#143 a)
    m.face_colours = Mapping::FaceColours::kOff;
    s = prompt_style(m, PadFamily::kXbox);
    CHECK(s.face == FaceStyle::kXbox && !s.colours && !s.gamecube_colours && s.positions);
    // #584: Face button colours: GameCube keeps the Xbox letters and positions in the GameCube palette;
    // the PlayStation shapes keep their own colours (on, no palette), the GameCube look its own
    m.face_colours = Mapping::FaceColours::kGameCube;
    s = prompt_style(m, PadFamily::kXbox);
    CHECK(s.face == FaceStyle::kXbox && s.colours && s.gamecube_colours && s.positions && s.shoulders == ShoulderStyle::kXbox);
    {
        Mapping x = m;
        x.face_colours = Mapping::FaceColours::kXbox;
        const PromptStyle xs = prompt_style(x, PadFamily::kXbox);  // the same letters and spots as the Xbox colours
        CHECK(s.buttons == xs.buttons && s.spots == xs.spots && s != xs && !face_colours_shapes(m, s));
    }
    s = prompt_style(m, PadFamily::kPlayStation);
    CHECK(s.face == FaceStyle::kPlayStation && s.colours && !s.gamecube_colours && face_colours_shapes(m, s));
    m.face_colours = Mapping::FaceColours::kXbox;
    s = prompt_style(m, PadFamily::kXbox);
    CHECK(s.colours && !s.gamecube_colours && !face_colours_shapes(m, prompt_style(m, PadFamily::kPlayStation)));
    CHECK(std::string(face_colours_label(Mapping::FaceColours::kOff)) == "Off" &&
          std::string(face_colours_label(Mapping::FaceColours::kXbox)) == "Xbox" &&
          std::string(face_colours_label(Mapping::FaceColours::kGameCube)) == "GameCube");
    // fixed choices
    m.prompts = Mapping::Prompts::kPlayStation;
    CHECK(prompt_style(m, PadFamily::kXbox).face == FaceStyle::kPlayStation);
    m.prompts = Mapping::Prompts::kXbox;
    CHECK(prompt_style(m, PadFamily::kPlayStation).face == FaceStyle::kXbox);
    m.prompts = Mapping::Prompts::kOriginal;
    s = prompt_style(m, PadFamily::kXbox);
    CHECK(!s.active() && !s.positions && !s.colours);
    // the colour options are dimmed where the resolved look ignores them (#584); the saved choice stays
    CHECK(!face_colours_apply(s) && !text_colours_apply(s) && m.face_colours == Mapping::FaceColours::kXbox && m.prompt_text_colours);
    {
        Mapping c = m;
        for (auto [p, icons, text] : {std::tuple{Mapping::Prompts::kXbox, true, true}, std::tuple{Mapping::Prompts::kPlayStation, true, true},
                                      std::tuple{Mapping::Prompts::kNintendo, true, true},
                                      std::tuple{Mapping::Prompts::kGameCube, false, false}, std::tuple{Mapping::Prompts::kKeyboard, false, false},
                                      std::tuple{Mapping::Prompts::kOriginal, false, false}}) {
            c.prompts = p;
            const PromptStyle r = prompt_style(c, PadFamily::kXbox);
            CHECK(face_colours_apply(r) == icons && text_colours_apply(r) == text);
            // where they apply they change the look (GameCube keeps the icon flag, its art ignores it)
            Mapping off = c;
            off.face_colours = Mapping::FaceColours::kOff;
            off.prompt_text_colours = false;
            const PromptStyle o = prompt_style(off, PadFamily::kXbox);
            CHECK((r.colours != o.colours) == (icons || p == Mapping::Prompts::kGameCube));
            CHECK((r.text_colours != o.text_colours) == text);
        }
        c.prompts = Mapping::Prompts::kAuto;  // automatic: follows the pad
        CHECK(face_colours_apply(prompt_style(c, PadFamily::kPlayStation)));
    }
    m.shoulder_names = Mapping::ShoulderNames::kNumbered;  // today's R1/R2 names, kept on request
    CHECK(prompt_style(m, PadFamily::kXbox).shoulders == ShoulderStyle::kNumbered);
    m.shoulder_names = Mapping::ShoulderNames::kNintendo;
    m.prompts = Mapping::Prompts::kAuto;
    CHECK(prompt_style(m, PadFamily::kXbox).shoulders == ShoulderStyle::kOriginal);
    // a fixed shoulder choice also applies by position (the shoulder bindings do not move)
    apply_face_layout(m, FaceLayout::kPosition);
    m.shoulder_names = Mapping::ShoulderNames::kXbox;
    s = prompt_style(m, PadFamily::kXbox);
    CHECK(s.face == FaceStyle::kXbox && !s.positions && s.shoulders == ShoulderStyle::kXbox && s.active());
    // custom face bindings that cannot describe four buttons: the game's prompts
    apply_face_layout(m, FaceLayout::kLabels);
    m.pad[kX] = kPadLB;
    const auto custom = prompt_style(m, PadFamily::kXbox);
    CHECK(custom.face == FaceStyle::kOriginal && !custom.positions);
    CHECK(custom.buttons == (std::array<int, 4>{0, 1, 2, 3}));
    CHECK(prompt_style(m, PadFamily::kNintendo).face == FaceStyle::kOriginal);

    // controls.json: defaults are not written; every choice comes back
    const Mapping d = Mapping::defaults();
    const std::string plain = to_json(d);
    CHECK(plain.find("button_prompts") == std::string::npos && plain.find("shoulder_names") == std::string::npos &&
          plain.find("button_colours") == std::string::npos && plain.find("button_text_colours") == std::string::npos);
    for (auto p : {Mapping::Prompts::kAuto, Mapping::Prompts::kOriginal, Mapping::Prompts::kXbox, Mapping::Prompts::kPlayStation, Mapping::Prompts::kGameCube,
                   Mapping::Prompts::kNintendo})
        for (auto n : {Mapping::ShoulderNames::kAuto, Mapping::ShoulderNames::kNintendo, Mapping::ShoulderNames::kNumbered,
                       Mapping::ShoulderNames::kXbox})
            for (auto c : {Mapping::FaceColours::kOff, Mapping::FaceColours::kXbox, Mapping::FaceColours::kGameCube})
            for (bool text : {true, false}) {
                Mapping w = d, r;
                w.prompts = p;
                w.shoulder_names = n;
                w.face_colours = c;
                w.prompt_text_colours = text;
                const auto style = prompt_style(w, PadFamily::kXbox);
                // Original and GameCube prompts keep the game's words whatever the setting.
                CHECK(style.text_colours == (text && (style.face == FaceStyle::kXbox || style.face == FaceStyle::kPlayStation)));
                if (style.face == FaceStyle::kOriginal)
                    CHECK(style.active() == (style.shoulders != ShoulderStyle::kOriginal));
                // the GameCube palette only on the Xbox look's letters (Xbox and Nintendo)
                CHECK(style.gamecube_colours == (c == Mapping::FaceColours::kGameCube && style.face == FaceStyle::kXbox));
                std::string err;
                CHECK(from_json(to_json(w), r, &err) && err.empty() && r == w);
            }
    // #584: controls files from before the choice: "button_colours" true reads as Xbox, false as Off;
    // "face_colours" wins over it; Off still writes the old key (an older build reads it as off), the
    // default writes neither
    {
        CHECK(plain.find("face_colours") == std::string::npos);
        Mapping old;
        std::string e;
        CHECK(from_json("{\"options\": {\"button_colours\": false}}", old, &e) && e.empty() &&
              old.face_colours == Mapping::FaceColours::kOff);
        CHECK(from_json("{\"options\": {\"button_colours\": true}}", old, &e) && e.empty() &&
              old.face_colours == Mapping::FaceColours::kXbox);
        CHECK(from_json("{\"options\": {\"button_colours\": false, \"face_colours\": \"gamecube\"}}", old, &e) && e.empty() &&
              old.face_colours == Mapping::FaceColours::kGameCube);
        CHECK(from_json("{\"options\": {\"face_colours\": \"neon\"}}", old, &e) && !e.empty() &&
              old.face_colours == Mapping::FaceColours::kXbox);
        Mapping w = d;
        w.face_colours = Mapping::FaceColours::kOff;
        const std::string off = to_json(w);
        CHECK(off.find("\"face_colours\": \"off\"") != std::string::npos && off.find("\"button_colours\": false") != std::string::npos);
        w.face_colours = Mapping::FaceColours::kGameCube;
        const std::string gc = to_json(w);
        CHECK(gc.find("\"face_colours\": \"gamecube\"") != std::string::npos && gc.find("button_colours") == std::string::npos);
    }
    Mapping r;
    std::string err;
    CHECK(from_json("{\"options\": {\"button_prompts\": \"sega\", \"shoulder_names\": 3}}", r, &err));
    CHECK(r.prompts == Mapping::Prompts::kAuto && r.shoulder_names == Mapping::ShoulderNames::kAuto);
    note_gamecube(false);
    const uint32_t no_change = generation();
    note_gamecube(false);
    CHECK(generation() == no_change);
    note_gamecube(true);
    const uint32_t detected = generation();
    CHECK(detected != no_change);
    note_gamecube(true);
    CHECK(generation() == detected);
    CHECK(prompt_style(d, PadFamily::kXbox).face == FaceStyle::kGameCube);
    note_gamecube(false);
    CHECK(generation() != detected);
    CHECK(prompt_style(d, PadFamily::kXbox).face == FaceStyle::kXbox);
    CHECK(err.find("button_prompts") != std::string::npos);

    // a new pad family is a new generation: the prompts follow the pad that was plugged in
    note_face_labels(xbox);
    const uint32_t g = generation();
    note_face_labels(ps);
    CHECK(pad_family() == PadFamily::kPlayStation && generation() != g);
    const uint32_t g2 = generation();
    note_face_labels(none);  // unplugged: the last family stands
    CHECK(pad_family() == PadFamily::kPlayStation && generation() == g2);
    note_face_labels(xbox);
    CHECK(pad_family() == PadFamily::kXbox);
}

static void test_face_label_text() {
    using FL = FaceLabel;
    // the SF Symbol names GameController reports: the name first, the decoration after a dot.
    // The decoration must not decide: "circle" is B only as a name, never as ".circle".
    CHECK(face_label_from_text("a.circle") == FL::kA);
    CHECK(face_label_from_text("b.circle") == FL::kB);
    CHECK(face_label_from_text("x.circle") == FL::kX);
    CHECK(face_label_from_text("y.circle") == FL::kY);
    CHECK(face_label_from_text("a.circle.fill") == FL::kA);
    CHECK(face_label_from_text("xmark.circle") == FL::kCross);   // PlayStation: the shapes stay shapes
    CHECK(face_label_from_text("xmark.circle.fill") == FL::kCross);
    CHECK(face_label_from_text("circle.circle") == FL::kCircle);
    CHECK(face_label_from_text("circle") == FL::kCircle);
    CHECK(face_label_from_text("square.circle") == FL::kSquare);  // Square, not Circle
    CHECK(face_label_from_text("square.circle.fill") == FL::kSquare);
    CHECK(face_label_from_text("square.fill") == FL::kSquare);
    CHECK(face_label_from_text("triangle.circle") == FL::kTriangle);
    CHECK(face_label_from_text("triangle") == FL::kTriangle);
    CHECK(face_label_from_text("x.square.fill") == FL::kX);      // letter in a square, not Square
    // localized names and vendor-style names: the one word that is a letter
    CHECK(face_label_from_text("Button A") == FL::kA);
    CHECK(face_label_from_text("Button B") == FL::kB);
    CHECK(face_label_from_text("Cross Button") == FL::kCross);
    CHECK(face_label_from_text("Circle Button") == FL::kCircle);
    CHECK(face_label_from_text("xbox.button.a") == FL::kA);
    CHECK(face_label_from_text("xbox.button.y") == FL::kY);
    CHECK(face_label_from_text("X Button") == FL::kX);
    // a PlayStation pad's shapes: the PlayStation family, bound as the letters in their places
    {
        const FL ps[4] = {face_label_from_text("xmark.circle"), face_label_from_text("circle.circle"),
                          face_label_from_text("square.circle"), face_label_from_text("triangle.circle")};
        CHECK(pad_family_from_labels(ps) == PadFamily::kPlayStation);
        int bind[4];
        CHECK(face_bindings_from_labels(ps, bind) && bind[0] == kPadA && bind[1] == kPadB && bind[2] == kPadX &&
              bind[3] == kPadY);
    }
    // nothing a name can say: unknown
    CHECK(face_label_from_text(nullptr) == FL::kUnknown);
    CHECK(face_label_from_text("") == FL::kUnknown);
    CHECK(face_label_from_text("button") == FL::kUnknown);
    CHECK(face_label_from_text("fill") == FL::kUnknown);
    CHECK(face_label_from_text("gamepad") == FL::kUnknown);
}

static void test_names() {
    for (int a = 0; a < kActionCount; a++) CHECK(action_from_id(action_id(a)) == a);
    for (int p = 1; p < kPadCount; p++) CHECK(pad_from_id(pad_id(p)) == p);
    for (int k = 0; k < 256; k++) CHECK(key_from_id(key_id(k)) == k);
    CHECK(key_from_id("LeftShift") == kVK_Shift);
    CHECK(key_from_id("Nonsense") == kNoKey);
    CHECK(action_from_id("Nonsense") == -1);
}

static void test_reserved() {
    for (int k : std::initializer_list<int>{kVK_ANSI_9, kVK_ANSI_P, kVK_F12})
        CHECK(reserved_key(k) != nullptr);
    CHECK(reserved_key(kVK_ANSI_K) == nullptr);
    CHECK(reserved_key(kVK_ANSI_5) == nullptr);
}

static void test_conflicts() {
    Mapping m = Mapping::defaults();
    auto u = key_users(m, kVK_ANSI_K);
    CHECK(u.size() == 1 && u[0] == kA);
    CHECK(key_users(m, kVK_ANSI_K, kA).empty());
    m.keys[kB][1] = kVK_ANSI_K;  // K on A and B
    u = key_users(m, kVK_ANSI_K, kB);
    CHECK(u.size() == 1 && u[0] == kA);
    CHECK(key_users(m, kVK_ANSI_K).size() == 2);
    CHECK(press(m, {kVK_ANSI_K}).buttons == (input::kA | input::kB));
    auto p = pad_users(m, kPadA);
    CHECK(p.size() == 1 && p[0] == kB);
    CHECK(pad_users(m, kPadNone).empty());
}

static void test_json_roundtrip() {
    Mapping m = Mapping::defaults();
    std::string err;
    Mapping r;
    CHECK(from_json(to_json(m), r, &err) && err.empty());
    CHECK(r == m);
    // swap A and B everywhere, clear Home, change options
    std::swap(m.keys[kA], m.keys[kB]);
    std::swap(m.pad[kA], m.pad[kB]);
    m.keys[kHome] = {kNoKey, kNoKey};
    m.pad[kHome] = kPadNone;
    m.keys[kZR] = {kVK_ANSI_C, 93};  // unnamed code survives as "Key93"
    m.deadzone = 0.15f;
    m.invert_camera_y = true;
    std::string j = to_json(m);
    CHECK(j.find("\"Key93\"") != std::string::npos);
    CHECK(from_json(j, r, &err) && err.empty());
    CHECK(r == m);
    CHECK(press(r, {kVK_ANSI_K}).buttons == input::kB);
    CHECK(press(r, {kVK_ANSI_J}).buttons == input::kA);
    CHECK(press(r, {kVK_ANSI_H}).buttons == 0);
    CHECK(press(r, {kVK_UpArrow}).ry == 1);   // issue #167: the stick stays as it is (the camera inverts)
    // issue #604: Invert camera left/right round-trips, is written only when on (older files unchanged)
    CHECK(j.find("invert_camera_x") == std::string::npos);
    m.invert_camera_x = true;
    j = to_json(m);
    CHECK(j.find("\"invert_camera_x\": true") != std::string::npos);
    CHECK(from_json(j, r, &err) && err.empty() && r == m && r.invert_camera_x);
    CHECK(press(r, {kVK_RightArrow}).rx == 1);  // the stick stays as it is (the camera inverts)
    m.invert_camera_x = false;
    j = to_json(m);
    CHECK(press(r, {kVK_ANSI_W}).ly == 1);    // move stick not inverted
    // the Automatic preset is the one face state that is stored
    CHECK(to_json(Mapping::defaults()).find("face_layout") == std::string::npos);
    m.face_auto = true;
    j = to_json(m);
    CHECK(j.find("\"face_layout\": \"auto\"") != std::string::npos);
    CHECK(from_json(j, r, &err) && err.empty() && r == m);
    CHECK(from_json(R"({"options": {"face_layout": "manual"}})", r, &err) && !r.face_auto);
    CHECK(from_json(R"({"options": {"face_layout": "auto"}})", r, &err) && r.face_auto);
}

static void test_json_partial_and_bad() {
    Mapping r;
    std::string err;
    // missing inputs keep defaults; a single string is accepted for one key; null unbinds
    CHECK(from_json(R"({"keyboard": {"A": "J", "B": ["K", "Space"]}, "controller": {"Home": null}})", r, &err));
    CHECK(err.empty());
    CHECK(r.keys[kA][0] == kVK_ANSI_J && r.keys[kA][1] == kNoKey);
    CHECK(r.keys[kB][0] == kVK_ANSI_K && r.keys[kB][1] == kVK_Space);
    CHECK(r.keys[kX] == Mapping::defaults().keys[kX]);
    CHECK(r.pad[kHome] == kPadNone && r.pad[kA] == kPadB);
    CHECK(r.deadzone == 0.15f && !r.invert_camera_y && !r.invert_camera_x);
    // unknown names and app shortcuts are dropped with a warning, the rest still loads
    CHECK(from_json(R"({"keyboard": {"A": ["R", "K"], "Jump": ["J"], "B": ["Bogus"]}, "options": {"stick_deadzone": 5}})", r, &err));
    CHECK(!err.empty());
    CHECK(r.keys[kA][0] == kVK_ANSI_R && r.keys[kA][1] == kVK_ANSI_K);
    CHECK(r.keys[kB][0] == kNoKey);
    CHECK(r.deadzone == 0.9f);  // clamped
    // syntax errors fail and leave the output alone
    Mapping before = r;
    CHECK(!from_json("{\"keyboard\": {\"A\": [\"K\"}", r, &err) && !err.empty());
    CHECK(!from_json("[1, 2]", r, &err));
    CHECK(!from_json("", r, &err));
    CHECK(!from_json("{} x", r, &err));
    CHECK(r == before);
    CHECK(from_json("{}", r, &err) && r == Mapping::defaults());
}

static void test_deadzone() {
    Mapping m = Mapping::defaults();
    float drift[kPadCount] = {};
    // A resting stick with 1% noise must deliver exact neutral, not a slow zoom that leaves
    // the game's full zoom-blur preset selected. Cover both signs and both sticks.
    for (int axis : {kPadLSUp, kPadLSDown, kPadLSLeft, kPadLSRight,
                     kPadRSUp, kPadRSDown, kPadRSLeft, kPadRSRight}) {
        drift[axis] = 0.01f;
        auto p = controller_state(m, drift);
        CHECK(p.lx == 0 && p.ly == 0 && p.rx == 0 && p.ry == 0);
        drift[axis] = 0;
    }
    drift[kPadLSUp] = drift[kPadLSRight] = 0.1f;
    CHECK(controller_state(m, drift).lx == 0 && controller_state(m, drift).ly == 0);
    drift[kPadLSUp] = drift[kPadLSRight] = 0;
    drift[kPadLSUp] = 1;
    CHECK(controller_state(m, drift).ly == 1);
    drift[kPadLSUp] = 0;
    // Unmarked zero was the old default; marked zero is an explicit raw-input preference.
    std::string err;
    Mapping raw;
    CHECK(from_json(R"({"options":{"stick_deadzone":0}})", raw, &err));
    CHECK(raw.deadzone == 0.15f);
    CHECK(to_json(raw).find("\"format\": 2") != std::string::npos);
    Mapping migrated;
    CHECK(from_json(to_json(raw), migrated, &err) && migrated == raw);
    CHECK(from_json(R"({"options":{"stick_deadzone":0.23}})", raw, &err));
    CHECK(raw.deadzone == 0.23f);
    CHECK(from_json(R"({"options":{"format":2,"stick_deadzone":0}})", raw, &err));
    CHECK(raw.deadzone == 0);
    CHECK(from_json(to_json(raw), migrated, &err) && migrated == raw);
    drift[kPadLSUp] = 0.01f;
    CHECK(controller_state(raw, drift).ly == 0.01f);
    CHECK(controller_state(m, drift).ly == 0);
    m.deadzone = 0.2f;
    float v[kPadCount] = {};
    v[kPadLSRight] = 0.15f;
    CHECK(controller_state(m, v).lx == 0);
    v[kPadLSRight] = 1.0f;
    CHECK(std::fabs(controller_state(m, v).lx - 1.0f) < 1e-6);
    v[kPadLSRight] = 0.6f;
    CHECK(std::fabs(controller_state(m, v).lx - 0.5f) < 1e-6);  // (0.6 - 0.2) / 0.8
    v[kPadLSRight] = 0; v[kPadRSDown] = 0.6f;
    m.invert_camera_y = true;
    CHECK(std::fabs(controller_state(m, v).ry + 0.5f) < 1e-6);  // issue #167: not inverted here
    v[kPadRSDown] = 0; v[kPadRSRight] = 0.6f;
    m.invert_camera_x = true;
    CHECK(std::fabs(controller_state(m, v).rx - 0.5f) < 1e-6);  // issue #604: not inverted here either
}

// issue #167: Invert camera up/down is camera only (camera_invert.h): the mapping hands the game the
// stick as it is, and only the camera's reads of it are inverted, so the Wind Waker baton is not
static void test_camera_invert() {
    using camera_invert::Use;
    Mapping m = Mapping::defaults();
    float v[kPadCount] = {};
    v[kPadRSUp] = 1.0f;
    for (bool inv : {false, true}) {
        m.invert_camera_y = inv;
        const float ry = controller_state(m, v).ry;
        CHECK(ry == 1.0f);                                                  // controller: raw either way
        CHECK(camera_invert::stick_y(ry, inv, Use::kBaton) == 1.0f);        // baton: conducts up
        CHECK(camera_invert::stick_y(ry, inv, Use::kFigureZoom) == 1.0f);   // figure viewer zoom
        CHECK(camera_invert::stick_y(ry, inv, Use::kCamera) == (inv ? -1.0f : 1.0f));  // camera inverted
        CHECK(camera_invert::mouse_pitch_sign(inv) == (inv ? -1.0f : 1.0f));
    }
    bool keys[256] = {};
    for (int k : m.keys[kRUp])
        if (k >= 0 && k < 256) keys[k] = true;
    m.invert_camera_y = true;
    CHECK(keyboard_state(m, keys).ry == 1.0f);  // keyboard: raw too
    // every reader of the right stick's Y is classified; only the camera's are hooked
    int camera = 0, baton = 0;
    for (const auto& site : camera_invert::kSites) {
        camera += site.use == Use::kCamera;
        baton += site.use == Use::kBaton;
        CHECK(camera_invert::inverts(site.use) == (site.use == Use::kCamera));
    }
    CHECK(camera == 5 && baton == 1);
    // issue #1029: CalcSubjectAngle multiplies the stick by +1 with the game's own aiming inversion on, by -1 with it
    // off (> 0: the view goes down). With the setting on, stick up looks down either way; off, the game decides.
    for (bool inv : {false, true}) {
        for (bool game : {false, true}) {
            const float down = camera_invert::aim_stick_y(1.0f, inv, game) * (game ? 1.0f : -1.0f);
            CHECK(down == (inv || game ? 1.0f : -1.0f));
        }
    }
    // The guest helper flips its delta for descending endpoints. Both input paths
    // must have the same final direction, independent of the live style order.
    const Mapping previous_mapping = current();
    for (bool inv : {false, true, false, true}) {
        m.invert_camera_y = inv;
        set_current(m, false);
        CHECK(invert_camera_y() == inv);  // Controls changes publish immediately
        for (double direction : {-1.0, 1.0}) {
            for (bool descending : {false, true}) {
                const double first = descending ? 10.0 : -10.0;
                const double second = -first;
                const double mouse = direction * camera_invert::mouse_pitch_sign(inv);
                const double stick = -camera_invert::stick_y(float(-direction), inv, Use::kCamera);
                for (double input : {mouse, stick}) {
                    double delta = camera_invert::manual_pitch_delta(input, first, second);
                    if (descending) delta = -delta;  // guest limited_range_addition
                    CHECK(delta == direction * (inv ? -1.0 : 1.0));
                }
            }
        }
    }
    set_current(previous_mapping, false);
    // issue #604: left/right, the same way, independent of up/down
    v[kPadRSUp] = 0; v[kPadRSRight] = 1.0f;
    for (bool inv : {false, true}) {
        m = Mapping::defaults();
        m.invert_camera_x = inv;
        const float rx = controller_state(m, v).rx;
        CHECK(rx == 1.0f);                                                  // controller: raw either way
        CHECK(camera_invert::stick_x(rx, inv, Use::kBaton) == 1.0f);        // baton: conducts right
        CHECK(camera_invert::stick_x(rx, inv, Use::kCamera) == (inv ? -1.0f : 1.0f));  // camera inverted
        CHECK(camera_invert::stick_y(1.0f, m.invert_camera_y, Use::kCamera) == 1.0f);  // up/down untouched
        CHECK(camera_invert::mouse_yaw_sign(inv) == (inv ? -1.0f : 1.0f));
        // the camera swing behind Link is pre-signed: after the inverted read it turns as before
        CHECK(camera_invert::stick_x(camera_invert::mouse_yaw_sign(inv), inv, Use::kCamera) == 1.0f);
        CHECK(camera_invert::mouse_yaw_sign(inv) * camera_invert::mouse_yaw_sign(inv) == 1.0f);
    }
    int camera_x = 0, baton_x = 0;
    for (const auto& site : camera_invert::kSitesX) {
        camera_x += site.use == Use::kCamera;
        baton_x += site.use == Use::kBaton;
        CHECK(site.use != Use::kFigureZoom);  // the figure viewer reads no X
    }
    CHECK(camera_x == 6 && baton_x == 1);
    for (bool inv : {false, true, false}) {
        m = Mapping::defaults();
        m.invert_camera_x = inv;
        set_current(m, false);
        CHECK(invert_camera_x() == inv && !invert_camera_y());  // publishes immediately, on its own
    }
    set_current(previous_mapping, false);
    CHECK(!std::signbit(camera_invert::manual_pitch_delta(0.0, 10.0, -10.0)));
    CHECK(std::signbit(camera_invert::manual_pitch_delta(-0.0, 10.0, -10.0)));
    CHECK(camera_invert::manual_pitch_delta(1.0, 5.0, 5.0) == 1.0);
}

// Concurrent mapping writers must leave the camera and Controls in agreement.
// Check only while both workers are parked: a read across an active update may
// legitimately observe different generations, but a settled disagreement is stale.
static void test_live_camera_invert_publication() {
    const Mapping previous = current();
    auto on = Mapping::defaults(), off = on;
    on.invert_camera_y = true;
    on.invert_camera_x = true;
    constexpr unsigned rounds = 2048;
    std::barrier phase(3);
    auto writer = [&](Mapping m) {
        for (unsigned round = 0; round < rounds; ++round) {
            phase.arrive_and_wait();
            for (unsigned update = 0; update < 8; ++update) set_current(m, false);
            phase.arrive_and_wait();
        }
    };
    std::thread first(writer, on), second(writer, off);
    for (unsigned round = 0; round < rounds; ++round) {
        phase.arrive_and_wait();
        phase.arrive_and_wait();
        CHECK(current().invert_camera_y == invert_camera_y());
        CHECK(current().invert_camera_x == invert_camera_x());
    }
    first.join();
    second.join();
    set_current(previous, false);
}

// issue #40: per-stick range, applied radially after the dead zone
static void test_stick_range() {
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-5f; };
    Mapping m = Mapping::defaults();
    CHECK(m.left_range == 1.0f && m.right_range == 1.0f);
    m.deadzone = 0;
    float v[kPadCount] = {};
    // default 1.0 is the identity
    v[kPadRSDown] = 0.9f;
    v[kPadLSRight] = 0.37f;
    auto p = controller_state(m, v);
    CHECK(p.ry == -0.9f && p.lx == 0.37f);
    // a stick that stops at 0.9 reaches full deflection at 1.11, only on the stick that has it
    m.right_range = 1.11f;  // 0.9 * 1.11 = 0.999: full deflection to the game's resolution
    p = controller_state(m, v);
    CHECK(std::fabs(p.ry + 1.0f) < 1.5e-3f && p.ry >= -1.0f);
    CHECK(p.lx == 0.37f);
    m.right_range = 1.12f;  // past 1/0.9 the result is exactly 1
    CHECK(controller_state(m, v).ry == -1.0f);
    // the magnitude is capped at 1
    m.right_range = 1.5f;
    v[kPadRSDown] = 1.0f;
    CHECK(controller_state(m, v).ry == -1.0f);
    v[kPadRSDown] = 0.5f;
    CHECK(near(controller_state(m, v).ry, -0.75f));
    // diagonal input keeps its angle and is capped radially, not per axis
    v[kPadRSDown] = 0;
    v[kPadLSUp] = 0.6f;
    v[kPadLSRight] = 0.3f;
    m.left_range = 1.5f;
    p = controller_state(m, v);
    CHECK(near(p.ly / p.lx, 2.0f));
    CHECK(near(std::sqrt(p.lx * p.lx + p.ly * p.ly), 1.0f));
    v[kPadLSUp] = 0.4f;  // length 0.5 -> 0.75, angle kept
    p = controller_state(m, v);
    CHECK(near(p.lx, 0.3f * 1.5f) && near(p.ly, 0.4f * 1.5f));
    // dead zone first, then range: 0.6 with a 0.2 dead zone is 0.5, times 1.5 is 0.75
    Mapping d = Mapping::defaults();
    d.deadzone = 0.2f;
    d.left_range = 1.5f;
    float w[kPadCount] = {};
    w[kPadLSRight] = 0.6f;
    CHECK(near(controller_state(d, w).lx, 0.75f));
    w[kPadLSRight] = 0.15f;  // inside the dead zone stays exactly neutral
    CHECK(controller_state(d, w).lx == 0);
    // out-of-range values in the struct are clamped when applied
    d.deadzone = 0;
    d.left_range = 3.0f;
    w[kPadLSRight] = 0.5f;
    CHECK(near(controller_state(d, w).lx, 0.75f));
    d.left_range = 0.5f;
    CHECK(controller_state(d, w).lx == 0.5f);
    // save / load round trip, new keys next to the format marker
    std::string err;
    Mapping s = Mapping::defaults(), r;
    s.left_range = 1.25f;
    s.right_range = 1.11f;
    std::string j = to_json(s);
    CHECK(j.find("\"left_stick_range\": 1.25") != std::string::npos);
    CHECK(j.find("\"right_stick_range\": 1.11") != std::string::npos);
    CHECK(j.find("\"format\": 2") != std::string::npos);
    CHECK(from_json(j, r, &err) && err.empty() && r == s);
    // older files without the keys load at 1.0 (and the rest unchanged)
    CHECK(from_json(R"({"options":{"format":2,"stick_deadzone":0.2,"invert_camera_y":true}})", r, &err));
    CHECK(r.left_range == 1.0f && r.right_range == 1.0f && r.deadzone == 0.2f && r.invert_camera_y);
    CHECK(from_json(R"({"options":{"stick_deadzone":0}})", r, &err));
    CHECK(r.left_range == 1.0f && r.right_range == 1.0f && r.deadzone == 0.15f);
    // out-of-range and wrongly typed values
    CHECK(from_json(R"({"options":{"left_stick_range":7,"right_stick_range":0.2}})", r, &err));
    CHECK(r.left_range == 1.5f && r.right_range == 1.0f);
    CHECK(from_json(R"({"options":{"left_stick_range":-1,"right_stick_range":"big"}})", r, &err));
    CHECK(r.left_range == 1.0f && r.right_range == 1.0f);
}

static void test_files() {
    std::string dir=(std::filesystem::temp_directory_path()/("input_map_test."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).string();
    std::error_code ec;
    CHECK(std::filesystem::create_directory(dir,ec));
    std::string path = std::string(dir) + "/sub/dir/controls.json";  // directories are created
    Mapping m = Mapping::defaults();
    std::swap(m.keys[kA], m.keys[kB]);
    CHECK(save_file(path, m));
    Mapping r;
    std::string err;
    CHECK(load_file(path, r, &err) && r == m);
    CHECK(!load_file(std::string(dir) + "/missing.json", r, &err));
    // the live mapping: WWHD_CONTROLS points it at our file
#ifdef _WIN32
    _putenv_s("WWHD_CONTROLS",path.c_str());
#else
    setenv("WWHD_CONTROLS", path.c_str(), 1);
#endif
    CHECK(default_path() == path);
    load_startup();
    CHECK(current() == m);
    uint32_t g = generation();
    set_current(Mapping::defaults());
    CHECK(generation() != g);
    CHECK(load_file(path, r, &err) && r == Mapping::defaults());  // saved
    // the overlay's menus and on-screen keyboard confirm/cancel with the Wii U's A/B of the live
    // mapping: by position (the default) the right button is A and the bottom one is B
    CHECK(face_input(kA) == kPadB && face_input(kB) == kPadA && face_input(kX) == kPadY && face_input(kY) == kPadX);
    Mapping labels = Mapping::defaults();
    apply_face_layout(labels, FaceLayout::kLabels);
    set_current(labels, false);
    CHECK(face_input(kA) == kPadA && face_input(kB) == kPadB && face_input(kX) == kPadX && face_input(kY) == kPadY);
    labels.pad[kA] = kPadNone;  // unbound: the by-position button
    set_current(labels, false);
    CHECK(face_input(kA) == kPadB && face_input(kB) == kPadB);
    set_current(Mapping::defaults(), false);
    std::filesystem::remove_all(dir,ec);
}

static void test_conflict_helpers() {
    Mapping m = Mapping::defaults();
    CHECK(conflict_count(m) == 0);
    for (int a = 0; a < kActionCount; a++) CHECK(!has_conflict(m, a));
    m.keys[kZR][1] = kVK_ANSI_K;  // K is also A's key
    CHECK(has_conflict(m, kZR) && has_conflict(m, kA) && !has_conflict(m, kB));
    CHECK(conflict_count(m) == 1);
    m.pad[kX] = m.pad[kY];        // two actions on one controller button
    CHECK(has_conflict(m, kX) && has_conflict(m, kY));
    CHECK(conflict_count(m) == 2);
    m.pad[kX] = kPadNone;
    CHECK(!has_conflict(m, kX) && !has_conflict(m, kY) && conflict_count(m) == 1);
    CHECK(key_short_label(kVK_Shift) == "L ⇧");
    CHECK(key_short_label(kVK_ANSI_Keypad5) == "Num 5");
    CHECK(key_short_label(kVK_ANSI_K) == "K");
    CHECK(std::string(pad_short_label(kPadLT)) == "LT");
    CHECK(std::string(pad_short_label(kPadNone)).empty());
    for (int p = 1; p < kPadCount; p++) CHECK(*pad_short_label(p));
}

static void test_binding_capture_faces() {
    for (int face : {kPadA, kPadB, kPadX, kPadY}) {
        overlay::BindingCapture capture;
        float values[kPadCount] = {};
        values[kPadB] = 1;
        CHECK(capture.poll(values) == -1);  // the confirm that opened capture
        values[kPadB] = 0;
        CHECK(capture.poll(values) == -1);
        values[face] = 1;
        CHECK(capture.poll(values) == face);
        Mapping m = Mapping::defaults();
        for (int action = kA; action <= kY; ++action) {
            set_pad_binding(m, action, face);
            CHECK(controller_state(m, values).buttons & action_bit(action));
        }
        capture.reset();
        CHECK(capture.poll(values) == -1);
    }
}

// Capture against each input's resting value (issue: AYN Odin, nothing recorded). A trigger resting
// half-way and a stick axis drifting at 0.35 never read below 0.3, which the old "everything released
// first" rule needed before it took anything: the capture timed out or took the wrong input.
static void test_binding_capture_resting_inputs() {
    // the Odin-like pad: LT rests at 0.5, the left stick drifts down at 0.35 (+-0.1 noise)
    {
        overlay::BindingCapture capture;
        float values[kPadCount] = {};
        values[kPadLT] = 0.5f;
        values[kPadLSDown] = 0.35f;
        values[kPadB] = 1;  // the confirm that opened the capture, still held
        CHECK(capture.poll(values) == -1);
        for (int i = 0; i < 120; ++i) {  // two seconds of drift: nothing recorded
            values[kPadLSDown] = 0.35f + 0.1f * std::sin(i * 0.7f);
            values[kPadLT] = 0.5f + 0.05f * std::cos(i * 0.3f);
            if (i == 10) values[kPadB] = 0;  // the confirm is let go
            CHECK(capture.poll(values) == -1);
        }
        CHECK(capture.rest(kPadB) == 0.f && capture.rest(kPadLT) == 0.5f);
        values[kPadX] = 1;  // a real press while LT and the stick still rest off 0
        CHECK(capture.poll(values) == kPadX);
        CHECK(capture.down(values, kPadX) && !capture.down(values, kPadLT) && !capture.down(values, kPadLSDown));
        values[kPadX] = 0;
        // the resting trigger pulled all the way, the drifting stick pushed fully: real presses
        values[kPadLT] = 1;
        CHECK(capture.poll(values) == kPadLT);
        values[kPadLT] = 0.5f;
        values[kPadLSDown] = 1;
        CHECK(capture.poll(values) == kPadLSDown);
        values[kPadLSDown] = 0.35f;
        // the button held at the start counts once let go and pressed again
        capture.reset();
        values[kPadA] = 1;
        CHECK(capture.poll(values) == -1);
        CHECK(capture.poll(values) == -1 && !capture.down(values, kPadA));
        values[kPadA] = 0;
        CHECK(capture.poll(values) == -1);
        values[kPadA] = 1;
        CHECK(capture.poll(values) == kPadA);
    }
    // a stick that wanders up to 0.61 from a 0.35 rest is drift, not a press (the old Mac window's rule
    // took it); a held input does not wait for the others: B while A is still held counts
    {
        overlay::BindingCapture capture;
        float values[kPadCount] = {};
        values[kPadRSLeft] = 0.35f;
        values[kPadA] = 1;
        CHECK(capture.poll(values) == -1);
        values[kPadRSLeft] = 0.61f;
        CHECK(capture.poll(values) == -1);
        values[kPadB] = 1;
        CHECK(capture.poll(values) == kPadB);
    }
    // a normal controller (everything resting at 0): exactly as before - the first input above 0.6
    // after the one held at the start is let go, in pad order; half presses are not taken
    {
        overlay::BindingCapture capture;
        float values[kPadCount] = {};
        CHECK(capture.poll(values) == -1);
        values[kPadRT] = 0.55f;
        CHECK(capture.poll(values) == -1 && capture.down(values, kPadRT));  // held (> 0.5), not pressed (> 0.6)
        values[kPadRT] = 0.61f;
        CHECK(capture.poll(values) == kPadRT);
        values[kPadRT] = 0;
        values[kPadDUp] = values[kPadY] = 1;
        CHECK(capture.poll(values) == kPadY);  // two at once: the first in pad order, as before
        values[kPadDUp] = values[kPadY] = 0;
        for (int p = 1; p < kPadCount; ++p) {
            capture.reset();
            float v[kPadCount] = {};
            CHECK(capture.poll(v) == -1);
            v[p] = 1;
            CHECK(capture.poll(v) == p && capture.down(v, p));
        }
    }
}

// The Controls page opens on the bindings the controller in use plays with; a set the user picks wins
// while that controller stays in use; the shared view says when its edits don't reach that controller.
static void test_binding_choice() {
    Mapping m = Mapping::defaults();
    const std::string og = "odin-guid", on = "Odin Controller", xg = "xbox-guid", xn = "Xbox Controller";
    ensure_profile(m, og, on);
    BindingChoice choice;
    bool own = false;
    std::string guid, name;
    // the Odin (its own bindings) in use: the page starts on them, the shared view shows the notice
    CHECK(choice.open(m, og, on, own, guid, name) && own && guid == og && name == on);
    CHECK(shared_view_notice(m, og, on) == "Odin Controller uses its own bindings, so changes here don't apply to it.");
    // the user picks the shared set: it stays on reopening while the Odin is in use
    choice.choose(og, on);
    CHECK(!choice.open(m, og, on, own, guid, name));
    CHECK(!choice.open(m, og, on, own, guid, name));
    // another controller in use (no profile of its own): the page follows it to the shared set, no notice
    CHECK(choice.open(m, xg, xn, own, guid, name) && !own && guid.empty() && name.empty());
    CHECK(shared_view_notice(m, xg, xn).empty());
    // the Odin again: its own bindings again (the earlier pick was for the Odin then, and was left)
    CHECK(choice.open(m, og, on, own, guid, name) && own && name == on);
    // keyboard only / no controller in use: the shared set, no notice
    CHECK(choice.open(m, "", "", own, guid, name) && !own);
    CHECK(shared_view_notice(m, "", "").empty());
    // the GUID-only and name-only fallbacks the game uses (profile_index) count as its own
    CHECK(shared_view_notice(m, og, "Odin Controller (USB)").find("Odin Controller (USB) uses its own") == 0);
    CHECK(shared_view_notice(m, og, "").find("The controller in use uses its own") == 0);
    // a normal setup (no profiles): always the shared set, never a notice
    BindingChoice plain;
    CHECK(plain.open(Mapping::defaults(), xg, xn, own, guid, name) && !own);
    CHECK(shared_view_notice(Mapping::defaults(), xg, xn).empty());
}

static void test_android_odin_mapping() {
    const std::string old = "03000000,name,a:b0,b:b1,back:b4,start:b6,leftx:a0,lefty:a1,face:abxy,";
    CHECK(android_controller::mapping(0x045e, 0x111, old) == old);
    CHECK(android_controller::mapping(0x2020, 0x112, old) == old);
    const auto fixed = android_controller::mapping(0x2020, 0x111, old);
    CHECK(fixed.find("a:b1,b:b0,x:b3,y:b2,face:bayx,") != std::string::npos);
    CHECK(fixed.find("back:b4,start:b6,leftx:a0,lefty:a1,") != std::string::npos);
    CHECK(fixed.find("a:b0,") == std::string::npos);
    CHECK(android_controller::mapping(0x2020, 0x111, fixed) == fixed);
    // #1098: RG DDS (484B:1101) gets the explicit mapping, keeping SDL's GUID and name.
    CHECK(!android_controller::corrected(0x484B, 0x1102));
    CHECK(android_controller::corrected(0x484B, 0x1101) && android_controller::corrected(0x2020, 0x111));
    CHECK(android_controller::mapping(0x484B, 0x1102, old) == old);
    const std::string dds_generated = "0500f3dc4b48000001110000ffff3f00,retrogame_joypad,a:b0,b:b1,dpup:h0.1,leftx:a0,";
    const std::string dds_explicit =
        "0500f3dc4b48000001110000ffff3f00,retrogame_joypad,a:b0,b:b1,x:b2,y:b3,back:b4,guide:b5,start:b6,"
        "leftstick:b7,rightstick:b8,leftshoulder:b9,rightshoulder:b10,dpup:b11,dpdown:b12,dpleft:b13,dpright:b14,"
        "leftx:a0,lefty:a1,rightx:a2,righty:a3,lefttrigger:a4,righttrigger:a5,platform:Android,";
    CHECK(android_controller::mapping(0x484B, 0x1101, dds_generated) == dds_explicit);
    CHECK(android_controller::mapping(0x484B, 0x1101, dds_explicit) == dds_explicit);
    CHECK(android_controller::mapping(0x484B, 0x1101, "bad") == "bad");
    Mapping repaired;
    std::string warning;
    CHECK(from_json(R"({"controller":{"A":null,"B":null,"X":null,"Y":null,"Home":null}})", repaired, &warning));
    for (int a = kA; a <= kY; ++a) {
        CHECK(repaired.pad[a] == Mapping::defaults().pad[a]);
        CHECK(warning.find(std::string("null face binding ") + action_id(a) + " repaired") != std::string::npos);
    }
    CHECK(repaired.pad[kHome] == kPadNone);
}

static void test_settings_shortcut() {
    using S = overlay::SettingsShortcut;
    S s;
    CHECK(s.poll(10, true, false, false) == S::None);
    CHECK(s.poll(10.499, true, false, false) == S::None);
    CHECK(s.poll(10.5, true, false, false) == S::Open);
    CHECK(s.poll(13, true, false, true) == S::None);  // held: never toggle again
    CHECK(s.poll(14, false, false, true) == S::None);
    CHECK(s.poll(15, true, false, true) == S::Close);
    CHECK(s.poll(16, false, false, false) == S::None);
    CHECK(s.poll(17, true, false, false) == S::None);
    CHECK(s.poll(17.2, false, false, false) == S::None);  // short Minus stays in the game
    CHECK(s.poll(18, false, true, false) == S::Open);
    CHECK(s.poll(19, false, true, true) == S::None);
    CHECK(s.poll(20, false, false, true) == S::None);
    CHECK(s.poll(21, false, true, true) == S::Close);
    // Input polls continue while the renderer is stalled for three seconds.
    S stalled;
    double opened = -1;
    for (int i = 0; i <= 3000; ++i)
        if (stalled.poll(i / 1000.0, true, false, false) == S::Open) opened = i / 1000.0;
    CHECK(opened == 0.5);
}

#if WWHD_ONLINE
// online co-op's emote keys (GAPS C22): Alt+1..5 by default, one per emote in coop_emotes.h's order, no clash with
// the game's keys (1-4 are the D-pad: an Alt shortcut takes the key first) or another shortcut, rebindable and saved
static void test_emote_keys() {
    auto m = Mapping::defaults();
    CHECK(kEmote5 - kEmote1 + 1 == mods::coop::emotes::kCount);
    for (int e = 0; e < mods::coop::emotes::kCount; ++e) {
        const int a = kEmote1 + e;
        CHECK(std::string(shortcut_info(a).group) == "Online");
        CHECK(std::string(shortcut_info(a).name) == std::string("Emote: ") + mods::coop::emotes::kEmotes[e].name);
        static const int digit[5] = {kVK_ANSI_1, kVK_ANSI_2, kVK_ANSI_3, kVK_ANSI_4, kVK_ANSI_5};
        CHECK(m.shortcuts[a].keys[0] == (ShortcutKey{digit[e], kModAlt}));
        CHECK(m.shortcuts[a].keys[0].mods == kModAlt && !m.shortcuts[a].button);
        CHECK(!shortcut_conflict(m, a));
        CHECK(shortcut_for_key(m, m.shortcuts[a].keys[0].code, kModAlt) == a);
    }
    // the plain digits stay the game's (D-pad 1-4) and 5 nothing's: no emote without Alt
    CHECK(shortcut_for_key(m, kVK_ANSI_1, 0) != kEmote1 && shortcut_for_key(m, kVK_ANSI_5, 0) != kEmote5);
    CHECK(m.keys[kDUp][0] == kVK_ANSI_1);
    // rebound and saved: the new key comes back from controls.json, the old one is free
    m.shortcuts[kEmote2].keys[0] = {kVK_ANSI_U, 0};
    CHECK(!shortcut_conflict(m, kEmote2));
    Mapping out;
    CHECK(from_json(to_json(m), out));
    CHECK(out.shortcuts[kEmote2].keys[0] == (ShortcutKey{kVK_ANSI_U, 0}));
    CHECK(shortcut_for_key(out, kVK_ANSI_U, 0) == kEmote2 && shortcut_for_key(out, kVK_ANSI_2, kModAlt) == -1);
    // the chat (coop_chat.h): T, which no game input or other shortcut uses (Enter is the game's Plus); no button
    const auto d = Mapping::defaults();
    CHECK(d.shortcuts[kChat].keys[0] == (ShortcutKey{kVK_ANSI_T, 0}) && !d.shortcuts[kChat].button);
    CHECK(std::string(shortcut_info(kChat).group) == "Online" && !shortcut_conflict(d, kChat));
    CHECK(shortcut_for_key(d, kVK_ANSI_T, 0) == kChat && d.keys[kPlus][0] == kVK_Return);
    // a key a game input uses is reported (plain J is the game's B)
    m.shortcuts[kEmote3].keys[0] = {kVK_ANSI_J, 0};
    CHECK(shortcut_conflict(m, kEmote3));
}
#endif

static void test_shortcuts() {
    auto m = Mapping::defaults();
    // A persisted Quit binding must be usable, fire once per press, and keep its buttons from the game.
    {
        Mapping quit;
        CHECK(from_json(R"({"shortcuts":{"Quit":{"keys":[{"key":"F9","modifiers":2}],"hold":"Options","button":"Menu"}}})", quit));
        const int action = shortcut_for_key(quit, kVK_F9, kModCtrl);
        CHECK(action >= 0);
        if (action >= 0) {
            Mapping round;
            CHECK(from_json(to_json(quit), round) && round == quit);
            float raw[kPadCount]{}, game[kPadCount]{};
            ShortcutPoll poll;
            raw[kPadOptions] = raw[kPadMenu] = raw[kPadA] = 1;
            std::copy(std::begin(raw), std::end(raw), game);
            CHECK(poll.poll(round, raw, game) == std::vector<int>{action});
            CHECK(game[kPadOptions] == 0 && game[kPadMenu] == 0 && game[kPadA] == 1);
            CHECK(poll.poll(round, raw, game).empty());
            raw[kPadMenu] = 0;
            CHECK(poll.poll(round, raw, game).empty());
            raw[kPadMenu] = 1;
            CHECK(poll.poll(round, raw, game) == std::vector<int>{action});
        }
    }
    CHECK(shortcut_for_key(m, kVK_F6, 0) == kLoad1);
    CHECK(shortcut_for_key(m, kVK_F1, 0) == kSettings);
    CHECK(shortcut_for_key(m, kVK_Escape, 0) == kSettings);
    CHECK(shortcut_for_key(m, kVK_F1, kModShift) == kSave1);
    CHECK(shortcut_for_key(m, kVK_F10, 0) == kPhoto);
    for (int a = 0; a < kShortcutCount; ++a) {
        CHECK(*shortcut_info(a).id && *shortcut_info(a).name && *shortcut_info(a).group);
        CHECK(!shortcut_conflict(m, a));
        for (int b = a + 1; b < kShortcutCount; ++b) CHECK(std::string(shortcut_info(a).id) != shortcut_info(b).id);
    }
    for (int a = kPiP; a < kShortcutCount; ++a) {
        if (a == kMark) continue;  // the editor's Mark a spot: F9 (below)
        CHECK(m.shortcuts[a].keys[0].code == kNoKey);
        CHECK(m.shortcuts[a].keys[1].code == kNoKey);
        CHECK(!m.shortcuts[a].hold && !m.shortcuts[a].button);
    }
    CHECK(m.shortcuts[kSettings].button==kPadHome && !m.shortcuts[kSettings].hold);
    CHECK(!reserved_key(kVK_Escape));
    // Settings: Esc first, F1 as the alternate, Home on a controller.
    CHECK(m.shortcuts[kSettings].keys[0] == ShortcutKey{kVK_Escape} && m.shortcuts[kSettings].keys[1] == ShortcutKey{kVK_F1});
    CHECK(shortcut_for_key(m, kVK_Escape, 0) == kSettings && settings_reachable(m, false));
    {
        // Files written before Esc opened Settings: only the untouched default moves to Esc + F1.
        auto legacy = [](std::array<ShortcutKey, 2> keys, int escGameInput = -1) {
            Mapping old = Mapping::defaults();
            old.shortcuts[kSettings].keys = keys;
            if (escGameInput >= 0) old.keys[escGameInput][1] = kVK_Escape;
            std::string text = to_json(old);
            const std::string now = "\"shortcuts_version\": " + std::to_string(kShortcutsVersion);
            const size_t at = text.find(now);
            CHECK(at != std::string::npos);
            return std::pair{text.replace(at, now.size(), "\"shortcuts_version\": 2"), old};
        };
        const auto defaults = shortcut_defaults()[kSettings].keys;
        Mapping loaded;
        for (auto keys : {std::array<ShortcutKey, 2>{{{kVK_F1}, {}}}, std::array<ShortcutKey, 2>{{{kVK_F1}, {kVK_ANSI_Comma, kModSuper}}}}) {
            auto [text, old] = legacy(keys);
            CHECK(from_json(text, loaded) && loaded.shortcuts[kSettings].keys == defaults);
            CHECK(loaded.shortcuts[kSettings].button == kPadHome);
            loaded.shortcuts[kSettings].keys = old.shortcuts[kSettings].keys; CHECK(loaded == old); // nothing else changes
        }
        // Saved custom bindings are kept, as is F1 when a game input already uses Esc.
        for (auto keys : {std::array<ShortcutKey, 2>{{{kVK_F9}, {kVK_F1}}}, std::array<ShortcutKey, 2>{{{kVK_F1}, {kVK_F8, kModAlt}}},
                          std::array<ShortcutKey, 2>{{{}, {kVK_F1}}}, std::array<ShortcutKey, 2>{{{kVK_F1, kModCtrl}, {}}}}) {
            auto [text, old] = legacy(keys);
            CHECK(from_json(text, loaded) && loaded == old);
        }
        auto [text, old] = legacy({{{kVK_F1}, {}}}, kB);
        CHECK(from_json(text, loaded) && loaded == old && loaded.shortcuts[kSettings].keys[0] == ShortcutKey{kVK_F1});
        // A current file is never migrated: a player who removed Esc keeps F1 alone.
        Mapping f1Only = Mapping::defaults(); f1Only.shortcuts[kSettings].keys = {{{kVK_F1}, {}}};
        CHECK(to_json(f1Only).find("\"shortcuts_version\": 3") != std::string::npos);
        CHECK(from_json(to_json(f1Only), loaded) && loaded == f1Only);
        // A file without shortcuts gets the current defaults.
        CHECK(from_json(R"({"keyboard":{"A":["K"]}})", loaded) && loaded.shortcuts[kSettings].keys == defaults);
    }
    for (int p=kPadCapture;p<kPadCount;++p) {
        CHECK(*pad_id(p) && *pad_label(p) && *pad_short_label(p));
        m.pad[kZR]=p; Mapping round; CHECK(from_json(to_json(m),round)); CHECK(round==m);
        float raw[kPadCount]{};raw[p]=1;CHECK(controller_state(m,raw).buttons&input::kZR);
    }
    {
        // A file from before True 60 was retired: its "True60" row (key 7) is ignored without a
        // warning, the other shortcuts load, and key 7 is no shortcut any more.
        std::string warn;
        Mapping old;
        CHECK(from_json(R"({"shortcuts_version":3,"shortcuts":{"True60":{"keys":[{"key":"7","modifiers":0}],"hold":"","button":""},)"
                        R"("FXAA":{"keys":[{"key":"F8","modifiers":4}],"hold":"","button":""}}})", old, &warn));
        CHECK(warn.empty());
        CHECK(old.shortcuts[kFXAA].keys[0] == (ShortcutKey{kVK_F8, kModAlt}));
        CHECK(shortcut_for_key(old, kVK_ANSI_7, 0) == -1);
        CHECK(to_json(old).find("True60") == std::string::npos);
        CHECK(shortcut_for_key(Mapping::defaults(), kVK_ANSI_7, 0) == -1);
    }
    m=Mapping::defaults();
    CHECK(from_json(R"({"shortcuts":{"Settings":{"keys":[{"key":"F9","modifiers":0}],"hold":"","button":""}}})",m));
    CHECK(m.shortcuts[kSettings].keys[0].code==kVK_F9 && m.shortcuts[kSettings].button==kPadHome);
    m.shortcuts[kSettings].button=0;
    Mapping round;CHECK(from_json(to_json(m),round));CHECK(!round.shortcuts[kSettings].button);
    m=Mapping::defaults();
    m.shortcuts[kPhoto].keys[1] = {kVK_ANSI_K, kModCtrl};
    CHECK(!shortcut_conflict(m, kPhoto)); // a Ctrl/Alt/Cmd shortcut takes its key press before the game
    m.shortcuts[kPhoto].keys[1] = {kVK_ANSI_K, kModShift};
    CHECK(shortcut_conflict(m, kPhoto) && has_conflict(m, kA)); // plain or Shift keys share the game's K
    m.shortcuts[kPhoto].keys[1] = {kVK_ANSI_K, 0};
    CHECK(shortcut_conflict(m, kPhoto));
    m.shortcuts[kPhoto].keys[1] = m.shortcuts[kSettings].keys[0];
    CHECK(shortcut_conflict(m, kPhoto) && shortcut_conflict(m, kSettings));
    m.shortcuts[kSettings] = {};
    CHECK(settings_reachable(m)); // immutable Home / Select fallback
    CHECK(!settings_reachable(m, false));
    m.shortcuts[kSettings].keys[1] = {kVK_F9, kModAlt};
    CHECK(settings_reachable(m, false));
    m.shortcuts[kPhoto].keys = {{{kVK_F9, kModShift | kModCtrl}, {kVK_F8, kModAlt}}};
    m.shortcuts[kPhoto].hold = kPadOptions; m.shortcuts[kPhoto].button = kPadDUp;
    CHECK(shortcut_for_key(m, kVK_F9, kModShift | kModCtrl) == kPhoto);
    CHECK(shortcut_for_key(m, kVK_F10, 0) == -1);
    Mapping out; CHECK(from_json(to_json(m), out)); CHECK(out == m);
    CHECK(from_json(R"({"keyboard":{"Screenshot":["F9","F8"]},"controller":{"Screenshot":"RightStickButton"}})", out));
    CHECK(out.shortcuts[kPhoto].keys[0].code == kVK_F9 && out.shortcuts[kPhoto].keys[1].code == kVK_F8);
    CHECK(out.pad[kScreenshot] == kPadR3);
    CHECK(from_json(R"({"keyboard":{"Screenshot":["Mouse4"]}})", out));
    CHECK(out.shortcuts[kPhoto].keys[0].code == kMouse4);
    CHECK(from_json(to_json(out), m)); CHECK(out == m);
    m = Mapping::defaults();
    m.shortcuts[kPhoto].hold = kPadOptions; m.shortcuts[kPhoto].button = kPadDUp;
    float raw[kPadCount]{}, game[kPadCount]{}; ShortcutPoll poll;
    raw[kPadOptions] = 1; std::copy(std::begin(raw), std::end(raw), game);
    CHECK(poll.poll(m, raw, game).empty()); CHECK(game[kPadOptions] == 1);
    raw[kPadDUp] = 1; raw[kPadA] = 1; std::copy(std::begin(raw), std::end(raw), game);
    CHECK(poll.poll(m, raw, game) == std::vector<int>{kPhoto});
    CHECK(game[kPadOptions] == 0 && game[kPadDUp] == 0 && game[kPadA] == 1);
    CHECK(poll.poll(m, raw, game).empty());
    raw[kPadDUp] = 0; std::copy(std::begin(raw), std::end(raw), game);
    CHECK(poll.poll(m, raw, game).empty()); CHECK(game[kPadOptions] == 1);
    raw[kPadDUp] = 1; CHECK(poll.poll(m, raw, game) == std::vector<int>{kPhoto});
    m.shortcuts[kMute].hold = kPadDUp; m.shortcuts[kMute].button = kPadOptions;
    CHECK(shortcut_conflict(m, kPhoto) && shortcut_conflict(m, kMute));
    {
        // #666 follow-up: Switch first-person aiming, unbound by default (no key, no button: nothing changes)
        const Mapping d = Mapping::defaults();
        CHECK(std::string(shortcut_info(kAimStick).id) == "AimStick" && kAimStick == kShowHud - 1);
        CHECK(d.shortcuts[kAimStick] == ShortcutBinding{});
        CHECK(shortcut_defaults()[kAimStick] == ShortcutBinding{});
        CHECK(to_json(d).find("\"AimStick\": {\"keys\": [{\"key\": null, \"modifiers\": 0}, {\"key\": null, "
                              "\"modifiers\": 0}], \"hold\": \"\", \"button\": \"\"}") != std::string::npos);
        // a file from before it: unbound, the rest as saved
        Mapping old = d; old.shortcuts[kMute].keys[0] = {kVK_ANSI_K};
        std::string text = to_json(old);
        const size_t at = text.find(",\n    \"AimStick\"");
        CHECK(at != std::string::npos);
        text.erase(at, text.find('}', text.find("\"button\"", at)) + 1 - at);
        CHECK(text.find("AimStick") == std::string::npos);
        Mapping back;
        CHECK(from_json(text, back) && back == old);
        // bound to L3 (the Wii U's left stick click keeps its own L3 binding: no conflict), a key and a combination:
        // the round trip keeps them
        Mapping a = d;
        CHECK(a.pad[kStickLClick] == kPadL3);
        a.shortcuts[kAimStick].button = kPadL3;
        a.shortcuts[kAimStick].keys = {ShortcutKey{kVK_F7}, ShortcutKey{kVK_ANSI_J, kModCtrl}};
        CHECK(!shortcut_conflict(a, kAimStick));
        CHECK(shortcut_for_key(a, kVK_F7, 0) == kAimStick && shortcut_for_key(a, kVK_ANSI_J, kModCtrl) == kAimStick);
        CHECK(shortcut_for_key(a, kVK_ANSI_J, 0) != kAimStick);
        CHECK(from_json(to_json(a), back) && back == a && back.shortcuts[kAimStick].button == kPadL3);
        Mapping combo = d;
        combo.shortcuts[kAimStick].hold = kPadLB; combo.shortcuts[kAimStick].button = kPadL3;
        CHECK(!shortcut_conflict(combo, kAimStick));
        CHECK(from_json(to_json(combo), back) && back == combo);
        // L3 alone: one activation per press, and the game does not get L3 while it is held
        float r[kPadCount]{}, g[kPadCount]{}; ShortcutPoll p;
        r[kPadL3] = 1; r[kPadA] = 1; std::copy(std::begin(r), std::end(r), g);
        CHECK(p.poll(a, r, g) == std::vector<int>{kAimStick});
        CHECK(g[kPadL3] == 0 && g[kPadA] == 1);
        std::copy(std::begin(r), std::end(r), g);
        CHECK(p.poll(a, r, g).empty() && g[kPadL3] == 0);  // held: no repeat
        r[kPadL3] = 0; std::copy(std::begin(r), std::end(r), g);
        CHECK(p.poll(a, r, g).empty());
        r[kPadL3] = 1; CHECK(p.poll(a, r, g) == std::vector<int>{kAimStick});
        // the hold-and-press combination: LB alone reaches the game, LB + L3 switches and takes both
        ShortcutPoll pc; float rc[kPadCount]{}, gc[kPadCount]{};
        rc[kPadLB] = 1; std::copy(std::begin(rc), std::end(rc), gc);
        CHECK(pc.poll(combo, rc, gc).empty() && gc[kPadLB] == 1);
        rc[kPadL3] = 1; std::copy(std::begin(rc), std::end(rc), gc);
        CHECK(pc.poll(combo, rc, gc) == std::vector<int>{kAimStick} && gc[kPadLB] == 0 && gc[kPadL3] == 0);
        // a binding another shortcut has is a conflict, as for the others
        a.shortcuts[kMute].button = kPadL3;
        CHECK(shortcut_conflict(a, kAimStick) && shortcut_conflict(a, kMute));
    }
    {
        // the world editor's Mark a spot (editor/marks.h): F9, last, no controller button, no conflict with any default
        const Mapping d = Mapping::defaults();
        CHECK(std::string(shortcut_info(kMark).id) == "Mark" && kMark == kShortcutCount - 1);
        CHECK(d.shortcuts[kMark].keys[0].code == kVK_F9 && d.shortcuts[kMark].keys[0].mods == 0 && d.shortcuts[kMark].keys[1].code == kNoKey);
        CHECK(!d.shortcuts[kMark].hold && !d.shortcuts[kMark].button && !shortcut_conflict(d, kMark));
        CHECK(shortcut_for_key(d, kVK_F9, 0) == kMark && shortcut_for_key(d, kVK_F9, kModShift) == -1);
    }
    {
        // #453: Show HUD, unbound by default. The right-stick click the request suggested is not free (the game's R3
        // toggles first person, and a shortcut's button doesn't reach the game while held); D-pad down is (the game
        // doesn't use it while Link plays): bound there it keeps the game's own binding, no conflict
        const Mapping d = Mapping::defaults();
        CHECK(std::string(shortcut_info(kShowHud).id) == "ShowHud" && kShowHud == kMark - 1);
        CHECK(d.shortcuts[kShowHud] == ShortcutBinding{} && shortcut_defaults()[kShowHud] == ShortcutBinding{});
        CHECK(free_in_play(kDDown) && d.pad[kDDown] == kPadDDown);
        for (int other = 0; other < kShortcutCount; ++other) CHECK(d.shortcuts[other].button != kPadDDown && d.shortcuts[other].hold != kPadDDown);
        Mapping a = d;
        a.shortcuts[kShowHud].button = kPadDDown;
        CHECK(!shortcut_conflict(a, kShowHud));
        Mapping back;
        CHECK(from_json(to_json(a), back) && back == a && back.shortcuts[kShowHud].button == kPadDDown);
        float r[kPadCount]{}, g[kPadCount]{}; ShortcutPoll p;
        r[kPadDDown] = 1; std::copy(std::begin(r), std::end(r), g);
        CHECK(p.poll(a, r, g) == std::vector<int>{kShowHud} && g[kPadDDown] == 0);
        std::copy(std::begin(r), std::end(r), g);
        CHECK(p.poll(a, r, g).empty());  // held: once per press
    }
}

// Settings sizes by screen (mobile_ui.h): phones a compact layout, tablets and handhelds as before unless they lack
// room (#1099), desktop as before
static void test_screen_layouts() {
    struct Screen { const char* name; float w, h, dpi; bool phone; };
    const Screen screens[] = {
        {"OnePlus 8 Pro 6.78\" at 1080p", 2400, 1080, 388, true},
        {"OnePlus 8 Pro portrait", 1080, 2400, 388, true},
        {"OnePlus 8 Pro at 1440p", 3168, 1440, 513, true},
        {"Galaxy S25 6.2\"", 2340, 1080, 416, true},
        {"Galaxy S25 portrait", 1080, 2340, 416, true},
        {"Pixel 2 XL 18:9 6\"", 2880, 1440, 538, true},
        {"Retroid Pocket 5 5.5\" 16:9", 1920, 1080, 401, false},
        {"AYN Thor / Odin 2 6\" 16:9", 1920, 1080, 367, false},
        {"Odin 2 Portal 7\" 16:9", 1920, 1080, 315, false},
        {"Retroid Pocket Mini 3.9\" 4:3-ish", 1240, 1080, 420, false},
        {"Anbernic RG DDS 1200x720 (#1099)", 1200, 720, 320.8f, false},
        {"tablet 11\" 16:10", 2560, 1600, 274, false},
        {"foldable inner 7.6\"", 2208, 1768, 373, false},
        {"a long tablet 10\" 21:9 (too large for a phone)", 2560, 1080, 278, false},
    };
    for (const Screen& s : screens) {
        const mobile_ui::Layout a = mobile_ui::layout(s.dpi, s.dpi / 160, mobile_ui::kAutomatic, s.w, s.h);
        CHECK(a.phone == s.phone);
        const float classic = mobile_ui::scale(s.dpi, s.dpi / 160, 0);  // today's size
        if (s.phone) {
            // smaller text than before (2.2 mm instead of 2.8), controls still 48 dp = 7.6 mm to tap
            CHECK(std::fabs(a.control_mm(s.dpi) - 7.62f) < 0.01f);
            CHECK(std::fabs(a.text_mm(s.dpi) - 2.20f) < 0.02f);
            CHECK(a.scale < classic * 0.81f);
            // the player's choice decides: Small < Automatic < Medium < Large, every control at least 7 mm
            const float mm[] = {0, 7, 8, 9};
            float last = 0;
            for (int p : {1, 0, 2, 3}) {
                const mobile_ui::Layout l = mobile_ui::layout(s.dpi, s.dpi / 160, p, s.w, s.h);
                CHECK(l.phone && l.scale > last && l.control_mm(s.dpi) >= 7.0f - 0.01f);
                if (p) CHECK(std::fabs(l.control_mm(s.dpi) - mm[p]) < 0.01f);
                last = l.scale;
            }
        } else {
            // tablets and handhelds: today's padding; a chosen UI size is the same whatever the screen
            for (int p = 1; p < mobile_ui::kPresetCount; ++p) {
                const mobile_ui::Layout l = mobile_ui::layout(s.dpi, s.dpi / 160, p, s.w, s.h);
                CHECK(!l.phone && l.pad_y == 16 && l.scale == mobile_ui::scale(s.dpi, s.dpi / 160, p));
            }
            // Automatic: 8 mm where that leaves 800 x 450 layout pixels; smaller where it doesn't (#1099), until
            // they fit or the controls are 5.5 mm (Extra small)
            const float lo = std::min(s.w, s.h), hi = std::max(s.w, s.h);
            CHECK(!a.phone && a.pad_y == 16);
            if (hi / classic >= mobile_ui::kRoomLong && lo / classic >= mobile_ui::kRoomShort)
                CHECK(std::fabs(a.control_mm(s.dpi) - 8.0f) < 0.01f);
            else
                CHECK(a.scale < classic && a.control_mm(s.dpi) >= mobile_ui::kExtraSmallMm - 0.01f &&
                      (std::fabs(a.control_mm(s.dpi) - mobile_ui::kExtraSmallMm) < 0.01f ||
                       (hi / a.scale >= mobile_ui::kRoomLong - 0.5f && lo / a.scale >= mobile_ui::kRoomShort - 0.5f)));
        }
        std::printf("  %-48s %s: scale %.2f (was %.2f), control %.1f mm, text %.1f mm, %4.0fx%-4.0f layout px\n", s.name,
                    a.phone ? "phone   " : "handheld", a.scale, classic, a.control_mm(s.dpi), a.text_mm(s.dpi), s.w / a.scale, s.h / a.scale);
    }
    // an unknown screen shape keeps the tablet layout
    CHECK(!mobile_ui::layout(400, 2.5f, 0).phone);
    // desktop: unchanged (backing scale, larger on tall windows)
    CHECK(mobile_ui::desktop_scale(1, 752) == 1.0f && mobile_ui::desktop_scale(2, 1504) == 2.0f);
    CHECK(std::fabs(mobile_ui::desktop_scale(1, 2160) - 2160 / 820.0f) < 1e-5f);
}


// ---- P6: virtual inputs, per-controller bindings, the move / take-off rule, L and d-pad down in play

static void test_virtual_actions() {
    Mapping m = Mapping::defaults();
    CHECK(is_virtual(kJump) && is_virtual(kMoonJump) && !is_virtual(kL) && !is_virtual(kScreenshot));
    CHECK(action_bit(kJump) == 0 && action_bit(kMoonJump) == 0);
    CHECK(action_virtual(kJump) == input::kVirtJump && action_virtual(kMoonJump) == input::kVirtMoonJump);
    CHECK(action_from_id("Jump") == kJump && action_from_id("MoonJump") == kMoonJump);
    // Q and L1 press the Wii U's L and both virtual inputs; the virtual ones never set a game button
    auto k = press(m, {kVK_ANSI_Q});
    CHECK(k.buttons == input::kL && k.virt == (input::kVirtJump | input::kVirtMoonJump));
    float v[kPadCount] = {};
    v[kPadLB] = 1;
    auto c = controller_state(m, v);
    CHECK(c.buttons == input::kL && c.virt == (input::kVirtJump | input::kVirtMoonJump));
    // a virtual action alone on a face button: the game gets nothing from that button
    CHECK(bind_virtual(m, kJump, kPadR3, Displace::kTakeOff));
    v[kPadLB] = 0; v[kPadR3] = 1;
    c = controller_state(m, v);
    CHECK(c.buttons == 0 && c.virt == input::kVirtJump);
    // combine: buttons and virtual bits add up, sticks follow the furthest
    input::PadState a, b;
    a.buttons = input::kA; a.lx = .2f; b.virt = input::kVirtJump; b.lx = -.9f; b.ry = .5f;
    auto s = combine(a, b);
    CHECK(s.buttons == input::kA && s.virt == input::kVirtJump && s.lx == -.9f && s.ry == .5f);
}

// issue #626: the slow walk, a third virtual action that scales the left stick while held
static void test_stick_readout() {
    // issue #854: a receiver that delivers 0.91 up: the preview says so, and the length after the 15% dead zone
    Mapping m = Mapping::defaults();
    float v[kPadCount] = {};
    CHECK(stick_readout(v, false, 0, 0).empty());  // at rest: nothing
    v[kPadLSUp] = 0.9072f;
    v[kPadLSRight] = 0.01f;  // drift below 0.02: left out
    input::PadState s = controller_state(m, v);
    CHECK(std::fabs(s.ly - 0.8908f) < 1e-3f);
    CHECK(stick_readout(v, false, s.lx, s.ly) == "\u21910.91 \u00B7 0.89");
    v[kPadLSRight] = 0.42f;  // two directions: both raw, then the length
    s = controller_state(m, v);
    CHECK(stick_readout(v, false, s.lx, s.ly).rfind("\u21910.91 \u21920.42 \u00B7 ", 0) == 0);
    CHECK(stick_readout(v, true, 0, 0).empty());  // the right stick rests
    // with Left stick range 112% the same stick reaches full
    m.left_range = 1.12f;
    v[kPadLSRight] = 0;
    s = controller_state(m, v);
    CHECK(stick_readout(v, false, s.lx, s.ly) == "\u21910.91 \u00B7 1.00");
}

static void test_slow_walk() {
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-5f; };
    Mapping m = Mapping::defaults();
    CHECK(is_virtual(kSlowWalk) && !is_jump(kSlowWalk) && is_jump(kJump) && is_jump(kMoonJump));
    CHECK(action_bit(kSlowWalk) == 0 && action_virtual(kSlowWalk) == input::kVirtSlowWalk);
    CHECK(action_from_id("SlowWalk") == kSlowWalk && std::string(action_label(kSlowWalk)) == "Slow walk (hold)");
    // unbound by default: Left Shift, the usual walk key, is the keyboard's ZL
    CHECK(m.keys[kZL][0] == kVK_Shift);
    CHECK(m.keys[kSlowWalk][0] == kNoKey && m.keys[kSlowWalk][1] == kNoKey && m.pad[kSlowWalk] == kPadNone);
    CHECK(m.slow_walk_share == kDefaultSlowWalk && kDefaultSlowWalk == 0.3f);
    // bound to G: a full-tilt keyboard diagonal ends at the share (0.3 of length 1), direction kept
    m.keys[kSlowWalk] = {kVK_ANSI_G, kNoKey};
    CHECK(!has_conflict(m, kSlowWalk) && conflict_count(m) == 0);
    auto k = press(m, {kVK_ANSI_W, kVK_ANSI_D, kVK_ANSI_G});
    CHECK(k.buttons == 0 && k.virt == input::kVirtSlowWalk);
    apply_slow_walk(k, m.slow_walk_share);
    CHECK(near(std::sqrt(k.lx * k.lx + k.ly * k.ly), 0.3f) && near(k.lx, k.ly));
    k = press(m, {kVK_ANSI_W});
    apply_slow_walk(k, m.slow_walk_share);  // not held: unchanged
    CHECK(k.ly == 1 && k.lx == 0);
    // a controller at full tilt, after its dead zone and range: the share too
    m.pad[kSlowWalk] = kPadRB;  // (R1 is the Wii U's R: a conflict, but it still works)
    m.left_range = 1.5f;
    float v[kPadCount] = {};
    v[kPadLSLeft] = 1.0f;
    v[kPadRB] = 1.0f;
    auto c = controller_state(m, v);
    CHECK(c.virt == input::kVirtSlowWalk && c.lx == -1.0f);
    apply_slow_walk(c, m.slow_walk_share);
    CHECK(near(c.lx, -0.3f) && c.ly == 0);
    // a half tilt walks at the share of that; the right stick is never touched
    v[kPadLSLeft] = 0.5f;
    v[kPadRSUp] = 1.0f;
    m.left_range = 1.0f;
    m.deadzone = 0;
    c = controller_state(m, v);
    apply_slow_walk(c, 0.5f);
    CHECK(near(c.lx, -0.25f) && c.ry == 1.0f);
    // the share is clamped to 10..90 %
    input::PadState s;
    s.virt = input::kVirtSlowWalk; s.lx = 1;
    apply_slow_walk(s, 0.01f);
    CHECK(near(s.lx, kMinSlowWalk));
    s.lx = 1; apply_slow_walk(s, 2.0f);
    CHECK(near(s.lx, kMaxSlowWalk));
    // its bit rides with keyboard and controllers like the jumps (combine), never a game button
    input::PadState a, b;
    a.lx = 1; b.virt = input::kVirtSlowWalk;
    auto both = combine(a, b);
    apply_slow_walk(both, 0.3f);
    CHECK(near(both.lx, 0.3f) && both.buttons == 0);
    // it shares no input with the jumps (holding it would also jump) but may share L or d-pad down
    Mapping j = Mapping::defaults();
    j.keys[kSlowWalk] = {kVK_ANSI_Q, kNoKey};
    CHECK(has_conflict(j, kSlowWalk));
    j.keys[kJump] = j.keys[kMoonJump] = {kVK_ANSI_G, kNoKey};
    CHECK(!has_conflict(j, kSlowWalk));  // alone with the Wii U's L on Q
    j.pad[kSlowWalk] = kPadDDown;
    CHECK(!has_conflict(j, kSlowWalk));
    // in play a held slow walk on L's input keeps L back (it acts whenever held), as a jump does
    CHECK(play_buttons(j, input::kL, true, input::kVirtSlowWalk) == 0);
    CHECK(play_buttons(j, input::kL, false, input::kVirtSlowWalk) == input::kL);
    // moving Jump off L1 does not take the slow walk along (only the moon jump follows the jump)
    Mapping f = Mapping::defaults();
    f.pad[kSlowWalk] = kPadLB;
    CHECK(bind_virtual(f, kJump, kPadR3, Displace::kTakeOff));
    CHECK(f.pad[kSlowWalk] == kPadLB);
    // a slow walk on a face button leaves the prompt look alone (it reads only A, B, X, Y)
    Mapping p = Mapping::defaults(), q = p;
    q.pad[kSlowWalk] = kPadA;  // shared with the Wii U's B: a conflict the page shows, not a new look
    for (PadFamily fam : {PadFamily::kUnknown, PadFamily::kXbox, PadFamily::kPlayStation, PadFamily::kNintendo})
        CHECK(prompt_style(q, fam) == prompt_style(p, fam));
    CHECK(hud_spots(q) == hud_spots(p) && face_layout(q) == face_layout(p));
    // JSON: the share only when not the default; older files keep 30 %; out of range is clamped
    std::string err;
    Mapping r, w = Mapping::defaults();
    std::string text = to_json(w);
    CHECK(text.find("slow_walk_share") == std::string::npos);
    CHECK(text.find("\"SlowWalk\": []") != std::string::npos && text.find("\"SlowWalk\": null") != std::string::npos);
    w.slow_walk_share = 0.45f;
    w.keys[kSlowWalk] = {kVK_ANSI_G, kNoKey};
    w.pad[kSlowWalk] = kPadR3;
    text = to_json(w);
    CHECK(text.find("\"slow_walk_share\": 0.45") != std::string::npos);
    CHECK(from_json(text, r, &err) && err.empty() && r == w);
    CHECK(from_json(R"({"version":2,"options":{"format":2}})", r, &err) && r.slow_walk_share == kDefaultSlowWalk);
    CHECK(r.keys[kSlowWalk][0] == kNoKey && r.pad[kSlowWalk] == kPadNone);
    CHECK(from_json(R"({"version":2,"options":{"format":2,"slow_walk_share":5}})", r, &err) && r.slow_walk_share == kMaxSlowWalk);
    CHECK(from_json(R"({"version":2,"options":{"format":2,"slow_walk_share":0}})", r, &err) && r.slow_walk_share == kMinSlowWalk);
    // format 1: Jump and the moon jump take L's inputs; the slow walk stays unbound
    CHECK(from_json(R"({"keyboard":{"L":["R"]}})", r, &err));
    CHECK(r.keys[kJump][0] == r.keys[kL][0] && r.keys[kSlowWalk][0] == kNoKey && r.pad[kSlowWalk] == kPadNone);
    // a GameCube preset saved before the slow walk (one action less in "previous") still restores
    Mapping g = Mapping::defaults();
    apply_gamecube(g);
    std::string saved = to_json(g);
    const std::string tail = ", \"" + std::string(pad_id(kPadNone)) + "\"]";
    // (three actions less: the slow walk and the two menu bindings of issue #858 came later)
    for (int i = 0; i < 3; i++) {
        const size_t at = saved.find(tail, saved.find("\"previous\""));
        CHECK(at != std::string::npos);
        saved.replace(at, tail.size(), "]");
    }
    CHECK(from_json(saved, r, &err) && r.preset.saved);
    CHECK(restore_pad_preset(r) && r.pad == Mapping::defaults().pad);
}

// issue #858: Menu confirm / Menu back, the menus' A and B on inputs of their own
static void test_menu_bindings() {
    const uint32_t A = input::kA, B = input::kB, X = input::kX, Y = input::kY;
    CHECK(is_menu(kMenuConfirm) && is_menu(kMenuBack) && !is_menu(kA) && !is_virtual(kMenuConfirm));
    CHECK(menu_target(kMenuConfirm) == kA && menu_target(kMenuBack) == kB);
    CHECK(action_bit(kMenuConfirm) == 0 && action_virtual(kMenuBack) == 0);
    CHECK(action_from_id("MenuConfirm") == kMenuConfirm && action_from_id("MenuBack") == kMenuBack);
    CHECK(std::string(action_label(kMenuConfirm)) == "Menu confirm" && std::string(action_label(kMenuBack)) == "Menu back");
    // defaults: unbound, and every input gives the menus exactly what it gives play (no change)
    const Mapping d = Mapping::defaults();
    CHECK(d.pad[kMenuConfirm] == kPadNone && d.pad[kMenuBack] == kPadNone);
    CHECK(d.keys[kMenuConfirm][0] == kNoKey && d.keys[kMenuBack][1] == kNoKey);
    CHECK(conflict_count(d) == 0);
    for (int p = 1; p < kPadCount; p++) {
        float v[kPadCount] = {};
        v[p] = 1;
        const auto s = controller_state(d, v);
        CHECK(s.menu_on == 0 && s.menu_off == 0 && menu_buttons(s) == s.buttons);
    }
    for (int k = 0; k < 256; k++) {
        const auto s = press(d, {k});
        CHECK(s.menu_on == 0 && s.menu_off == 0);
    }
    // the issue's set-up on an Xbox pad by position (south = Wii U B, east = A, west = Y, north = X): the sword
    // (B) on north instead, X on south; menus confirm on south and go back on east
    Mapping m = d;
    m.pad[kB] = kPadY;   // north: the sword in play
    m.pad[kX] = kPadA;   // south: an item in play
    m.pad[kMenuConfirm] = kPadA;
    m.pad[kMenuBack] = kPadB;
    CHECK(!has_conflict(m, kMenuConfirm) && !has_conflict(m, kMenuBack) && conflict_count(m) == 0);
    auto pad = [&](const Mapping& mm, std::initializer_list<int> held) {
        float v[kPadCount] = {};
        for (int p : held) v[p] = 1;
        return controller_state(mm, v);
    };
    auto south = pad(m, {kPadA}), east = pad(m, {kPadB}), north = pad(m, {kPadY});
    CHECK(south.buttons == X && menu_buttons(south) == A);   // play: the item; menus: confirm only
    CHECK(east.buttons == A && menu_buttons(east) == B);     // play: A (action); menus: back
    CHECK(north.buttons == B && menu_buttons(north) == X);   // play: the sword; menus: X, moved off south (item menu)
    {
        const auto v = menu_view(m.pad);
        CHECK(v[kA] == kPadA && v[kB] == kPadB && v[kX] == kPadY && v[kY] == kPadX);
        CHECK(v[kMenuConfirm] == kPadNone && v[kMenuBack] == kPadNone);
        for (int a = kL; a < kScreenshot; a++) CHECK(v[a] == m.pad[a]);  // the rest unchanged
        CHECK(menu_view(d.pad) == ([&] { auto x = d.pad; return x; })());  // no menu bindings: unchanged
    }
    CHECK(menu_buttons(pad(m, {kPadX})) == Y);               // west stays Y in both
    CHECK(menu_buttons(pad(m, {kPadA, kPadB})) == (A | B));
    // a confirm on a button no game action uses: only the menus read it
    Mapping p = d;
    p.pad[kMenuConfirm] = kPadRightPaddle1;
    auto paddle = pad(p, {kPadRightPaddle1});
    CHECK(paddle.buttons == 0 && menu_buttons(paddle) == A);
    CHECK(menu_buttons(pad(p, {kPadB})) == 0 && pad(p, {kPadB}).buttons == A);  // A's own input: play only
    CHECK(menu_buttons(pad(p, {kPadA})) == B);  // Menu back unbound: B's input still goes back
    // keyboard: the same per key; an unbound key slot leaves A's keys confirming
    Mapping k = d;
    k.keys[kMenuConfirm] = {kVK_ANSI_I, kNoKey};  // I: the Wii U's Y in play
    auto i = press(k, {kVK_ANSI_I});
    CHECK(i.buttons == Y && menu_buttons(i) == A);
    auto kk = press(k, {kVK_ANSI_K});
    CHECK(kk.buttons == A && menu_buttons(kk) == Y);  // A's freed key carries Y (moved off I) in menus
    CHECK(menu_key_view(k)[kY][0] == kVK_ANSI_K && menu_key_view(k)[kA][0] == kVK_ANSI_I);
    CHECK(menu_buttons(press(k, {kVK_ANSI_J})) == B);
    // the keyboard's binding does not change a controller's (and the other way round)
    CHECK(menu_buttons(pad(k, {kPadB})) == A && menu_buttons(press(m, {kVK_ANSI_K})) == A);
    // combine / merge_buttons: each device's own menu buttons add up
    {
        const auto both = combine(south, pad(d, {kPadY}));  // a second pad (default) holds its X (north)
        CHECK(both.buttons == X && menu_buttons(both) == (A | X));
        input::PadState s = pad(m, {kPadA});
        merge_buttons(s, press(d, {kVK_ANSI_L}));  // the keyboard's X
        CHECK(s.buttons == X && menu_buttons(s) == (A | X));
        input::PadState t = press(d, {kVK_ANSI_K});
        merge_buttons(t, east);
        CHECK(t.buttons == A && menu_buttons(t) == (A | B));
    }
    // Start as a modifier (GameCube chords) holds the menu buttons back alike
    {
        Mapping g = d;
        g.pad[kMenuConfirm] = kPadMenu;
        g.pad[kHome] = kPadStartRight;
        StartGate gate;
        float v[kPadCount] = {};
        v[kPadMenu] = 1;
        auto s = gate.read(g, v, 1.0);
        CHECK(s.buttons == 0 && menu_buttons(s) == 0);  // held: a modifier
        v[kPadMenu] = 0;
        s = gate.read(g, v, 1.05);
        CHECK(s.buttons == input::kPlus && menu_buttons(s) == A);  // the tap: Plus in play, confirm in menus
    }
    // MenuGate: menus read the menu buttons, play the buttons
    {
        MenuGate g;
        CHECK(g.apply(south, false) == A);
        // the message closes with south still held: play does not get its item until it is let go
        CHECK(g.apply(south, true) == 0);
        CHECK(g.apply(south, true) == 0);
        input::PadState none;
        CHECK(g.apply(none, true) == 0);
        CHECK(g.apply(south, true) == X);  // pressed again: the item
        // an item held when a menu opens does not confirm in it until let go
        CHECK(g.apply(south, false) == 0);
        CHECK(g.apply(none, false) == 0 && g.apply(south, false) == A);
        // a button the bindings do not change is never held back
        MenuGate h;
        auto west = pad(m, {kPadX});
        CHECK(h.apply(west, true) == Y && h.apply(west, false) == Y && h.apply(west, true) == Y);
        // defaults: nothing held back at any change
        MenuGate z;
        auto a = pad(d, {kPadB});
        CHECK(z.apply(a, false) == A && z.apply(a, true) == A && z.apply(a, false) == A);
        // a fresh press on the very poll of a change counts when the bindings do not move it
        MenuGate f;
        CHECK(f.apply(none, false) == 0 && f.apply(a, true) == A);
    }
    // the overlay's confirm / back / X / Y inputs
    CHECK(menu_faces(d.pad) == (std::array<int, 4>{kPadB, kPadA, kPadY, kPadX}));
    CHECK(menu_faces(m.pad) == (std::array<int, 4>{kPadA, kPadB, kPadY, kPadX}));  // X's south moves to the freed north
    {
        // only confirm bound, on B's input (south by position): back takes A's input (east), the two swap
        Mapping o = d;
        o.pad[kMenuConfirm] = kPadA;
        CHECK(menu_pads(o.pad) == (std::array<int, 2>{kPadA, kPadB}));
        CHECK(menu_faces(o.pad) == (std::array<int, 4>{kPadA, kPadB, kPadY, kPadX}));
        CHECK(menu_buttons(pad(o, {kPadA})) == A && menu_buttons(pad(o, {kPadB})) == B);
        CHECK(pad(o, {kPadA}).buttons == B && pad(o, {kPadB}).buttons == A);  // play unchanged
        Mapping ob = d;  // the same from the other side: back on A's input
        ob.pad[kMenuBack] = kPadB;
        CHECK(menu_pads(ob.pad) == (std::array<int, 2>{kPadA, kPadB}));
        CHECK(menu_buttons(pad(ob, {kPadA})) == A && menu_buttons(pad(ob, {kPadB})) == B);
        // keyboard: confirm on J (B's key) gives back K and Space (A's keys)
        Mapping ok = d;
        ok.keys[kMenuConfirm] = {kVK_ANSI_J, kNoKey};
        CHECK(menu_keys(ok)[1] == ok.keys[kA]);
        CHECK(menu_buttons(press(ok, {kVK_ANSI_J})) == A && menu_buttons(press(ok, {kVK_Space})) == B);
        CHECK(menu_buttons(press(ok, {kVK_ANSI_K})) == B && press(ok, {kVK_ANSI_K}).buttons == A);
        // confirm elsewhere: no swap, back stays B's
        CHECK(menu_pads(p.pad) == (std::array<int, 2>{kPadRightPaddle1, kPadNone}));
        Mapping q = d;
        q.pad[kMenuConfirm] = kPadY;  // confirm on north, X's input: X moves to the freed east (A's input)
        CHECK(menu_faces(q.pad) == (std::array<int, 4>{kPadY, kPadA, kPadB, kPadX}));
        Mapping n;
        n.pad.fill(kPadNone);
        CHECK(menu_faces(n.pad) == (std::array<int, 4>{kPadB, kPadA, kPadY, kPadX}));  // unbound: by position
    }
    // conflicts: a menu binding shares with play's buttons, not with the other menu binding or the screenshot
    {
        Mapping c = d;
        c.pad[kMenuConfirm] = c.pad[kMenuBack] = kPadRB;
        CHECK(has_conflict(c, kMenuConfirm) && has_conflict(c, kMenuBack));
        c.pad[kMenuBack] = kPadNone;
        CHECK(!has_conflict(c, kMenuConfirm));
        c.keys[kMenuConfirm] = c.keys[kScreenshot];
        CHECK(has_conflict(c, kMenuConfirm));
        c.keys[kMenuConfirm] = {kVK_Return, kNoKey};  // Plus's key: fine (only the menus read it as confirm)
        CHECK(!has_conflict(c, kMenuConfirm));
    }
    // JSON: saved and read back; older files (no entries) keep them unbound; GameCube's preset clears them
    {
        std::string err;
        Mapping r, w = m;
        w.keys[kMenuBack] = {kVK_ANSI_G, kVK_Escape};
        const std::string text = to_json(w);
        CHECK(text.find("\"MenuConfirm\": \"" + std::string(pad_id(kPadA)) + "\"") != std::string::npos);
        CHECK(from_json(text, r, &err) && err.empty() && r == w);
        CHECK(from_json(R"({"version":2,"options":{"format":2}})", r, &err) && r.pad[kMenuConfirm] == kPadNone &&
              r.keys[kMenuBack][0] == kNoKey);
        Mapping g = w;
        apply_gamecube(g);
        CHECK(g.pad[kMenuConfirm] == kPadNone && g.pad[kMenuBack] == kPadNone);
        CHECK(restore_pad_preset(g) && g.pad == w.pad);
        // a GameCube preset saved before the menu bindings (two actions less) restores, menus unbound
        Mapping h = d;
        apply_gamecube(h);
        std::string saved = to_json(h);
        const std::string tail = ", \"" + std::string(pad_id(kPadNone)) + "\"]";
        for (int i = 0; i < 2; i++) {
            const size_t at = saved.find(tail, saved.find("\"previous\""));
            CHECK(at != std::string::npos);
            saved.replace(at, tail.size(), "]");
        }
        CHECK(from_json(saved, r, &err) && r.preset.saved && restore_pad_preset(r) && r.pad == d.pad);
        // a controller's own bindings carry them too
        Mapping pr = d;
        Mapping::Controller c;
        c.guid = "03000000de280000ff11000001000000";
        c.name = "Pad";
        c.pad = m.pad;
        pr.controllers.push_back(c);
        CHECK(from_json(to_json(pr), r, &err) && r.controllers.size() == 1 && r.controllers[0].pad[kMenuConfirm] == kPadA);
    }
    // the button pictures: in play the menu bindings change nothing; in menus (menu_prompt_view) the A picture is
    // Menu confirm's button
    {
        Mapping q = d;
        q.pad[kMenuConfirm] = kPadA;
        q.pad[kMenuBack] = kPadB;
        for (PadFamily fam : {PadFamily::kUnknown, PadFamily::kXbox, PadFamily::kPlayStation, PadFamily::kNintendo})
            CHECK(prompt_style(q, fam) == prompt_style(d, fam));
        const auto play = prompt_style(d, PadFamily::kXbox), menus = prompt_style(menu_prompt_view(q), PadFamily::kXbox);
        CHECK(play.buttons[0] == 1 && play.buttons[1] == 0);    // play: A is the right button, B the bottom one
        CHECK(menus.buttons[0] == 0 && menus.buttons[1] == 1);  // menus: A (confirm) bottom, B (back) right
        CHECK(prompt_style(menu_prompt_view(d), PadFamily::kXbox) == play);  // no menu bindings: the same
        Mapping kq = d;
        kq.keys[kMenuConfirm] = {kVK_ANSI_G, kNoKey};
        CHECK(prompt_key_label(menu_prompt_view(kq), kA) == "G" && prompt_key_label(kq, kA) == "K");
        // the hosts report the context; only a set with menu bindings rebuilds the prompts
        set_current(d, false);
        uint32_t g0 = generation();
        set_menu_context(true);
        CHECK(menu_context() && generation() == g0);
        set_menu_context(false);
        set_current(q, false);
        g0 = generation();
        set_menu_context(true);
        CHECK(generation() == g0 + 1);
        set_menu_context(true);
        CHECK(generation() == g0 + 1);  // no change: no rebuild
        set_menu_context(false);
        CHECK(generation() == g0 + 2 && !menu_context());
        set_current(Mapping::defaults(), false);
    }
}

static void test_play_buttons() {
    Mapping m = Mapping::defaults();
    const uint32_t J = input::kVirtJump, M = input::kVirtMoonJump;
    // issue #406: with nothing jumping (Jump anywhere and the moon jump off, the defaults) L turns the
    // GamePad page in play too, as on the Wii U
    CHECK(play_buttons(m, input::kL | input::kA, true, 0) == (input::kL | input::kA));
    // L1 / Q also jump (the default bindings): in play that input jumps only (option off), in menus it is L
    CHECK(play_buttons(m, input::kL | input::kA, true, J) == input::kA);
    CHECK(play_buttons(m, input::kL | input::kA, true, M) == input::kA);
    CHECK(play_buttons(m, input::kL | input::kA, false, J) == (input::kL | input::kA));
    m.l_turns_page = true;
    CHECK(play_buttons(m, input::kL, true, J) == input::kL);
    m.l_turns_page = false;
    {
        // Jump on another input than L: L and the jump held together both act
        Mapping o = Mapping::defaults();
        o.pad[kJump] = o.pad[kMoonJump] = kPadR3;
        o.keys[kJump] = o.keys[kMoonJump] = {kVK_ANSI_G, kNoKey};
        CHECK(play_buttons(o, input::kL, true, J) == input::kL);
        CHECK(play_buttons(o, input::kL, true, J | M) == input::kL);
        // a controller's own bindings that put Jump on L1 count
        Mapping c = o;
        Mapping::Controller pc;
        pc.pad = o.pad;
        pc.pad[kJump] = pc.pad[kL];
        c.controllers.push_back(pc);
        CHECK(play_buttons(c, input::kL, true, J) == 0);
        CHECK(play_buttons(c, input::kL, true, M) == input::kL);
    }
    // an item button moved to d-pad down: the item in play, d-pad down in menus
    CHECK(bind_virtual(m, kJump, m.pad[kY], Displace::kMoveToDDown));
    CHECK(m.pad[kY] == kPadDDown && m.pad[kDDown] == kPadDDown && !has_conflict(m, kY) && !has_conflict(m, kDDown));
    float v[kPadCount] = {};
    v[kPadDDown] = 1;
    const uint32_t both = controller_state(m, v).buttons;
    CHECK(both == (input::kY | input::kDown));
    CHECK(play_buttons(m, both, true, 0) == input::kY);
    CHECK(play_buttons(m, both, false, 0) == input::kDown);
    // d-pad down pressed on its own (another input of the same bindings is not shared): kept
    CHECK(play_buttons(m, input::kDown, true, 0) == input::kDown);
    // unrelated buttons held together are not filtered
    Mapping d = Mapping::defaults();
    CHECK(play_buttons(d, input::kDown | input::kY, true, J) == (input::kDown | input::kY));
}

static void test_displace_rules() {
    // Move (L1 first): the face button that was B moves to L1, which then no longer presses L
    Mapping m = Mapping::defaults();
    const int bottom = m.pad[kB];  // by position: the bottom face button is the Wii U's B
    CHECK(displaced_by(m, bottom) == std::vector<int>{kB});
    CHECK(displaced_by(m, kPadLB).empty());  // L (unused in play) does not count
    CHECK(move_target(m, kB) == kPadLB);
    CHECK(bind_virtual(m, kJump, bottom, Displace::kMove));
    CHECK(m.pad[kJump] == bottom && m.pad[kB] == kPadLB && m.pad[kL] == kPadNone);
    CHECK(!has_conflict(m, kB) && !has_conflict(m, kJump));
    // the moon jump, which sat on L1 with Jump, comes along (on one input the moon jump wins)
    CHECK(m.pad[kMoonJump] == bottom && !has_conflict(m, kMoonJump));
    // L1 is taken now: the next Move goes to d-pad down
    CHECK(move_target(m, kX) == kPadDDown);
    const int left = m.pad[kY];
    CHECK(bind_virtual(m, kMoonJump, left, Displace::kMove));
    CHECK(m.pad[kY] == kPadDDown && m.pad[kMoonJump] == left);
    // nowhere left to move to: Move and Move to L1 / d-pad down refuse and change nothing
    Mapping before = m;
    CHECK(move_target(m, kA) == kPadNone);
    CHECK(!bind_virtual(m, kJump, m.pad[kA], Displace::kMove));
    CHECK(!bind_virtual(m, kJump, m.pad[kA], Displace::kMoveToL1));
    CHECK(!bind_virtual(m, kJump, m.pad[kA], Displace::kMoveToDDown));
    CHECK(m == before);
    // Take off: the item button can't be pressed from the controller any more
    Mapping t = Mapping::defaults();
    const int top = t.pad[kX];
    CHECK(bind_virtual(t, kJump, top, Displace::kTakeOff));
    CHECK(t.pad[kX] == kPadNone && t.pad[kJump] == top && t.pad[kL] == kPadLB);
    float v[kPadCount] = {};
    v[top] = 1;
    CHECK(controller_state(t, v).buttons == 0 && controller_state(t, v).virt == input::kVirtJump);
    // Move to L1 for an item button: its item goes there (by its Wii U button), L leaves L1
    Mapping l = Mapping::defaults();
    CHECK(bind_virtual(l, kJump, l.pad[kR], Displace::kMoveToL1));
    CHECK(l.pad[kR] == kPadLB && l.pad[kL] == kPadNone && l.pad[kJump] == kPadRB);
    // a free input (L1 / unbound): bound at once, nothing displaced, whatever is chosen
    Mapping f = Mapping::defaults();
    CHECK(bind_virtual(f, kJump, kPadLB, Displace::kTakeOff) && f.pad[kL] == kPadLB);
    CHECK(bind_virtual(f, kJump, kPadMisc2, Displace::kMove) && f.pad[kJump] == kPadMisc2);
    // only virtual actions and real inputs
    CHECK(!bind_virtual(f, kA, kPadMisc3, Displace::kMove));
    CHECK(!bind_virtual(f, kJump, kPadNone, Displace::kMove));
    // a face button moved by hand is no preset any more
    Mapping a = Mapping::defaults();
    a.face_auto = true;
    CHECK(bind_virtual(a, kJump, a.pad[kA], Displace::kMove) && !a.face_auto);
}

// Jump anywhere / the moon jump on a face button: the game action there moves off the faces (L1,
// d-pad down, or off). The prompts must look exactly as they did before the remap: style, colours,
// letters and by-label placement, for any explicit choice.
// #584: Nintendo prompts: the letters printed on a pad with A right, B bottom, X top and Y left, each in
// its place there, in the chosen colours.
static void test_nintendo_prompts() {
    using A4 = std::array<int, 4>;
    constexpr A4 same = {0, 1, 2, 3}, swapped = {1, 0, 3, 2};
    const auto families = {PadFamily::kUnknown, PadFamily::kXbox, PadFamily::kPlayStation, PadFamily::kNintendo};
    Mapping m = Mapping::defaults();
    m.prompts = Mapping::Prompts::kNintendo;
    CHECK(std::string(prompts_label(m.prompts)) == "Nintendo");
    for (PadFamily f : families) {
        // by position: A (roll) on the right, B (sword) at the bottom, as the game draws them
        apply_face_layout(m, FaceLayout::kPosition);
        PromptStyle s = prompt_style(m, f);
        CHECK(s.face == FaceStyle::kXbox && s.active() && s.buttons == same && s.spots == same && !s.positions);
        CHECK(s.shoulders == ShoulderStyle::kOriginal && s.colours && !s.gamecube_colours && s.text_colours);
        // by label: a pad that names its inputs by the printed letters shows the same; on a pad known as a
        // Nintendo one the bottom button (printed B) is the Wii U's A, and the prompt says so
        apply_face_layout(m, FaceLayout::kLabels);
        s = prompt_style(m, f);
        const A4 want = f == PadFamily::kNintendo ? swapped : same;
        CHECK(s.face == FaceStyle::kXbox && s.buttons == want && s.spots == want && !s.positions);
        CHECK(s.shoulders == ShoulderStyle::kOriginal);
        CHECK(recovered_face_layout(m) == FaceLayout::kPosition);  // the Controls drawings: A right, B bottom
        // custom: the sword on the left button (printed Y), the Y item on the bottom one (printed B)
        apply_face_layout(m, FaceLayout::kPosition);
        std::swap(m.pad[kB], m.pad[kY]);
        s = prompt_style(m, f);
        CHECK(s.buttons == (A4{0, 3, 2, 1}) && s.spots == s.buttons);
        // any four faces: the letter and its place are those of the bound button's position
        A4 order = same;
        do {
            if (order == same) continue;  // by label, above
            for (int i = 0; i < 4; ++i) m.pad[kA + i] = kPadA + order[i];
            s = prompt_style(m, f);
            for (int i = 0; i < 4; ++i) CHECK(s.buttons[i] == (order[i] ^ 1) && s.spots[i] == hud_spots(m)[i]);
        } while (std::next_permutation(order.begin(), order.end()));
        // Jump anywhere on a face button leaves the look as it was
        for (FaceLayout l : {FaceLayout::kPosition, FaceLayout::kLabels}) {
            apply_face_layout(m, l);
            const PromptStyle before = prompt_style(m, f);
            Mapping j = m;
            j.pad[kJump] = j.pad[kX];
            j.pad[kX] = kPadLB;
            CHECK(prompt_style(j, f) == before);
        }
        // bindings that cannot describe four buttons: the game's own icons, the colour options dimmed
        apply_face_layout(m, FaceLayout::kPosition);
        Mapping bad = m;
        bad.pad[kX] = kPadLB;
        s = prompt_style(bad, f);
        CHECK(!s.active() && s.buttons == same && s.spots == same && !face_colours_apply(s) && !text_colours_apply(s));
        // the device in use does not matter: only Automatic follows it
        CHECK(prompt_style(m, f, InputDevice::kKeyboardMouse) == prompt_style(m, f));
    }
    // the colour choices: the palette and the words follow them, letters and places stay
    for (auto c : {Mapping::FaceColours::kOff, Mapping::FaceColours::kXbox, Mapping::FaceColours::kGameCube})
        for (bool text : {true, false}) {
            m.face_colours = c;
            m.prompt_text_colours = text;
            const PromptStyle s = prompt_style(m, PadFamily::kXbox);
            CHECK(s.buttons == same && s.spots == same);
            CHECK(s.colours == (c != Mapping::FaceColours::kOff) && s.gamecube_colours == (c == Mapping::FaceColours::kGameCube));
            CHECK(s.text_colours == text && face_colours_apply(s) && text_colours_apply(s) && !face_colours_shapes(m, s));
        }
    for (const char* note : {face_colours_note(), text_colours_note()})  // shown where the options are dimmed
        CHECK(std::string(note) == "Xbox, Nintendo and PlayStation looks only");
    // a fixed shoulder choice still wins
    m.shoulder_names = Mapping::ShoulderNames::kXbox;
    CHECK(prompt_style(m, PadFamily::kUnknown).shoulders == ShoulderStyle::kXbox);
    // controls.json
    m = Mapping::defaults();
    m.prompts = Mapping::Prompts::kNintendo;
    const std::string text = to_json(m);
    CHECK(text.find("\"button_prompts\": \"nintendo\"") != std::string::npos);
    Mapping r;
    std::string err;
    CHECK(from_json(text, r, &err) && err.empty() && r == m);
    // older files keep their look: every value saved before reads as it did
    for (auto [id, p] : {std::pair{"auto", Mapping::Prompts::kAuto}, std::pair{"original", Mapping::Prompts::kOriginal},
                         std::pair{"xbox", Mapping::Prompts::kXbox}, std::pair{"playstation", Mapping::Prompts::kPlayStation},
                         std::pair{"gamecube", Mapping::Prompts::kGameCube}, std::pair{"keyboard", Mapping::Prompts::kKeyboard}}) {
        CHECK(from_json(std::string("{\"options\": {\"button_prompts\": \"") + id + "\"}}", r, &err) && err.empty() && r.prompts == p);
    }
    CHECK(from_json("{\"options\": {}}", r, &err) && r.prompts == Mapping::Prompts::kAuto);
    // Automatic never picks it
    for (PadFamily f : families) {
        const PromptStyle s = prompt_style(Mapping::defaults(), f);
        CHECK(s.face == (f == PadFamily::kXbox ? FaceStyle::kXbox : f == PadFamily::kPlayStation ? FaceStyle::kPlayStation : FaceStyle::kOriginal));
    }
}

static void test_prompt_after_jump_remap() {
    for (auto layout : {FaceLayout::kPosition, FaceLayout::kLabels}) {
        Mapping base = Mapping::defaults();
        apply_face_layout(base, layout);
        base.prompts = Mapping::Prompts::kXbox;
        const PromptStyle expected = prompt_style(base, PadFamily::kXbox);
        CHECK(recovered_face_layout(base) == layout);
        for (int host = kPadA; host <= kPadY; ++host)
            for (auto how : {Displace::kMove, Displace::kMoveToL1, Displace::kMoveToDDown, Displace::kTakeOff}) {
                Mapping m = base;
                CHECK(bind_virtual(m, kJump, host, how));
                const PromptStyle got = prompt_style(m, PadFamily::kXbox);
                CHECK(got.face == expected.face && got.buttons == expected.buttons && got.spots == expected.spots &&
                      got.positions == expected.positions && got.colours == expected.colours &&
                      got.text_colours == expected.text_colours);
                m.face_colours = Mapping::FaceColours::kOff;
                CHECK(prompt_style(m, PadFamily::kXbox).colours == false);
                m.face_colours = Mapping::FaceColours::kXbox;
                m.prompts = Mapping::Prompts::kPlayStation;
                const PromptStyle ps = prompt_style(m, PadFamily::kXbox);
                CHECK(ps.face == FaceStyle::kPlayStation && ps.buttons == expected.buttons &&
                      ps.spots == expected.spots && ps.positions == expected.positions);
                m.prompts = Mapping::Prompts::kGameCube;
                CHECK(prompt_style(m, PadFamily::kXbox).face == FaceStyle::kGameCube);
                m.prompts = Mapping::Prompts::kAuto;
                CHECK(prompt_style(m, PadFamily::kXbox).face == FaceStyle::kXbox);
                CHECK(recovered_face_layout(m) == layout);  // the Controls drawings keep it
                Mapping n = base;
                CHECK(bind_virtual(n, kMoonJump, host, how));
                const PromptStyle moon = prompt_style(n, PadFamily::kXbox);
                CHECK(moon.face == expected.face && moon.buttons == expected.buttons && moon.positions == expected.positions);
                CHECK(recovered_face_layout(n) == layout);
            }
    }
    // a face really gone, with no virtual action on the free button: the bindings cannot describe
    // a four-button picture, so the game's own icons are used even with an explicit choice
    Mapping off = Mapping::defaults();
    off.prompts = Mapping::Prompts::kXbox;
    off.pad[kA] = kPadLB;
    CHECK(face_layout(off) == FaceLayout::kCustom);
    const PromptStyle off_style = prompt_style(off, PadFamily::kXbox);
    CHECK(off_style.face == FaceStyle::kOriginal && !off_style.positions &&
          off_style.buttons == (std::array<int, 4>{0, 1, 2, 3}));
    // duplicate bindings: the same
    Mapping dup = Mapping::defaults();
    dup.prompts = Mapping::Prompts::kXbox;
    CHECK(bind_virtual(dup, kJump, kPadB, Displace::kMoveToL1));
    dup.pad[kB] = dup.pad[kX];  // the same host face twice
    CHECK(face_layout(dup) == FaceLayout::kCustom);
    CHECK(prompt_style(dup, PadFamily::kXbox).face == FaceStyle::kOriginal);
    CHECK(recovered_face_layout(off) == FaceLayout::kCustom);
    CHECK(recovered_face_layout(dup) == FaceLayout::kCustom);
    // two game actions off the faces (Jump anywhere and the moon jump each on a face button of its
    // own): no single button can be put back, so the original icons are used even with an explicit
    // choice
    Mapping two = Mapping::defaults();
    two.prompts = Mapping::Prompts::kXbox;
    CHECK(bind_virtual(two, kJump, kPadA, Displace::kTakeOff));
    CHECK(bind_virtual(two, kMoonJump, kPadB, Displace::kTakeOff));
    CHECK(face_layout(two) == FaceLayout::kCustom);
    const PromptStyle two_style = prompt_style(two, PadFamily::kXbox);
    CHECK(two_style.face == FaceStyle::kOriginal && !two_style.positions &&
          two_style.buttons == (std::array<int, 4>{0, 1, 2, 3}));
    CHECK(recovered_face_layout(two) == FaceLayout::kCustom);
    // moving the jump between two face buttons displaces a second game action, so two game actions
    // are off the faces: the original icons too
    Mapping moved = Mapping::defaults();
    moved.prompts = Mapping::Prompts::kXbox;
    CHECK(bind_virtual(moved, kJump, kPadA, Displace::kMove));
    CHECK(bind_virtual(moved, kJump, kPadB, Displace::kMove));
    CHECK(!(moved.pad[kA] >= kPadA && moved.pad[kA] <= kPadY) &&
          !(moved.pad[kB] >= kPadA && moved.pad[kB] <= kPadY));  // both game actions left the faces
    CHECK(face_layout(moved) == FaceLayout::kCustom);
    const PromptStyle moved_style = prompt_style(moved, PadFamily::kXbox);
    CHECK(moved_style.face == FaceStyle::kOriginal && !moved_style.positions &&
          moved_style.buttons == (std::array<int, 4>{0, 1, 2, 3}));
    CHECK(recovered_face_layout(moved) == FaceLayout::kCustom);
    // the Controls drawings follow the recovered bindings, not the prompt style
    Mapping drawn = Mapping::defaults();
    apply_face_layout(drawn, FaceLayout::kLabels);
    CHECK(recovered_face_layout(drawn) == FaceLayout::kLabels);
    CHECK(bind_virtual(drawn, kJump, kPadY, Displace::kMoveToL1));
    CHECK(recovered_face_layout(drawn) == FaceLayout::kLabels);
    drawn.prompts = Mapping::Prompts::kOriginal;
    CHECK(recovered_face_layout(drawn) == FaceLayout::kLabels);
    drawn.pad[kJump] = drawn.pad[kMoonJump] = kPadNone;  // nothing holds the free face: no single answer
    CHECK(recovered_face_layout(drawn) == FaceLayout::kCustom);
}

static void test_profiles() {
    Mapping m = Mapping::defaults();
    const std::string xg = "030000005e0400008e02000014010000", xn = "Xbox 360 Controller";
    const std::string pg = "050000004c050000e60c000000810000", pn = "DualSense Wireless Controller";
    // no profile: the shared bindings
    CHECK(profile_index(m, xg, xn) == -1 && &pads_for(m, xg, xn) == &m.pad);
    CHECK(setup_offer_due(m, xg, xn, false));
    CHECK(!setup_offer_due(m, xg, xn, true));  // the on-screen controls / a test pad: never offered
    CHECK(!setup_offer_due(m, "", "", false));
    // its own bindings: a copy of the shared ones, then by letters for the Xbox pad only
    const int xi = ensure_profile(m, xg, xn);
    CHECK(xi == 0 && ensure_profile(m, xg, xn) == 0 && m.controllers.size() == 1);
    CHECK(m.controllers[0].pad == m.pad && !setup_offer_due(m, xg, xn, false));
    Mapping view = view_for(m, xi);
    apply_face_layout(view, FaceLayout::kLabels);
    store_view(m, view, xi);
    CHECK(face_layout(m) == FaceLayout::kPosition);  // the shared ones are untouched
    float v[kPadCount] = {};
    v[kPadA] = 1;  // the bottom button
    CHECK(controller_state(m, v, pads_for(m, xg, xn)).buttons == input::kA);  // the Xbox pad: by letters
    CHECK(controller_state(m, v, pads_for(m, pg, pn)).buttons == input::kB);  // others: by position
    // the fallbacks: the same GUID with another name, then the same name (another bus, or AppKit)
    CHECK(profile_index(m, xg, "Xbox Wireless") == xi);
    CHECK(profile_index(m, "", xn) == xi);
    CHECK(profile_index(m, "0300000000000000000000000000ffff", xn) == xi);
    CHECK(profile_index(m, "0300000000000000000000000000ffff", "Other") == -1);
    // an exact match beats a GUID-only one
    const int pi = ensure_profile(m, pg, pn);
    const int pi2 = ensure_profile(m, pg, pn + " (USB)");
    CHECK(pi == 1 && pi2 == 2);
    m.controllers[pi2].pad[kZR] = kPadNone;
    CHECK(profile_index(m, pg, pn + " (USB)") == pi2 && profile_index(m, pg, pn) == pi);
    // a shared-view edit keeps the profiles; the profile view keeps the keyboard edits shared
    Mapping sv = view_for(m, -1);
    sv.keys[kA] = {kVK_ANSI_Z, kNoKey};
    sv.pad[kZL] = kPadNone;
    store_view(m, sv, -1);
    CHECK(m.controllers.size() == 3 && m.pad[kZL] == kPadNone && m.controllers[xi].pad[kZL] == kPadLT);
    Mapping pv = view_for(m, pi);
    pv.keys[kB] = {kVK_ANSI_O, kNoKey};
    pv.pad[kR] = kPadNone;
    store_view(m, pv, pi);
    CHECK(m.keys[kB][0] == kVK_ANSI_O && m.pad[kR] == kPadRB && m.controllers[pi].pad[kR] == kPadNone);
    // "Don't ask again", and a profile clears it
    m.setup_declined.push_back(controller_key("aa", "Pad"));
    CHECK(!setup_offer_due(m, "aa", "Pad", false) && setup_offer_due(m, "bb", "Pad", false));
    // JSON round trip (format 2), names with quotes, backslashes and control characters
    m.controllers[pi].name = "Odd \"pad\" \\ \x01";
    m.l_turns_page = true;
    std::string err;
    const std::string j = to_json(m);
    CHECK(j.find("\"version\": 2") != std::string::npos && json_version(j) == 2);
    CHECK(j.find("\"l_turns_gamepad_page\": true") != std::string::npos);
    Mapping r;
    CHECK(from_json(j, r, &err) && err.empty());
    if (!err.empty()) fprintf(stderr, "%s\n%s\n", err.c_str(), j.c_str());
    CHECK(r == m);
    remove_profile(m, xi);
    CHECK(m.controllers.size() == 2 && profile_index(m, xg, xn) == -1);
    // the option is written only when on
    CHECK(to_json(Mapping::defaults()).find("l_turns_gamepad_page") == std::string::npos);
    // a profile missing inputs takes the shared ones; bad entries are skipped with a warning
    CHECK(from_json(R"({"version":2,"controller":{"ZR":null},"controllers":[{"guid":"g","name":"n","controller":{"A":"Y","Bogus":"A"}},{"name":"no guid"}]})", r, &err));
    CHECK(r.controllers.size() == 1 && r.controllers[0].pad[kA] == kPadY && r.controllers[0].pad[kZR] == kPadNone);
    CHECK(r.controllers[0].pad[kB] == r.pad[kB] && !err.empty());
}

// The game's prompts follow the bindings of the controller in use: its own profile's, else the
// shared ones (no controller in use: keyboard only). A switch bumps generation() so cached styles
// (button_glyphs::style) re-read; the same controller again does not.
static void test_active_prompts() {
    const Mapping previous = current();
    Mapping m = Mapping::defaults();
    apply_face_layout(m, FaceLayout::kLabels);  // shared: by label (A south, B east, X west, Y north)
    m.prompts = Mapping::Prompts::kXbox;
    Mapping::Controller one, two;
    one.guid = "03000000000000000000000000000001";
    one.name = "Pad One";
    one.pad = m.pad;
    std::swap(one.pad[kA], one.pad[kB]);  // Wii U A on the east button, B on the south one
    two.guid = "03000000000000000000000000000002";
    two.name = "Pad Two";
    two.pad = m.pad;
    std::swap(two.pad[kX], two.pad[kY]);
    m.controllers = {one, two};
    set_current(m, false);
    const PromptStyle shared = prompt_style(m, pad_family());
    CHECK(shared.face == FaceStyle::kXbox && shared.buttons == (std::array<int, 4>{0, 1, 2, 3}));

    set_active_controller("", "");
    CHECK(active_prompt_style() == shared);  // keyboard only: the shared bindings

    uint32_t gen = generation();
    set_active_controller(one.guid, one.name);
    CHECK(generation() != gen);
    const PromptStyle a = active_prompt_style();
    CHECK(a.face == FaceStyle::kXbox && a.buttons == (std::array<int, 4>{1, 0, 2, 3}));
    CHECK(a.spots == hud_spots(view_for(m, 0)) && a.spots != shared.spots);
    gen = generation();
    set_active_controller(one.guid, one.name);  // the same controller pressing again: no re-read
    CHECK(generation() == gen);

    set_active_controller(two.guid, two.name);
    CHECK(generation() != gen);
    const PromptStyle b = active_prompt_style();
    CHECK(b.buttons == (std::array<int, 4>{0, 1, 3, 2}) && b.spots == hud_spots(view_for(m, 1)));

    // the same model on another bus (GUID match) uses that profile; a controller without one, the shared
    set_active_controller(one.guid, "Pad One (USB)");
    CHECK(active_prompt_style().buttons == a.buttons);
    set_active_controller("03000000000000000000000000000003", "Pad Three");
    CHECK(active_prompt_style() == shared);
    CHECK(active_view(m).pad == m.pad);

    set_active_controller("", "");
    set_current(previous, false);
}

// Automatic prompts follow the controller in use, not the first connected one (issue #459)
static void test_auto_prompts_follow_pad_in_use() {
    using FL = FaceLabel;
    const FL xbox[4] = {FL::kA, FL::kB, FL::kX, FL::kY};
    const FL ps[4] = {FL::kCross, FL::kCircle, FL::kSquare, FL::kTriangle};
    const FL gc[4] = {FL::kA, FL::kX, FL::kB, FL::kY};
    const Mapping previous = current();
    Mapping m = Mapping::defaults();
    apply_face_layout(m, FaceLayout::kLabels);  // the Xbox pad plays with the shared bindings
    const std::string gc_guid = "030042717e0500003703000000016800", gc_name = "Nintendo GameCube Controller";
    const std::string xbox_guid = "0300fa67c82d00000b31000014017801", xbox_name = "XInput Controller #1";
    CHECK(auto_gamecube(m, gc_guid, gc_name, true));  // the adapter's pads get their GameCube layout
    CHECK(m.prompts == Mapping::Prompts::kAuto);
    set_current(m, false);

    // the adapter connected first: GameCube prompts until something is pressed
    note_face_labels(gc);
    note_gamecube(true);
    set_active_controller("", "");
    CHECK(active_prompt_style().face == FaceStyle::kGameCube);

    uint32_t gen = generation();
    set_active_controller(xbox_guid, xbox_name, pad_family_from_labels(xbox), false);
    CHECK(generation() != gen);
    CHECK(!gamecube_pad() && pad_family() == PadFamily::kXbox);
    CHECK(active_prompt_style().face == FaceStyle::kXbox);
    gen = generation();
    set_active_controller(gc_guid, gc_name, pad_family_from_labels(gc), true);
    CHECK(generation() != gen);
    CHECK(active_prompt_style().face == FaceStyle::kGameCube);

    // the Xbox pad connected first: a GameCube press still gives GameCube prompts, not the original ones
    note_face_labels(xbox);
    note_gamecube(false);
    CHECK(active_prompt_style().face == FaceStyle::kGameCube);
    set_active_controller(xbox_guid, xbox_name, PadFamily::kXbox, false);
    CHECK(active_prompt_style().face == FaceStyle::kXbox);

    // a pad in use with unknown labels takes the first pad's family, but not its GameCube identity
    note_face_labels(ps);
    note_gamecube(true);
    set_active_controller("03000000000000000000000000000003", "Pad Three", PadFamily::kUnknown, false);
    CHECK(!gamecube_pad() && pad_family() == PadFamily::kPlayStation);
    CHECK(active_prompt_style().face == FaceStyle::kPlayStation);

    // the Controls tab's button names follow the pad in use too
    set_active_controller("03000000000000000000000000000004", "Pad Four", PadFamily::kNintendo, false);
    CHECK(std::string(pad_label(kPadA)) == "B (bottom)");
    set_active_controller(xbox_guid, xbox_name, PadFamily::kXbox, false);
    CHECK(std::string(pad_label(kPadA)) != "B (bottom)");

    // an explicit choice ignores the pad in use
    Mapping fixed = m;
    fixed.prompts = Mapping::Prompts::kXbox;
    set_current(fixed, false);
    set_active_controller(gc_guid, gc_name, pad_family_from_labels(gc), true);
    CHECK(active_prompt_style().face == FaceStyle::kXbox);

    // switching pads never rewrites the bindings (the Automatic face preset follows the first pad)
    CHECK(current() == fixed);

    // nothing in use again: the first connected pad decides
    set_active_controller("", "");
    CHECK(gamecube_pad() && pad_family() == PadFamily::kPlayStation);
    note_gamecube(false);
    note_face_labels(xbox);
    set_current(previous, false);
}

// #731: Automatic prompts follow the keyboard and mouse or the controller, whichever was used last
static void test_input_device() {
    using D = InputDevice;
    // the tracker: a press names the device; held input, both at once and quick switches do not flicker
    {
        DeviceTracker t;
        CHECK(!t.update(false, false, 0) && t.device == D::kNone);
        CHECK(t.update(true, false, 10) && t.device == D::kKeyboardMouse);  // the first press: at once
        CHECK(!t.update(true, false, 20));                                   // held: nothing new
        // a pad press while a key is still held is the only new press: the pad
        CHECK(t.update(true, true, 1000) && t.device == D::kController);
        CHECK(!t.update(true, false, 1010) && t.device == D::kController);  // the held key is not a new press
    }
    {
        DeviceTracker t;
        CHECK(t.update(false, true, 0) && t.device == D::kController);
        CHECK(!t.update(false, false, 10));
        CHECK(t.update(true, false, 1000) && t.device == D::kKeyboardMouse);
        CHECK(!t.update(false, false, 1010));
        // a controller press inside the dwell waits for it...
        CHECK(!t.update(false, true, 1100) && t.device == D::kKeyboardMouse && t.pending == D::kController);
        CHECK(!t.update(false, true, 1300) && t.device == D::kKeyboardMouse);
        CHECK(t.update(false, true, 1000 + DeviceTracker::kDwellMs) && t.device == D::kController);
        // ...unless the first device pressed again meanwhile
        CHECK(!t.update(false, false, 1500));
        CHECK(!t.update(true, false, 1600) && t.pending == D::kKeyboardMouse);
        CHECK(!t.update(false, false, 1650));
        CHECK(!t.update(false, true, 1700) && t.pending == D::kNone);
        CHECK(!t.update(false, false, 3000) && t.device == D::kController);
        // a press of both at once keeps the device in use
        CHECK(!t.update(true, true, 5000) && t.device == D::kController);
        CHECK(!t.update(false, false, 5010));
        CHECK(!t.update(true, true, 6000) && t.device == D::kController);
    }
    {
        DeviceTracker t;  // a stick held from before a key press does not take the prompts back
        CHECK(t.update(false, true, 0));
        CHECK(t.update(true, true, 1000) && t.device == D::kKeyboardMouse);
        CHECK(!t.update(false, true, 2000) && t.device == D::kKeyboardMouse);
        CHECK(!t.update(false, false, 2100));
        CHECK(t.update(false, true, 2200) && t.device == D::kController);  // let go and pressed again: the pad
    }
    // what counts as a press: buttons, Jump-style keys, a stick past half way (not drift or a resting thumb)
    {
        input::PadState s;
        CHECK(!device_input_active(s));
        s.lx = 0.3f; s.ry = -0.45f;
        CHECK(!device_input_active(s));
        s.ry = -0.8f;
        CHECK(device_input_active(s));
        s = {}; s.buttons = input::kA;
        CHECK(device_input_active(s));
        s = {}; s.virt = input::kVirtJump;
        CHECK(device_input_active(s));
        s = {}; s.touch = true;  // the GamePad screen is neither
        CHECK(!device_input_active(s));
    }
    // the look: Automatic with the keyboard in use is the keyboard / mouse look, with any pad family
    {
        Mapping m = Mapping::defaults();
        apply_face_layout(m, FaceLayout::kLabels);
        for (auto family : {PadFamily::kUnknown, PadFamily::kXbox, PadFamily::kPlayStation, PadFamily::kNintendo}) {
            const PromptStyle k = prompt_style(m, family, D::kKeyboardMouse);
            CHECK(k.face == FaceStyle::kKeyboard && !k.colours && !k.positions && k.shoulders == ShoulderStyle::kOriginal);
            CHECK(prompt_style(m, family, D::kController) == prompt_style(m, family));
            Mapping fixed = m;
            fixed.prompts = Mapping::Prompts::kKeyboard;
            CHECK(prompt_style(fixed, family, D::kNone) == k);  // the same look as the explicit choice
        }
        // explicit controller looks ignore the device
        for (auto p : {Mapping::Prompts::kOriginal, Mapping::Prompts::kXbox, Mapping::Prompts::kPlayStation, Mapping::Prompts::kGameCube}) {
            Mapping fixed = m;
            fixed.prompts = p;
            CHECK(prompt_style(fixed, PadFamily::kXbox, D::kKeyboardMouse) == prompt_style(fixed, PadFamily::kXbox));
        }
    }
    // live: the hosts' note_device_input switches active_prompt_style and bumps the generation
    {
        const Mapping previous = current();
        Mapping m = Mapping::defaults();
        apply_face_layout(m, FaceLayout::kLabels);
        set_current(m, false);
        set_active_controller("0300fa67c82d00000b31000014017801", "XInput Controller #1", PadFamily::kXbox, false);
        set_input_device_for_test(D::kNone);
        CHECK(active_prompt_style().face == FaceStyle::kXbox);
        bool keys[256] = {};
        keys[m.keys[kB][0]] = true;
        const input::PadState k = keyboard_state(m, keys), none{};
        uint32_t gen = generation();
        note_device_input(k, none);
        CHECK(input_device() == D::kKeyboardMouse && generation() != gen);
        CHECK(active_prompt_style().face == FaceStyle::kKeyboard);
        gen = generation();
        note_device_input(none, none);
        note_device_input(k, none);  // the same device again: no rebuild
        CHECK(generation() == gen);
        // a stick resting past the drift but under half way never takes the prompts back
        input::PadState drift;
        drift.lx = 0.35f;
        note_device_input(none, drift);
        CHECK(input_device() == D::kKeyboardMouse);
        // a controller press does (the tracker above covers the dwell; a fresh one has none)
        set_input_device_for_test(D::kNone);
        input::PadState pad;
        pad.buttons = input::kA;
        note_device_input(none, pad);
        CHECK(input_device() == D::kController && active_prompt_style().face == FaceStyle::kXbox);
        // rebinding updates the keyboard captions (the cached look follows set_current's generation)
        Mapping rebound = m;
        rebound.keys[kB] = {key_from_id("Space"), kNoKey};
        rebound.keys[kA] = {kMouse1, kNoKey};
        rebound.keys[kZL] = {key_from_id("LeftShift"), kNoKey};
        gen = generation();
        set_current(rebound, false);
        CHECK(generation() != gen);
        CHECK(prompt_key_label(current(), kB) == "Space");
        CHECK(prompt_key_label(current(), kA) == "M1");
        CHECK(prompt_key_label(current(), kZL) == "LShift");
        set_input_device_for_test(D::kNone);
        set_active_controller("", "");
        set_current(previous, false);
    }
}

static void test_v1_migration() {
    // a format 1 file: no profiles; Jump and the moon jump on whatever pressed the Wii U's L
    const char* v1 = R"({"version":1,"keyboard":{"L":["U"]},"controller":{"L":"LeftTrigger","ZL":"LeftShoulder"},"options":{"format":2}})";
    Mapping r;
    std::string err;
    CHECK(json_version(v1) == 1 && json_version("{}") == 1 && json_version("nonsense") == 1);
    CHECK(from_json(v1, r, &err) && err.empty());
    CHECK(r.controllers.empty() && r.setup_declined.empty() && !r.l_turns_page);
    CHECK(r.pad[kJump] == kPadLT && r.pad[kMoonJump] == kPadLT);
    CHECK(r.keys[kJump][0] == kVK_ANSI_U && r.keys[kMoonJump][0] == kVK_ANSI_U);
    // the default format 1 file reads as today's defaults
    std::string old = to_json(Mapping::defaults());
    const size_t at = old.find("\"version\": 2");
    old.replace(at, 12, "\"version\": 1");
    CHECK(from_json(old, r, &err) && r == Mapping::defaults());
    // a format 2 file keeps its own Jump bindings, also where L moved
    Mapping m = Mapping::defaults();
    m.pad[kL] = kPadMisc2;
    CHECK(from_json(to_json(m), r) && r.pad[kJump] == kPadLB);
    // the old Jump anywhere button choice: Jump on that button's inputs, which keep their own use
    Mapping j = Mapping::defaults();
    jump_from_legacy(j, input::kStickR);
    CHECK(j.pad[kJump] == kPadR3 && j.keys[kJump][0] == kVK_ANSI_V && j.pad[kStickRClick] == kPadR3);
    CHECK(j.pad[kMoonJump] == kPadLB);
    jump_from_legacy(j, 0x12345);  // not a button: nothing
    CHECK(j.pad[kJump] == kPadR3);
}

static void test_gamecube() {
    auto m = Mapping::defaults(), original = m;
    apply_gamecube(m);
    CHECK(m.preset.gamecube && !m.face_auto && m.preset.saved);
    const std::array<int,kActionCount> expected = {
        kPadA,kPadX,kPadB,kPadY,kPadStartLeft,kPadRB,kPadGCL,kPadGCR,
        kPadMenu,kPadStartDown,kPadStartRight,kPadDUp,kPadDDown,kPadDLeft,kPadDRight,
        kPadNone,kPadStartUp,kPadLSUp,kPadLSDown,kPadLSLeft,kPadLSRight,
        kPadRSUp,kPadRSDown,kPadRSLeft,kPadRSRight,kPadNone,kPadNone,kPadNone,kPadNone};
    CHECK(m.pad == expected); CHECK(m.keys == original.keys); CHECK(m.shortcuts == original.shortcuts);
    for (int p=kPadGCL;p<kPadCount;++p) {
        CHECK(pad_from_id(pad_id(p))==p); CHECK(pad_label(p)[0]); CHECK(pad_short_label(p)[0]);
    }
    float v[kPadCount]{};
    for (int a=0;a<4;++a) {
        std::fill_n(v,kPadCount,0.f);v[expected[a]]=1;
        CHECK(controller_state(m,v).buttons==action_bit(a));
    }
    std::fill_n(v,kPadCount,0.f);v[kPadRB]=1;
    CHECK(controller_state(m,v).buttons==input::kR);
    std::fill_n(v,kPadCount,0.f);v[kPadLT]=.249f;v[kPadRT]=.249f;
    CHECK(controller_state(m,v).buttons==0);
    v[kPadLT]=.25f;CHECK(controller_state(m,v).buttons==input::kZL);
    v[kPadRT]=.25f;CHECK(controller_state(m,v).buttons==(input::kZL|input::kZR));
    v[kPadLT]=v[kPadRT]=0;v[kPadMisc3]=v[kPadMisc4]=1;
    CHECK(controller_state(m,v).buttons==(input::kZL|input::kZR));
    std::fill_n(v,kPadCount,0.f);v[kPadRSRight]=1;v[kPadLSUp]=1;
    CHECK(controller_state(m,v).rx==1 && controller_state(m,v).ly==1);
    StartGate gate;double tick=0;
    auto read_gate=[&] { tick+=.2;return gate.read(m,v,tick); };
    std::fill_n(v,kPadCount,0.f);v[kPadMenu]=1;
    CHECK(read_gate().buttons==0);
    v[kPadMenu]=0;CHECK(read_gate().buttons==input::kPlus);
    CHECK(read_gate().buttons==0);
    v[kPadMenu]=1;gate.read(m,v,10);v[kPadMenu]=0;
    CHECK(gate.read(m,v,10.01).buttons==input::kPlus);
    CHECK(gate.read(m,v,10.05).buttons==input::kPlus);
    CHECK(gate.read(m,v,10.12).buttons==0);gate={};
    const uint32_t chords[]={input::kStickR,input::kMinus,input::kL,input::kHome};
    for(int c=0;c<4;++c) {
        v[kPadMenu]=1;CHECK(read_gate().buttons==0);
        v[kPadDUp+c]=1;CHECK(read_gate().buttons==chords[c]);
        v[kPadDUp+c]=0;CHECK(read_gate().buttons==0);
        v[kPadMenu]=0;CHECK(read_gate().buttons==0);
    }
    Mapping loaded;CHECK(from_json(to_json(m),loaded)); CHECK(loaded==m);
    CHECK(restore_pad_preset(loaded));CHECK(loaded==original);CHECK(!restore_pad_preset(loaded));
    apply_gamecube(m);CHECK(m.preset.previous==original.pad); // repeated click keeps original
    for(auto [vendor,product] : {std::pair{0x057e,0x0337},{0x057e,0x2073},{0x0079,0x1843},{0x0079,0x1844},{0x0079,0x1846},{0x0926,0x8888},{0x1a34,0xf705},{0x05e3,0x0681},{0x20d6,0xa711},{0x0e6f,0x0185}})
        CHECK(is_gamecube(false,vendor,product));
    CHECK(is_gamecube(true,0,0));CHECK(!is_gamecube(false,0x057e,0x2009));
    CHECK(!is_gamecube(false,0x2dc8,0x3106)); // 8BitDo is not a device identity
    CHECK(!is_gamecube(false,0x045e,0x02ea));
    m=original;CHECK(auto_gamecube(m,"gc","GC",true)); // Recognized hardware works with fresh defaults.
    CHECK(m.controllers[0].pad[kZL]==kPadGCL);
    auto fresh_gc=view_for(m,0);
    float click[kPadCount]{};click[kPadMisc3]=1;
    CHECK(controller_state(fresh_gc,click).buttons==input::kZL);
    click[kPadMisc3]=0;click[kPadLT]=.25f;
    CHECK(controller_state(fresh_gc,click).buttons==input::kZL);
    CHECK(!setup_offer_due(m,"gc","GC",false));
    CHECK(m.pad==original.pad);
    m=original;
    m.face_auto=true;auto shared=m;
    CHECK(auto_gamecube(m,"gc","GC",true));CHECK(m.pad==shared.pad && m.face_auto);
    CHECK(m.controllers.size()==1);auto view=view_for(m,0);CHECK(view.preset.gamecube);
    CHECK(!auto_gamecube(m,"gc","GC",true));CHECK(!auto_gamecube(m,"x","Xbox",false));
    set_pad_binding(view,kA,kPadDDown);store_view(m,view,0);
    CHECK(!auto_gamecube(m,"gc","GC",true));CHECK(m.controllers[0].pad[kA]==kPadDDown);
    CHECK(from_json(to_json(m),loaded));CHECK(loaded==m);
    view=view_for(loaded,0);CHECK(restore_pad_preset(view));store_view(loaded,view,0);
    CHECK(loaded.pad==shared.pad);CHECK(loaded.controllers[0].pad==shared.pad);
    m=shared;m.pad[kZL]=kPadRB;CHECK(auto_gamecube(m,"gc","GC",true));
    CHECK(m.pad[kZL]==kPadRB && m.controllers[0].pad[kZL]==kPadGCL);
    m=shared;ensure_profile(m,"gc","GC");CHECK(!auto_gamecube(m,"gc","GC",true));
    // Duplicate adapter ports edit one GUID/name profile, including saved entries.
    input::ControllerInfo port;port.guid="gc";port.name="GC";
    input::ControllerInfo virtual_pad=port;virtual_pad.is_virtual=true;virtual_pad.name="virtual";
    auto targets=binding_targets(m,{port,port,virtual_pad});
    CHECK(targets.size()==1 && targets[0].connected && targets[0].guid=="gc");
    CHECK(automatic_face_available(false) && !automatic_face_available(true));
    input::ControllerInfo legacy;legacy.vendor=0x0079;legacy.product=0x1844;
    CHECK(legacy_gamecube_faces(legacy));legacy.type="gamecube";CHECK(!legacy_gamecube_faces(legacy));
    legacy.type="";legacy.vendor=0x057e;legacy.product=0x0337;CHECK(!legacy_gamecube_faces(legacy));
    legacy.vendor=0x045e;legacy.product=0x02ea;CHECK(!legacy_gamecube_faces(legacy));
    legacy.type="gamecube-apple";CHECK(legacy_gamecube_faces(legacy));
    auto gc=original;apply_gamecube(gc);
    CHECK(prompt_style(gc,PadFamily::kXbox).face==FaceStyle::kOriginal);
    gc.shoulder_names=Mapping::ShoulderNames::kNumbered;
    CHECK(prompt_style(gc,PadFamily::kXbox).shoulders==ShoulderStyle::kNumbered);
    auto switcher=original;apply_gamecube(switcher);
    apply_face_layout(switcher,FaceLayout::kLabels);
    CHECK(switcher.preset.saved && !switcher.preset.gamecube);
    CHECK(restore_pad_preset(switcher) && switcher==original);
    m=original;apply_gamecube(m,true);CHECK(m.pad[kB]==kPadB && m.pad[kX]==kPadX);
    set_current(m,false);set_active_controller("","");
    CHECK(face_input(kA)==kPadA && face_input(kB)==kPadB);
    set_current(original,false);
}

int main() {
    {
        auto m = Mapping::defaults();
        m.prompts = Mapping::Prompts::kKeyboard;
        m.pad[kA] = kPadNone; // keyboard appearance does not depend on controller bindings
        CHECK(prompt_style(m, PadFamily::kXbox).face == FaceStyle::kKeyboard);
        CHECK(!prompt_style(m, PadFamily::kXbox).positions);
        m.keys[kA] = {key_from_id("Tab"), key_from_id("M")};
        CHECK(prompt_key_label(m,kA) == "Tab");
        m.keys[kA] = {kNoKey,key_from_id("M")};
        CHECK(prompt_key_label(m,kA) == "M");
        m.keys[kX] = {kMouse5,kNoKey}; CHECK(prompt_key_label(m,kX) == "M5");
        m.keys[kY] = {kWheelDown,kNoKey}; CHECK(prompt_key_label(m,kY) == "Wh-");
        m.keys[kR] = {kNoKey,kNoKey}; CHECK(prompt_key_label(m,kR) == "None");
        Mapping loaded;
        CHECK(from_json(to_json(m),loaded));
        CHECK(loaded.prompts == Mapping::Prompts::kKeyboard);
        CHECK(prompt_key_label(loaded,kA) == "M");
    }
    test_gamecube();
    test_input_device();
    // Old controls files default to showing Quit; an explicit choice round-trips.
    {
        auto mapping = input_map::Mapping::defaults();
        CHECK(mapping.file_select_quit);
        mapping.file_select_quit = false;
        input_map::Mapping loaded;
        CHECK(input_map::from_json(input_map::to_json(mapping), loaded));
        CHECK(!loaded.file_select_quit);
    }
    // Quit consumes the mapped Wii U X action. Its displayed host identity is
    // resolved from the same face preset as the game's existing prompt glyphs.
    for (auto layout : {FaceLayout::kPosition, FaceLayout::kLabels}) {
        auto mapping = Mapping::defaults();
        apply_face_layout(mapping, layout);
        float physical[kPadCount]{};
        const int button = mapping.pad[kX];
        physical[button] = 1;
        const auto delivered = controller_state(mapping, physical);
        CHECK(delivered.buttons == input::kX);
        for (bool shown : {false, true}) {
            file_select_quit::Routing routing;
            auto filtered = delivered;
            CHECK(routing.filter(filtered, shown) == shown);
            CHECK(filtered.buttons == (shown ? 0u : input::kX));
        }
        for (auto prompts : {Mapping::Prompts::kXbox, Mapping::Prompts::kPlayStation}) {
            mapping.prompts = prompts;
            const auto look = prompt_style(mapping, PadFamily::kUnknown);
            CHECK(look.buttons[2] == button - kPadA);
        }
    }
    test_shortcuts();
#if WWHD_ONLINE
    test_emote_keys();
#endif
    for (int mode : {touch_buttons::Automatic, touch_buttons::AlwaysShow, touch_buttons::Hide})
        for (bool controller : {false, true}) {
            CHECK(touch_buttons::visible(mode, controller, false) ==
                  (mode == touch_buttons::AlwaysShow || (mode == touch_buttons::Automatic && !controller)));
            CHECK(touch_buttons::visible(mode, controller, true));
        }
    for (float dpi : {160.f, 320.f, 367.f, 420.f, 640.f}) {
        const float automatic = mobile_ui::scale(dpi, 1, 0);
        CHECK(std::fabs(49 * automatic * 25.4f / dpi - 8.0f) < 0.001f);
        CHECK(mobile_ui::scale(dpi, 1, 1) < automatic);
        CHECK(mobile_ui::scale(dpi, 1, 2) == automatic);
        CHECK(mobile_ui::scale(dpi, 1, 3) > automatic);
    }
    CHECK(std::isfinite(mobile_ui::scale(NAN, NAN, 0)));
    test_screen_layouts();
    test_settings_shortcut();
    test_android_odin_mapping();
    test_binding_capture_faces();
    test_conflict_helpers();
    test_mouse();
    test_defaults();
    test_apple_element_names();
    test_apple_face_normalization();
    test_named_face_labels();
    test_face_layout();
    test_face_auto();
    test_prompts();
    test_nintendo_prompts();
    test_touch_face();
    test_face_label_text();
    test_names();
    test_reserved();
    test_conflicts();
    test_json_roundtrip();
    test_json_partial_and_bad();
    test_deadzone();
    test_stick_range();
    test_camera_invert();
    test_live_camera_invert_publication();
    using controller_selection::decision;
    CHECK(decision(true, true, 0, true, true) == 0);
    CHECK(decision(true, true, 1, true, true) == 1);
    CHECK(decision(false, true, 0, true, true) == -1);
    CHECK(decision(true, false, 1, true, true) == -1);
    CHECK(decision(true, true, -1, true, true) == -1);
    CHECK(decision(true, true, 2, true, true) == -1);
    CHECK(decision(true, true, 0, false, true) == -1);
    CHECK(decision(true, true, 1, true, false) == -1);
    Mapping skip = Mapping::defaults(), parsed;
    CHECK(skip.skip_controller_selection);
    CHECK(from_json("{\"options\":{}}", parsed));
    CHECK(parsed.skip_controller_selection);
    skip.skip_controller_selection = false;
    CHECK(from_json(to_json(skip), parsed));
    CHECK(parsed == skip);
    set_current(skip, false);
    CHECK(!skip_controller_selection());
    set_current(Mapping::defaults(), false);
    CHECK(skip_controller_selection());
    Mapping pause = Mapping::defaults();
    CHECK(pause.settings_pause_page && settings_pause_page());
    CHECK(from_json("{\"options\":{}}", parsed) && parsed.settings_pause_page);
    pause.settings_pause_page = false;
    CHECK(from_json(to_json(pause), parsed) && parsed == pause);
    set_current(pause, false);
    CHECK(!settings_pause_page());
    set_current(Mapping::defaults(), false);
    CHECK(settings_pause_page());
    // issue #267: controller input in the background, off by default, saved only when on
    Mapping background = Mapping::defaults();
    CHECK(!background.background_controllers && !background_controllers());
    CHECK(to_json(background).find("background_controllers") == std::string::npos);
    // one controller per copy (platform/pad_choice.h): written only when chosen, however long
    CHECK(background.only_controller.empty() && to_json(background).find("only_controller") == std::string::npos);
    {
        Mapping one = background;
        one.only_controller = "name=A \"long\" controller name;guid=0300000000000000000000000000000;path=" + std::string(400, 'x');
        Mapping back;
        CHECK(from_json(to_json(one), back) && back.only_controller == one.only_controller);
    }
    CHECK(from_json("{\"options\":{}}", parsed) && !parsed.background_controllers);
    background.background_controllers = true;
    CHECK(to_json(background).find("\"background_controllers\": true") != std::string::npos);
    CHECK(from_json(to_json(background), parsed));
    CHECK(parsed == background);
    set_current(background, false);
    CHECK(background_controllers());
    set_current(Mapping::defaults(), false);
    CHECK(!background_controllers());
    // issue #757: the Home / Guide button: Automatic (default) sets it aside in Steam's Gaming Mode only,
    // saved only when not Automatic
    {
        using H = Mapping::HomeButton;
        static_assert(home_button_read(H::kAuto, false) && !home_button_read(H::kAuto, true));
        static_assert(home_button_read(H::kOn, false) && home_button_read(H::kOn, true));
        static_assert(!home_button_read(H::kOff, false) && !home_button_read(H::kOff, true));
        // Gaming Mode as the hosts detect it (gaming_mode.h): the Steam Deck's Gaming Mode session
        // (XDG_CURRENT_DESKTOP=gamescope), Proton there (WINE_HOST_XDG_CURRENT_DESKTOP), the Deck's desktop
        // (KDE Plasma on Wayland) and a non-Linux platform
        using gaming_mode::Platform;
        auto read = [](H h, Platform p, gaming_mode::Environment e) { return home_button_read(h, gaming_mode::detect(p, e) != nullptr); };
        CHECK(!read(H::kAuto, Platform::Linux, {"gamescope", "gamescope-0", "gamescope-0"}));
        CHECK(!read(H::kAuto, Platform::Linux, {nullptr, nullptr, "gamescope-0"}));
        CHECK(!read(H::kAuto, Platform::Windows, {nullptr, nullptr, nullptr, "gamescope"}));
        CHECK(read(H::kAuto, Platform::Linux, {"KDE", "wayland-0", nullptr}));
        CHECK(read(H::kAuto, Platform::Windows, {}));
        CHECK(read(H::kAuto, Platform::Other, {"gamescope", "gamescope-0", "gamescope-0"}));
        CHECK(read(H::kOn, Platform::Linux, {"gamescope", nullptr, nullptr}));
        CHECK(!read(H::kOff, Platform::Linux, {"KDE", nullptr, nullptr}));
        Mapping home = Mapping::defaults();
        CHECK(home.home_button == H::kAuto && home_button() == H::kAuto);
        CHECK(to_json(home).find("home_button") == std::string::npos);
        CHECK(from_json("{\"options\":{}}", parsed) && parsed.home_button == H::kAuto);
        for (H h : {H::kOn, H::kOff}) {
            home.home_button = h;
            CHECK(to_json(home).find(h == H::kOn ? "\"home_button\": \"on\"" : "\"home_button\": \"off\"") != std::string::npos);
            CHECK(from_json(to_json(home), parsed) && parsed == home);
            set_current(home, false);
            CHECK(home_button() == h);
        }
        CHECK(from_json("{\"options\":{\"home_button\":\"sometimes\"}}", parsed) && parsed.home_button == H::kAuto);
        set_current(Mapping::defaults(), false);
        CHECK(home_button() == H::kAuto);
    }
    test_files();
    test_virtual_actions();
    test_slow_walk();
    test_menu_bindings();
    test_stick_readout();
    test_play_buttons();
    test_displace_rules();
    test_prompt_after_jump_remap();
    test_profiles();
    test_binding_capture_resting_inputs();
    test_binding_choice();
    test_active_prompts();
    test_auto_prompts_follow_pad_in_use();
    test_v1_migration();
    printf("input_map_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
