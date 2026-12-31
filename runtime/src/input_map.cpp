// Controls mapping model, JSON persistence and evaluation (see input_map.h).
#include "input_map.h"

#include "platform/keycodes.h"
#include "platform/host.h"
#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <utility>

namespace input_map {

// ---- names

namespace {
struct ActionInfo { const char* id; const char* label; uint32_t bit; };
const ActionInfo kActions[kActionCount] = {
    {"A", "A", input::kA}, {"B", "B", input::kB}, {"X", "X", input::kX}, {"Y", "Y", input::kY},
    {"L", "L", input::kL}, {"R", "R", input::kR}, {"ZL", "ZL", input::kZL}, {"ZR", "ZR", input::kZR},
    {"Plus", "+ (Start)", input::kPlus}, {"Minus", "− (Select)", input::kMinus}, {"Home", "Home", input::kHome},
    {"DpadUp", "D-pad ↑", input::kUp}, {"DpadDown", "D-pad ↓", input::kDown},
    {"DpadLeft", "D-pad ←", input::kLeft}, {"DpadRight", "D-pad →", input::kRight},
    {"LeftStickClick", "Left stick click", input::kStickL}, {"RightStickClick", "Right stick click", input::kStickR},
    {"LeftStickUp", "Left stick ↑ (move)", 0}, {"LeftStickDown", "Left stick ↓ (move)", 0},
    {"LeftStickLeft", "Left stick ← (move)", 0}, {"LeftStickRight", "Left stick → (move)", 0},
    {"RightStickUp", "Right stick ↑ (camera)", 0}, {"RightStickDown", "Right stick ↓ (camera)", 0},
    {"RightStickLeft", "Right stick ← (camera)", 0}, {"RightStickRight", "Right stick → (camera)", 0},
    {"Screenshot", "Screenshot (app)", 0},
    {"Jump", "Jump anywhere (mod)", 0}, {"MoonJump", "Moon jump (cheat)", 0},
    {"SlowWalk", "Slow walk (hold)", 0},
    {"MenuConfirm", "Menu confirm", 0}, {"MenuBack", "Menu back", 0},
};

struct PadInfo { const char* id; const char* label; };
const PadInfo kPads[kPadCount] = {
    {"", ""},
    {"A", "A / Cross (bottom)"}, {"B", "B / Circle (right)"}, {"X", "X / Square (left)"}, {"Y", "Y / Triangle (top)"},
    {"LeftShoulder", "LB / L1"}, {"RightShoulder", "RB / R1"}, {"LeftTrigger", "LT / L2"}, {"RightTrigger", "RT / R2"},
    {"Menu", "Menu / Options"}, {"Options", "View / Share"}, {"Home", "Home / Guide"},
    {"LeftStickButton", "Left stick click"}, {"RightStickButton", "Right stick click"},
    {"DpadUp", "D-pad ↑"}, {"DpadDown", "D-pad ↓"}, {"DpadLeft", "D-pad ←"}, {"DpadRight", "D-pad →"},
    {"LeftStickUp", "Left stick ↑"}, {"LeftStickDown", "Left stick ↓"},
    {"LeftStickLeft", "Left stick ←"}, {"LeftStickRight", "Left stick →"},
    {"RightStickUp", "Right stick ↑"}, {"RightStickDown", "Right stick ↓"},
    {"RightStickLeft", "Right stick ←"}, {"RightStickRight", "Right stick →"},
    {"Capture", "Capture / Share"}, {"RightPaddle1", "Right paddle 1"}, {"LeftPaddle1", "Left paddle 1"},
    {"RightPaddle2", "Right paddle 2"}, {"LeftPaddle2", "Left paddle 2"}, {"Touchpad", "Touchpad click"},
    {"Misc2", "Extra button 2"}, {"Misc3", "Extra button 3"}, {"Misc4", "Extra button 4"},
    {"Misc5", "Extra button 5"}, {"Misc6", "Extra button 6"},
    {"GameCubeL", "GC L (25% / click)"}, {"GameCubeR", "GC R (25% / click)"},
    {"StartUp", "Start + D-pad up"}, {"StartDown", "Start + D-pad down"},
    {"StartLeft", "Start + D-pad left"}, {"StartRight", "Start + D-pad right"},
};

struct KeyInfo { int code; const char* id; const char* label; };
const KeyInfo kKeys[] = {
    {kVK_ANSI_A, "A", "A"}, {kVK_ANSI_B, "B", "B"}, {kVK_ANSI_C, "C", "C"}, {kVK_ANSI_D, "D", "D"},
    {kVK_ANSI_E, "E", "E"}, {kVK_ANSI_F, "F", "F"}, {kVK_ANSI_G, "G", "G"}, {kVK_ANSI_H, "H", "H"},
    {kVK_ANSI_I, "I", "I"}, {kVK_ANSI_J, "J", "J"}, {kVK_ANSI_K, "K", "K"}, {kVK_ANSI_L, "L", "L"},
    {kVK_ANSI_M, "M", "M"}, {kVK_ANSI_N, "N", "N"}, {kVK_ANSI_O, "O", "O"}, {kVK_ANSI_P, "P", "P"},
    {kVK_ANSI_Q, "Q", "Q"}, {kVK_ANSI_R, "R", "R"}, {kVK_ANSI_S, "S", "S"}, {kVK_ANSI_T, "T", "T"},
    {kVK_ANSI_U, "U", "U"}, {kVK_ANSI_V, "V", "V"}, {kVK_ANSI_W, "W", "W"}, {kVK_ANSI_X, "X", "X"},
    {kVK_ANSI_Y, "Y", "Y"}, {kVK_ANSI_Z, "Z", "Z"},
    {kVK_ANSI_0, "0", "0"}, {kVK_ANSI_1, "1", "1"}, {kVK_ANSI_2, "2", "2"}, {kVK_ANSI_3, "3", "3"},
    {kVK_ANSI_4, "4", "4"}, {kVK_ANSI_5, "5", "5"}, {kVK_ANSI_6, "6", "6"}, {kVK_ANSI_7, "7", "7"},
    {kVK_ANSI_8, "8", "8"}, {kVK_ANSI_9, "9", "9"},
    {kVK_ANSI_Minus, "Minus", "-"}, {kVK_ANSI_Equal, "Equal", "="}, {kVK_ANSI_LeftBracket, "LeftBracket", "["},
    {kVK_ANSI_RightBracket, "RightBracket", "]"}, {kVK_ANSI_Backslash, "Backslash", "\\"},
    {kVK_ANSI_Semicolon, "Semicolon", ";"}, {kVK_ANSI_Quote, "Quote", "'"}, {kVK_ANSI_Comma, "Comma", ","},
    {kVK_ANSI_Period, "Period", "."}, {kVK_ANSI_Slash, "Slash", "/"}, {kVK_ANSI_Grave, "Grave", "`"},
    {kVK_ISO_Section, "Section", "§"},
    {kVK_Space, "Space", "Space"}, {kVK_Return, "Return", "Return"}, {kVK_Tab, "Tab", "Tab"},
    {kVK_Delete, "Backspace", "Delete ⌫"}, {kVK_ForwardDelete, "ForwardDelete", "Forward Delete ⌦"},
    {kVK_Escape, "Escape", "Esc"},
    {kVK_Shift, "LeftShift", "Left Shift"}, {kVK_RightShift, "RightShift", "Right Shift"},
    {kVK_Control, "LeftControl", "Left Control"}, {kVK_RightControl, "RightControl", "Right Control"},
    {kVK_Option, "LeftOption", "Left Option"}, {kVK_RightOption, "RightOption", "Right Option"},
    {kVK_CapsLock, "CapsLock", "Caps Lock"},
    {kVK_UpArrow, "Up", "↑"}, {kVK_DownArrow, "Down", "↓"},
    {kVK_LeftArrow, "Left", "←"}, {kVK_RightArrow, "Right", "→"},
    {kVK_Home, "HomeKey", "Home"}, {kVK_End, "End", "End"}, {kVK_PageUp, "PageUp", "Page Up"},
    {kVK_PageDown, "PageDown", "Page Down"},
    {kVK_F1, "F1", "F1"}, {kVK_F2, "F2", "F2"}, {kVK_F3, "F3", "F3"}, {kVK_F4, "F4", "F4"},
    {kVK_F5, "F5", "F5"}, {kVK_F6, "F6", "F6"}, {kVK_F7, "F7", "F7"}, {kVK_F8, "F8", "F8"},
    {kVK_F9, "F9", "F9"}, {kVK_F10, "F10", "F10"}, {kVK_F11, "F11", "F11"}, {kVK_F12, "F12", "F12"},
    {kVK_F13, "F13", "F13"}, {kVK_F14, "F14", "F14"}, {kVK_F15, "F15", "F15"}, {kVK_F16, "F16", "F16"},
    {kVK_ANSI_Keypad0, "Keypad0", "Keypad 0"}, {kVK_ANSI_Keypad1, "Keypad1", "Keypad 1"},
    {kVK_ANSI_Keypad2, "Keypad2", "Keypad 2"}, {kVK_ANSI_Keypad3, "Keypad3", "Keypad 3"},
    {kVK_ANSI_Keypad4, "Keypad4", "Keypad 4"}, {kVK_ANSI_Keypad5, "Keypad5", "Keypad 5"},
    {kVK_ANSI_Keypad6, "Keypad6", "Keypad 6"}, {kVK_ANSI_Keypad7, "Keypad7", "Keypad 7"},
    {kVK_ANSI_Keypad8, "Keypad8", "Keypad 8"}, {kVK_ANSI_Keypad9, "Keypad9", "Keypad 9"},
    {kVK_ANSI_KeypadDecimal, "KeypadDecimal", "Keypad ."}, {kVK_ANSI_KeypadMultiply, "KeypadMultiply", "Keypad *"},
    {kVK_ANSI_KeypadPlus, "KeypadPlus", "Keypad +"}, {kVK_ANSI_KeypadMinus, "KeypadMinus", "Keypad -"},
    {kVK_ANSI_KeypadDivide, "KeypadDivide", "Keypad /"}, {kVK_ANSI_KeypadEnter, "KeypadEnter", "Keypad Enter"},
    {kVK_ANSI_KeypadEquals, "KeypadEquals", "Keypad ="}, {kVK_ANSI_KeypadClear, "KeypadClear", "Keypad Clear"},
};
const KeyInfo* find_key(int code) {
    for (auto& k : kKeys)
        if (k.code == code) return &k;
    return nullptr;
}
}  // namespace

const char* action_id(int a) { return a >= 0 && a < kActionCount ? kActions[a].id : ""; }
const char* action_label(int a) { return a >= 0 && a < kActionCount ? kActions[a].label : ""; }
uint32_t action_bit(int a) { return a >= 0 && a < kActionCount ? kActions[a].bit : 0; }
uint32_t action_virtual(int a) {
    return a == kJump ? input::kVirtJump : a == kMoonJump ? input::kVirtMoonJump : a == kSlowWalk ? input::kVirtSlowWalk : 0;
}
int action_from_id(const std::string& id) {
    for (int a = 0; a < kActionCount; a++)
        if (id == kActions[a].id) return a;
    return -1;
}

const char* pad_id(int p) { return p >= 0 && p < kPadCount ? kPads[p].id : ""; }
const char* pad_label(int p) {
    static const char* const nintendo[] = {"B (bottom)", "A (right)", "Y (left)", "X (top)"};
    if (p >= kPadA && p <= kPadY && pad_family() == PadFamily::kNintendo) return nintendo[p - kPadA];
    return p > 0 && p < kPadCount ? kPads[p].label : "";
}
int pad_from_id(const std::string& id) {
    if (id.empty()) return kPadNone;
    for (int p = 1; p < kPadCount; p++)
        if (id == kPads[p].id) return p;
    return -1;
}

static const char* mouse_ids[] = {"Mouse1", "Mouse2", "Mouse3", "Mouse4", "Mouse5", "WheelUp", "WheelDown"};
static const char* mouse_labels[] = {"Left mouse button", "Right mouse button", "Middle mouse button", "Mouse 4", "Mouse 5", "Wheel up", "Wheel down"};
std::string key_id(int code) {
    if (code >= kMouse1 && code < kInputCount) return mouse_ids[code-kMouse1];
    if (code < 0 || code > 255) return "";
    if (auto* k = find_key(code)) return k->id;
    return "Key" + std::to_string(code);
}
std::string key_label(int code) {
    if (code >= kMouse1 && code < kInputCount) return mouse_labels[code-kMouse1];
    if (code < 0 || code > 255) return "";
    if (auto* k = find_key(code)) return k->label;
    return "Key " + std::to_string(code);
}
int key_from_id(const std::string& id) {
    for (int i = kMouse1; i < kInputCount; ++i) if (id == mouse_ids[i-kMouse1]) return i;
    for (auto& k : kKeys)
        if (id == k.id) return k.code;
    if (id.size() > 3 && id.compare(0, 3, "Key") == 0) {
        char* end;
        long v = strtol(id.c_str() + 3, &end, 10);
        if (!*end && v >= 0 && v <= 255) return (int)v;
    }
    return kNoKey;
}

const char* reserved_key(int code) {
    // keep in sync with gfx::menu_hotkey (gfx/menu.mm)
    switch (code) {
    case kVK_ANSI_9: return "Graphics › Record sound activity";
    case kVK_ANSI_P: case kVK_F12: return "Graphics › Capture frame";
    case kVK_Command: case kVK_RightCommand: return "menu shortcuts (⌘)";
    default: return nullptr;
    }
}

// All host action labels and defaults live here. F6 loads slot 1: no existing binding uses it.
// Settings: Esc is the long-term key. F1 stays as the alternate during the transition; dropping it
// later is this one line ({kVK_Escape}, {}). With a captured mouse the first Esc only frees the mouse
// (overlay::key).
static const ShortcutInfo kShortcuts[kShortcutCount] = {
    {"Settings", "Settings", "General", {kVK_Escape}, {kVK_F1}, kPadHome},
    {"Fullscreen", "Full screen", "General",
#if defined(__APPLE__) && !defined(WWHD_SDL_HOST)
     {kVK_ANSI_F, kModSuper}, {kVK_ANSI_F, kModCtrl | kModSuper}},
#else
     {kVK_F11}, {kVK_Return, kModAlt}},
#endif
    {"Screenshot", "Screenshot", "General", {kVK_F10}, {}},
    {"Quit", "Quit Game", "General", {}, {}},
    {"Save1", "Save state 1", "Save states", {kVK_F1, kModShift}, {}},
    {"Save2", "Save state 2", "Save states", {kVK_F2, kModShift}, {}},
    {"Save3", "Save state 3", "Save states", {kVK_F3, kModShift}, {}},
    {"Save4", "Save state 4", "Save states", {kVK_F4, kModShift}, {}},
    {"Save5", "Save state 5", "Save states", {kVK_F5, kModShift}, {}},
    {"Load1", "Load state 1", "Save states", {kVK_F6}, {}},
    {"Load2", "Load state 2", "Save states", {kVK_F2}, {}},
    {"Load3", "Load state 3", "Save states", {kVK_F3}, {}},
    {"Load4", "Load state 4", "Save states", {kVK_F4}, {}},
    {"Load5", "Load state 5", "Save states", {kVK_F5}, {}},
    {"Resolution", "Internal resolution", "Graphics", {kVK_ANSI_R}, {}},
    {"AO", "Ambient occlusion", "Graphics", {kVK_ANSI_O}, {}},
    {"AOHires", "Full-size occlusion depth", "Graphics", {kVK_ANSI_M}, {}},
    {"Aniso", "Anisotropic filtering", "Graphics", {kVK_ANSI_N}, {}},
    {"Interpolation", "Frame interpolation", "Graphics", {kVK_ANSI_6}, {}},
    {"FXAA", "FXAA", "Graphics", {kVK_ANSI_8}, {}},
#if WWHD_ONLINE
    // online co-op's emotes (mods/coop_emotes.h kEmotes, in its order; the others see your Link play it): Alt+1..5,
    // which nothing else uses (Alt shortcuts take the key before the game's D-pad on 1-4 sees it)
    {"Emote1", "Emote: Wave", "Online", {kVK_ANSI_1, kModAlt}, {}},
    {"Emote2", "Emote: Cheer", "Online", {kVK_ANSI_2, kModAlt}, {}},
    {"Emote3", "Emote: Yes", "Online", {kVK_ANSI_3, kModAlt}, {}},
    {"Emote4", "Emote: Surprised", "Online", {kVK_ANSI_4, kModAlt}, {}},
    {"Emote5", "Emote: Look around", "Online", {kVK_ANSI_5, kModAlt}, {}},
    // online co-op's text chat (mods/coop_chat.h): T opens the line to type (Enter, the usual chat key, is the game's
    // Plus, its pause menu); a controller button bound here opens the chat menu with the quick phrases
    {"Chat", "Chat", "Online", {kVK_ANSI_T}, {}},
    // online co-op's voice chat with push-to-talk on: held while talking (a key; coop_voice.cpp reads it held)
    {"Talk", "Push to talk (voice chat)", "Online", {kVK_ANSI_Y}, {}},
#endif
    {"PiP", "GamePad picture-in-picture", "Display and audio", {}, {}},
    {"Performance", "Performance overlay", "Display and audio", {}, {}},
    {"Mute", "Mute", "Display and audio", {}, {}},
    {"VolumeDown", "Volume down", "Display and audio", {}, {}},
    {"VolumeUp", "Volume up", "Display and audio", {}, {}},
    // #666 follow-up: unbound by default (no key, no button); overlay::activate_shortcut flips the saved choice
    {"AimStick", "Switch first-person aiming", "Controls", {}, {}},
    // #453: unbound by default; overlay::activate_shortcut brings the HUD fades' elements back for 5 s
    {"ShowHud", "Show HUD", "Screen (HUD)", {}, {}},
    // the world editor's test mode (editor::start_mark): elsewhere the key does nothing
    {"Mark", "Mark a spot (editor test mode)", "General", {kVK_F9}, {}},
};
const ShortcutInfo& shortcut_info(int a) { return kShortcuts[a]; }
std::array<ShortcutBinding, kShortcutCount> shortcut_defaults() {
    std::array<ShortcutBinding, kShortcutCount> out{};
    for (int a = 0; a < kShortcutCount; ++a) {
        out[a].keys = {kShortcuts[a].primary, kShortcuts[a].alternate};
        out[a].button = kShortcuts[a].button;
    }
    return out;
}
std::string shortcut_key_label(ShortcutKey k) {
    if (k.code == kNoKey) return "Unbound";
    return std::string(k.mods & kModCtrl ? "Ctrl+" : "") + (k.mods & kModAlt ? "Alt+" : "") +
        (k.mods & kModShift ? "Shift+" : "") + (k.mods & kModSuper ? "Cmd+" : "") + key_label(k.code);
}
int shortcut_for_key(const Mapping& m, int code, int mods) {
    if (code == kNoKey) return -1;
    for (int a = 0; a < kShortcutCount; ++a)
        for (auto k : m.shortcuts[a].keys) if (k.code == code && k.mods == (mods & 15)) return a;
    return -1;
}
bool settings_reachable(const Mapping& m, bool controller_settings) {
    for (auto k : m.shortcuts[kSettings].keys) if (k.code >= 0 && k.code < kInputCount) return true;
    const auto& b = m.shortcuts[kSettings];
    if (b.button > 0 && b.button < kPadCount && b.hold >= 0 && b.hold < kPadCount && b.hold != b.button) return true;
    // The existing held-Select shortcut remains unless Select is used as a combination modifier.
    if (controller_settings) {
        for (const auto& binding : m.shortcuts) if (binding.hold == kPadOptions && binding.button) return false;
        return true;
    }
    return false;
}
bool shortcut_conflict(const Mapping& m, int a) {
    const auto& b = m.shortcuts[a];
    for (auto k : b.keys) {
        if (k.code == kNoKey) continue;
        if (reserved_key(k.code)) return true;
        // Game bindings do not test modifiers, so a plain or Shift shortcut shares their key. A Ctrl/Alt/Cmd
        // shortcut takes its key press before the game sees it (F11/Alt+Enter beside Plus on Enter).
        if (!(k.mods & (kModCtrl | kModAlt | kModSuper)))
            for (int g = 0; g < kScreenshot; ++g)
                for (int v : m.keys[g]) if (v == k.code) return true;
        for (int other = 0; other < kShortcutCount; ++other) if (other != a)
            for (auto v : m.shortcuts[other].keys) if (v == k) return true;
    }
    if (b.button) for (int other = 0; other < kShortcutCount; ++other) if (other != a) {
        const auto& v = m.shortcuts[other];
        if ((!b.hold && (v.hold==b.button || v.button==b.button)) ||
            (!v.hold && v.button && (b.hold==v.button || b.button==v.button))) return true;
        if ((v.hold == b.hold && v.button == b.button) || (v.hold == b.button && v.button == b.hold)) return true;
    }
    return false;
}
static bool combo_down(const ShortcutBinding& b, const float* raw) {
    return b.hold >= 0 && b.hold < kPadCount && b.button > 0 && b.button < kPadCount &&
        b.hold != b.button && (!b.hold || raw[b.hold] > 0.5f) && raw[b.button] > 0.5f;
}
void consume_shortcut_buttons(const Mapping& m, const float* raw, float* game) {
    for (const auto& b : m.shortcuts) if (combo_down(b, raw)) game[b.hold] = game[b.button] = 0;
}
std::vector<int> ShortcutPoll::poll(const Mapping& m, const float* raw, float* game) {
    std::vector<int> pressed;
    for (int a = 0; a < kShortcutCount; ++a) {
        bool down = combo_down(m.shortcuts[a], raw);
        if (down && !held[a]) pressed.push_back(a);
        held[a] = down;
    }
    consume_shortcut_buttons(m, raw, game);
    return pressed;
}

// ---- model

Mapping Mapping::defaults() {
    Mapping m;
    for (auto& k : m.keys) k.fill(kNoKey);
    m.pad.fill(kPadNone);
    auto key = [&](int a, int k0, int k1 = kNoKey) { m.keys[a] = {k0, k1}; };
    key(kA, kVK_ANSI_K, kVK_Space); key(kB, kVK_ANSI_J); key(kX, kVK_ANSI_L); key(kY, kVK_ANSI_I);
    key(kL, kVK_ANSI_Q); key(kR, kVK_ANSI_E); key(kZL, kVK_Shift); key(kZR, kVK_ANSI_C);
    key(kPlus, kVK_Return); key(kMinus, kVK_Tab); key(kHome, kVK_ANSI_H);
    key(kDUp, kVK_ANSI_1); key(kDDown, kVK_ANSI_2); key(kDLeft, kVK_ANSI_3); key(kDRight, kVK_ANSI_4);
    key(kStickLClick, kVK_ANSI_X); key(kStickRClick, kVK_ANSI_V);
    key(kLUp, kVK_ANSI_W); key(kLDown, kVK_ANSI_S); key(kLLeft, kVK_ANSI_A); key(kLRight, kVK_ANSI_D);
    key(kRUp, kVK_UpArrow); key(kRDown, kVK_DownArrow); key(kRLeft, kVK_LeftArrow); key(kRRight, kVK_RightArrow);
    key(kScreenshot, kVK_F10);  // free on every host (F11: SDL full screen, F12/P: debug frame capture)
    // Jump anywhere and the moon jump where they always were, on the L inputs: in play, while one of them
    // is on, the game gets no L from them (play_buttons), so L1 / Q jump without turning the GamePad page
    key(kJump, kVK_ANSI_Q); key(kMoonJump, kVK_ANSI_Q);
    // Slow walk (issue #626): unbound. Left Shift, the usual walk key, is the keyboard's ZL (target) here.
    // controllers map by position: the bottom face button (Xbox A) is the Wii U's B (face_layout)
    const int pads[kActionCount] = {
        kPadNone, kPadNone, kPadNone, kPadNone,  // A B X Y: face-layout preset, filled below
        kPadLB, kPadRB, kPadLT, kPadRT, kPadMenu, kPadOptions, kPadHome,
        kPadDUp, kPadDDown, kPadDLeft, kPadDRight, kPadL3, kPadR3,
        kPadLSUp, kPadLSDown, kPadLSLeft, kPadLSRight, kPadRSUp, kPadRSDown, kPadRSLeft, kPadRSRight,
        kPadNone,  // Screenshot: no controller input by default (every button already plays)
        kPadLB, kPadLB,  // Jump, MoonJump: L1 (shared with the Wii U's L, see above)
        kPadNone,        // SlowWalk: every controller input already plays (the stick itself walks slowly)
        kPadNone, kPadNone,  // MenuConfirm, MenuBack (issue #858): unbound, the menus read A and B as today
    };
    for (int a = 0; a < kActionCount; a++) m.pad[a] = pads[a];
    apply_face_layout(m, FaceLayout::kPosition);
    return m;
}

// ---- face-button presets (issue #78): pad inputs for the actions kA, kB, kX, kY

namespace {
const int kFaceByPosition[4] = {kPadB, kPadA, kPadY, kPadX};  // by position (default)
const int kFaceByLabel[4] = {kPadA, kPadB, kPadX, kPadY};     // by label (Xbox)

// The four face bindings as the prompts show them: Wii U A/B/X/Y -> host face index 0..3, or -1
// when the set cannot be told apart. When a virtual action takes a face button its game action
// moves off the faces (L1, d-pad down, or off); the virtual action now holds the one free face
// button, so the prompt keeps the face it had and the whole look stays as without the remap. Any
// virtual action on the free face counts, not only the one that caused the remap (today Jump
// anywhere, the moon jump and Slow walk): a Mapping keeps no history, so the current layout is the
// evidence. The moved action's prompt then names the button that now carries it: that pre-remap picture
// is intended (a truthful prompt would need a shoulder glyph this path cannot draw). Duplicate
// bindings or two off-face actions have no single button to put back.
std::array<int, 4> prompt_faces(const Mapping& m) {
    const std::array<int, 4> none = {-1, -1, -1, -1};
    std::array<int, 4> faces = none;
    unsigned used = 0;
    int missing = -1;
    for (int i = 0; i < 4; ++i) {
        const int b = m.pad[kA + i] - kPadA;
        if (b < 0 || b >= 4) {
            if (missing >= 0) return none;
            missing = i;
            continue;
        }
        if (used & (1u << b)) return none;
        used |= 1u << b;
        faces[i] = b;
    }
    if (missing < 0) return faces;
    int free = 0;
    while (used & (1u << free)) ++free;
    for (int v = kFirstVirtual; v < kActionCount; ++v)
        if (is_virtual(v) && m.pad[v] == kPadA + free) {
            faces[missing] = free;
            return faces;
        }
    return none;
}

// Host face indices in the by-label order (A -> A, B -> B, X -> X, Y -> Y).
bool by_label(const std::array<int, 4>& faces) {
    for (int i = 0; i < 4; ++i)
        if (faces[i] != i) return false;
    return true;
}
}  // namespace

FaceLayout face_layout(const Mapping& m) {
    bool pos = true, lab = true;
    for (int i = 0; i < 4; i++) {
        pos &= m.pad[kA + i] == kFaceByPosition[i];
        lab &= m.pad[kA + i] == kFaceByLabel[i];
    }
    return pos ? FaceLayout::kPosition : lab ? FaceLayout::kLabels : FaceLayout::kCustom;
}

void apply_face_layout(Mapping& m, FaceLayout layout) {
    if (layout == FaceLayout::kCustom) return;
    m.preset.gamecube = false;
    m.face_auto = false;  // a preset is a choice, not a pad's to make
    const int* src = layout == FaceLayout::kLabels ? kFaceByLabel : kFaceByPosition;
    for (int i = 0; i < 4; i++) m.pad[kA + i] = src[i];
}

int face_input(int action) {
    std::string guid, name;
    active_controller(guid, name);
    const Mapping m = current();
    const int p = guid.empty() && name.empty() ? m.pad[action] : pads_for(m, guid, name)[action];
    return p != kPadNone ? p : kFaceByPosition[action - kA];
}

int menu_input(int action) {
    std::string guid, name;
    active_controller(guid, name);
    const Mapping m = current();
    return menu_faces(guid.empty() && name.empty() ? m.pad : pads_for(m, guid, name))[action - kA];
}

const char* face_layout_label(FaceLayout l) {
    switch (l) {
    case FaceLayout::kPosition: return "by position (Nintendo)";
    case FaceLayout::kLabels: return "by label (Xbox)";
    default: return "custom";
    }
}

// ---- the Automatic preset: follow the labels printed on the dominant pad (issue #78)

namespace {
// Cross/Circle/Square/Triangle are the PlayStation names for the A/B/X/Y letters
int label_letter(FaceLabel l) {
    switch (l) {
    case FaceLabel::kA: case FaceLabel::kCross: return 0;
    case FaceLabel::kB: case FaceLabel::kCircle: return 1;
    case FaceLabel::kX: case FaceLabel::kSquare: return 2;
    case FaceLabel::kY: case FaceLabel::kTriangle: return 3;
    default: return -1;
    }
}

FaceLabel word_letter(const std::string& w) {
    // PlayStation's shapes stay shapes (the PlayStation prompts); they bind as the letters in their places
    if (w == "a") return FaceLabel::kA;
    if (w == "b") return FaceLabel::kB;
    if (w == "x") return FaceLabel::kX;
    if (w == "y") return FaceLabel::kY;
    if (w == "xmark" || w == "cross") return FaceLabel::kCross;
    if (w == "circle") return FaceLabel::kCircle;
    if (w == "square") return FaceLabel::kSquare;
    if (w == "triangle") return FaceLabel::kTriangle;
    return FaceLabel::kUnknown;
}
}  // namespace

FaceLabel face_label_from_text(const char* text) {
    if (!text || !*text) return FaceLabel::kUnknown;
    std::string t;
    for (const char* p = text; *p; p++) t.push_back((char)tolower((unsigned char)*p));
    // SF Symbols: the name first, the decoration after a dot ("a.circle", "x.square.fill"). The
    // name alone decides: "square.circle" is Square, not Circle.
    if (const FaceLabel l = word_letter(t.substr(0, t.find('.'))); l != FaceLabel::kUnknown) return l;
    // a free-form name ("Button A", "Cross Button", "xbox.button.a"): the one word that is a letter
    FaceLabel found = FaceLabel::kUnknown;
    std::string w;
    auto consider = [&](char c) {
        if (c >= 'a' && c <= 'z') {
            w.push_back(c);
            return;
        }
        if (w != "button" && w != "fill" && w != "grid" && w != "the" && found == FaceLabel::kUnknown)
            found = word_letter(w);
        w.clear();
    };
    for (char c : t) consider(c);
    consider(' ');  // the last word
    return found;
}

AppleFaceLayout apple_face_layout(const char* product_category, const char* vendor_name) {
    auto words = [](const char* text) {
        std::string out = " ";
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text ? text : ""); *p; ++p) {
            if (std::isalnum(*p)) out += char(std::tolower(*p));
            else if (out.back() != ' ') out += ' ';
        }
        return out + " ";
    };
    const std::string category = words(product_category), vendor = words(vendor_name);
    // A recognized standard profile wins over a vendor name (e.g. a Nintendo-style pad
    // connected in Xbox mode). Its GameController elements already represent positions.
    for (const char* family : {" xbox ", " dualsense ", " dualshock ", " playstation "})
        if (category.find(family) != std::string::npos) return AppleFaceLayout::kStandard;
    const std::string who = category + vendor;
    auto has = [&](const char* word) { return who.find(word) != std::string::npos; };
    // Do not infer the four-button diamond for other Nintendo retro controllers.
    if (has(" n64 ") || has(" nes ") || has(" genesis ") || has(" gamecube ")) return AppleFaceLayout::kStandard;
    const bool joycon = has(" joy con ") || has(" joycon ");
    if (joycon && !has(" l r ") && !has(" pair ") && (has(" l ") || has(" r ")))
        return AppleFaceLayout::kJoyConSingle;
    if (joycon || has(" nintendo ") || has(" switch pro ") || has(" snes ") || has(" super famicom "))
        return AppleFaceLayout::kNintendo;
    return AppleFaceLayout::kStandard;
}

int apple_face_input(AppleFaceLayout layout, int pad) {
    if (pad < kPadA || pad > kPadY) return pad;
    // SDL's MFi driver uses these same destinations for GCInputButtonA/B/X/Y.
    static constexpr int nintendo[] = {kPadB, kPadA, kPadY, kPadX};
    static constexpr int single[] = {kPadA, kPadX, kPadB, kPadY};
    return layout == AppleFaceLayout::kNintendo ? nintendo[pad - kPadA]
         : layout == AppleFaceLayout::kJoyConSingle ? single[pad - kPadA] : pad;
}

void apple_face_labels(AppleFaceLayout layout, FaceLabel labels[4]) {
    const std::array<FaceLabel, 4> raw = {labels[0], labels[1], labels[2], labels[3]};
    for (int i = 0; i < 4; ++i) labels[apple_face_input(layout, kPadA + i) - kPadA] = raw[i];
}

static std::string lower(const char* a, const char* b) {
    std::string s = std::string(a ? a : "") + " " + (b ? b : "");
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

void family_face_labels(const char* vendor_name, const char* product_category, FaceLabel out[4]) {
    using FL = FaceLabel;
    const std::string who = lower(vendor_name, product_category);
    auto has = [&](const char* w) { return who.find(w) != std::string::npos; };
    if (apple_face_layout(product_category, vendor_name) == AppleFaceLayout::kNintendo) {
        out[0] = FL::kB; out[1] = FL::kA; out[2] = FL::kY; out[3] = FL::kX;
    } else if (has("sony") || has("dualsense") || has("dualshock") || has("playstation")) {
        // the Xbox letters' places; the in-game prompts show the shapes (#143)
        out[0] = FL::kCross; out[1] = FL::kCircle; out[2] = FL::kSquare; out[3] = FL::kTriangle;
    } else if (has("xbox") || has("microsoft") || has("steam") || has("stadia") || has("luna")) {
        out[0] = FL::kA; out[1] = FL::kB; out[2] = FL::kX; out[3] = FL::kY;
    }
}

bool gamecube_named(const char* vendor_name, const char* product_category) {
    return lower(vendor_name, product_category).find("gamecube") != std::string::npos;
}

int apple_button_input(const char* element_name) {
    if (!element_name) return kPadNone;
    static constexpr std::pair<const char*, int> names[] = {
        {"Button A", kPadA}, {"Button B", kPadB}, {"Button X", kPadX}, {"Button Y", kPadY},
        {"Left Shoulder", kPadLB}, {"Right Shoulder", kPadRB}, {"Left Bumper", kPadLB}, {"Right Bumper", kPadRB},
        {"Left Trigger", kPadLT}, {"Right Trigger", kPadRT}, {"Trigger", kPadRT},
        {"Button Menu", kPadMenu}, {"Button Options", kPadOptions}, {"Button Home", kPadHome},
        {"Button Share", kPadCapture}, {"Left Thumbstick Button", kPadL3}, {"Right Thumbstick Button", kPadR3},
        {"Thumbstick Button", kPadL3},
    };
    for (const auto& [n, pad] : names)
        if (!std::strcmp(element_name, n)) return pad;
    return kPadNone;
}

AppleDpad apple_dpad_kind(const char* element_name) {
    if (!element_name) return AppleDpad::kNone;
    if (!std::strcmp(element_name, "Direction Pad")) return AppleDpad::kDpad;
    if (!std::strcmp(element_name, "Left Thumbstick") || !std::strcmp(element_name, "Thumbstick"))
        return AppleDpad::kLeftStick;
    if (!std::strcmp(element_name, "Right Thumbstick")) return AppleDpad::kRightStick;
    return AppleDpad::kNone;
}

void named_face_labels(const char* vendor_name, const char* product_category, const char* const faces[4],
                       FaceLabel labels[4]) {
    bool any = false;
    for (int i = 0; i < 4; i++) {
        labels[i] = face_label_from_text(faces[i]);
        any |= labels[i] != FaceLabel::kUnknown;
    }
    apple_face_labels(apple_face_layout(product_category, vendor_name), labels);
    if (!any) family_face_labels(vendor_name, product_category, labels);
}

bool apple_face_workaround(const Mapping& m, AppleFaceLayout layout) {
    return layout == AppleFaceLayout::kNintendo && !m.face_auto && face_layout(m) == FaceLayout::kLabels;
}

bool face_bindings_from_labels(const FaceLabel labels[4], int out[4]) {
    // 0..3 are the face pads in the labels' order: kPadA (south), kPadB (east), kPadX, kPadY
    int bind[4] = {-1, -1, -1, -1};  // bind[Wii U letter] = the host face button driving it
    bool taken[4] = {false, false, false, false};
    int found = 0;
    for (int h = 0; h < 4; h++) {  // a printed letter drives the Wii U button of that letter
        const int letter = label_letter(labels[h]);
        if (letter < 0) continue;
        bind[letter] = h;
        taken[h] = true;
        found++;
    }
    if (!found) return false;
    for (int i = 0; i < 4; i++) {  // no printed letter: the by-position button, or the first free one
        if (bind[i] >= 0) continue;
        int h = kFaceByPosition[i] - kPadA;
        if (taken[h]) {
            for (h = 0; h < 4 && taken[h]; h++) {}
            if (h == 4) return false;  // unreachable: four letters, four buttons
        }
        bind[i] = h;
        taken[h] = true;
    }
    for (int i = 0; i < 4; i++) out[i] = kPadA + bind[i];
    return true;
}

PadFamily pad_family_from_labels(const FaceLabel labels[4]) {
    for (int i = 0; i < 4; i++)
        if (labels[i] == FaceLabel::kCross || labels[i] == FaceLabel::kCircle || labels[i] == FaceLabel::kSquare ||
            labels[i] == FaceLabel::kTriangle)
            return PadFamily::kPlayStation;
    if (labels[0] == FaceLabel::kA) return PadFamily::kXbox;      // south
    if (labels[0] == FaceLabel::kB) return PadFamily::kNintendo;
    return PadFamily::kUnknown;
}

std::array<int, 4> hud_spots(const Mapping& m) {
    // The game draws A east, B south, X north and Y west; host buttons are named by Xbox
    // position (A south, B east, X west, Y north), so host button h sits on face h ^ 1's spot.
    std::array<int, 4> spots = {-1, -1, -1, -1};
    unsigned taken = 0;
    for (int i = 0; i < 4; ++i) {
        const int button = m.pad[kA + i] - kPadA;
        if (button < 0 || button >= 4 || (taken & (1u << (button ^ 1)))) continue;
        spots[i] = button ^ 1;
        taken |= 1u << spots[i];
    }
    for (int i = 0; i < 4; ++i)  // not on a face button (or one taken already): its own spot if free
        if (spots[i] < 0 && !(taken & (1u << i))) { spots[i] = i; taken |= 1u << i; }
    for (int i = 0; i < 4; ++i) {
        if (spots[i] >= 0) continue;
        int free = 0;
        while (taken & (1u << free)) ++free;
        spots[i] = free;
        taken |= 1u << free;
    }
    return spots;
}

PromptStyle prompt_style(const Mapping& m, PadFamily family, InputDevice device) {
    PromptStyle s;
    // A face set the game can describe keeps its buttons: a face taken by a virtual action (Jump
    // anywhere, the moon jump, Slow walk) is put back from the virtual action that holds it.
    // Duplicate or non-face bindings cannot
    // describe a four-button picture, so they keep the game's own complete icon set.
    const std::array<int, 4> faces = prompt_faces(m);
    const bool faces_known = faces[0] >= 0;
    const bool labels = faces_known && by_label(faces);
    if (faces_known) {
        s.buttons = faces;
        switch (m.prompts) {
        case Mapping::Prompts::kAuto:
            s.face = gamecube_pad() ? FaceStyle::kGameCube : m.preset.gamecube ? FaceStyle::kOriginal : family == PadFamily::kPlayStation ? FaceStyle::kPlayStation
                   : labels || family == PadFamily::kXbox ? FaceStyle::kXbox : FaceStyle::kOriginal;
            break;
        case Mapping::Prompts::kXbox:
        case Mapping::Prompts::kNintendo: s.face = FaceStyle::kXbox; break;
        case Mapping::Prompts::kPlayStation: s.face = FaceStyle::kPlayStation; break;
        case Mapping::Prompts::kGameCube: s.face = FaceStyle::kGameCube; break;
        case Mapping::Prompts::kKeyboard: break;
        case Mapping::Prompts::kOriginal: break;
        }
    }
    if (s.face == FaceStyle::kOriginal || s.face == FaceStyle::kGameCube) s.buttons = {0, 1, 2, 3};
    s.positions = s.face != FaceStyle::kOriginal && labels;
    if (s.face != FaceStyle::kOriginal) s.spots = s.face == FaceStyle::kGameCube ? std::array<int,4>{0,1,2,3} : hud_spots(m);
    const bool nintendo = faces_known && m.prompts == Mapping::Prompts::kNintendo;
    if (nintendo) {  // the letter printed on each bound button, drawn where a Nintendo pad has it (#584)
        if (!labels || family == PadFamily::kNintendo)  // else the input named A is the button printed A
            for (int& b : s.buttons) b ^= 1;            // south B, east A, west Y, north X
        s.spots = s.buttons;
        s.positions = false;
    }
    s.colours = s.face != FaceStyle::kOriginal && m.face_colours != Mapping::FaceColours::kOff;
    s.gamecube_colours = s.face == FaceStyle::kXbox && m.face_colours == Mapping::FaceColours::kGameCube;
    s.text_colours = text_colours_apply(s) && m.prompt_text_colours;
    switch (m.shoulder_names) {
    case Mapping::ShoulderNames::kAuto:
        s.shoulders = nintendo ? ShoulderStyle::kOriginal
                    : s.face == FaceStyle::kXbox ? ShoulderStyle::kXbox
                    : s.face == FaceStyle::kPlayStation ? ShoulderStyle::kNumbered
                    : s.face == FaceStyle::kGameCube ? ShoulderStyle::kGameCube : ShoulderStyle::kOriginal;
        break;
    case Mapping::ShoulderNames::kNintendo: break;
    case Mapping::ShoulderNames::kNumbered: s.shoulders = ShoulderStyle::kNumbered; break;
    case Mapping::ShoulderNames::kXbox: s.shoulders = ShoulderStyle::kXbox; break;
    }
    // Automatic follows the keyboard and mouse while they are in use (#731)
    if (m.prompts == Mapping::Prompts::kKeyboard ||
        (m.prompts == Mapping::Prompts::kAuto && device == InputDevice::kKeyboardMouse)) {
        s.face = FaceStyle::kKeyboard;
        s.buttons = s.spots = {0,1,2,3};
        s.positions = s.colours = s.gamecube_colours = s.text_colours = false;
        s.shoulders = ShoulderStyle::kOriginal;
    }
    return s;
}

const char* face_colours_label(Mapping::FaceColours c) {
    switch (c) {
    case Mapping::FaceColours::kOff: return "Off";
    case Mapping::FaceColours::kXbox: return "Xbox";
    case Mapping::FaceColours::kGameCube: return "GameCube";
    }
    return "Xbox";
}

FaceLayout recovered_face_layout(const Mapping& m) {
    if (m.prompts == Mapping::Prompts::kNintendo) return FaceLayout::kPosition;
    const std::array<int, 4> faces = prompt_faces(m);
    if (faces[0] < 0) return face_layout(m);
    bool pos = true;
    for (int i = 0; i < 4; ++i) pos &= faces[i] == kFaceByPosition[i] - kPadA;
    return by_label(faces) ? FaceLayout::kLabels : pos ? FaceLayout::kPosition : face_layout(m);
}

const char* prompts_label(Mapping::Prompts p) {
    switch (p) {
    case Mapping::Prompts::kAuto: return "automatic";
    case Mapping::Prompts::kOriginal: return "original";
    case Mapping::Prompts::kXbox: return "Xbox";
    case Mapping::Prompts::kPlayStation: return "PlayStation";
    case Mapping::Prompts::kGameCube: return "GameCube";
    case Mapping::Prompts::kKeyboard: return "Keyboard / mouse";
    case Mapping::Prompts::kNintendo: return "Nintendo";
    }
    return "?";
}

const char* shoulder_names_label(Mapping::ShoulderNames n) {
    switch (n) {
    case Mapping::ShoulderNames::kAuto: return "automatic";
    case Mapping::ShoulderNames::kNintendo: return "L / R / ZL / ZR";
    case Mapping::ShoulderNames::kNumbered: return "L1 / R1 / L2 / R2";
    case Mapping::ShoulderNames::kXbox: return "LB / RB / LT / RT";
    }
    return "?";
}

void set_pad_binding(Mapping& m, int action, int pad) {
    if (action < 0 || action >= kActionCount) return;
    if (m.pad[action] != pad) m.preset.gamecube = false;
    m.pad[action] = pad;
    if (action <= kY) m.face_auto = false;  // a hand-edited face binding is nobody's preset
}

std::vector<int> key_users(const Mapping& m, int code, int except) {
    std::vector<int> v;
    if (code == kNoKey) return v;
    for (int a = 0; a < kActionCount; a++)
        if (a != except)
            for (int k : m.keys[a])
                if (k == code) { v.push_back(a); break; }
    return v;
}
std::vector<int> pad_users(const Mapping& m, int pad, int except) {
    std::vector<int> v;
    if (pad == kPadNone) return v;
    for (int a = 0; a < kActionCount; a++)
        if (a != except && m.pad[a] == pad) v.push_back(a);
    return v;
}

// Two actions may share an input without it counting as a conflict: virtual actions share with each
// other (the moon jump wins) and with the game buttons unused in play (L, d-pad down); a game button
// moved to d-pad down shares it (play_buttons gives it to one of them by the game's state).
static bool shares_ok(int a, int b) {
    // Menu confirm / Menu back (issue #858) act outside play only: they share with anything that plays,
    // not with each other or the screenshot
    if (is_menu(a) || is_menu(b)) return !(is_menu(a) && is_menu(b)) && a != kScreenshot && b != kScreenshot;
    if (is_virtual(a) && is_virtual(b)) return is_jump(a) && is_jump(b);  // the slow walk would also jump
    if (is_virtual(a) || is_virtual(b)) return free_in_play(is_virtual(a) ? b : a);
    if (a == kScreenshot || b == kScreenshot) return false;
    return (a == kDDown) != (b == kDDown) && !free_in_play(a == kDDown ? b : a);
}

bool has_conflict(const Mapping& m, int a) {
    if (a < 0 || a >= kActionCount) return false;
    for (int k : m.keys[a])
        if (k != kNoKey)
            for (int b : key_users(m, k, a))
                if (!shares_ok(a, b)) return true;
    if (a < kScreenshot || is_menu(a)) for (int k : m.keys[a]) if (k != kNoKey)
        for (const auto& b : m.shortcuts) for (auto key : b.keys)
            if (key.code == k && !(key.mods & (kModCtrl | kModAlt | kModSuper))) return true;
    if (m.pad[a] != kPadNone)
        for (int b : pad_users(m, m.pad[a], a))
            if (!shares_ok(a, b)) return true;
    return false;
}

static bool users_conflict(const std::vector<int>& users) {
    for (size_t i = 0; i < users.size(); i++)
        for (size_t j = i + 1; j < users.size(); j++)
            if (!shares_ok(users[i], users[j])) return true;
    return false;
}

int conflict_count(const Mapping& m) {
    int n = 0;
    for (int code = 0; code < kInputCount; code++)
        if (users_conflict(key_users(m, code))) n++;
    for (int p = 1; p < kPadCount; p++)
        if (users_conflict(pad_users(m, p))) n++;
    return n;
}

std::string key_short_label(int code) {
    if (code >= kMouse1 && code <= kMouse5) return "Mouse " + std::to_string(code-kMouse1+1);
    switch (code) {
    case kVK_Shift: return "L ⇧";
    case kVK_RightShift: return "R ⇧";
    case kVK_Control: return "L ⌃";
    case kVK_RightControl: return "R ⌃";
    case kVK_Option: return "L ⌥";
    case kVK_RightOption: return "R ⌥";
    case kVK_CapsLock: return "⇪";
    case kVK_Delete: return "⌫";
    case kVK_ForwardDelete: return "⌦";
    case kVK_PageUp: return "PgUp";
    case kVK_PageDown: return "PgDn";
    case kVK_ANSI_KeypadEnter: return "Num ⏎";
    default: break;
    }
    std::string l = key_label(code);
    if (l.compare(0, 7, "Keypad ") == 0) return "Num " + l.substr(7);
    return l;
}

int prompt_key_code(const Mapping& m, int action) {
    if (action < 0 || action >= kActionCount) return kNoKey;
    for (int key : m.keys[action]) if (key >= 0 && key < kInputCount) return key;
    return kNoKey;
}

std::string prompt_key_label(const Mapping& m, int action) {
    const int code = prompt_key_code(m,action);
    if (code == kNoKey) return "None";
    if (code >= kMouse1 && code <= kMouse5) return "M" + std::to_string(code-kMouse1+1);
    if (code == kWheelUp) return "Wh+";
    if (code == kWheelDown) return "Wh-";
    // JSON key names are ASCII and stable across hosts, unlike modifier/arrow UI symbols.
    std::string label = key_id(code);
    for (auto suffix : {"Shift", "Control", "Option"}) {
        if (label == std::string("Left") + suffix || label == std::string("Right") + suffix)
            return std::string(label.starts_with("Left") ? "L" : "R") +
                   (std::string_view(suffix) == "Control" ? "Ctrl" : std::string_view(suffix) == "Option" ? "Alt" : suffix);
    }
    if (label.starts_with("Keypad")) {
        auto tail = label.substr(6);
        if (tail == "Decimal") tail = ".";
        if (tail == "Multiply") tail = "*";
        if (tail == "Plus") tail = "+";
        if (tail == "Minus") tail = "-";
        if (tail == "Divide") tail = "/";
        if (tail == "Equals") tail = "=";
        if (tail == "Enter") tail = "Ent";
        if (tail == "Clear") tail = "Clr";
        return "Num" + tail;
    }
    if (label == "ForwardDelete") label = "Del";
    if (label == "CapsLock") label = "Caps";
    if (label == "Escape") label = "Esc";
    if (label == "HomeKey") label = "Home";
    if (const auto* info = find_key(code); info && std::strlen(info->label)==1) return info->label;
    if (label == "Return") label = "Enter";
    if (label == "Backspace") label = "Bksp";
    if (label == "PageDown") label = "PgDn";
    if (label == "PageUp") label = "PgUp";
    return label;
}

const char* pad_short_label(int p) {
    static const char* const nintendo[] = {"B", "A", "Y", "X"};
    if (p >= kPadA && p <= kPadY && pad_family() == PadFamily::kNintendo) return nintendo[p - kPadA];
    static const char* const kShort[kPadCount] = {
        "", "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Menu", "View", "Home", "L3", "R3",
        "D-pad ↑", "D-pad ↓", "D-pad ←", "D-pad →", "LS ↑", "LS ↓", "LS ←", "LS →", "RS ↑", "RS ↓", "RS ←", "RS →",
        "Capture", "R paddle 1", "L paddle 1", "R paddle 2", "L paddle 2", "Touchpad",
        "Extra 2", "Extra 3", "Extra 4", "Extra 5", "Extra 6",
        "GC L", "GC R", "Start + ↑", "Start + ↓", "Start + ←", "Start + →",
    };
    return p > 0 && p < kPadCount ? kShort[p] : "";
}

input::PadState keyboard_state(const Mapping& m, const bool* keys, int count) {
    float v[kActionCount];
    for (int a = 0; a < kActionCount; a++) {
        v[a] = 0;
        for (int k : m.keys[a])
            if (k >= 0 && k < count && keys[k]) v[a] = 1;
    }
    input::PadState s;
    for (int a = 0; a < kActionCount; a++)
        if (v[a]) {
            s.buttons |= action_bit(a);
            s.virt |= action_virtual(a);
        }
    // issue #858: outside play a bound Menu confirm / Menu back key presses A / B instead of A / B's own
    // keys, and nothing else
    const auto kv = menu_key_view(m);
    uint32_t menu = 0;
    for (int a = 0; a < kScreenshot; a++)
        for (int k : kv[a])
            if (k >= 0 && k < count && keys[k]) menu |= action_bit(a);
    set_menu_buttons(s, menu);
    s.lx = v[kLRight] - v[kLLeft];
    s.ly = v[kLUp] - v[kLDown];
    s.rx = v[kRRight] - v[kRLeft];
    s.ry = v[kRUp] - v[kRDown];
    if (s.lx && s.ly) { s.lx *= 0.7071f; s.ly *= 0.7071f; }  // keep diagonal walking at full-stick length
    // invert_camera_y / _x are not applied here: the camera applies them (camera_invert.h, issues #167, #604)
    return s;
}

static void apply_deadzone(float& x, float& y, float dz) {
    float len = std::sqrt(x * x + y * y);
    if (dz <= 0) return;
    if (len <= dz) { x = y = 0; return; }
    float scale = std::min(1.0f, (len - dz) / (1.0f - dz)) / len;  // rescale so the edge still reaches 1
    x *= scale;
    y *= scale;
}

// issue #40: scale the vector's length by the range and cap it at full deflection, keeping
// the direction, so a stick that physically stops short still reaches 1.0.
static void apply_range(float& x, float& y, float range) {
    range = std::clamp(range, kMinStickRange, kMaxStickRange);
    if (range == 1.0f) return;
    float len = std::sqrt(x * x + y * y);
    if (len <= 0) return;
    float scale = std::min(len * range, 1.0f) / len;
    x *= scale;
    y *= scale;
}

input::PadState controller_state(const Mapping& m, const float values[kPadCount]) {
    return controller_state(m, values, m.pad);
}

// issue #858: Menu confirm / Menu back's inputs, with the swap when one alone sits on the other's game button
std::array<int, 2> menu_pads(const std::array<int, kActionCount>& pad) {
    int c = pad[kMenuConfirm], b = pad[kMenuBack];
    if (c == kPadNone && b != kPadNone && b == pad[kA] && pad[kB] != kPadNone) c = pad[kB];
    else if (b == kPadNone && c != kPadNone && c == pad[kB] && pad[kA] != kPadNone) b = pad[kA];
    return {c, b};
}

std::array<std::array<int, kKeysPerAction>, kActionCount> menu_key_view(const Mapping& m) {
    auto v = m.keys;
    const auto mk = menu_keys(m);
    v[kMenuConfirm] = v[kMenuBack] = {kNoKey, kNoKey};
    const auto bound = [](const std::array<int, kKeysPerAction>& k) { return k[0] != kNoKey || k[1] != kNoKey; };
    if (!bound(mk[0]) && !bound(mk[1])) return v;
    if (bound(mk[0])) v[kA] = mk[0];
    if (bound(mk[1])) v[kB] = mk[1];
    const auto in = [](const std::array<int, kKeysPerAction>& set, int k) { return k != kNoKey && (set[0] == k || set[1] == k); };
    const auto menu_key = [&](int k) { return (bound(mk[0]) && in(mk[0], k)) || (bound(mk[1]) && in(mk[1], k)); };
    std::vector<int> freed;
    for (int a : {(int)kA, (int)kB})
        for (int k : m.keys[a])
            if (k != kNoKey && !in(v[kA], k) && !in(v[kB], k) && std::find(freed.begin(), freed.end(), k) == freed.end())
                freed.push_back(k);
    size_t next = 0;
    for (int a = 0; a < kScreenshot; a++) {
        if (a == kA || a == kB || !action_bit(a)) continue;
        for (int& k : v[a])
            if (menu_key(k)) k = next < freed.size() ? freed[next++] : kNoKey;
    }
    return v;
}

std::array<std::array<int, kKeysPerAction>, 2> menu_keys(const Mapping& m) {
    const auto none = [](const std::array<int, kKeysPerAction>& k) { return k[0] == kNoKey && k[1] == kNoKey; };
    const auto meets = [](const std::array<int, kKeysPerAction>& x, const std::array<int, kKeysPerAction>& y) {
        for (int k : x)
            if (k != kNoKey && (y[0] == k || y[1] == k)) return true;
        return false;
    };
    std::array<std::array<int, kKeysPerAction>, 2> r = {m.keys[kMenuConfirm], m.keys[kMenuBack]};
    if (none(r[0]) && !none(r[1]) && meets(r[1], m.keys[kA])) r[0] = m.keys[kB];
    else if (none(r[1]) && !none(r[0]) && meets(r[0], m.keys[kB])) r[1] = m.keys[kA];
    return r;
}

std::array<int, kActionCount> menu_view(const std::array<int, kActionCount>& pad) {
    std::array<int, kActionCount> v = pad;
    const auto mp = menu_pads(pad);
    v[kMenuConfirm] = v[kMenuBack] = kPadNone;
    if (mp[0] == kPadNone && mp[1] == kPadNone) return v;
    if (mp[0] != kPadNone) v[kA] = mp[0];
    if (mp[1] != kPadNone) v[kB] = mp[1];
    // A's and B's play inputs that no menu input took: free for the buttons the menu inputs displaced
    int freed[2] = {kPadNone, kPadNone}, n = 0;
    for (int old : {pad[kA], pad[kB]})
        if (old != kPadNone && old != v[kA] && old != v[kB] && (n == 0 || freed[0] != old)) freed[n++] = old;
    int next = 0;
    for (int a = 0; a < kScreenshot; a++) {
        if (a == kA || a == kB || !action_bit(a) || pad[a] == kPadNone) continue;
        if ((mp[0] != kPadNone && pad[a] == mp[0]) || (mp[1] != kPadNone && pad[a] == mp[1]))
            v[a] = next < n ? freed[next++] : kPadNone;
    }
    return v;
}

// issue #858: the buttons the held controller inputs press outside play (`held(p)`: input p is held)
template <class Held>
static uint32_t menu_from(const std::array<int, kActionCount>& pad, Held held) {
    const auto v = menu_view(pad);
    uint32_t menu = 0;
    for (int a = 0; a < kScreenshot; a++)
        if (action_bit(a) && v[a] != kPadNone && held(v[a])) menu |= action_bit(a);
    return menu;
}

input::PadState controller_state(const Mapping& m, const float values[kPadCount], const std::array<int, kActionCount>& pad) {
    float resolved[kPadCount];
    std::copy_n(values, kPadCount, resolved);
    resolved[kPadGCL] = std::max(values[kPadGCL], values[kPadLT] >= 0.25f || values[kPadMisc3] > 0.5f ? 1.f : 0.f);
    resolved[kPadGCR] = std::max(values[kPadGCR], values[kPadRT] >= 0.25f || values[kPadMisc4] > 0.5f ? 1.f : 0.f);
    // Chords consume Start and their D-pad direction only when that chord is actually bound.
    for (int c = 0; c < 4; ++c) {
        int chord = kPadStartUp + c, direction = kPadDUp + c;
        const bool used = std::find(pad.begin(), pad.end(), chord) != pad.end();
        resolved[chord] = std::max(values[chord], used && values[kPadMenu] > .5f && values[direction] > .5f ? 1.f : 0.f);
        if (resolved[chord]) { resolved[kPadMenu] = 0; resolved[direction] = 0; }
    }
    float v[kActionCount];
    for (int a = 0; a < kActionCount; a++) {
        int p = pad[a];
        v[a] = p > kPadNone && p < kPadCount ? resolved[p] : 0;
    }
    input::PadState s;
    for (int a = 0; a < kActionCount; a++)
        if (v[a] > 0.5f) {
            s.buttons |= action_bit(a);
            s.virt |= action_virtual(a);
        }
    set_menu_buttons(s, menu_from(pad, [&](int p) { return p > kPadNone && p < kPadCount && resolved[p] > 0.5f; }));
    s.lx = v[kLRight] - v[kLLeft];
    s.ly = v[kLUp] - v[kLDown];
    s.rx = v[kRRight] - v[kRLeft];
    s.ry = v[kRUp] - v[kRDown];
    float dz = std::clamp(m.deadzone, 0.0f, 0.9f);
    apply_deadzone(s.lx, s.ly, dz);
    apply_deadzone(s.rx, s.ry, dz);
    apply_range(s.lx, s.ly, m.left_range);
    apply_range(s.rx, s.ry, m.right_range);
    return s;
}

bool gamecube_settings_chord(const Mapping& m, const float values[kPadCount]) {
    return m.pad[kHome] == kPadStartRight && values[kPadMenu] > .5f && values[kPadDRight] > .5f;
}
input::PadState StartGate::read(const Mapping& m, const float values[kPadCount], double seconds) {
    if (seconds < 0) seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (bindings != m.pad) { held = used = false; directions = 0; tap_until = 0; bindings = m.pad; }
    bool chords = false;
    for (int p : m.pad) chords |= p >= kPadStartUp && p <= kPadStartRight;
    if (!chords) { *this = {}; return controller_state(m, values); }
    const bool down = values[kPadMenu] > .5f;
    float filtered[kPadCount]; std::copy_n(values, kPadCount, filtered);
    for (int c = 0; c < 4; ++c) {
        if (values[kPadDUp+c] <= .5f) directions &= ~(1 << c);
        if (!down && (directions & (1 << c))) filtered[kPadDUp+c] = 0;
    }
    auto s = controller_state(m, filtered);
    // issue #858: Start as a modifier holds back what it presses in menus alike
    const uint32_t start_menu = menu_from(m.pad, [](int p) { return p == kPadMenu; });
    uint32_t menu = menu_buttons(s);
    if (down) {
        tap_until = 0;
        if (!held) used = false;
        for (int c = 0; c < 4; ++c)
            if (values[kPadDUp + c] > .5f &&
                std::find(m.pad.begin(), m.pad.end(), kPadStartUp + c) != m.pad.end()) { used = true; directions |= 1 << c; }
        // Start is a modifier until released. Chord outputs were already evaluated above.
        for (int a = 0; a < kActionCount; ++a)
            if (m.pad[a] == kPadMenu) { s.buttons &= ~action_bit(a); s.virt &= ~action_virtual(a); }
        menu &= ~start_menu;
    } else if (held && !used) {
        // Host polling may outrun the game's 30 Hz input read. Keep one press long enough to be seen.
        tap_until = seconds + .1;
    }
    if (!down && seconds < tap_until) {
        for (int a = 0; a < kActionCount; ++a)
            if (m.pad[a] == kPadMenu) { s.buttons |= action_bit(a); s.virt |= action_virtual(a); }
        menu |= start_menu;
    }
    set_menu_buttons(s, menu);
    held = down;
    return s;
}

// SDL 3.4's GameCube classification, deliberately no vendor-wide or name substring guesses.
bool is_gamecube(bool type, uint16_t v, uint16_t p) {
    return type || (v == 0x057e && (p == 0x0337 || p == 0x2073)) ||
        (v == 0x0079 && (p == 0x1843 || p == 0x1844 || p == 0x1846)) ||
        (v == 0x0926 && p == 0x8888) || (v == 0x1a34 && p == 0xf705) ||
        (v == 0x05e3 && p == 0x0681) || (v == 0x20d6 && p == 0xa711) ||
        (v == 0x0e6f && p == 0x0185);
}
bool legacy_gamecube_faces(const input::ControllerInfo& c) {
    // HIDAPI's adapter layout is positional even when an older SDL doesn't classify its type.
    if (c.type == "gamecube-apple") return true;  // framework elements retain their original letter identities
    return is_gamecube(c.type == "gamecube", c.vendor, c.product) && c.type != "gamecube" &&
        !(c.vendor == 0x057e && c.product == 0x0337);
}
void apply_gamecube(Mapping& m, bool pc) {
    if (!m.preset.gamecube) {
        m.preset.previous = m.pad;
        m.preset.saved_auto = m.face_auto;
        m.preset.saved = true;
    }
    m.preset.gamecube = true;
    m.face_auto = false;
    m.pad.fill(kPadNone);
    m.pad[kA] = kPadA; m.pad[kB] = pc ? kPadB : kPadX;
    m.pad[kX] = pc ? kPadX : kPadB; m.pad[kY] = kPadY;
    m.pad[kR] = kPadRB;  // physical Z: third item slot
    m.pad[kZL] = kPadGCL; m.pad[kZR] = kPadGCR;
    m.pad[kPlus] = kPadMenu;
    // HD's map is in the pause menu; retain ordinary D-pad navigation and ship shortcuts.
    m.pad[kDUp] = kPadDUp; m.pad[kDDown] = kPadDDown;
    m.pad[kDLeft] = kPadDLeft; m.pad[kDRight] = kPadDRight;
    m.pad[kStickRClick] = kPadStartUp;
    m.pad[kMinus] = kPadStartDown;
    m.pad[kL] = kPadStartLeft;
    m.pad[kHome] = kPadStartRight;
    for (int a = kLUp; a <= kRRight; ++a) m.pad[a] = kPadLSUp + a - kLUp;
}
bool restore_pad_preset(Mapping& m) {
    if (!m.preset.saved) return false;
    m.pad = m.preset.previous;
    m.face_auto = m.preset.saved_auto;
    m.preset = {};
    return true;
}
bool auto_gamecube(Mapping& m, const std::string& guid, const std::string& name, bool detected, bool pc) {
    if (!detected || (guid.empty() && name.empty()) || profile_index(m, guid, name) >= 0) return false;
    // Make a private layout without changing shared or existing controller bindings.
    int index = ensure_profile(m, guid, name);
    auto view = view_for(m, index);
    apply_gamecube(view, pc);
    store_view(m, view, index);
    return true;
}

// ---- per-controller bindings (format 2)

std::string controller_key(const std::string& guid, const std::string& name) { return guid + " " + name; }

int profile_index(const Mapping& m, const std::string& guid, const std::string& name) {
    const int n = (int)m.controllers.size();
    for (int i = 0; i < n; i++)
        if (m.controllers[i].guid == guid && m.controllers[i].name == name) return i;
    if (!guid.empty())
        for (int i = 0; i < n; i++)
            if (m.controllers[i].guid == guid) return i;
    if (!name.empty())
        for (int i = 0; i < n; i++)
            if (m.controllers[i].name == name) return i;
    return -1;
}

const std::array<int, kActionCount>& pads_for(const Mapping& m, const std::string& guid, const std::string& name) {
    const int i = profile_index(m, guid, name);
    return i >= 0 ? m.controllers[i].pad : m.pad;
}

std::vector<BindingTarget> binding_targets(const Mapping& m, const std::vector<input::ControllerInfo>& connected) {
    std::vector<BindingTarget> out;
    auto add = [&](const std::string& guid, const std::string& name, bool live) {
        for (auto& target : out) if (target.guid == guid && target.name == name) {
            target.connected |= live;
            return;
        }
        out.push_back({guid, name, live});
    };
    for (const auto& c : connected) if (!c.is_virtual) add(c.guid, c.name, true);
    for (const auto& c : m.controllers) add(c.guid, c.name, false);
    return out;
}

int ensure_profile(Mapping& m, const std::string& guid, const std::string& name) {
    for (int i = 0; i < (int)m.controllers.size(); i++)  // its own (exactly this controller) only
        if (m.controllers[i].guid == guid && m.controllers[i].name == name) return i;
    Mapping::Controller c;
    c.guid = guid;
    c.name = name;
    c.preset = view_for(m, profile_index(m, guid, name)).preset;
    c.pad = pads_for(m, guid, name);  // what it plays with now: a profile of the same model, or the shared
    m.controllers.push_back(c);
    std::erase(m.setup_declined, controller_key(guid, name));
    return (int)m.controllers.size() - 1;
}

void remove_profile(Mapping& m, int index) {
    if (index >= 0 && index < (int)m.controllers.size()) m.controllers.erase(m.controllers.begin() + index);
}

Mapping view_for(const Mapping& m, int index) {
    Mapping v = m;
    if (index >= 0 && index < (int)m.controllers.size()) {
        v.pad = m.controllers[index].pad;
        v.preset = m.controllers[index].preset;
        v.face_auto = false;  // a controller's own bindings are its own: Automatic is for the shared ones
    }
    return v;
}

Mapping active_view(const Mapping& m) {
    std::string guid, name;
    active_controller(guid, name);
    return guid.empty() && name.empty() ? m : view_for(m, profile_index(m, guid, name));
}

// issue #858: outside play the button pictures follow the menu bindings (Menu confirm's button is the A picture)
static std::atomic<bool> g_menu_context{false};
static bool has_menu_bindings(const Mapping& m) {
    const auto mp = menu_pads(m.pad);
    const auto mk = menu_keys(m);
    return mp[0] != kPadNone || mp[1] != kPadNone || mk[0][0] != kNoKey || mk[0][1] != kNoKey || mk[1][0] != kNoKey ||
           mk[1][1] != kNoKey;
}
Mapping menu_prompt_view(const Mapping& m) {
    Mapping v = m;
    v.pad = menu_view(m.pad);
    v.keys = menu_key_view(m);
    return v;
}
bool menu_context() { return g_menu_context.load(std::memory_order_relaxed); }
Mapping prompt_mapping() {
    const Mapping m = current();
    return menu_context() ? menu_prompt_view(m) : m;
}
PromptStyle active_prompt_style() {
    const Mapping v = active_view(current());
    return prompt_style(menu_context() ? menu_prompt_view(v) : v, pad_family(), input_device());
}

void store_view(Mapping& m, const Mapping& view, int index) {
    if (index < 0 || index >= (int)m.controllers.size()) {
        auto controllers = m.controllers;
        auto declined = m.setup_declined;
        m = view;
        m.controllers = controllers;
        m.setup_declined = declined;
        return;
    }
    const auto shared_preset = m.preset;
    const auto shared_pad = m.pad;
    const bool shared_auto = m.face_auto;
    auto controllers = m.controllers;
    auto declined = m.setup_declined;
    m = view;
    controllers[index].pad = view.pad;
    controllers[index].preset = view.preset;
    m.preset = shared_preset;
    m.pad = shared_pad;
    m.face_auto = shared_auto;
    m.controllers = controllers;
    m.setup_declined = declined;
}

void BindingChoice::choose(const std::string& active_guid, const std::string& active_name) {
    chosen = true;
    by_guid = active_guid;
    by_name = active_name;
}

bool BindingChoice::open(const Mapping& m, const std::string& active_guid, const std::string& active_name, bool& own,
                         std::string& guid, std::string& name) {
    if (chosen && by_guid == active_guid && by_name == active_name) return false;
    chosen = false;  // another controller is in use: the page follows it again
    own = !(active_guid.empty() && active_name.empty()) && profile_index(m, active_guid, active_name) >= 0;
    guid = own ? active_guid : std::string();
    name = own ? active_name : std::string();
    return true;
}

std::string shared_view_notice(const Mapping& m, const std::string& active_guid, const std::string& active_name) {
    if ((active_guid.empty() && active_name.empty()) || profile_index(m, active_guid, active_name) < 0) return "";
    return (active_name.empty() ? std::string("The controller in use") : active_name) +
           " uses its own bindings, so changes here don't apply to it.";
}

bool setup_offer_due(const Mapping& m, const std::string& guid, const std::string& name, bool is_virtual) {
    if (is_virtual || (guid.empty() && name.empty())) return false;
    if (profile_index(m, guid, name) >= 0) return false;
    const std::string key = controller_key(guid, name);
    return std::find(m.setup_declined.begin(), m.setup_declined.end(), key) == m.setup_declined.end();
}

void set_menu_buttons(input::PadState& s, uint32_t menu) {
    s.menu_on = menu & ~s.buttons;
    s.menu_off = s.buttons & ~menu;
}

void merge_buttons(input::PadState& s, const input::PadState& b) {
    const uint32_t menu = menu_buttons(s) | menu_buttons(b);
    s.buttons |= b.buttons;
    s.virt |= b.virt;
    set_menu_buttons(s, menu);
}

uint32_t MenuGate::apply(const input::PadState& s, bool play) {
    const uint32_t out = play ? s.buttons : menu_buttons(s);
    if (in_play >= 0 && play != (in_play != 0))
        held_back |= out & ~last & (s.menu_on | s.menu_off);  // only what the menu bindings change
    in_play = play ? 1 : 0;
    held_back &= out;  // let go: free again
    last = out & ~held_back;
    return last;
}

std::array<int, 4> menu_faces(const std::array<int, kActionCount>& pad) {
    auto filled = pad;
    for (int i = 0; i < 4; i++)
        if (filled[kA + i] == kPadNone) filled[kA + i] = kFaceByPosition[i];
    const auto v = menu_view(filled);
    return {v[kA], v[kB], v[kX], v[kY]};
}

input::PadState combine(const input::PadState& a, const input::PadState& b) {
    input::PadState s = a;
    merge_buttons(s, b);
    if (b.lx * b.lx + b.ly * b.ly > s.lx * s.lx + s.ly * s.ly) { s.lx = b.lx; s.ly = b.ly; }
    if (b.rx * b.rx + b.ry * b.ry > s.rx * s.rx + s.ry * s.ry) { s.rx = b.rx; s.ry = b.ry; }
    return s;
}

void apply_slow_walk(input::PadState& s, float share) {
    if (!(s.virt & input::kVirtSlowWalk)) return;
    share = std::clamp(share, kMinSlowWalk, kMaxSlowWalk);
    s.lx *= share;  // a uniform scale: the vector's length becomes share of it, its direction stays
    s.ly *= share;
}

std::string stick_readout(const float values[kPadCount], bool right, float x, float y) {
    const int first = right ? kPadRSUp : kPadLSUp;  // up, down, left, right
    static const char* const arrows[4] = {"\u2191", "\u2193", "\u2190", "\u2192"};
    std::string out;
    char b[32];
    for (int q = 0; q < 4; q++) {
        const float v = std::clamp(values[first + q], 0.0f, 1.0f);
        if (v <= 0.02f) continue;
        std::snprintf(b, sizeof b, "%s%s%.2f", out.empty() ? "" : " ", arrows[q], v);
        out += b;
    }
    if (out.empty()) return out;
    std::snprintf(b, sizeof b, " \u00B7 %.2f", std::min(1.0f, std::sqrt(x * x + y * y)));
    return out + b;
}

// ---- virtual actions on game buttons

std::vector<int> displaced_by(const Mapping& m, int pad) {
    std::vector<int> v;
    if (pad == kPadNone) return v;
    for (int a = 0; a < kScreenshot; a++)
        if (m.pad[a] == pad && !free_in_play(a)) v.push_back(a);
    return v;
}

// a controller input no game button uses in play: unbound, or only L / d-pad down / virtual actions
static bool free_input(const Mapping& m, int pad, int except) {
    for (int a = 0; a < kScreenshot; a++)
        if (a != except && m.pad[a] == pad && !free_in_play(a)) return false;
    return true;
}

int move_target(const Mapping& m, int a) {
    if (free_input(m, kPadLB, a)) return kPadLB;
    if (free_input(m, kPadDDown, a)) return kPadDDown;
    return kPadNone;
}

bool bind_virtual(Mapping& m, int v, int pad, Displace d) {
    if (!is_virtual(v) || pad <= kPadNone || pad >= kPadCount) return false;
    const std::vector<int> users = displaced_by(m, pad);
    // first check that every displaced button has somewhere to go (nothing changes otherwise)
    std::vector<int> to;
    for (int a : users) {
        int t = kPadNone;
        if (d == Displace::kMove) {
            t = move_target(m, a);
            if (t == kPadNone) return false;
        } else if (d == Displace::kMoveToL1) {
            if (!free_input(m, kPadLB, a) || pad == kPadLB) return false;
            t = kPadLB;
        } else if (d == Displace::kMoveToDDown) {
            if (!free_input(m, kPadDDown, a) || pad == kPadDDown) return false;
            t = kPadDDown;
        }
        to.push_back(t);
    }
    if (users.size() > 1 && d != Displace::kTakeOff) return false;  // one input, one free place
    for (size_t i = 0; i < users.size(); i++) {
        set_pad_binding(m, users[i], to[i]);
        // on L1 the moved button is the one that counts, in menus too (no page turns with L1)
        if (to[i] == kPadLB && m.pad[kL] == kPadLB) m.pad[kL] = kPadNone;
        // the other virtual action there (Jump and the moon jump sit together on L1 by default) comes
        // along to the new input: on one input the moon jump wins while it is on
        for (int o = kFirstVirtual; o < kActionCount; o++)
            if (o != v && is_jump(o) && is_jump(v) && to[i] != kPadNone && m.pad[o] == to[i]) m.pad[o] = pad;
    }
    m.pad[v] = pad;
    return true;
}

uint32_t play_buttons(const Mapping& m, uint32_t b, bool in_play, uint32_t acting_virt) {
    auto shares = [&](int f, int g) {
        if (m.pad[f] != kPadNone && m.pad[f] == m.pad[g]) return true;
        for (const auto& c : m.controllers)  // a controller's own bindings count as well
            if (c.pad[f] != kPadNone && c.pad[f] == c.pad[g]) return true;
        for (int k : m.keys[f])
            if (k != kNoKey && (m.keys[g][0] == k || m.keys[g][1] == k)) return true;
        return false;
    };
    // L leaves in play only while it would also jump: a Jump / moon jump input that acts now (its mod or
    // cheat on, held this poll) and shares an input with L. Otherwise L turns the GamePad page as on the
    // Wii U, whichever game window is in front (issue #406).
    if (in_play && !m.l_turns_page && (b & input::kL))
        for (int v = kFirstVirtual; v < kActionCount; v++)
            if ((acting_virt & action_virtual(v)) && shares(kL, v)) {
                b &= ~input::kL;
                break;
            }
    for (int f : {(int)kL, (int)kDDown}) {
        const uint32_t fb = action_bit(f);
        if (!(b & fb)) continue;
        for (int g = 0; g < kScreenshot; g++) {
            const uint32_t gb = action_bit(g);
            if (!gb || g == f || !(b & gb) || !shares(f, g)) continue;
            if (in_play) b &= ~fb;
            else b &= ~gb;
        }
    }
    return b;
}

void jump_from_legacy(Mapping& m, uint32_t vpad_bit) {
    for (int a = 0; a < kScreenshot; a++)
        if (action_bit(a) == vpad_bit) {
            m.keys[kJump] = m.keys[a];
            m.pad[kJump] = m.pad[a];
            return;
        }
}

// ---- JSON (just enough for this file: objects, arrays, strings, numbers, booleans, null)

namespace {
struct JsonMember;
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> arr;
    // not std::pair<std::string, Json>: libstdc++ rejects a pair of an incomplete type
    std::vector<JsonMember> obj;
    const Json* get(const char* k) const;
};
struct JsonMember {
    std::string key;
    Json value;
};
const Json* Json::get(const char* k) const {
    for (auto& [key, v] : obj)
        if (key == k) return &v;
    return nullptr;
}

struct Parser {
    const char* p;
    const char* end;
    std::string err;
    void ws() { while (p < end && isspace((unsigned char)*p)) p++; }
    bool fail(const char* what) {
        if (err.empty()) err = what;
        return false;
    }
    bool lit(const char* w) {
        size_t n = strlen(w);
        if ((size_t)(end - p) < n || memcmp(p, w, n)) return false;
        p += n;
        return true;
    }
    static void utf8(std::string& o, uint32_t c) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 0x3F)); }
        else { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | ((c >> 6) & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
    }
    bool str(std::string& o) {
        if (p >= end || *p != '"') return fail("expected string");
        p++;
        while (p < end && *p != '"') {
            if (*p == '\\') {
                if (++p >= end) break;
                char c = *p++;
                switch (c) {
                case 'n': o += '\n'; break;
                case 't': o += '\t'; break;
                case 'r': o += '\r'; break;
                case 'b': o += '\b'; break;
                case 'f': o += '\f'; break;
                case 'u': {
                    if (end - p < 4) return fail("bad \\u escape");
                    utf8(o, (uint32_t)strtoul(std::string(p, 4).c_str(), nullptr, 16));
                    p += 4;
                    break;
                }
                default: o += c;
                }
            } else o += *p++;
        }
        if (p >= end) return fail("unterminated string");
        p++;
        return true;
    }
    bool value(Json& v, int depth = 0) {
        if (depth > 32) return fail("nested too deep");
        ws();
        if (p >= end) return fail("unexpected end");
        if (*p == '{') {
            v.type = Json::Obj;
            p++;
            ws();
            if (p < end && *p == '}') { p++; return true; }
            for (;;) {
                ws();
                std::string k;
                if (!str(k)) return false;
                ws();
                if (p >= end || *p++ != ':') return fail("expected ':'");
                Json c;
                if (!value(c, depth + 1)) return false;
                v.obj.push_back({std::move(k), std::move(c)});
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == '}') { p++; return true; }
                return fail("expected ',' or '}'");
            }
        }
        if (*p == '[') {
            v.type = Json::Arr;
            p++;
            ws();
            if (p < end && *p == ']') { p++; return true; }
            for (;;) {
                Json c;
                if (!value(c, depth + 1)) return false;
                v.arr.push_back(std::move(c));
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == ']') { p++; return true; }
                return fail("expected ',' or ']'");
            }
        }
        if (*p == '"') { v.type = Json::Str; return str(v.s); }
        if (lit("true")) { v.type = Json::Bool; v.b = true; return true; }
        if (lit("false")) { v.type = Json::Bool; return true; }
        if (lit("null")) return true;
        char* e;
        v.n = strtod(p, &e);
        if (e == p) return fail("unexpected character");
        v.type = Json::Num;
        p = e;
        return true;
    }
};

std::string quote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if ((unsigned char)c < 0x20) {  // controller names come from devices: no raw control characters
            char u[8];
            snprintf(u, sizeof u, "\\u%04x", (unsigned char)c);
            o += u;
            continue;
        }
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o + "\"";
}
}  // namespace

static std::string preset_json(const PadPreset& p) {
    std::string out = "{\"gamecube\": " + std::string(p.gamecube ? "true" : "false");
    if (p.saved) {
        out += std::string(", \"automatic\": ") + (p.saved_auto ? "true" : "false") + ", \"previous\": [";
        for (int a = 0; a < kActionCount; ++a) out += std::string(a ? ", " : "") + quote(pad_id(p.previous[a]));
        out += "]";
    }
    return out + "}";
}
static PadPreset read_preset(const Json* j) {
    PadPreset p;
    if (!j || j->type != Json::Obj) return p;
    if (auto* g = j->get("gamecube"); g && g->type == Json::Bool) p.gamecube = g->b;
    if (auto* a = j->get("automatic"); a && a->type == Json::Bool) p.saved_auto = a->b;
    // a save from before the slow walk (issue #626) or the menu bindings (issue #858) lists fewer actions:
    // they had no controller input
    if (auto* a = j->get("previous"); a && a->type == Json::Arr && (a->arr.size() == kActionCount || a->arr.size() == kMenuConfirm ||
                                                              a->arr.size() == kSlowWalk)) {
        p.saved = true;
        p.previous.fill(kPadNone);
        for (int i = 0; i < (int)a->arr.size(); ++i) {
            const auto& v = a->arr[i];
            int b = v.type == Json::Str ? pad_from_id(v.s) : -1;
            if (b < 0) { p.saved = false; p.previous = {}; break; }
            p.previous[i] = b;
        }
    }
    return p;
}

std::string to_json(const Mapping& m) {
    std::string o = "{\n  \"version\": 2,\n  \"keyboard\": {\n";
    for (int a = 0; a < kActionCount; a++) {
        o += "    " + quote(action_id(a)) + ": [";
        bool first = true;
        for (int k : m.keys[a]) {
            if (k == kNoKey) continue;
            o += (first ? "" : ", ") + quote(key_id(k));
            first = false;
        }
        o += a + 1 < kActionCount ? "],\n" : "]\n";
    }
    o += "  },\n  \"controller\": {\n";
    for (int a = 0; a < kActionCount; a++) {
        o += "    " + quote(action_id(a)) + ": " + (m.pad[a] == kPadNone ? std::string("null") : quote(pad_id(m.pad[a])));
        o += a + 1 < kActionCount ? ",\n" : "\n";
    }
    // button prompts: written only when not the default, as face_layout
    static const char* const kPromptIds[] = {"auto", "original", "xbox", "playstation", "gamecube", "keyboard", "nintendo"};
    static const char* const kShoulderIds[] = {"auto", "nintendo", "numbered", "xbox"};
    std::string prompts;
    if (m.prompts != Mapping::Prompts::kAuto)
        prompts += std::string(",\n    \"button_prompts\": \"") + kPromptIds[(int)m.prompts] + "\"";
    if (m.shoulder_names != Mapping::ShoulderNames::kAuto)
        prompts += std::string(",\n    \"shoulder_names\": \"") + kShoulderIds[(int)m.shoulder_names] + "\"";
    // #584: "face_colours" when not Xbox; Off also keeps the older "button_colours": false, so an
    // older build reads it as off (GameCube reads there as on, the Xbox colours)
    if (m.face_colours == Mapping::FaceColours::kOff) prompts += ",\n    \"face_colours\": \"off\",\n    \"button_colours\": false";
    if (m.face_colours == Mapping::FaceColours::kGameCube) prompts += ",\n    \"face_colours\": \"gamecube\"";
    if (!m.prompt_text_colours) prompts += ",\n    \"button_text_colours\": false";
    // issue #267: written only when on (files without it stay as they were)
    if (m.background_controllers) prompts += ",\n    \"background_controllers\": true";
    // issue #757: written only when not Automatic
    if (m.home_button != Mapping::HomeButton::kAuto)
        prompts += std::string(",\n    \"home_button\": \"") + (m.home_button == Mapping::HomeButton::kOn ? "on" : "off") + "\"";
    // issue #604: written only when on
    if (m.invert_camera_x) prompts += ",\n    \"invert_camera_x\": true";
    if (m.l_turns_page) prompts += ",\n    \"l_turns_gamepad_page\": true";
    if (!m.settings_pause_page) prompts += ",\n    \"settings_pause_page\": false";
    if (m.slow_walk_share != kDefaultSlowWalk) {  // issue #626: older files and untouched ones stay without it
        char share[64];
        snprintf(share, sizeof share, ",\n    \"slow_walk_share\": %.3g", m.slow_walk_share);
        prompts += share;
    }
    char opt[320];
    snprintf(opt, sizeof opt,
             "  },\n  \"options\": {\n    \"format\": 2,\n    \"stick_deadzone\": %.3g,\n"
             "    \"left_stick_range\": %.3g,\n    \"right_stick_range\": %.3g,\n"
             "    \"skip_controller_selection\": %s,\n    \"invert_camera_y\": %s%s",
             m.deadzone, m.left_range, m.right_range, m.skip_controller_selection ? "true" : "false", m.invert_camera_y ? "true" : "false",
             m.face_auto ? ",\n    \"face_layout\": \"auto\"" : "");
    o += opt + prompts + std::string(",\n    \"file_select_quit\": ") + (m.file_select_quit ? "true" : "false") +
         (m.only_controller.empty() ? std::string() : ",\n    \"only_controller\": " + quote(m.only_controller)) + "\n  },\n";
    // per-controller bindings and the controllers that declined the setup (format 2)
    o += "  \"pad_preset\": " + preset_json(m.preset) + ",\n";
    o += "  \"controllers\": [";
    for (size_t i = 0; i < m.controllers.size(); i++) {
        const auto& c = m.controllers[i];
        o += std::string(i ? ",\n" : "\n") + "    {\"guid\": " + quote(c.guid) + ", \"name\": " + quote(c.name) + ", \"controller\": {";
        for (int a = 0; a < kActionCount; a++)
            o += std::string(a ? ", " : "") + quote(action_id(a)) + ": " + (c.pad[a] == kPadNone ? std::string("null") : quote(pad_id(c.pad[a])));
        o += "}, \"pad_preset\": " + preset_json(c.preset) + "}";
    }
    o += m.controllers.empty() ? "],\n" : "\n  ],\n";
    o += "  \"controller_setup_declined\": [";
    for (size_t i = 0; i < m.setup_declined.size(); i++) o += (i ? ", " : "") + quote(m.setup_declined[i]);
    o += "],\n  \"shortcuts_version\": " + std::to_string(kShortcutsVersion) + ",\n  \"shortcuts\": {\n";
    for (int a = 0; a < kShortcutCount; ++a) {
        const auto& b = m.shortcuts[a];
        o += "    " + quote(shortcut_info(a).id) + ": {\"keys\": [";
        for (int slot = 0; slot < 2; ++slot) {
            if (slot) o += ", ";
            const auto k = b.keys[slot];
            o += "{\"key\": " + (k.code == kNoKey ? std::string("null") : quote(key_id(k.code))) +
                ", \"modifiers\": " + std::to_string(k.mods) + "}";
        }
        o += "], \"hold\": " + quote(pad_id(b.hold)) + ", \"button\": " + quote(pad_id(b.button)) + "}";
        o += a + 1 < kShortcutCount ? ",\n" : "\n";
    }
    return o + "  }\n}\n";
}

bool from_json(const std::string& text, Mapping& out, std::string* error) {
    auto bad = [&](const std::string& e) { if (error) *error = e; return false; };
    Parser ps{text.data(), text.data() + text.size(), {}};
    Json root;
    if (!ps.value(root)) return bad("JSON: " + ps.err);
    ps.ws();
    if (ps.p != ps.end) return bad("JSON: trailing characters");
    if (root.type != Json::Obj) return bad("JSON: expected an object");
    Mapping m = Mapping::defaults();
    std::string warn;
    if (const Json* kb = root.get("keyboard"); kb && kb->type == Json::Obj) {
        for (auto& [id, v] : kb->obj) {
            int a = action_from_id(id);
            if (a < 0) { warn += "unknown input \"" + id + "\"; "; continue; }
            m.keys[a].fill(kNoKey);
            std::vector<const Json*> list;
            if (v.type == Json::Arr) for (auto& e : v.arr) list.push_back(&e);
            else if (v.type == Json::Str) list.push_back(&v);
            int slot = 0;
            for (const Json* e : list) {
                if (e->type != Json::Str) continue;
                int k = key_from_id(e->s);
                if (k == kNoKey) { warn += "unknown key \"" + e->s + "\"; "; continue; }
                if (reserved_key(k)) { warn += "key \"" + e->s + "\" is an app shortcut; "; continue; }
                if (slot < kKeysPerAction) m.keys[a][slot++] = k;
            }
        }
    }
    if (const Json* pc = root.get("controller"); pc && pc->type == Json::Obj) {
        for (auto& [id, v] : pc->obj) {
            int a = action_from_id(id);
            if (a < 0) { warn += "unknown input \"" + id + "\"; "; continue; }
            if (v.type == Json::Null) {
                if (a >= kA && a <= kY) {
                    warn += "null face binding " + id + " repaired to default; ";
                } else m.pad[a] = kPadNone;
                continue;
            }
            if (v.type != Json::Str) continue;
            int p = pad_from_id(v.s);
            if (p < 0) { warn += "unknown controller input \"" + v.s + "\"; "; continue; }
            m.pad[a] = p;
        }
    }
    const Json* fileVersion = root.get("version");
    if (!fileVersion || fileVersion->type != Json::Num || fileVersion->n < 2) {
        // format 1: Jump anywhere and the moon jump sat on the Wii U's L, whatever pressed it
        m.keys[kJump] = m.keys[kMoonJump] = m.keys[kL];
        m.pad[kJump] = m.pad[kMoonJump] = m.pad[kL];
    }
    if (const Json* list = root.get("controllers"); list && list->type == Json::Arr) {
        for (const Json& e : list->arr) {
            if (e.type != Json::Obj) continue;
            const Json* guid = e.get("guid");
            const Json* name = e.get("name");
            const Json* binds = e.get("controller");
            if (!guid || guid->type != Json::Str || !name || name->type != Json::Str) { warn += "controller without guid/name; "; continue; }
            Mapping::Controller c;
            c.preset = read_preset(e.get("pad_preset"));
            c.guid = guid->s;
            c.name = name->s;
            c.pad = m.pad;  // inputs missing from the profile: the shared binding
            if (binds && binds->type == Json::Obj)
                for (auto& [id, v] : binds->obj) {
                    const int a = action_from_id(id);
                    if (a < 0) { warn += "unknown input \"" + id + "\"; "; continue; }
                    if (v.type == Json::Null) { c.pad[a] = kPadNone; continue; }
                    if (v.type != Json::Str) continue;
                    const int p = pad_from_id(v.s);
                    if (p < 0) { warn += "unknown controller input \"" + v.s + "\"; "; continue; }
                    c.pad[a] = p;
                }
            bool dup = false;
            for (auto& o : m.controllers) dup |= o.guid == c.guid && o.name == c.name;
            if (!dup) m.controllers.push_back(std::move(c));
        }
    }
    if (const Json* list = root.get("controller_setup_declined"); list && list->type == Json::Arr)
        for (const Json& e : list->arr)
            if (e.type == Json::Str && std::find(m.setup_declined.begin(), m.setup_declined.end(), e.s) == m.setup_declined.end())
                m.setup_declined.push_back(e.s);
    if (const Json* op = root.get("options"); op && op->type == Json::Obj) {
        const Json* format = op->get("format");
        const bool legacy = !format || format->type != Json::Num || format->n < 2;
        if (const Json* d = op->get("stick_deadzone"); d && d->type == Json::Num) {
            // Old saves always wrote zero, the former default. Format 2 distinguishes a
            // deliberate zero from that default; saving writes the marker after migration.
            if (!(legacy && d->n == 0))
                m.deadzone = std::clamp((float)d->n, 0.0f, 0.9f);
        }
        // issue #40: missing keys keep the default 1.0 (no scaling)
        if (const Json* r = op->get("left_stick_range"); r && r->type == Json::Num)
            m.left_range = std::clamp((float)r->n, kMinStickRange, kMaxStickRange);
        if (const Json* r = op->get("right_stick_range"); r && r->type == Json::Num)
            m.right_range = std::clamp((float)r->n, kMinStickRange, kMaxStickRange);
        if (const Json* r = op->get("slow_walk_share"); r && r->type == Json::Num)  // issue #626
            m.slow_walk_share = std::clamp((float)r->n, kMinSlowWalk, kMaxSlowWalk);
        if (const Json* i = op->get("file_select_quit"); i && i->type == Json::Bool) m.file_select_quit = i->b;
        if (const Json* i = op->get("skip_controller_selection"); i && i->type == Json::Bool) m.skip_controller_selection = i->b;
        if (const Json* i = op->get("invert_camera_y"); i && i->type == Json::Bool) m.invert_camera_y = i->b;
        if (const Json* i = op->get("invert_camera_x"); i && i->type == Json::Bool) m.invert_camera_x = i->b;
        if (const Json* i = op->get("background_controllers"); i && i->type == Json::Bool) m.background_controllers = i->b;
        if (const Json* c = op->get("only_controller"); c && c->type == Json::Str) m.only_controller = c->s;
        if (const Json* h = op->get("home_button"); h && h->type == Json::Str)  // issue #757; unknown: Automatic
            m.home_button = h->s == "on" ? Mapping::HomeButton::kOn : h->s == "off" ? Mapping::HomeButton::kOff : Mapping::HomeButton::kAuto;
        if (const Json* i = op->get("l_turns_gamepad_page"); i && i->type == Json::Bool) m.l_turns_page = i->b;
        if (const Json* i = op->get("settings_pause_page"); i && i->type == Json::Bool) m.settings_pause_page = i->b;
        // only "automatic" is stored: the two manual presets are the shape of the face bindings
        if (const Json* f = op->get("face_layout"); f && f->type == Json::Str) m.face_auto = f->s == "auto";
        // button prompts (#143); an unknown value keeps the default
        if (const Json* p = op->get("button_prompts"); p && p->type == Json::Str) {
            if (p->s == "original") m.prompts = Mapping::Prompts::kOriginal;
            else if (p->s == "xbox") m.prompts = Mapping::Prompts::kXbox;
            else if (p->s == "playstation") m.prompts = Mapping::Prompts::kPlayStation;
            else if (p->s == "gamecube") m.prompts = Mapping::Prompts::kGameCube;
            else if (p->s == "keyboard") m.prompts = Mapping::Prompts::kKeyboard;
            else if (p->s == "nintendo") m.prompts = Mapping::Prompts::kNintendo;
            else if (p->s != "auto") warn += "unknown button_prompts \"" + p->s + "\"; ";
        }
        if (const Json* n = op->get("shoulder_names"); n && n->type == Json::Str) {
            if (n->s == "nintendo") m.shoulder_names = Mapping::ShoulderNames::kNintendo;
            else if (n->s == "numbered") m.shoulder_names = Mapping::ShoulderNames::kNumbered;
            else if (n->s == "xbox") m.shoulder_names = Mapping::ShoulderNames::kXbox;
            else if (n->s != "auto") warn += "unknown shoulder_names \"" + n->s + "\"; ";
        }
        // the older on/off "button_colours" (Xbox / Off), then "face_colours" over it (#584)
        if (const Json* c = op->get("button_colours"); c && c->type == Json::Bool)
            m.face_colours = c->b ? Mapping::FaceColours::kXbox : Mapping::FaceColours::kOff;
        if (const Json* c = op->get("face_colours"); c && c->type == Json::Str) {
            if (c->s == "off") m.face_colours = Mapping::FaceColours::kOff;
            else if (c->s == "xbox") m.face_colours = Mapping::FaceColours::kXbox;
            else if (c->s == "gamecube") m.face_colours = Mapping::FaceColours::kGameCube;
            else warn += "unknown face_colours \"" + c->s + "\"; ";
        }
        if (const Json* c = op->get("button_text_colours"); c && c->type == Json::Bool) m.prompt_text_colours = c->b;
    }
    m.preset = read_preset(root.get("pad_preset"));
    // Migration is one-way: an explicit shortcuts.Screenshot wins over the old Photo row.
    for (int i = 0; i < 2; ++i) m.shortcuts[kPhoto].keys[i] = {m.keys[kScreenshot][i], 0};
    // Legacy single-button controller screenshots retain their original path.
    const Json* versionValue = root.get("shortcuts_version");
    const double version = versionValue && versionValue->type == Json::Num ? versionValue->n : 0;
    if (const Json* sc = root.get("shortcuts"); sc && sc->type == Json::Obj) {
        for (int a = 0; a < kShortcutCount; ++a) {
            const Json* v = sc->get(shortcut_info(a).id);
            if (!v || v->type != Json::Obj) continue;
            auto& b = m.shortcuts[a];
            if (const Json* keys = v->get("keys"); keys && keys->type == Json::Arr) {
                b.keys = {};
                for (size_t i = 0; i < keys->arr.size() && i < 2; ++i) {
                    const auto& e = keys->arr[i];
                    const auto* key = e.get("key"); const auto* mods = e.get("modifiers");
                    if (key && key->type == Json::Str) {
                        int code = key_from_id(key->s);
                        if (code >= 0 && code < kInputCount) b.keys[i].code = code;
                    }
                    if (mods && mods->type == Json::Num && mods->n >= 0 && mods->n <= 15 && std::floor(mods->n) == mods->n)
                        b.keys[i].mods = int(mods->n);
                }
            }
            if (const Json* h = v->get("hold"); h && h->type == Json::Str) b.hold = std::max(0, pad_from_id(h->s));
            if (const Json* h = v->get("button"); h && h->type == Json::Str) b.button = std::max(0, pad_from_id(h->s));
            if (!b.button || b.hold == b.button) b.hold = b.button = kPadNone;
            // Old files could not edit the built-in Home shortcut. Make that implicit default visible.
            if (a == kSettings && !b.button && version < 2) b.button = kPadHome;
        }
    }
    // Files from before Esc opened Settings keep custom keys; the untouched old default (F1, plus
    // Cmd+, in the macOS app) becomes the current one, unless a game input already uses Esc. Cmd+, stays
    // available on macOS as the app menu's fixed Settings... key (gfx/menu_shortcuts.h).
    if (version < 3) {
        auto& keys = m.shortcuts[kSettings].keys;
        bool escUsed = false;
        for (int g = 0; g < kScreenshot; ++g) for (int v : m.keys[g]) escUsed |= v == kVK_Escape;
        for (int a = 0; a < kShortcutCount; ++a) for (auto k : m.shortcuts[a].keys) escUsed |= k.code == kVK_Escape;
        const bool legacy = keys[0] == ShortcutKey{kVK_F1} &&
            (keys[1] == ShortcutKey{} || keys[1] == ShortcutKey{kVK_ANSI_Comma, kModSuper});
        if (legacy && !escUsed) keys = shortcut_defaults()[kSettings].keys;
    }
    out = m;
    if (error) *error = warn;
    return true;
}

int json_version(const std::string& text) {
    Parser ps{text.data(), text.data() + text.size(), {}};
    Json root;
    if (!ps.value(root) || root.type != Json::Obj) return 1;
    const Json* v = root.get("version");
    return v && v->type == Json::Num && v->n >= 2 ? (int)v->n : 1;
}

bool load_file(const std::string& path, Mapping& out, std::string* error) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) {
        if (error) *error = strerror(errno);
        return false;
    }
    std::string text;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    fclose(f);
    return from_json(text, out, error);
}

static void mkdirs(const std::string& dir) {
    std::error_code ec; std::filesystem::create_directories(dir,ec);
}

bool save_file(const std::string& path, const Mapping& m) {
    size_t slash = path.rfind('/');
    if (slash != std::string::npos) mkdirs(path.substr(0, slash));
    std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    std::string text = to_json(m);
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = fclose(f) == 0 && ok;
    if (ok) ok = host::replace_file(tmp,path);  // atomic: never a half-written file
    if (!ok) remove(tmp.c_str());
    return ok;
}

std::string default_path() {
    // WWHD_CONTROLS=<file> uses another controls file (tests)
    if (const char* e = getenv("WWHD_CONTROLS"); e && *e) return e;
    return host::config_dir() + "/controls.json";
}

// ---- live mapping

static std::mutex g_mu;
static Mapping g_map = Mapping::defaults();
static std::atomic<uint32_t> g_gen{1};
static std::atomic<bool> g_skip_controller_selection{true};
static std::atomic<bool> g_background_controllers{false};
static std::atomic<Mapping::HomeButton> g_home_button{Mapping::HomeButton::kAuto};
static std::atomic<bool> g_file_select_quit{true};
static std::atomic<bool> g_invert_camera_y{false};
static std::atomic<bool> g_invert_camera_x{false};
static std::atomic<bool> g_l_turns_page{false};
static std::atomic<bool> g_settings_pause_page{true};
static std::atomic<float> g_slow_walk_share{kDefaultSlowWalk};
// format 1 (or no file) at startup: the old Jump anywhere button is still to be applied
static std::mutex g_legacy_mu;
static bool g_loaded = false, g_legacy = true;
static uint32_t g_legacy_bit = 0;
static std::mutex g_active_mu;
static std::string g_active_guid, g_active_name;
static std::atomic<int> g_active_family{(int)PadFamily::kUnknown};
static std::atomic<int> g_active_gamecube{-1};  // -1: no controller in use

// the dominant pad's labels as note_face_labels last reported them (its own lock: set_current
// takes g_mu)
static std::mutex g_labels_mu;
static FaceLabel g_labels[4] = {FaceLabel::kUnknown, FaceLabel::kUnknown, FaceLabel::kUnknown,
                                FaceLabel::kUnknown};

static std::atomic<int> g_family{(int)PadFamily::kUnknown};
static std::atomic<bool> g_gamecube_pad{false};

PadFamily pad_family() {
    const int active = g_active_family.load(std::memory_order_relaxed);
    return (PadFamily)(active != (int)PadFamily::kUnknown ? active : g_family.load(std::memory_order_relaxed));
}
void note_gamecube(bool detected) {
    if (g_gamecube_pad.exchange(detected, std::memory_order_relaxed) != detected)
        g_gen.fetch_add(1, std::memory_order_relaxed);
}
bool gamecube_pad() {
    const int active = g_active_gamecube.load(std::memory_order_relaxed);
    return active >= 0 ? active != 0 : g_gamecube_pad.load(std::memory_order_relaxed);
}

void note_face_labels(const FaceLabel labels[4]) {
    Mapping m = current();
    {
        std::lock_guard<std::mutex> lk(g_labels_mu);
        for (int i = 0; i < 4; i++) g_labels[i] = labels[i];
    }
    // the prompts follow the family (button_glyphs re-reads the style on a new generation). An
    // unplugged pad (all unknown) keeps the last family, as the Automatic face preset keeps its choice.
    if (const PadFamily f = pad_family_from_labels(labels);
        f != PadFamily::kUnknown && g_family.exchange((int)f, std::memory_order_relaxed) != (int)f)
        g_gen++;
    if (!m.face_auto) return;
    int out[4];
    if (!face_bindings_from_labels(labels, out)) return;
    bool changed = false;
    for (int i = 0; i < 4; i++) changed |= m.pad[kA + i] != out[i];
    if (!changed) return;
    for (int i = 0; i < 4; i++) m.pad[kA + i] = out[i];
    set_current(m);
}

void set_face_auto(Mapping& m, bool on) {
    m.face_auto = on;
    if (on) m.preset.gamecube = false;
    if (!on) return;
    int out[4];
    FaceLabel labels[4];
    {
        std::lock_guard<std::mutex> lk(g_labels_mu);
        for (int i = 0; i < 4; i++) labels[i] = g_labels[i];
    }
    if (face_bindings_from_labels(labels, out))  // none noted: the bindings wait for a pad
        for (int i = 0; i < 4; i++) m.pad[kA + i] = out[i];
}

void load_startup() {
    std::string path = default_path(), err;
    Mapping m;
    struct stat st;
    bool legacy = true;
    if (stat(path.c_str(), &st) == 0) {  // else no file yet: defaults
        if (load_file(path, m, &err)) {
            set_current(m, false);
            fprintf(stderr, "[input] controls loaded from %s%s%s\n", path.c_str(), err.empty() ? "" : ": ", err.c_str());
            if (FILE* f = fopen(path.c_str(), "rb")) {
                std::string text;
                char buf[4096];
                size_t n;
                while ((n = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
                fclose(f);
                legacy = json_version(text) < 2;
            }
        } else {
            fprintf(stderr, "[input] %s: %s; using default controls\n", path.c_str(), err.c_str());
        }
    }
    uint32_t bit = 0;
    {
        std::lock_guard<std::mutex> lk(g_legacy_mu);
        g_loaded = true;
        g_legacy = legacy;
        bit = std::exchange(g_legacy_bit, 0u);
    }
    if (bit) adopt_legacy_jump_button(bit);
}

void adopt_legacy_jump_button(uint32_t vpad_bit) {
    {
        std::lock_guard<std::mutex> lk(g_legacy_mu);
        if (!g_loaded) { g_legacy_bit = vpad_bit; return; }  // load_startup applies it
        if (!g_legacy) return;
        g_legacy = false;  // once
    }
    if (vpad_bit == input::kL) return;  // where format 1 already put it
    Mapping m = current();
    jump_from_legacy(m, vpad_bit);
    if (!(m == current())) {
        fprintf(stderr, "[input] Jump anywhere: the old button choice (%04X) became the Jump binding\n", vpad_bit);
        set_current(m);
    }
}

bool DeviceTracker::update(bool keys, bool pad, uint64_t now_ms) {
    const bool key_press = keys && !keys_held, pad_press = pad && !pad_held;
    keys_held = keys;
    pad_held = pad;
    // a press of one device alone names it; both at once (or none) leave the choice as it is
    if (key_press != pad_press) {
        const InputDevice pressed = key_press ? InputDevice::kKeyboardMouse : InputDevice::kController;
        pending = pressed == device ? InputDevice::kNone : pressed;  // the device in use again: stay
    }
    if (pending == InputDevice::kNone) return false;
    if (device != InputDevice::kNone && now_ms - switched_ms < kDwellMs) return false;
    device = pending;
    pending = InputDevice::kNone;
    switched_ms = now_ms;
    return true;
}

bool device_input_active(const input::PadState& s) {
    constexpr float kHalf = 0.5f;  // above stick drift and a thumb resting on the stick
    return s.buttons || s.virt || std::fabs(s.lx) > kHalf || std::fabs(s.ly) > kHalf || std::fabs(s.rx) > kHalf ||
           std::fabs(s.ry) > kHalf;
}

static std::mutex g_device_mu;
static DeviceTracker g_device;
static std::atomic<int> g_input_device{(int)InputDevice::kNone};

void note_device_input(const input::PadState& keys, const input::PadState& pad) {
    static const auto start = std::chrono::steady_clock::now();
    const uint64_t now = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - start).count();
    const bool k = device_input_active(keys), p = device_input_active(pad);
    InputDevice now_device;
    {
        std::lock_guard<std::mutex> lk(g_device_mu);
        if (!g_device.update(k, p, now)) return;
        now_device = g_device.device;
    }
    if (g_input_device.exchange((int)now_device, std::memory_order_relaxed) == (int)now_device) return;
    // (only Automatic prompts read it; a switch rebuilds the cached text once, button_glyphs::style)
    if (current().prompts == Mapping::Prompts::kAuto)
        fprintf(stderr, "[input] Automatic prompts: %s\n",
                now_device == InputDevice::kKeyboardMouse ? "keyboard / mouse" : "controller");
    g_gen++;
}

InputDevice input_device() { return (InputDevice)g_input_device.load(std::memory_order_relaxed); }

void set_input_device_for_test(InputDevice d) {
    {
        std::lock_guard<std::mutex> lk(g_device_mu);
        g_device = DeviceTracker{};
        g_device.device = d;
    }
    if (g_input_device.exchange((int)d, std::memory_order_relaxed) != (int)d) g_gen++;
}

void set_active_controller(const std::string& guid, const std::string& name, PadFamily family, bool gamecube) {
    const bool none = guid.empty() && name.empty();
    const int f = none ? (int)PadFamily::kUnknown : (int)family, gc = none ? -1 : (int)gamecube;
    std::lock_guard<std::mutex> lk(g_active_mu);
    if (g_active_guid == guid && g_active_name == name && g_active_family.load(std::memory_order_relaxed) == f &&
        g_active_gamecube.load(std::memory_order_relaxed) == gc)
        return;
    g_active_guid = guid;
    g_active_name = name;
    g_active_family.store(f, std::memory_order_relaxed);
    g_active_gamecube.store(gc, std::memory_order_relaxed);
    g_gen++;  // the game's prompts follow the controller in use (button_glyphs::style)
}
void active_controller(std::string& guid, std::string& name) {
    std::lock_guard<std::mutex> lk(g_active_mu);
    guid = g_active_guid;
    name = g_active_name;
}

Mapping current() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_map;
}

void set_current(const Mapping& requested, bool save) {
    Mapping m = requested;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (m.shortcuts[kPhoto] == g_map.shortcuts[kPhoto] && m.keys[kScreenshot] != g_map.keys[kScreenshot])
            for (int i = 0; i < 2; ++i) m.shortcuts[kPhoto].keys[i] = {m.keys[kScreenshot][i], 0};
    }

    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_map = m;
        // Publish the camera's cached option in the same writer order as the
        // mapping shown by Controls. Publishing after unlocking lets an older
        // writer overwrite a newer value, leaving the camera inverted while
        // current().invert_camera_y is false until another mapping update.
        g_invert_camera_y = m.invert_camera_y;
        g_invert_camera_x = m.invert_camera_x;
    }
    g_skip_controller_selection = m.skip_controller_selection;
    g_background_controllers = m.background_controllers;
    g_home_button = m.home_button;
    g_file_select_quit = m.file_select_quit;
    g_l_turns_page = m.l_turns_page;
    g_settings_pause_page = m.settings_pause_page;
    g_slow_walk_share = m.slow_walk_share;
    g_gen++;
    if (save && !save_file(default_path(), m))
        fprintf(stderr, "[input] could not save controls to %s\n", default_path().c_str());
}

uint32_t generation() { return g_gen.load(); }

void set_menu_context(bool menus) {
    if (g_menu_context.exchange(menus, std::memory_order_relaxed) == menus) return;
    // only a set with menu bindings looks different in menus: then the prompts are rebuilt once (button_glyphs)
    const Mapping m = current();
    bool any = has_menu_bindings(m);
    for (const auto& c : m.controllers) any = any || menu_pads(c.pad)[0] != kPadNone || menu_pads(c.pad)[1] != kPadNone;
    if (any) g_gen++;
}
bool file_select_quit() { return g_file_select_quit.load(std::memory_order_relaxed); }
bool skip_controller_selection() { return g_skip_controller_selection.load(std::memory_order_relaxed); }
bool background_controllers() { return g_background_controllers.load(std::memory_order_relaxed); }
Mapping::HomeButton home_button() { return g_home_button.load(std::memory_order_relaxed); }
bool invert_camera_y() { return g_invert_camera_y.load(std::memory_order_relaxed); }
bool invert_camera_x() { return g_invert_camera_x.load(std::memory_order_relaxed); }
bool settings_pause_page() { return g_settings_pause_page.load(std::memory_order_relaxed); }
float slow_walk_share() { return g_slow_walk_share.load(std::memory_order_relaxed); }
bool l_turns_page() { return g_l_turns_page.load(std::memory_order_relaxed); }

}  // namespace input_map
