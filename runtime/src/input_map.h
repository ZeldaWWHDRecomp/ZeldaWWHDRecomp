// Controls mapping: which keyboard/mouse and host-controller inputs drive each Wii U GamePad input.
//
// Plain C++ (no AppKit) so it can be unit-tested (runtime/tools/input_map_test.cpp). input.mm
// evaluates the current mapping on every read; the Controls window (gfx/controls_ui.mm) edits it.
// Persisted as JSON in ~/Library/Application Support/WWHD/controls.json ($WWHD_CONTROLS overrides).
//
// Format 2 (P6 of the controls plan; idea from the GreenNaugahyde Android fork, reimplemented):
//   - per-controller bindings: "controllers": [{"guid", "name", "controller": {...}}]. A controller
//     uses the profile with its SDL GUID and name, else one with its GUID, else one with its name (a
//     host without GUIDs, or the same model on another bus), else the shared "controller" bindings;
//   - the virtual actions Jump and MoonJump (Jump anywhere, the moon jump) and SlowWalk (issue #626:
//     held, the left stick walks at "slow_walk_share" of its tilt): bound like Wii U buttons, never sent
//     to the game (input::PadState::virt);
//   - "options": "l_turns_gamepad_page" (written only when on) and the controllers that asked not to
//     be offered the controller setup again ("controller_setup_declined").
// A format 1 file (no "version": 2) reads as before; its Jump and MoonJump take the inputs of the
// Wii U's L (where both mods used to sit), and the old Jump anywhere button choice is applied by
// adopt_legacy_jump_button().
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "input.h"

namespace input_map {

// Wii U GamePad / Pro Controller inputs, in the order the Controls window lists them, then the app
// actions that are bound the same way (no VPAD bit; the hosts act on them, see screenshot.h)
enum Action : int {
    kA, kB, kX, kY, kL, kR, kZL, kZR, kPlus, kMinus, kHome,
    kDUp, kDDown, kDLeft, kDRight, kStickLClick, kStickRClick,
    kLUp, kLDown, kLLeft, kLRight,   // left stick (move)
    kRUp, kRDown, kRLeft, kRRight,   // right stick (camera)
    kScreenshot,                     // app action, not a GamePad input: save a screenshot (screenshot.h)
    kJump, kMoonJump,                // virtual inputs (input::kVirt*): Jump anywhere, the moon jump
    kSlowWalk,                       // virtual input (issue #626): held, the left stick is scaled (apply_slow_walk)
    kMenuConfirm, kMenuBack,         // issue #858: the menus' A and B (menu_buttons); unbound: A and B themselves
    kActionCount
};
constexpr int kFirstVirtual = kJump;
inline bool is_virtual(int a) { return a == kJump || a == kMoonJump || a == kSlowWalk; }
// Jump anywhere and the moon jump: one input may carry both (the moon jump wins while it is on); the slow
// walk is held with other inputs, so it shares an input with neither
inline bool is_jump(int a) { return a == kJump || a == kMoonJump; }
// a Wii U button the game does not use while Link plays (L only turns the GamePad page, d-pad down
// is free): a virtual action or a moved item button may share its input (see play_buttons)
inline bool free_in_play(int a) { return a == kL || a == kDDown; }
inline bool is_item_action(int a) { return a == kX || a == kY || a == kR; }
// Menu confirm / Menu back (issue #858): no VPAD bit of their own. Outside play (title, file select, menus,
// talks, choices) their inputs press the Wii U's A / B and nothing else; unbound, A / B's own inputs do.
inline bool is_menu(int a) { return a == kMenuConfirm || a == kMenuBack; }
inline int menu_target(int a) { return a == kMenuConfirm ? kA : a == kMenuBack ? kB : -1; }
uint32_t action_virtual(int a);   // input::kVirt* bit, 0 for the others
const char* action_id(int a);     // JSON key, e.g. "ZL", "LeftStickUp"
const char* action_label(int a);  // for the UI, e.g. "Left stick ↑ (move)"
uint32_t action_bit(int a);       // VPAD button bit, 0 for stick directions
int action_from_id(const std::string& id);  // -1 if unknown

// Host controller inputs (GameController extended gamepad, named by Xbox position)
enum Pad : int {
    kPadNone,
    kPadA, kPadB, kPadX, kPadY, kPadLB, kPadRB, kPadLT, kPadRT,
    kPadMenu, kPadOptions, kPadHome, kPadL3, kPadR3,
    kPadDUp, kPadDDown, kPadDLeft, kPadDRight,
    kPadLSUp, kPadLSDown, kPadLSLeft, kPadLSRight,
    kPadRSUp, kPadRSDown, kPadRSLeft, kPadRSRight,
    kPadCapture, kPadRightPaddle1, kPadLeftPaddle1, kPadRightPaddle2, kPadLeftPaddle2, kPadTouchpad,
    kPadMisc2, kPadMisc3, kPadMisc4, kPadMisc5, kPadMisc6,
    kPadGCL, kPadGCR, kPadStartUp, kPadStartDown, kPadStartLeft, kPadStartRight,
    kPadCount
};
const char* pad_id(int p);     // JSON value, e.g. "LeftTrigger"
const char* pad_label(int p);  // for the UI
int pad_from_id(const std::string& id);  // -1 if unknown

// Keyboard: macOS virtual key codes (kVK_*), 0..255; mouse inputs use 256..262.
// Mouse IDs share the two keyboard binding slots, above the legacy 0..255 key range.
constexpr int kMouse1 = 256, kMouse2 = 257, kMouse3 = 258, kMouse4 = 259, kMouse5 = 260;
constexpr int kWheelUp = 261, kWheelDown = 262, kInputCount = 263;
constexpr int kNoKey = -1;
constexpr int kKeysPerAction = 2;
std::string key_id(int code);     // JSON value, e.g. "K", "Space", "LeftShift"; "Key93" for unnamed codes
std::string key_label(int code);  // for the UI, e.g. "Left Shift", "↑"
int key_from_id(const std::string& id);  // kNoKey if unknown

// Keys the app already uses as single-key shortcuts (menu_hotkey in gfx/menu.mm) or that the
// Controls window reserves (Escape cancels a capture). Returns what the key does, or nullptr.
const char* reserved_key(int code);

constexpr float kMinStickRange = 1.0f, kMaxStickRange = 1.5f;
// Slow walk (issue #626): the share of the left stick's length while its input is held
constexpr float kMinSlowWalk = 0.1f, kMaxSlowWalk = 0.9f, kDefaultSlowWalk = 0.3f;

// Host actions share controls.json, but do not drive GamePad inputs.
enum Shortcut { kSettings, kFullscreen, kPhoto, kQuit, kSave1, kSave2, kSave3, kSave4, kSave5,
    kLoad1, kLoad2, kLoad3, kLoad4, kLoad5, kResolution, kAO, kAOHires, kAniso,
    kInterpolation, kFXAA,
#if WWHD_ONLINE
    kEmote1, kEmote2, kEmote3, kEmote4, kEmote5, kChat, kTalk,
#endif
    kPiP, kPerformance, kMute, kVolumeDown, kVolumeUp,
    kAimStick,  // switches First-person aiming: Right stick (HD) / Left stick (classic) (#666; unbound)
    kShowHud,   // brings the faded HUD back for 5 s (#453; unbound; mods::hud_show_all)
    kMark,      // the world editor's test mode: mark the spot shown, with a note (editor/marks.h; F9)
    kShortcutCount };
enum KeyModifier { kModShift = 1, kModCtrl = 2, kModAlt = 4, kModSuper = 8 };
struct ShortcutKey {
    int code = kNoKey, mods = 0;
    bool operator==(const ShortcutKey&) const = default;
};
struct ShortcutBinding {
    std::array<ShortcutKey, 2> keys{};
    int hold = kPadNone, button = kPadNone;
    bool operator==(const ShortcutBinding&) const = default;
};
struct ShortcutInfo { const char* id; const char* name; const char* group; ShortcutKey primary, alternate; int button = kPadNone; };
const ShortcutInfo& shortcut_info(int action);
std::array<ShortcutBinding, kShortcutCount> shortcut_defaults();
// controls.json "shortcuts_version": 2 shows Home under Settings, 3 moves an untouched F1 Settings key to Esc + F1.
constexpr int kShortcutsVersion = 3;
std::string shortcut_key_label(ShortcutKey key);

struct PadPreset {
    bool gamecube = false;
    bool saved = false, saved_auto = false;
    std::array<int, kActionCount> previous{};
    bool operator==(const PadPreset&) const = default;
};

struct Mapping {
    PadPreset preset;
    std::array<ShortcutBinding, kShortcutCount> shortcuts = shortcut_defaults();
    std::array<std::array<int, kKeysPerAction>, kActionCount> keys;  // kNoKey = empty slot
    std::array<int, kActionCount> pad;                                // kPadNone = unbound
    // Real sticks do not reliably return exact zero. In particular, a tiny residual zoom input
    // keeps the Picto Box's zoom-blur preset active. Format 2 saves preserve an explicit zero;
    // unmarked saves migrate the former zero default to this value.
    float deadzone = 0.15f;         // radial dead zone for controller sticks, 0..0.9
    // Stick range (issue #40), per stick, kMinStickRange..kMaxStickRange. Applied after the dead
    // zone: the stick vector's length is multiplied by the range and capped at 1, direction kept,
    // so a worn stick that only reaches 0.9 delivers full deflection at about 1.11.
    float left_range = 1.0f;
    float right_range = 1.0f;
    // Slow walk (issue #626): while kSlowWalk is held the left stick's final vector (after the dead zone
    // and range) is scaled to this share, kMinSlowWalk..kMaxSlowWalk. "slow_walk_share", written when
    // not the default.
    float slow_walk_share = kDefaultSlowWalk;
    bool file_select_quit = true; // show the controller/mouse Quit button on file select
    bool skip_controller_selection = true; // title: choose the configured Wii U controller
    // Issue #267: controllers keep driving the game while no game window has the focus (a second
    // screen, streaming, remote play). Controllers only: keyboard and mouse are still released on
    // focus loss. Off by default; the host applies it (SDL's background-events hint, GameController's
    // shouldMonitorBackgroundEvents).
    bool background_controllers = false;
    // Controls > Controller > "Use only one controller" (platform/pad_choice.h's text; empty: every
    // controller): this copy reads that one and ignores the others, also while its window is not in
    // front. "only_controller", written only when set.
    std::string only_controller;
    // Controls > Controller > "Home / Guide button" (issue #757): Automatic (the default) reads the
    // controller's Home / Guide button except in Steam's Gaming Mode (gamescope, platform/gaming_mode.h),
    // where it is Steam's button (Steam on a Steam Deck) and opened Settings over Steam's own menu; On
    // and Off read it always / never. "home_button": "on" / "off", written when not Automatic.
    enum class HomeButton : uint8_t { kAuto, kOn, kOff };
    HomeButton home_button = HomeButton::kAuto;
    // Camera only (issue #167): applied where the game's camera reads the right stick
    // (camera_invert.h, mods/camera.cpp), never to the stick itself, so the baton is not inverted
    bool invert_camera_y = false;
    // The same for left/right (issue #604): the camera's reads of the right stick's X
    bool invert_camera_x = false;
    bool face_auto = false;         // Automatic face preset: follow the dominant pad's labels
    // In-game button prompts (issues #110, #141, #143; runtime/src/button_glyphs.cpp)
    enum class Prompts : uint8_t { kAuto, kOriginal, kXbox, kPlayStation, kGameCube, kKeyboard, kNintendo };
    enum class ShoulderNames : uint8_t { kAuto, kNintendo, kNumbered, kXbox };
    Prompts prompts = Prompts::kAuto;            // in-game face-button look
    ShoulderNames shoulder_names = ShoulderNames::kAuto;
    // Face button colours (#584): Off (the game's white buttons), Xbox (green A, red B, blue X, yellow Y) or
    // GameCube (the GameCube controller's colours: green A, red B, grey X and Y) on the Xbox and Nintendo looks. The
    // PlayStation shapes keep their own colours with Xbox and GameCube. Saved as "face_colours" (not the
    // default only); the older "button_colours" bool reads as Xbox (true) or Off (false).
    enum class FaceColours : uint8_t { kOff, kXbox, kGameCube };
    FaceColours face_colours = FaceColours::kXbox;
    // Controls > Controller > "L turns the GamePad page" (off): in play the game reads L only to turn
    // its GamePad screen between Items and Map; off, an input that presses L and a Jump / moon jump
    // that acts (its mod or cheat on) only jumps in play; L on its own always reaches the game
    // (play_buttons, issue #406)
    bool l_turns_page = false;
    bool settings_pause_page = true; // offer the settings page in the pause menu
    // per-controller bindings (format 2): see profile_index()
    struct Controller {
        std::string guid;   // SDL GUID (32 hex digits); empty on hosts without one (AppKit)
        std::string name;   // as the host names the controller
        std::array<int, kActionCount> pad{};
        PadPreset preset;
        bool operator==(const Controller&) const = default;
    };
    std::vector<Controller> controllers;
    std::vector<std::string> setup_declined;  // controller_key()s that asked "Don't ask again"
    bool prompt_text_colours = true;             // action words in their button's colour; off keeps the game's
    static Mapping defaults();
    bool operator==(const Mapping&) const = default;
};

// GameCube physical inputs are SDL's AXBY convention (A south, X east, B west, Y north).
// Old PC-mode SDL database mappings without GameCube classification, and native Apple
// GameCube framework elements, use ABXY instead. Existing host inputs are never normalized.
bool is_gamecube(bool sdl_gamecube_type, uint16_t vendor, uint16_t product);
bool legacy_gamecube_faces(const input::ControllerInfo& controller);
void apply_gamecube(Mapping& m, bool legacy_pc_faces = false);
bool restore_pad_preset(Mapping& m);  // one retained pre-preset set, persisted in controls.json
// Recognized GameCube pads get a complete private layout; existing profiles are retained.
bool auto_gamecube(Mapping& m, const std::string& guid, const std::string& name,
                   bool detected, bool legacy_pc_faces = false);
// Which host face buttons drive the Wii U's A/B/X/Y (issue #78). Not stored: it is the shape of
// the four face bindings, so a hand-edited mapping simply reads back as kCustom.
//   kPosition (default): by position — the bottom host button (Xbox A) is the Wii U's B, the right
//     one (Xbox B) is the Wii U's A, and X/Y are swapped the same way (Nintendo layout).
//   kLabels: by label — the host button named A is the Wii U's A (Xbox convention: A accepts,
//     B goes back; the X and Y items follow the printed labels too).
//   kCustom: the four face bindings match neither preset.
enum class FaceLayout { kPosition, kLabels, kCustom };
FaceLayout face_layout(const Mapping& m);
void apply_face_layout(Mapping& m, FaceLayout layout);  // rewrites pad[kA..kY]; kCustom is a no-op
const char* face_layout_label(FaceLayout l);            // for the UI
// the controller input that is the Wii U's A, B, X or Y (action kA..kY) in the current mapping, for
// the overlay's own menus and on-screen keyboard (confirm/back as in the game); unbound: by position
int face_input(int action);

// The Automatic preset (the follow-up to #97): the four face bindings follow whatever is printed
// on the dominant controller's buttons, so an Xbox pad plays by label and a Nintendo pad by
// position (where the two agree). face_auto is the one preset state that is stored — the two
// manual presets stay the shape of the four bindings — and the shape it resolved to is what
// face_layout() reports, so the drawings and the manual presets keep working unchanged.
// The labels of one pad's four face buttons, in the order the Pad enum names them (by Xbox
// position): [0] south (A), [1] east (B), [2] west (X), [3] north (Y). Cross/Circle/Square/
// Triangle are the PlayStation names for those same four letters.
enum class FaceLabel { kUnknown, kA, kB, kX, kY, kCross, kCircle, kSquare, kTriangle };

// The letter one button has printed on it, from the name a host gives it: an SF Symbol name
// ("a.circle", "xmark.circle", "square.circle.fill", "x.square.fill") or a localized name
// ("Button A", "Cross Button"). The first dot-separated component is the symbol's own name and
// what follows is decoration — so "square.circle" is Square (X) and not Circle (B) — and words
// like "button" are ignored in a free-form name. kUnknown when the name says nothing.
FaceLabel face_label_from_text(const char* text);

// GameController's Nintendo face elements use printed letters, unlike our positional Pad
// inputs. A single sideways Joy-Con has a different permutation from a Pro / paired pad.
// Name parsing and routing are pure so macOS hardware is not needed for regression tests.
enum class AppleFaceLayout { kStandard, kNintendo, kJoyConSingle };
AppleFaceLayout apple_face_layout(const char* product_category, const char* vendor_name);
int apple_face_input(AppleFaceLayout layout, int pad);  // non-face inputs pass through
void apple_face_labels(AppleFaceLayout layout, FaceLabel labels[4]);  // raw A/B/X/Y -> positions
// A pad whose buttons do not name themselves (older MFi, some HID): its family's letters by position
// (south, east, west, north) guessed from what it says it is; `out` untouched when that says nothing.
void family_face_labels(const char* vendor_name, const char* product_category, FaceLabel out[4]);
bool gamecube_named(const char* vendor_name, const char* product_category);
// A GameController element by its name (GCInputNames.h: "Button A", "Left Shoulder", "Trigger"), for the
// pads macOS lists without the extended gamepad profile (some GameCube adapters, arcade sticks, generic
// HID pads; issue #556): the controller input a button is (kPadNone: a name we don't know), and what a
// direction pad is. Face buttons come back as raw A/B/X/Y; apple_face_input puts them in place.
int apple_button_input(const char* element_name);
enum class AppleDpad { kNone, kDpad, kLeftStick, kRightStick };
AppleDpad apple_dpad_kind(const char* element_name);
// A GameController pad known only by its names (the iPhone GamePad's controller, remote_pad.h): the
// letters by position from its buttonA/B/X/Y names, else its family's.
void named_face_labels(const char* vendor_name, const char* product_category, const char* const faces[4],
                       FaceLabel labels[4]);
// A possible pre-#181 manual workaround; report it, never silently overwrite an intentional
// by-label choice (or a shared mapping used with another controller).
bool apple_face_workaround(const Mapping& m, AppleFaceLayout layout);

// The face bindings a pad with these labels asks for: each printed letter drives the Wii U button
// of that letter (Cross is A, Circle is B, and so on). A letter no button carries falls back to the
// by-position preset. Returns false and leaves `out` alone when no label is known at all (there is
// nothing to follow).
bool face_bindings_from_labels(const FaceLabel labels[4], int out[4]);

// The platform hosts call this whenever the dominant controller's labels may have changed
// (connect, disconnect, startup). With face_auto on it rewrites pad[kA..kY] and saves; otherwise
// it only remembers the labels for the next set_face_auto. An all-unknown report changes nothing.
void note_face_labels(const FaceLabel labels[4]);

// Turn the Automatic preset on or off on `m`. On rewrites pad[kA..kY] from the labels
// note_face_labels last reported (a mapping is ready before the next pad connects); with none
// reported the bindings stay as they are. apply_face_layout turns it off: a preset is a choice.
void set_face_auto(Mapping& m, bool on);

// A pad's family, from its face labels: PlayStation when it names Cross/Circle/Square/Triangle,
// Xbox when its bottom button is A, Nintendo when it is B.
enum class PadFamily { kUnknown, kXbox, kPlayStation, kNintendo };
// The dominant device GameCube-adapter identity, separate from its face labels.
void note_gamecube(bool detected);
PadFamily pad_family_from_labels(const FaceLabel labels[4]);
// The pad Automatic prompts describe: the controller in use (set_active_controller), else the
// dominant pad (note_gamecube, note_face_labels). A pad in use with unknown labels takes the
// dominant pad's family.
bool gamecube_pad();
PadFamily pad_family();

// What the in-game button prompts look like (button_glyphs.cpp draws it). Resolved from the
// mapping and the pad family; pure, so input_map_test and button_glyphs_test can cover it.
//   face: appearance and host-button identities follow the resolved face bindings. Automatic
//     follows Xbox/PlayStation and detected GameCube adapters; other Nintendo/unknown pads retain
//     original icons unless by label selects its existing Xbox fallback.
//     By label retains its existing Xbox fallback. Original never changes face prompts.
//     Duplicate or non-face bindings, or two actions that both left the faces, cannot describe a
//     four-button picture and keep the game's own complete icon set.
//     A face button taken by Jump anywhere, the moon jump or Slow walk keeps its face (the action
//     there moved off the faces to make room), so that remap leaves the whole prompt look as it
//     was; the moved action's prompt names the button that now carries the virtual action, which
//     this path cannot draw truthfully.
//     Nintendo (#584) is drawn as the Xbox look (kXbox: the game's letters, tinted), but `buttons`
//     are the letters printed on a pad with A right, B bottom, X top and Y left, and `spots` their
//     places there. Host inputs are named by position, so the letter is the one printed at the
//     bound position. By label is the exception: on a pad not known as a Nintendo one it means
//     that the input named A is the button printed A (Android handhelds that send their printed
//     letters), so A stays A, on the right.
//   shoulders: Automatic follows the face style (Xbox: LB/RB/LT/RT, PlayStation: L1/R1/L2/R2,
//     GameCube: L/R/Z; Original and Nintendo: the game's L/R/ZL/ZR; a fixed choice applies with any face layout.
enum class FaceStyle : uint8_t { kOriginal, kXbox, kPlayStation, kGameCube, kKeyboard };
enum class ShoulderStyle : uint8_t { kOriginal, kNumbered, kXbox, kGameCube };
struct PromptStyle {
    FaceStyle face = FaceStyle::kOriginal;
    bool colours = false;         // face colours (only with a face style)
    bool gamecube_colours = false;  // the Xbox or Nintendo look in the GameCube palette (icons and text; #584)
    bool text_colours = false;    // action words in their button's colour (only with a face style)
    ShoulderStyle shoulders = ShoulderStyle::kOriginal;
    bool positions = false;       // by label's look: the HUD cluster follows the host face buttons
    std::array<int, 4> buttons = {0, 1, 2, 3};  // Wii U face -> host A/B/X/Y, the printed letter (Nintendo), or identity for GameCube art
    std::array<int, 4> spots = {0, 1, 2, 3};    // HUD cluster: Wii U face -> destination spot
    bool active() const { return face != FaceStyle::kOriginal || shoulders != ShoulderStyle::kOriginal; }
    bool operator==(const PromptStyle&) const = default;
};
// The device Automatic prompts describe (#731): the keyboard and mouse after a bound key or mouse
// button did something in the game, a controller after a controller press; none before either.
enum class InputDevice : uint8_t { kNone, kController, kKeyboardMouse };
// Automatic with kKeyboardMouse resolves to the keyboard / mouse look (FaceStyle::kKeyboard).
PromptStyle prompt_style(const Mapping& m, PadFamily family, InputDevice device = InputDevice::kNone);
// Which device was used last, with hysteresis (pure: input_map_test covers it). update() takes one
// poll: whether a bound key / mouse button (or a key-driven stick) acts on the game, whether a
// controller does (a button, a trigger or a stick past half way, so drift and a resting stick never
// count), and a clock in milliseconds. Only a new press switches (a key or a stick still held from
// before does not), a press of both at once keeps the device, and after a switch the other device
// waits kDwellMs: a press inside that time switches when it ends unless the first device pressed
// again meanwhile. So prompts never flicker when both are in hand. Returns true when it switched.
struct DeviceTracker {
    static constexpr uint64_t kDwellMs = 400;
    InputDevice device = InputDevice::kNone, pending = InputDevice::kNone;
    uint64_t switched_ms = 0;
    bool keys_held = false, pad_held = false;
    bool update(bool keys, bool pad, uint64_t now_ms);
};
// Whether a game input state counts as a press for DeviceTracker (buttons, Jump-style keys, a
// stick past half way).
bool device_input_active(const input::PadState& s);
// Hosts, once per game input poll: the keyboard / mouse part and the controller part of the state.
// A switch bumps generation(), so the cached prompt look follows it.
void note_device_input(const input::PadState& keys, const input::PadState& pad);
InputDevice input_device();
void set_input_device_for_test(InputDevice d);  // tests: a fresh tracker on `d`
// Whether the two colour options change the prompts of a resolved look, so the settings can dim
// them where they do nothing (#584; the saved choices are kept): face button colours and coloured
// face button text with the Xbox, Nintendo and PlayStation looks. The GameCube look always has its own
// colours and the game's word colours (white with a blue outline, as on the GameCube); the
// original look and keyboard / mouse ignore both.
// The GameCube palette is for the Xbox and Nintendo looks; the PlayStation shapes keep their own colours with it
// (no pad has GameCube-coloured shapes), which face_colours_shapes_note() says.
inline bool face_colours_apply(const PromptStyle& s) { return s.face == FaceStyle::kXbox || s.face == FaceStyle::kPlayStation; }
inline bool text_colours_apply(const PromptStyle& s) { return face_colours_apply(s); }
inline const char* face_colours_note() { return "Xbox, Nintendo and PlayStation looks only"; }
inline const char* text_colours_note() { return "Xbox, Nintendo and PlayStation looks only"; }
inline const char* face_colours_shapes_note() { return "PlayStation shapes keep their own colours"; }
// The PlayStation look with the GameCube choice: shown in its own colours, so the settings say so
inline bool face_colours_shapes(const Mapping& m, const PromptStyle& s) {
    return s.face == FaceStyle::kPlayStation && m.face_colours == Mapping::FaceColours::kGameCube;
}
const char* face_colours_label(Mapping::FaceColours c);  // for the UI: "Off", "Xbox", "GameCube"
// The face layout after putting back a face taken by a virtual action (Jump anywhere, the moon jump
// or Slow walk; from whichever of them holds it); the bindings' own layout when no single set can be
// put back.
// The Controls drawings read it, so that remap does not change their letter arrangement. With
// Nintendo prompts it is by position: those drawings always have A right and B at the bottom.
FaceLayout recovered_face_layout(const Mapping& m);
// The game's prompts: prompt_style of the bindings the controller in use plays with (active_view)
// and the pad family. generation() bumps when the controller in use changes, so a cached style
// follows a switch to a controller with other bindings.
PromptStyle active_prompt_style();
// Where each Wii U face's HUD button is drawn, so the cluster matches the pad: an action on a
// host face button takes that button's spot (Xbox A south is where the game draws B, and so on);
// any other action keeps its own spot if it is free, else takes the first free one (A, B, X, Y).
std::array<int, 4> hud_spots(const Mapping& m);
const char* prompts_label(Mapping::Prompts p);              // for the UI
const char* shoulder_names_label(Mapping::ShoulderNames n);  // for the UI

// Rewrite one controller binding. A hand-edited face binding (kA..kY) drops the Automatic preset,
// so a custom binding is not overwritten when the next pad connects.
void set_pad_binding(Mapping& m, int action, int pad);

// actions (other than `except`) that use this key / controller input
std::vector<int> key_users(const Mapping& m, int code, int except = -1);
std::vector<int> pad_users(const Mapping& m, int pad, int except = -1);
// true if a key or the controller input bound to `a` is also bound to another action
bool has_conflict(const Mapping& m, int a);
// keys + controller inputs bound to more than one action (each counted once)
int conflict_count(const Mapping& m);
// short labels for compact UI chips, e.g. "L ⇧", "Num 5" / "LB", "LS ↑"
std::string key_short_label(int code);
// ASCII labels for game-font keycaps; first bound slot, or an explicit unbound label.
int prompt_key_code(const Mapping& m, int action);
std::string prompt_key_label(const Mapping& m, int action);
const char* pad_short_label(int p);

// Evaluate a mapping. keys[code] = held (count entries, 256 for legacy keyboard callers).
// values[p] = 0..1 for each Pad input (max over controllers).
input::PadState keyboard_state(const Mapping& m, const bool* keys, int count = 256);
input::PadState controller_state(const Mapping& m, const float values[kPadCount]);
input::PadState controller_state(const Mapping& m, const float values[kPadCount], const std::array<int, kActionCount>& pad);

// Defer a lone Start until release, so Start chords never open pause first.
// One gate per physical device; reset when changing layouts or suppressing host input.
bool gamecube_settings_chord(const Mapping& m, const float values[kPadCount]);
struct StartGate {
    bool held = false, used = false;
    uint8_t directions = 0;
    std::array<int, kActionCount> bindings{};
    double tap_until = 0;
    input::PadState read(const Mapping& m, const float values[kPadCount], double seconds = -1);
};

// ---- per-controller bindings (format 2) ----
std::string controller_key(const std::string& guid, const std::string& name);  // "guid name"
// the profile a controller uses: the same GUID and name, else the same GUID, else the same name; -1: none
int profile_index(const Mapping& m, const std::string& guid, const std::string& name);
// the controller bindings a controller plays with: its profile's, else the shared ones
const std::array<int, kActionCount>& pads_for(const Mapping& m, const std::string& guid, const std::string& name);
// Multiple adapter ports with one GUID/name edit one profile.
struct BindingTarget { std::string guid, name; bool connected; };
std::vector<BindingTarget> binding_targets(const Mapping&, const std::vector<input::ControllerInfo>&);
inline bool automatic_face_available(bool individual) { return !individual; }

// Give a controller its own bindings, or return its existing profile index.
int ensure_profile(Mapping& m, const std::string& guid, const std::string& name);
void remove_profile(Mapping& m, int index);
// the Controls tab edits one set of controller bindings: `view` is `m` with profile `index`'s bindings
// in pad (-1: the shared ones); store_view puts an edited view back (the profile gets pad, everything
// else is shared)
Mapping view_for(const Mapping& m, int index);
// `m` with the bindings the controller in use (active_controller) plays with: its profile's, else the
// shared ones; no controller in use (keyboard only) or none of its own: `m`'s shared bindings
Mapping active_view(const Mapping& m);
void store_view(Mapping& m, const Mapping& view, int index);
// The Controls page's "Bindings for" choice (the overlay's Controls tab and the Mac Controls window).
// The page opens on the bindings the controller in use plays with: its own when it has a profile, else
// the shared ones. A set the user picks there wins over that while the same controller stays in use.
struct BindingChoice {
    bool chosen = false;          // the user picked a set (choose)
    std::string by_guid, by_name; // the controller in use then
    // the user picked a set while (guid, name) was in use (both empty: keyboard only / none)
    void choose(const std::string& active_guid, const std::string& active_name);
    // the page opens with (active_guid, active_name) in use: false keeps the user's choice; true sets
    // own / guid / name to the set to show (own: that controller's profile; else the shared ones)
    bool open(const Mapping& m, const std::string& active_guid, const std::string& active_name, bool& own,
              std::string& guid, std::string& name);
};
// The line the shared bindings show when the controller in use plays with bindings of its own (edits
// there do not reach it); "" when it plays with the shared ones (or none is in use).
std::string shared_view_notice(const Mapping& m, const std::string& active_guid, const std::string& active_name);
// controller setup offer (controller_setup.h): a new controller (no profile, not declined, not virtual)
bool setup_offer_due(const Mapping& m, const std::string& guid, const std::string& name, bool is_virtual);

// several controllers at once, each through its own bindings: buttons and virtual inputs add up,
// each stick follows the controller that pushes it furthest
input::PadState combine(const input::PadState& a, const input::PadState& b);
// adds the buttons, virtual inputs and menu buttons of `b` (a keyboard, a controller) to `s`
void merge_buttons(input::PadState& s, const input::PadState& b);

// ---- Menu confirm / Menu back (issue #858) ----
// keyboard_state and controller_state fill PadState::menu_on / menu_off from the device's bindings: with
// Menu confirm bound, outside play its input presses A and A's own inputs do not; the input presses no
// other game button there either (so it never also assigns an item, say). The same for Menu back and B.
// The buttons the game gets outside play:
// The inputs that confirm and go back outside play for one set of controller bindings: Menu confirm / Menu
// back when bound. One of them alone on the other's game button (confirm on B's input, say) swaps the two: the
// other takes the input it freed (back on A's), so the menus keep both. kPadNone: A's / B's own inputs.
std::array<int, 2> menu_pads(const std::array<int, kActionCount>& pad);
// The same for the keyboard: confirm's and back's keys (two slots each); none: A's / B's keys
std::array<std::array<int, kKeysPerAction>, 2> menu_keys(const Mapping& m);
// The bindings as the menus read them (outside play): A and B on menu_pads, and a game button whose input a menu
// input took moves to the A or B input left free (X on the bottom button with Menu confirm there: X goes to B's
// old input, so the item menu can still assign X). The menu actions themselves are unbound in it. Without menu
// bindings: the bindings unchanged.
std::array<int, kActionCount> menu_view(const std::array<int, kActionCount>& pad);
std::array<std::array<int, kKeysPerAction>, kActionCount> menu_key_view(const Mapping& m);
inline uint32_t menu_buttons(const input::PadState& s) { return (s.buttons & ~s.menu_off) | s.menu_on; }
void set_menu_buttons(input::PadState& s, uint32_t menu);  // menu_on / menu_off from the buttons outside play
// The game's A / B as the menus read them (mods/controller_play.cpp, once per read): outside play
// menu_buttons, in play the buttons. When the game changes between the two, a button held across the change
// that only now appears (held for the menu's confirm, it is the sword in play) is held back until let go,
// so closing a message with it does not also swing the sword. Without menu bindings it never holds back.
struct MenuGate {
    int8_t in_play = -1;  // -1: the first read (nothing to hold back yet)
    uint32_t last = 0, held_back = 0;
    uint32_t apply(const input::PadState& s, bool in_play);
};
// The controller inputs the overlay (Settings, its on-screen keyboard) reads as confirm, back, X and Y for
// a binding set: Menu confirm / Menu back when bound, else the A / B inputs; X or Y on one of those two moves
// to the A or B input it freed. Unbound faces: by position.
std::array<int, 4> menu_faces(const std::array<int, kActionCount>& pad);
int menu_input(int action);  // menu_faces of the controller in use (as face_input), action kA..kY
// The game's button pictures (button_glyphs, active_prompt_style) follow the menu bindings outside play: the
// hosts' game read tells (mods/controller_play.cpp); a change bumps generation() only for a set with menu bindings.
void set_menu_context(bool menus);
bool menu_context();
Mapping menu_prompt_view(const Mapping& m);  // pad = menu_view, keys = menu_key_view
Mapping prompt_mapping();  // current(), as menu_prompt_view outside play (keyboard prompts)
// Slow walk (issue #626): with input::kVirtSlowWalk held, the left stick's length times `share` (clamped
// to kMinSlowWalk..kMaxSlowWalk), direction kept. The hosts call it on the merged pad (keyboard, controllers,
// touch), after the dead zone and range, before the game reads it.
void apply_slow_walk(input::PadState& s, float share);
float slow_walk_share();  // current().slow_walk_share, any thread (hosts poll it)
// The Controls preview's numbers under a stick (issue #854): what the controller delivers in each direction it is
// pushed (its raw axis, 0..1) and the stick's length the game gets after the dead zone and the stick range (x, y:
// controller_state's). "↑0.91 · 0.89": a receiver that stops short of full tilt shows it, where the drawn dot
// looks full. `right`: the right stick. "" when the stick rests (nothing above 0.02).
std::string stick_readout(const float values[kPadCount], bool right, float x, float y);

// ---- virtual actions on game buttons (Jump anywhere, the moon jump) ----
// Binding Jump or the moon jump to a controller input that a game button uses asks what happens to
// that button's own function:
//   kMove: to a free input, L1 first, else d-pad down (both unused in play);
//   kMoveToL1: the button goes to L1 (with its item, for an item button); L1 then no longer presses
//     the Wii U's L (no page turns with L1, as on the fork);
//   kMoveToDDown: to d-pad down, which stays d-pad down outside play (play_buttons);
//   kTakeOff: no controller input presses it any more.
enum class Displace { kMove, kMoveToL1, kMoveToDDown, kTakeOff };
// the game actions a virtual action would take `pad` from (free-in-play and virtual ones share it)
std::vector<int> displaced_by(const Mapping& m, int pad);
// where kMove would put action `a` (kPadNone: nowhere free)
int move_target(const Mapping& m, int a);
// bind virtual action `v` to `pad`, doing `d` with the displaced game actions; false: nothing changed
bool bind_virtual(Mapping& m, int v, int pad, Displace d);
// The buttons the game gets in play or outside it: in play L leaves while it shares an input with a
// virtual action that acts now (acting_virt: input::kVirt* bits held this poll whose mod / cheat is on),
// unless l_turns_page; an input shared by a game button and L or d-pad down presses, in play, the game
// button only and, outside play, L or d-pad down only.
uint32_t play_buttons(const Mapping& m, uint32_t buttons, bool in_play, uint32_t acting_virt);
// Format 1 migration: Jump on the inputs of the Wii U button `vpad_bit` (the old Jump anywhere button
// choice, one of L, R, ZL, ZR, L3, R3). The game button keeps them too, as it did.
void jump_from_legacy(Mapping& m, uint32_t vpad_bit);

// JSON. from_json starts from defaults: inputs missing from the file keep their default binding.
std::string to_json(const Mapping& m);
bool from_json(const std::string& text, Mapping& out, std::string* error = nullptr);
int json_version(const std::string& text);  // the file's "version" (1 when missing or unreadable)
bool load_file(const std::string& path, Mapping& out, std::string* error = nullptr);
bool save_file(const std::string& path, const Mapping& m);
std::string default_path();

// Settings has a remappable Home default and a held-Select fallback unless Select is a modifier.
bool settings_reachable(const Mapping& m, bool controller_settings = true);
bool shortcut_conflict(const Mapping& m, int action);
int shortcut_for_key(const Mapping& m, int code, int mods);
// A single button or complete combination consumes its inputs only while held. One activation per press.
struct ShortcutPoll {
    std::array<bool, kShortcutCount> held{};
    std::vector<int> poll(const Mapping& m, const float* raw, float* game);
};
void consume_shortcut_buttons(const Mapping& m, const float* raw, float* game);

// The live mapping (thread safe). load_startup() reads default_path() if it exists.
void load_startup();
Mapping current();
void set_current(const Mapping& m, bool save = true);  // applies immediately; saves to default_path()
uint32_t generation();  // bumps on every set_current, a new pad family and a new controller in use
bool skip_controller_selection();
bool background_controllers();  // current().background_controllers, any thread (hosts poll it)
// The hosts read the controller's Home / Guide button (kPadHome) as an input: the choice above, with
// gaming = Steam's Gaming Mode (gaming_mode::active()). Off, the button opens neither Settings nor the
// game's HOME; Settings stays on hold Select, Esc / F1 and any other binding (issue #757).
constexpr bool home_button_read(Mapping::HomeButton choice, bool gaming) {
    return choice == Mapping::HomeButton::kOn || (choice == Mapping::HomeButton::kAuto && !gaming);
}
Mapping::HomeButton home_button();  // current().home_button, any thread (hosts poll it)
bool file_select_quit();
bool invert_camera_y();  // current().invert_camera_y without copying the mapping (camera hooks)
bool invert_camera_x();  // current().invert_camera_x, the same (issue #604)
bool settings_pause_page(); // current().settings_pause_page, any thread
bool l_turns_page();     // current().l_turns_page, any thread
// The old Jump anywhere button (mods: traversal_settings): applied once to a format 1 (or missing)
// controls.json; a format 2 file has its own Jump bindings and ignores it.
void adopt_legacy_jump_button(uint32_t vpad_bit);
// The controller in use (hosts: the one that pressed something last), for the overlay's confirm and
// back buttons (face_input), the Controls tab's first choice and Automatic prompts (`family` and
// `gamecube` describe it). Empty: none.
void set_active_controller(const std::string& guid, const std::string& name,
                           PadFamily family = PadFamily::kUnknown, bool gamecube = false);
void active_controller(std::string& guid, std::string& name);

}  // namespace input_map
