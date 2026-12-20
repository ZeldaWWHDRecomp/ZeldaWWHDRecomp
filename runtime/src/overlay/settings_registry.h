// Settings 2.0, step 1: one table describing every user-facing option of the Settings window (overlay.cpp's
// tabs, mods_tab.h's switches, controls_options.h and gyro_popup.h), with where it lives today and where the
// goal pages put it (Quick setup, Game, Controls, Picture, Performance, Sound, System, Mods, Help).
//
// Data only (no ImGui, no game headers), so a test can check it. Settings 2.0's pages (overlay.cpp settings2_page,
// behind "Try the new Settings" / WWHD_SETTINGS2=1) are drawn from it: each row by its function in overlay.cpp's
// kRowDrawers (the same functions the old tabs call), with search, the "changed from default" dot (where .def is
// known) and each page's "Show advanced". Labels are the labels the Settings window shows today, exactly; a radio group without a
// label of its own is named by its heading, or by its first choice where it has no heading either.
//
// Persistence: the options are saved in several stores (Store below): most in settings.ini (SDL hosts) /
// display.plist (AppKit) through hostui::get / set; the graphics and GamePad-screen options through the host's own
// save lists (gfx/vulkan/overlay_sdl.cpp graphics_changed / save_display, gfx/menu.mm, gfx/display.mm), the same
// file; bindings and the controller options in controls.json (input_map::set_current); the save-state options in
// small files in the states folder; built-in mods' switches and options in settings.ini AND the current mod profile
// (mods/packages.h remember_option / remember_builtin); a few are not saved at all (this session only).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace settings_registry {

// ---------------------------------------------------------------- the goal pages and their sections
enum class Page : uint8_t { QuickSetup, Game, Controls, Picture, Performance, Sound, System, Mods, Help, Count };
inline constexpr const char* kPageNames[] = {"Quick setup", "Game",   "Controls", "Picture", "Performance",
                                             "Sound",       "System", "Mods",     "Help"};
static_assert(sizeof kPageNames / sizeof kPageNames[0] == size_t(Page::Count));
inline constexpr const char* page_name(Page p) { return p < Page::Count ? kPageNames[size_t(p)] : "?"; }

struct Section {
    Page page;
    const char* name;
};
// in page order, then the order the page shows them
inline constexpr Section kSections[] = {
    {Page::QuickSetup, "Essentials"},
    {Page::Game, "Gameplay features"},
    {Page::Game, "HUD"},
    {Page::Game, "Saves"},
    {Page::Game, "Game progress"},
    {Page::Game, "Achievements"},
    {Page::Controls, "Bindings"},
    {Page::Controls, "Controller"},
    {Page::Controls, "Sticks and vibration"},
    {Page::Controls, "Phone GamePad"},
    {Page::Controls, "Menus"},
    {Page::Controls, "Button prompts"},
    {Page::Controls, "Camera"},
    {Page::Controls, "Movement"},
    {Page::Controls, "Items"},
    {Page::Controls, "Talks"},
    {Page::Controls, "Touch"},
    {Page::Controls, "Shortcuts"},
    {Page::Picture, "GamePad screen"},
    {Page::Picture, "Window"},
    {Page::Picture, "Scaling"},
    {Page::Picture, "Aspect ratio"},
    {Page::Picture, "Field of view"},
    {Page::Picture, "Effects"},
    {Page::Picture, "Anti-aliasing"},
    {Page::Picture, "Stereoscopic 3D"},
    {Page::Picture, "HDR"},
    {Page::Performance, "Frame rate"},
    {Page::Performance, "Resolution"},
    {Page::Performance, "Detail"},
    {Page::Performance, "Shaders"},
    {Page::Performance, "Renderer"},
    {Page::Performance, "Presentation"},
    {Page::Performance, "Overlay"},
    {Page::Performance, "Advanced"},
    {Page::Sound, "Volume"},
    {Page::Sound, "GamePad sounds"},
    {Page::Sound, "Output"},
    {Page::System, "Language"},
    {Page::System, "Menu"},
    {Page::System, "Screenshots"},
    {Page::System, "Bug reports"},
    {Page::System, "Debug"},
    {Page::Mods, "Mod list"},
    {Page::Mods, "Profiles"},
    {Page::Mods, "Code mods"},
    {Page::Mods, "Speedrun"},
    {Page::Mods, "Cheats"},
    {Page::Help, "About"},
};
inline constexpr bool section_valid(Page page, std::string_view name) {
    for (const Section& s : kSections)
        if (s.page == page && name == s.name) return true;
    return false;
}

// ---------------------------------------------------------------- one option
enum class Kind : uint8_t {
    Toggle,   // a check box / switch
    Choice,   // a combo or a radio group
    Number,   // a slider
    Action,   // a button (no value of its own: Copy, Rebuild, Load ...)
    Binding,  // an input binding row or table (controls.json)
};

enum class Store : uint8_t {
    Settings,     // settings.ini / display.plist through hostui::get / set
    Graphics,     // the same file, saved by the host's graphics list (hostui::graphics_changed; gfx/menu.mm on AppKit)
    Display,      // the same file, saved by the host's GamePad-screen list (save_display; gfx/display.mm on AppKit)
    ModSettings,  // settings.ini (mod.<id>...) and the current mod profile (packages::remember_option / _builtin)
    Controls,     // controls.json (input_map::set_current); key: the Mapping field
    StatesDir,    // a small file in the states folder; key: "<file>" or "<file>:<line key>"
    OwnFile,      // a module's own file (save folder choice, GPU driver store, code-mod switch, mod profiles)
    SaveFile,     // the game's save file (cking.sav)
    Session,      // not saved: this run only
};

// where an option can show (Platform) and what the build / host must have (Needs). Step 2: a row whose platform or
// needs do not hold is left out of the page, not greyed.
enum Platform : uint8_t { kDesktop = 1, kAndroid = 2, kAllPlatforms = kDesktop | kAndroid };
enum Needs : uint32_t {
    kNone = 0,
    kVulkan = 1u << 0,          // WWHD_HAS_VULKAN and the Vulkan renderer active
    kHdr = 1u << 1,             // WWHD_HDR_OUTPUT
    kDecomp = 1u << 2,          // WWHD_DECOMP (true logic)
    kDecompFast = 1u << 3,      // WWHD_DECOMP_FAST
    kLeiaSR = 1u << 4,          // WWHD_LEIASR
    kRendererChoice = 1u << 5,  // render::can_choose() (macOS: Metal / Vulkan)
    kBuiltinRenderer = 1u << 6, // !render::platform() (no platform backend)
    kSmoothDevice = 1u << 7,    // WWHD_VK_SMOOTH and gfxvk::smooth_defaults::device() (phones, Steam Deck)
    kClipboard = 1u << 8,       // ext::features().clipboard
    kFullStates = 1u << 9,      // ext::features().full_states
    kScreenshots = 1u << 10,    // ext::features().screenshots
    kRemotePad = 1u << 11,      // remote_pad::host_supported()
    kSpeakerChoice = 1u << 12,  // ext::features().speaker_choice
    kCodeMods = 1u << 13,       // ext::features().code_mods
    kModDownloads = 1u << 14,   // ext::features().mod_downloads
    kFilePicker = 1u << 15,     // ext::features().file_picker
    kDrcModes = 1u << 16,       // hostui::drc_modes() >= 4 (the GamePad view choice)
    kFrameGen = 1u << 17,       // framegen::available()
};
enum Flags : uint8_t {
    kAdvanced = 1,  // hidden until the page's "Show advanced"
    kDebug = 2,     // a debugging aid (System > Debug)
    kRestart = 4,   // applies at the next start
    kOwnPage = 8,   // drawn by its page's own code, not as a row (the Mods page is today's Mods tab)
};

struct Option {
    const char* id;                // stable, "<page>.<name>" (does not change when the option moves again)
    const char* key = nullptr;     // the saved key in its store (nullptr: not saved, or saved inside a bigger value)
    Store store = Store::Settings;
    const char* env = nullptr;     // the WWHD_* variable that sets it for a start (and keeps it from being saved)
    Page page = Page::Game;
    const char* section = "";
    const char* label = "";        // exactly as the Settings window shows it today
    Kind kind = Kind::Toggle;
    uint8_t flags = 0;
    uint8_t platform = kAllPlatforms;
    uint32_t needs = kNone;
    const char* synonyms = "";     // a few extra words for search
    const char* old_tab = "";      // its kBuiltinTabs id today (extensions.h): saves, graphics, display, audio, mods,
                                   // controls, shortcuts, about
    const char* old_heading = "";  // the heading / page / mod it sits under today
    const char* more_keys = "";    // further saved keys of the same option, space separated
    const char* group = nullptr;   // drawn by that row (the option it belongs to), not as a row of its own
    const char* def = nullptr;     // the default as saved (settings.ini), where known: the "changed" dot
};

inline constexpr Option kOptions[] = {
    // ============================================================ Game
    // ---- Gameplay features (today: Mods > Built-in; manager.cpp entries, saved as mod.<id>.enabled)
    {.id = "game.lock_on", .key = "mod.lock-on.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_LOCK_ON", .page = Page::Game, .section = "Gameplay features", .label = "Extended enemy lock-on", .synonyms = "target z-target", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.lock_on_range", .key = "mod.lock-on.range", .store = Store::ModSettings, .env = "WWHD_MOD_LOCK_ON_RANGE", .page = Page::Game, .section = "Gameplay features", .label = "Enemy lock-on range", .kind = Kind::Number, .old_tab = "mods", .old_heading = "Extended enemy lock-on", .group = "game.lock_on"},
    {.id = "game.lock_on_cycling", .key = "mod.lock-on.cycling", .store = Store::ModSettings, .env = "WWHD_MOD_LOCK_ON_CYCLING", .page = Page::Game, .section = "Gameplay features", .label = "Cycle enemy targets with R3", .old_tab = "mods", .old_heading = "Extended enemy lock-on", .group = "game.lock_on"},
    {.id = "game.wall_climb", .key = "mod.wall-climb.enabled", .store = Store::ModSettings, .env = "WWHD_CLIMB", .page = Page::Game, .section = "Gameplay features", .label = "Climb any wall", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.quick_use", .key = "mod.quick-use.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_QUICK_USE", .page = Page::Game, .section = "Gameplay features", .label = "Quick-use locked items", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.quick_use_speed", .key = "mod.quick-use.speed", .store = Store::ModSettings, .env = "WWHD_MOD_QUICK_USE_SPEED", .page = Page::Game, .section = "Gameplay features", .label = "Quick-use animation speed", .kind = Kind::Choice, .old_tab = "mods", .old_heading = "Quick-use locked items", .group = "game.quick_use"},
    {.id = "game.quick_doors", .key = "mod.quick-doors.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_QUICK_DOORS", .page = Page::Game, .section = "Gameplay features", .label = "Quick doors", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.quick_doors_mode", .key = "mod.quick-doors.mode", .store = Store::ModSettings, .env = "WWHD_MOD_DOOR_MODE", .page = Page::Game, .section = "Gameplay features", .label = "Faster", .kind = Kind::Choice, .synonyms = "walk through doors", .old_tab = "mods", .old_heading = "Quick doors", .group = "game.quick_doors"},
    {.id = "game.quick_doors_by_a", .key = "mod.quick-doors.by-a", .store = Store::ModSettings, .env = "WWHD_MOD_WALK_DOORS_A", .page = Page::Game, .section = "Gameplay features", .label = "Walk-through doors open with A", .old_tab = "mods", .old_heading = "Quick doors", .group = "game.quick_doors"},
    {.id = "game.move_speed", .key = "mod.move-speed.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_MOVE_SPEED", .page = Page::Game, .section = "Gameplay features", .label = "Run/swim speed", .synonyms = "sprint dash boost", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.move_speed_mode", .key = "mod.move-speed.mode", .store = Store::ModSettings, .page = Page::Game, .section = "Gameplay features", .label = "Hold the button", .kind = Kind::Choice, .synonyms = "press to toggle", .old_tab = "mods", .old_heading = "Run/swim speed", .group = "game.move_speed"},
    {.id = "game.move_speed_anim", .key = "mod.move-speed.anim", .store = Store::ModSettings, .env = "WWHD_MOD_MOVE_ANIM", .page = Page::Game, .section = "Gameplay features", .label = "Native animation, played faster", .kind = Kind::Choice, .flags = kAdvanced, .synonyms = "dash sprint pose", .old_tab = "mods", .old_heading = "Run/swim speed", .group = "game.move_speed"},
    {.id = "game.move_speed_land", .key = "mod.move-speed.land", .store = Store::ModSettings, .env = "WWHD_MOD_MOVE_FACTOR", .page = Page::Game, .section = "Gameplay features", .label = "Running", .kind = Kind::Number, .old_tab = "mods", .old_heading = "Run/swim speed", .group = "game.move_speed"},
    {.id = "game.move_speed_swim", .key = "mod.move-speed.swim", .store = Store::ModSettings, .env = "WWHD_MOD_MOVE_SWIM", .page = Page::Game, .section = "Gameplay features", .label = "Swimming", .kind = Kind::Number, .old_tab = "mods", .old_heading = "Run/swim speed", .group = "game.move_speed"},
    {.id = "game.move_speed_stamina", .key = "mod.move-speed.stamina", .store = Store::ModSettings, .env = "WWHD_MOD_MOVE_STAMINA", .page = Page::Game, .section = "Gameplay features", .label = "Boost time", .kind = Kind::Number, .flags = kAdvanced, .old_tab = "mods", .old_heading = "Run/swim speed", .group = "game.move_speed"},
    {.id = "game.move_speed_cooldown", .key = "mod.move-speed.cooldown", .store = Store::ModSettings, .env = "WWHD_MOD_MOVE_COOLDOWN", .page = Page::Game, .section = "Gameplay features", .label = "Cooldown", .kind = Kind::Number, .flags = kAdvanced, .old_tab = "mods", .old_heading = "Run/swim speed", .group = "game.move_speed"},
    {.id = "game.move_speed_bar", .key = "mod.move-speed.bar", .store = Store::ModSettings, .env = "WWHD_MOD_MOVE_BAR", .page = Page::Game, .section = "Gameplay features", .label = "Show boost bar", .old_tab = "mods", .old_heading = "Run/swim speed", .group = "game.move_speed"},
    {.id = "game.move_speed_button", .key = "mod.move-speed.button", .store = Store::ModSettings, .env = "WWHD_MOD_MOVE_BUTTON", .page = Page::Game, .section = "Gameplay features", .label = "L3", .kind = Kind::Choice, .synonyms = "boost button roll then hold a", .old_tab = "mods", .old_heading = "Run/swim speed", .group = "game.move_speed"},
    {.id = "game.ladder_speed", .key = "mod.ladder-speed.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_LADDER_SPEED", .page = Page::Game, .section = "Gameplay features", .label = "Faster ladders", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.ladder_speed_factor", .key = "mod.ladder-speed.factor", .store = Store::ModSettings, .env = "WWHD_MOD_LADDER_FACTOR", .page = Page::Game, .section = "Gameplay features", .label = "Speed", .kind = Kind::Number, .synonyms = "ladder", .old_tab = "mods", .old_heading = "Faster ladders", .group = "game.ladder_speed"},
    {.id = "game.sidle_speed", .key = "mod.sidle-speed.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_SIDLE_SPEED", .page = Page::Game, .section = "Gameplay features", .label = "Faster sidling", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.sidle_speed_factor", .key = "mod.sidle-speed.factor", .store = Store::ModSettings, .env = "WWHD_MOD_SIDLE_FACTOR", .page = Page::Game, .section = "Gameplay features", .label = "Speed", .kind = Kind::Number, .synonyms = "sidle", .old_tab = "mods", .old_heading = "Faster sidling", .group = "game.sidle_speed"},
    {.id = "game.ivy_speed", .key = "mod.ivy-speed.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_IVY_SPEED", .page = Page::Game, .section = "Gameplay features", .label = "Faster ivy climbing", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.ivy_speed_factor", .key = "mod.ivy-speed.factor", .store = Store::ModSettings, .env = "WWHD_MOD_IVY_FACTOR", .page = Page::Game, .section = "Gameplay features", .label = "Speed", .kind = Kind::Number, .synonyms = "ivy", .old_tab = "mods", .old_heading = "Faster ivy climbing", .group = "game.ivy_speed"},
    {.id = "game.hang_speed", .key = "mod.hang-speed.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_HANG_SPEED", .page = Page::Game, .section = "Gameplay features", .label = "Faster ledge hanging", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.hang_speed_factor", .key = "mod.hang-speed.factor", .store = Store::ModSettings, .env = "WWHD_MOD_HANG_FACTOR", .page = Page::Game, .section = "Gameplay features", .label = "Speed", .kind = Kind::Number, .synonyms = "ledge hang", .old_tab = "mods", .old_heading = "Faster ledge hanging", .group = "game.hang_speed"},
    {.id = "game.sail_speed", .key = "mod.sail-speed.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_SAIL_SPEED", .page = Page::Game, .section = "Gameplay features", .label = "Sailing speed", .synonyms = "boat", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.sail_speed_normal", .key = "mod.sail-speed.normal", .store = Store::ModSettings, .env = "WWHD_MOD_SAIL_FACTOR", .page = Page::Game, .section = "Gameplay features", .label = "Normal sail", .kind = Kind::Number, .old_tab = "mods", .old_heading = "Sailing speed", .group = "game.sail_speed"},
    {.id = "game.sail_speed_swift", .key = "mod.sail-speed.swift", .store = Store::ModSettings, .env = "WWHD_MOD_SWIFT_SAIL_FACTOR", .page = Page::Game, .section = "Gameplay features", .label = "Swift Sail", .kind = Kind::Number, .old_tab = "mods", .old_heading = "Sailing speed", .group = "game.sail_speed"},
    {.id = "game.auto_wind", .key = "mod.auto-wind.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_AUTO_WIND", .page = Page::Game, .section = "Gameplay features", .label = "Automatic wind", .synonyms = "sail boat wind waker", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.jump_anywhere", .key = "mod.jump-anywhere.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_JUMP", .page = Page::Game, .section = "Gameplay features", .label = "Jump anywhere", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.double_jump", .key = "mod.jump-anywhere.double", .store = Store::ModSettings, .env = "WWHD_MOD_JUMP_DOUBLE", .page = Page::Game, .section = "Gameplay features", .label = "Double jump (once more in the air)", .old_tab = "mods", .old_heading = "Jump anywhere", .group = "game.jump_anywhere"},
    {.id = "game.no_auto_jump", .key = "mod.jump-anywhere.no-auto", .store = Store::ModSettings, .env = "WWHD_MOD_JUMP_NO_AUTO", .page = Page::Game, .section = "Gameplay features", .label = "No automatic jumps off ledges", .old_tab = "mods", .old_heading = "Jump anywhere", .group = "game.jump_anywhere"},
    {.id = "game.leaf_rise", .key = "mod.leaf-rise.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_LEAF_RISE", .page = Page::Game, .section = "Gameplay features", .label = "Deku Leaf: wave to rise", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.leaf_rise_height", .key = "mod.leaf-rise.height", .store = Store::ModSettings, .env = "WWHD_MOD_LEAF_HEIGHT", .page = Page::Game, .section = "Gameplay features", .label = "Height of one wave", .kind = Kind::Choice, .old_tab = "mods", .old_heading = "Deku Leaf: wave to rise", .group = "game.leaf_rise"},
    {.id = "game.fast_forward", .key = "mod.fast-forward.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_FAST_FORWARD", .page = Page::Game, .section = "Gameplay features", .label = "Fast forward cutscenes and dialogue", .synonyms = "skip speed up", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.fast_forward_rate", .key = "mod.fast-forward.rate", .store = Store::ModSettings, .env = "WWHD_MOD_FF_RATE", .page = Page::Game, .section = "Gameplay features", .label = "2x", .kind = Kind::Choice, .synonyms = "fast forward rate", .old_tab = "mods", .old_heading = "Fast forward cutscenes and dialogue", .group = "game.fast_forward"},
    {.id = "game.fast_forward_button", .key = "mod.fast-forward.button", .store = Store::ModSettings, .env = "WWHD_MOD_FF_BUTTON", .page = Page::Game, .section = "Gameplay features", .label = "L3", .kind = Kind::Choice, .synonyms = "fast forward button", .old_tab = "mods", .old_heading = "Fast forward cutscenes and dialogue", .group = "game.fast_forward"},
    {.id = "game.fast_forward_mute", .key = "mod.fast-forward.mute", .store = Store::ModSettings, .env = "WWHD_MOD_FF_MUTE", .page = Page::Game, .section = "Gameplay features", .label = "Mute audio while fast forwarding", .old_tab = "mods", .old_heading = "Fast forward cutscenes and dialogue", .group = "game.fast_forward"},
    {.id = "game.fast_scenes", .key = "mod.fast-scenes.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_FAST_SCENES", .page = Page::Game, .section = "Gameplay features", .label = "Fast scene changes", .synonyms = "loading", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.instant_text", .key = "mod.instant-text.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_INSTANT_TEXT", .page = Page::Game, .section = "Gameplay features", .label = "Instant text", .synonyms = "dialogue speed", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.no_text_pauses", .key = "mod.no-text-pauses.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_NO_TEXT_PAUSES", .page = Page::Game, .section = "Gameplay features", .label = "No pauses in texts", .synonyms = "dialogue", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.fix_game_bugs", .key = "mod.fix-game-bugs.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_FIX_GAME_BUGS", .page = Page::Game, .section = "Gameplay features", .label = "Fix original game bugs", .old_tab = "mods", .old_heading = "Built-in", .def = "1"},
    {.id = "game.camera_directed_items", .key = "mod.camera-directed-items.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_CAMERA_DIRECTED_ITEMS", .page = Page::Game, .section = "Gameplay features", .label = "Camera-directed items (prototype)", .flags = kAdvanced, .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.story_system", .key = "mod.story-system.enabled", .store = Store::ModSettings, .env = "WWHD_STORY_SYSTEM", .page = Page::Game, .section = "Gameplay features", .label = "Story system", .flags = kRestart, .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    // ---- HUD (today: Display > Screen (HUD); mods/hud_fade.cpp)
    {.id = "game.hud_minimal", .store = Store::Session, .env = "WWHD_HUD_FADE", .page = Page::Game, .section = "HUD", .label = "Minimal HUD", .synonyms = "clean hide interface", .old_tab = "display", .old_heading = "Screen (HUD)"},  // the four fades below at once (no key of its own)
    {.id = "game.hud_hearts", .key = "hudFadeHearts", .env = "WWHD_HUD_FADE", .page = Page::Game, .section = "HUD", .label = "Hearts only in combat", .old_tab = "display", .old_heading = "Screen (HUD)", .def = "0"},
    {.id = "game.hud_rupees", .key = "hudFadeRupees", .env = "WWHD_HUD_FADE", .page = Page::Game, .section = "HUD", .label = "Rupees only when they change", .old_tab = "display", .old_heading = "Screen (HUD)", .def = "0"},
    {.id = "game.hud_magic", .key = "hudFadeMagic", .env = "WWHD_HUD_FADE", .page = Page::Game, .section = "HUD", .label = "Magic only while used", .old_tab = "display", .old_heading = "Screen (HUD)", .def = "0"},
    {.id = "game.hud_buttons", .key = "hudFadeButtons", .env = "WWHD_HUD_FADE", .page = Page::Game, .section = "HUD", .label = "Buttons only when needed", .old_tab = "display", .old_heading = "Screen (HUD)", .def = "0"},
    {.id = "game.large_picto", .key = "hudLargePicto", .env = "WWHD_LARGE_PICTO", .page = Page::Game, .section = "HUD", .label = "Large Picto Box view", .synonyms = "camera photo", .old_tab = "display", .old_heading = "Screen (HUD)", .def = "0"},
    {.id = "game.hud_aspect", .key = "hudAspectMode", .env = "WWHD_HUD_ASPECT", .page = Page::Game, .section = "HUD", .label = "Constrain HUD to aspect ratio", .kind = Kind::Choice, .synonyms = "ultrawide 21:9 32:9", .old_tab = "graphics", .old_heading = "Constrain HUD to aspect ratio"},
    {.id = "game.target_letterbox", .key = "mod.target-letterbox.mode", .store = Store::ModSettings, .env = "WWHD_TARGET_LETTERBOX_MODE", .page = Page::Game, .section = "HUD", .label = "Letterbox while targeting", .kind = Kind::Choice, .synonyms = "black bars lock-on", .old_tab = "mods", .old_heading = "Letterbox while targeting", .more_keys = "mod.target-letterbox.enabled"},
    // ---- Saves (today: Saves)
    {.id = "game.link_name", .store = Store::SaveFile, .page = Page::Game, .section = "Saves", .label = "Link's name", .kind = Kind::Action, .synonyms = "rename hero player", .old_tab = "saves", .old_heading = "Save file"},
    {.id = "game.save_states", .store = Store::StatesDir, .page = Page::Game, .section = "Saves", .label = "Save states", .kind = Kind::Action, .synonyms = "slot load quick save", .old_tab = "saves", .old_heading = "Save states"},
    {.id = "game.last_session", .store = Store::StatesDir, .page = Page::Game, .section = "Saves", .label = "Last session", .kind = Kind::Action, .old_tab = "saves", .old_heading = "Last session and auto saves"},
    {.id = "game.auto_save", .key = "save_options.cfg:autosave", .store = Store::StatesDir, .page = Page::Game, .section = "Saves", .label = "Auto save every", .kind = Kind::Choice, .synonyms = "autosave minutes", .old_tab = "saves", .old_heading = "Last session and auto saves"},
    {.id = "game.at_start", .key = "save_options.cfg:start", .store = Store::StatesDir, .page = Page::Game, .section = "Saves", .label = "At start", .kind = Kind::Choice, .synonyms = "continue last session boot", .old_tab = "saves", .old_heading = "Last session and auto saves"},
    {.id = "game.crash_recovery", .key = "crash_recovery.cfg", .store = Store::StatesDir, .page = Page::Game, .section = "Saves", .label = "Crash Recovery (automatic state every few minutes)", .flags = kAdvanced, .needs = kFullStates, .old_tab = "saves", .old_heading = "Crash Recovery"},
    {.id = "game.save_folder", .key = "save folder choice", .store = Store::OwnFile, .page = Page::Game, .section = "Saves", .label = "Choose save folder...", .kind = Kind::Action, .flags = kRestart | kAdvanced, .platform = kDesktop, .synonyms = "cloud onedrive dropbox icloud", .old_tab = "saves", .old_heading = "Save folder"},
    // ---- Game progress, Achievements (today: Mods > Built-in)
    {.id = "game.progress", .key = "mod.game-progress.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_GAME_PROGRESS", .page = Page::Game, .section = "Game progress", .label = "Game progress", .synonyms = "percent completion checklist", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.progress_on_screen", .key = "mod.game-progress.on-screen", .store = Store::ModSettings, .env = "WWHD_MOD_PROGRESS_ON_SCREEN", .page = Page::Game, .section = "Game progress", .label = "Percent on screen", .old_tab = "mods", .old_heading = "Game progress", .group = "game.progress"},
    {.id = "game.achievements", .key = "mod.achievements.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_ACHIEVEMENTS", .page = Page::Game, .section = "Achievements", .label = "Achievements", .synonyms = "trophies", .old_tab = "mods", .old_heading = "Built-in", .def = "0"},
    {.id = "game.achievements_popup", .key = "mod.achievements.popup", .page = Page::Game, .section = "Achievements", .label = "Pop-up on screen", .old_tab = "mods", .old_heading = "Achievements", .group = "game.achievements"},
    {.id = "game.achievements_link", .key = "mod.achievements.link", .page = Page::Game, .section = "Achievements", .label = "Link holds it up", .old_tab = "mods", .old_heading = "Achievements", .group = "game.achievements"},
    {.id = "game.achievements_jingle", .key = "mod.achievements.jingle", .page = Page::Game, .section = "Achievements", .label = "Jingle (the game's item fanfare)", .old_tab = "mods", .old_heading = "Achievements", .group = "game.achievements"},
    {.id = "game.achievements_volume", .key = "mod.achievements.volume", .page = Page::Game, .section = "Achievements", .label = "Jingle volume", .kind = Kind::Number, .old_tab = "mods", .old_heading = "Achievements", .group = "game.achievements"},
    {.id = "game.achievements_each_file", .key = "mod.achievements.each-file", .page = Page::Game, .section = "Achievements", .label = "Pop-ups in every save game", .old_tab = "mods", .old_heading = "Achievements", .group = "game.achievements"},
    {.id = "game.achievements_with_cheats", .key = "mod.achievements.with-cheats", .page = Page::Game, .section = "Achievements", .label = "Earn with cheats", .old_tab = "mods", .old_heading = "Achievements", .group = "game.achievements"},
    {.id = "game.achievements_reset", .page = Page::Game, .section = "Achievements", .label = "Reset achievements", .kind = Kind::Action, .flags = kAdvanced, .old_tab = "mods", .old_heading = "Achievements", .group = "game.achievements"},

    // ============================================================ Controls
    // ---- Bindings (today: Controls > Bindings; controls.json)
    {.id = "controls.bindings_for", .store = Store::Session, .page = Page::Controls, .section = "Bindings", .label = "Bindings for", .kind = Kind::Choice, .synonyms = "controller profile its own buttons", .old_tab = "controls", .old_heading = "Bindings", .group = "controls.bindings"},
    {.id = "controls.list_view", .store = Store::Session, .page = Page::Controls, .section = "Bindings", .label = "List view", .old_tab = "controls", .old_heading = "Bindings", .group = "controls.bindings"},
    {.id = "controls.bindings", .key = "pad keys", .store = Store::Controls, .page = Page::Controls, .section = "Bindings", .label = "Bindings", .kind = Kind::Binding, .synonyms = "remap buttons keys keyboard mouse", .old_tab = "controls", .old_heading = "Bindings"},
    {.id = "controls.jump", .key = "pad[Jump] keys[Jump]", .store = Store::Controls, .page = Page::Controls, .section = "Bindings", .label = "Jump anywhere", .kind = Kind::Binding, .old_tab = "controls", .old_heading = "Bindings", .group = "controls.bindings"},
    {.id = "controls.moon_jump", .key = "pad[MoonJump] keys[MoonJump]", .store = Store::Controls, .page = Page::Controls, .section = "Bindings", .label = "Moon jump", .kind = Kind::Binding, .old_tab = "controls", .old_heading = "Bindings", .group = "controls.bindings"},
    {.id = "controls.slow_walk", .key = "pad[SlowWalk] keys[SlowWalk]", .store = Store::Controls, .page = Page::Controls, .section = "Bindings", .label = "Slow walk (hold)", .kind = Kind::Binding, .old_tab = "controls", .old_heading = "Bindings", .group = "controls.bindings"},
    {.id = "controls.slow_walk_speed", .key = "slow_walk_share", .store = Store::Controls, .page = Page::Controls, .section = "Bindings", .label = "Speed", .kind = Kind::Number, .synonyms = "slow walk", .old_tab = "controls", .old_heading = "Bindings", .group = "controls.bindings"},
    {.id = "controls.menu_confirm", .key = "pad[MenuConfirm] keys[MenuConfirm]", .store = Store::Controls, .page = Page::Controls, .section = "Bindings", .label = "Menu confirm", .kind = Kind::Binding, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Bindings", .group = "controls.bindings"},
    {.id = "controls.menu_back", .key = "pad[MenuBack] keys[MenuBack]", .store = Store::Controls, .page = Page::Controls, .section = "Bindings", .label = "Menu back", .kind = Kind::Binding, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Bindings", .group = "controls.bindings"},
    // ---- Controller (today: Controls > Controller)
    {.id = "controls.pro_controller", .key = "proController", .env = "WWHD_PRO_CONTROLLER", .page = Page::Controls, .section = "Controller", .label = "Keyboard and controllers act as", .kind = Kind::Choice, .synonyms = "wii u gamepad pro controller", .old_tab = "controls", .old_heading = "Wii U controller"},
    {.id = "controls.face_buttons", .key = "face_auto preset pad", .store = Store::Controls, .page = Page::Controls, .section = "Controller", .label = "Face buttons", .kind = Kind::Choice, .synonyms = "abxy layout nintendo xbox gamecube position labels", .old_tab = "controls", .old_heading = "Face-button layout"},
    {.id = "controls.restore_bindings", .key = "preset.saved", .store = Store::Controls, .page = Page::Controls, .section = "Controller", .label = "Restore previous controller bindings", .kind = Kind::Action, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Face-button layout", .group = "controls.face_buttons"},
    // ---- Sticks and vibration (controls_options.h)
    {.id = "controls.deadzone", .key = "deadzone", .store = Store::Controls, .page = Page::Controls, .section = "Sticks and vibration", .label = "Stick dead zone", .kind = Kind::Number, .synonyms = "drift", .old_tab = "controls", .old_heading = "Sticks, vibration and gyro"},
    {.id = "controls.invert_y", .key = "invert_camera_y", .store = Store::Controls, .page = Page::Controls, .section = "Sticks and vibration", .label = "Invert camera up/down", .synonyms = "inverted y axis", .old_tab = "controls", .old_heading = "Sticks, vibration and gyro", .group = "controls.deadzone"},
    {.id = "controls.invert_x", .key = "invert_camera_x", .store = Store::Controls, .page = Page::Controls, .section = "Sticks and vibration", .label = "Invert left/right", .synonyms = "inverted x axis", .old_tab = "controls", .old_heading = "Sticks, vibration and gyro", .group = "controls.deadzone"},
    {.id = "controls.rumble", .key = "rumble", .env = "WWHD_RUMBLE", .page = Page::Controls, .section = "Sticks and vibration", .label = "Rumble", .synonyms = "vibration force feedback", .old_tab = "controls", .old_heading = "Sticks, vibration and gyro", .group = "controls.deadzone"},
    {.id = "controls.phone_rumble", .key = "phoneRumble", .page = Page::Controls, .section = "Sticks and vibration", .label = "Rumble on", .kind = Kind::Choice, .platform = kAndroid, .synonyms = "vibration phone", .old_tab = "controls", .old_heading = "Sticks, vibration and gyro", .group = "controls.deadzone"},
    {.id = "controls.stick_range_left", .key = "left_range", .store = Store::Controls, .page = Page::Controls, .section = "Sticks and vibration", .label = "Left stick range", .kind = Kind::Number, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Sticks, vibration and gyro", .group = "controls.deadzone"},
    {.id = "controls.stick_range_right", .key = "right_range", .store = Store::Controls, .page = Page::Controls, .section = "Sticks and vibration", .label = "Right stick range", .kind = Kind::Number, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Sticks, vibration and gyro", .group = "controls.deadzone"},
    {.id = "controls.reset_controller", .store = Store::Controls, .page = Page::Controls, .section = "Sticks and vibration", .label = "Reset to defaults", .kind = Kind::Action, .old_tab = "controls", .old_heading = "Sticks, vibration and gyro", .group = "controls.deadzone"},
    // ---- Gyro (the Gyro... dialog, gyro_popup.h; motion::kKeys)
    {.id = "controls.gyro_source", .key = "gyro.source", .page = Page::Controls, .section = "Sticks and vibration", .label = "Gyro", .kind = Kind::Choice, .synonyms = "motion aim cemuhook dsu", .old_tab = "controls", .old_heading = "Sticks, vibration and gyro", .more_keys = "gyro.format", .group = "controls.deadzone"},
    {.id = "controls.gyro_axis", .key = "gyro.axis", .page = Page::Controls, .section = "Sticks and vibration", .label = "Turn left/right by", .kind = Kind::Choice, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_sensitivity_x", .key = "gyro.sensitivityX", .page = Page::Controls, .section = "Sticks and vibration", .label = "Sensitivity left/right", .kind = Kind::Number, .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_invert_x", .key = "gyro.invertX", .page = Page::Controls, .section = "Sticks and vibration", .label = "Invert", .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_sensitivity_y", .key = "gyro.sensitivityY", .page = Page::Controls, .section = "Sticks and vibration", .label = "Sensitivity up/down", .kind = Kind::Number, .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_invert_y", .key = "gyro.invertY", .page = Page::Controls, .section = "Sticks and vibration", .label = "Invert", .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_mouse_degrees", .key = "gyro.mouseDegrees", .page = Page::Controls, .section = "Sticks and vibration", .label = "Mouse: degrees per point", .kind = Kind::Number, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_dsu_host", .key = "gyro.dsuHost", .page = Page::Controls, .section = "Sticks and vibration", .label = "Server", .kind = Kind::Choice, .flags = kAdvanced, .synonyms = "cemuhook dsu", .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_dsu_port", .key = "gyro.dsuPort", .page = Page::Controls, .section = "Sticks and vibration", .label = "Port", .kind = Kind::Number, .flags = kAdvanced, .synonyms = "cemuhook dsu", .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_dsu_slot", .key = "gyro.dsuSlot", .page = Page::Controls, .section = "Sticks and vibration", .label = "Controller slot", .kind = Kind::Number, .flags = kAdvanced, .synonyms = "cemuhook dsu", .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_recenter_pad", .key = "gyro.recenterPad", .page = Page::Controls, .section = "Sticks and vibration", .label = "Recalibrate: controller", .kind = Kind::Choice, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    {.id = "controls.gyro_recenter_key", .key = "gyro.recenterKey", .page = Page::Controls, .section = "Sticks and vibration", .label = "Recalibrate: key", .kind = Kind::Choice, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Gyro", .group = "controls.deadzone"},
    // ---- Phone GamePad
    {.id = "controls.remote_pad", .key = "remotePad", .env = "WWHD_REMOTE_PAD", .page = Page::Controls, .section = "Phone GamePad", .label = "Use a phone as the GamePad", .needs = kRemotePad, .synonyms = "iphone remote", .old_tab = "controls", .old_heading = "Phone GamePad", .def = "0"},
    {.id = "controls.remote_pad_forget", .key = "remotePadPhones", .page = Page::Controls, .section = "Phone GamePad", .label = "Forget paired phones", .kind = Kind::Action, .flags = kAdvanced, .needs = kRemotePad, .old_tab = "controls", .old_heading = "Phone GamePad", .group = "controls.remote_pad"},
    // ---- Menus (today: Controls > Controller > Menus and background input)
    {.id = "controls.settings_pause_page", .key = "settings_pause_page", .store = Store::Controls, .page = Page::Controls, .section = "Menus", .label = "Settings page in the pause menu", .old_tab = "controls", .old_heading = "Menus and background input"},
    {.id = "controls.l_turns_page", .key = "l_turns_page", .store = Store::Controls, .page = Page::Controls, .section = "Menus", .label = "L turns the GamePad page", .old_tab = "controls", .old_heading = "Menus and background input"},
    {.id = "controls.file_select_quit", .key = "file_select_quit", .store = Store::Controls, .page = Page::Controls, .section = "Menus", .label = "File select Quit button", .old_tab = "controls", .old_heading = "Menus and background input"},
    {.id = "controls.skip_controller_selection", .key = "skip_controller_selection", .store = Store::Controls, .page = Page::Controls, .section = "Menus", .label = "Skip controller selection", .old_tab = "controls", .old_heading = "Menus and background input"},
    {.id = "controls.background_input", .key = "background_controllers", .store = Store::Controls, .page = Page::Controls, .section = "Menus", .label = "Controller input in the background", .platform = kDesktop, .synonyms = "unfocused window", .old_tab = "controls", .old_heading = "Menus and background input"},
    {.id = "controls.home_button", .key = "home_button", .store = Store::Controls, .page = Page::Controls, .section = "Menus", .label = "Home / Guide button", .kind = Kind::Choice, .platform = kDesktop, .synonyms = "steam xbox ps button", .old_tab = "controls", .old_heading = "Menus and background input"},
    // ---- Button prompts (today: Controls > Prompts)
    {.id = "controls.prompts", .key = "prompts", .store = Store::Controls, .page = Page::Controls, .section = "Button prompts", .label = "Button prompts", .kind = Kind::Choice, .synonyms = "icons glyphs xbox playstation", .old_tab = "controls", .old_heading = "In-game button prompts"},
    {.id = "controls.shoulder_names", .key = "shoulder_names", .store = Store::Controls, .page = Page::Controls, .section = "Button prompts", .label = "Shoulder names", .kind = Kind::Choice, .flags = kAdvanced, .synonyms = "lb rb l1 r1", .old_tab = "controls", .old_heading = "In-game button prompts", .group = "controls.prompts"},
    {.id = "controls.face_colours", .key = "face_colours", .store = Store::Controls, .page = Page::Controls, .section = "Button prompts", .label = "Face button colours", .kind = Kind::Choice, .flags = kAdvanced, .synonyms = "colors", .old_tab = "controls", .old_heading = "In-game button prompts", .group = "controls.prompts"},
    {.id = "controls.prompt_text_colours", .key = "prompt_text_colours", .store = Store::Controls, .page = Page::Controls, .section = "Button prompts", .label = "Coloured face button text", .flags = kAdvanced, .synonyms = "colors", .old_tab = "controls", .old_heading = "In-game button prompts", .group = "controls.prompts"},
    // ---- Camera (today: Controls > Camera)
    {.id = "controls.mouse_camera", .key = "mod.mouse-camera.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_MOUSE_CAMERA", .page = Page::Controls, .section = "Camera", .label = "Mouse camera", .old_tab = "controls", .old_heading = "Camera controls", .def = "0"},
    {.id = "controls.mouse_sensitivity", .key = "mod.mouse-camera.sensitivity", .store = Store::ModSettings, .env = "WWHD_MOD_MOUSE_SENS", .page = Page::Controls, .section = "Camera", .label = "Sensitivity", .kind = Kind::Number, .synonyms = "mouse", .old_tab = "controls", .old_heading = "Mouse camera", .group = "controls.mouse_camera"},
    {.id = "controls.mouse_first_person", .key = "mod.mouse-camera.first-person", .store = Store::ModSettings, .env = "WWHD_MOD_MOUSE_FP", .page = Page::Controls, .section = "Camera", .label = "First-person sensitivity", .kind = Kind::Number, .synonyms = "mouse", .old_tab = "controls", .old_heading = "Mouse camera", .group = "controls.mouse_camera"},
    {.id = "controls.direct_camera", .key = "mod.direct-camera.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_DIRECT_CAMERA", .page = Page::Controls, .section = "Camera", .label = "Direct right-stick camera", .synonyms = "free camera", .old_tab = "controls", .old_heading = "Camera controls", .def = "0"},
    {.id = "controls.camera_speed", .key = "mod.direct-camera.speed", .store = Store::ModSettings, .env = "WWHD_MOD_CAMERA_SPEED", .page = Page::Controls, .section = "Camera", .label = "Camera speed", .kind = Kind::Number, .synonyms = "sensitivity", .old_tab = "controls", .old_heading = "Direct right-stick camera", .group = "controls.direct_camera"},
    {.id = "controls.mouse_wheel", .key = "mod.mouse-wheel", .env = "WWHD_MOUSE_WHEEL", .page = Page::Controls, .section = "Camera", .label = "Mouse wheel", .kind = Kind::Choice, .platform = kDesktop, .synonyms = "scroll first person zoom", .old_tab = "controls", .old_heading = "Camera controls", .more_keys = "mod.first-person.enabled"},
    {.id = "controls.wheel_zoom_style", .key = "wheelZoomStyle", .env = "WWHD_WHEEL_ZOOM_STYLE", .page = Page::Controls, .section = "Camera", .label = "Wheel zoom", .kind = Kind::Choice, .flags = kAdvanced, .platform = kDesktop, .old_tab = "controls", .old_heading = "Camera controls", .group = "controls.mouse_wheel"},
    {.id = "controls.wheel_zoom_smoothing", .key = "wheelZoomSmoothing", .env = "WWHD_WHEEL_ZOOM_SMOOTH", .page = Page::Controls, .section = "Camera", .label = "Wheel zoom smoothing", .kind = Kind::Choice, .flags = kAdvanced, .platform = kDesktop, .old_tab = "controls", .old_heading = "Camera controls", .group = "controls.mouse_wheel"},
    {.id = "controls.stick_pitch", .key = "cameraStickPitch", .env = "WWHD_CAM_STICK_PITCH", .page = Page::Controls, .section = "Camera", .label = "Right stick up/down", .kind = Kind::Choice, .synonyms = "look up down zoom", .old_tab = "controls", .old_heading = "Camera controls", .def = "0"},
    {.id = "controls.zoom_hold", .key = "cameraZoomHold", .env = "WWHD_CAM_ZOOM_HOLD", .page = Page::Controls, .section = "Camera", .label = "Zoom while holding", .kind = Kind::Choice, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Camera controls", .group = "controls.stick_pitch"},
    {.id = "controls.aim_left_stick", .key = "aimLeftStick", .env = "WWHD_AIM_LEFT_STICK", .page = Page::Controls, .section = "Camera", .label = "First-person aiming", .kind = Kind::Choice, .synonyms = "classic left stick aim", .old_tab = "controls", .old_heading = "Camera controls", .def = "0"},
    // ---- Movement (today: Controls > Camera > Movement and sailing; mods/steer.cpp)
    {.id = "controls.steer_mode", .key = "steerMode", .env = "WWHD_STEER_MODE", .page = Page::Controls, .section = "Movement", .label = "Walking direction", .kind = Kind::Choice, .old_tab = "controls", .old_heading = "Movement and sailing"},
    {.id = "controls.camera_swing", .key = "cameraSwing", .env = "WWHD_CAMERA_SWING", .page = Page::Controls, .section = "Movement", .label = "Camera swings behind Link", .old_tab = "controls", .old_heading = "Movement and sailing", .def = "0"},
    {.id = "controls.direct_boat_speed", .key = "directBoatSpeed", .env = "WWHD_DIRECT_BOAT", .page = Page::Controls, .section = "Movement", .label = "Direct camera as fast on the boat", .old_tab = "controls", .old_heading = "Movement and sailing", .def = "1"},
    // ---- Items (today: Controls > Gameplay > Item selection; mods/item_ring.cpp)
    {.id = "controls.item_ring", .key = "itemRing", .env = "WWHD_ITEM_RING", .page = Page::Controls, .section = "Items", .label = "Item ring", .kind = Kind::Choice, .synonyms = "wheel radial quick select", .old_tab = "controls", .old_heading = "Item selection"},
    {.id = "controls.item_ring_pace", .key = "itemRingPace", .env = "WWHD_ITEM_RING_PACE", .page = Page::Controls, .section = "Items", .label = "While the ring is open", .kind = Kind::Choice, .synonyms = "slow motion pause", .old_tab = "controls", .old_heading = "Item selection", .group = "controls.item_ring"},
    {.id = "controls.item_button_names", .key = "itemButtonNames", .env = "WWHD_ITEM_NAMES", .page = Page::Controls, .section = "Items", .label = "Item button names", .kind = Kind::Choice, .flags = kAdvanced, .old_tab = "controls", .old_heading = "Item selection", .group = "controls.item_ring"},
    // ---- Talks (today: Controls > Gameplay > Talks, answers and shops; mods/touch_talk.cpp). One key, a label per platform.
    {.id = "controls.touch_talk", .key = "touchTalk", .env = "WWHD_TOUCH_TALK", .page = Page::Controls, .section = "Talks", .label = "Talks, answers and shops by touch", .platform = kAndroid, .synonyms = "dialogue tap", .old_tab = "controls", .old_heading = "Talks, answers and shops", .def = "1"},
    {.id = "controls.mouse_talk", .key = "touchTalk", .env = "WWHD_TOUCH_TALK", .page = Page::Controls, .section = "Talks", .label = "Talks, answers and shops by mouse", .platform = kDesktop, .synonyms = "dialogue click", .old_tab = "controls", .old_heading = "Talks, answers and shops", .def = "0"},
    {.id = "controls.pad_hold_a", .key = "padHoldA", .env = "WWHD_PAD_HOLD_A", .page = Page::Controls, .section = "Talks", .label = "Hold A to go on in talks", .synonyms = "dialogue", .old_tab = "controls", .old_heading = "Talks, answers and shops", .def = "0"},
    {.id = "controls.talk_hold_ff", .key = "talkHoldFastForward", .env = "WWHD_TALK_HOLD_FF", .page = Page::Controls, .section = "Talks", .label = "Fast forward while a talk is held", .synonyms = "dialogue", .old_tab = "controls", .old_heading = "Talks, answers and shops", .def = "0"},
    // ---- Touch (today: Display > Touch controls, Android only; platform/touch_options.cpp, mods/context_touch.cpp)
    {.id = "controls.touch_controls", .key = "touchControls", .store = Store::Graphics, .page = Page::Controls, .section = "Touch", .label = "On-screen controls", .platform = kAndroid, .synonyms = "touch screen buttons", .old_tab = "display", .old_heading = "Touch controls"},
    {.id = "controls.touch_buttons", .key = "touchButtons", .store = Store::Graphics, .page = Page::Controls, .section = "Touch", .label = "Touch buttons", .kind = Kind::Choice, .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls"},
    {.id = "controls.touch_style", .key = "touchStyle", .page = Page::Controls, .section = "Touch", .label = "Touch style", .kind = Kind::Choice, .platform = kAndroid, .synonyms = "classic flexible", .old_tab = "display", .old_heading = "Touch controls", .more_keys = "touchStyleAsked"},
    {.id = "controls.touch_right", .key = "touchRight", .page = Page::Controls, .section = "Touch", .label = "Right half", .kind = Kind::Choice, .platform = kAndroid, .synonyms = "swipe camera stick", .old_tab = "display", .old_heading = "Touch controls", .group = "controls.touch_style"},
    {.id = "controls.touch_show_sticks", .key = "touchShowSticks", .page = Page::Controls, .section = "Touch", .label = "Show sticks", .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls", .group = "controls.touch_style"},
    {.id = "controls.touch_follow", .key = "touchFollow", .page = Page::Controls, .section = "Touch", .label = "Left stick follows the thumb", .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls", .group = "controls.touch_style"},
    {.id = "controls.touch_swipe_speed", .key = "touchSwipeSpeed", .page = Page::Controls, .section = "Touch", .label = "Swipe speed", .kind = Kind::Number, .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls", .group = "controls.touch_style"},
    {.id = "controls.touch_swipe_boat", .key = "touchSwipeBoat", .page = Page::Controls, .section = "Touch", .label = "Swipe speed on the boat", .kind = Kind::Number, .flags = kAdvanced, .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls", .group = "controls.touch_style"},
    {.id = "controls.context_buttons", .key = "touchContextButtons", .env = "WWHD_CONTEXT_BUTTONS", .page = Page::Controls, .section = "Touch", .label = "Context buttons", .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls", .def = "1"},
    {.id = "controls.link_poses", .key = "touchLinkPoses", .env = "WWHD_LINK_POSES", .page = Page::Controls, .section = "Touch", .label = "Link in the button pictures", .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls", .group = "controls.context_buttons"},
    {.id = "controls.item_tap", .key = "touchItemTap", .env = "WWHD_ITEM_TAP", .page = Page::Controls, .section = "Touch", .label = "Items by tap", .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls", .def = "1"},
    {.id = "controls.aim_only", .key = "touchAimOnly", .env = "WWHD_AIM_ONLY", .page = Page::Controls, .section = "Touch", .label = "Only aiming buttons while aiming", .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls", .group = "controls.item_tap"},
    {.id = "controls.auto_put_away", .key = "touchAutoPutAway", .env = "WWHD_AUTO_PUT_AWAY", .page = Page::Controls, .section = "Touch", .label = "Put away the sword and the Deku Leaf", .platform = kAndroid, .old_tab = "display", .old_heading = "Touch controls", .def = "1"},
    {.id = "controls.zl_latch", .key = "touchZlLatch", .env = "WWHD_ZL_LATCH", .page = Page::Controls, .section = "Touch", .label = "ZL tapped", .kind = Kind::Choice, .platform = kAndroid, .synonyms = "lock on target", .old_tab = "display", .old_heading = "Touch controls"},
    {.id = "controls.pinch_fov", .key = "touchPinchFov", .env = "WWHD_PINCH_FOV", .page = Page::Controls, .section = "Touch", .label = "Pinch changes the field of view", .platform = kAndroid, .synonyms = "zoom fov", .old_tab = "controls", .old_heading = "Movement and sailing", .def = "1"},
    // ---- Shortcuts (today: the Shortcuts tab; controls.json)
    {.id = "controls.shortcuts", .key = "shortcuts", .store = Store::Controls, .page = Page::Controls, .section = "Shortcuts", .label = "Shortcuts", .kind = Kind::Binding, .synonyms = "hotkeys keys screenshot fast forward", .old_tab = "shortcuts", .old_heading = ""},

    // ============================================================ Picture
    // ---- GamePad screen (today: Display > GamePad screen)
    {.id = "picture.gamepad_view", .key = "drcMode", .store = Store::Display, .env = "WWHD_DRC_MODE", .page = Page::Picture, .section = "GamePad screen", .label = "View", .kind = Kind::Choice, .needs = kDrcModes, .synonyms = "gamepad window picture-in-picture pip", .old_tab = "display", .old_heading = "GamePad screen"},
    {.id = "picture.show_gamepad", .key = "androidSecondScreenOff", .store = Store::Display, .page = Page::Picture, .section = "GamePad screen", .label = "Show GamePad screen", .synonyms = "pin picture-in-picture", .old_tab = "display", .old_heading = "GamePad screen"},  // saved on Android only (a second screen); elsewhere this session
    {.id = "picture.one_screen", .key = "oneScreen", .env = "WWHD_ONE_SCREEN", .page = Page::Picture, .section = "GamePad screen", .label = "One screen (handheld)", .flags = kRestart, .synonyms = "off-tv play", .old_tab = "display", .old_heading = "GamePad screen"},
    {.id = "picture.gamepad_bars", .key = "gamepad-bar-background", .page = Page::Picture, .section = "GamePad screen", .label = "Fill GamePad bars with background", .old_tab = "display", .old_heading = "GamePad screen", .def = "1"},
    {.id = "picture.song_list", .key = "auto-pip-song-list", .env = "WWHD_AUTO_PIP_BATON", .page = Page::Picture, .section = "GamePad screen", .label = "Song list while conducting", .kind = Kind::Choice, .flags = kAdvanced, .needs = kDrcModes, .synonyms = "wind waker baton", .old_tab = "display", .old_heading = "GamePad screen", .group = "picture.gamepad_view"},
    {.id = "picture.pip_position", .key = "pipAnchor", .store = Store::Display, .page = Page::Picture, .section = "GamePad screen", .label = "Position", .kind = Kind::Choice, .needs = kDrcModes, .synonyms = "picture-in-picture pip corner", .old_tab = "display", .old_heading = "Picture-in-picture placement", .more_keys = "pipX pipY pipCorner"},
    {.id = "picture.pip_size", .key = "pipSize", .store = Store::Display, .page = Page::Picture, .section = "GamePad screen", .label = "Size (%)", .kind = Kind::Number, .needs = kDrcModes, .synonyms = "picture-in-picture pip", .old_tab = "display", .old_heading = "Picture-in-picture placement", .group = "picture.pip_position"},
    {.id = "picture.pip_opacity", .key = "pipOpacity", .store = Store::Display, .page = Page::Picture, .section = "GamePad screen", .label = "Opacity (%)", .kind = Kind::Number, .flags = kAdvanced, .needs = kDrcModes, .synonyms = "picture-in-picture pip transparency", .old_tab = "display", .old_heading = "Picture-in-picture placement", .group = "picture.pip_position"},
    {.id = "picture.swap_displays", .key = "androidSwapDisplays", .store = Store::Display, .page = Page::Picture, .section = "GamePad screen", .label = "Swap TV and GamePad displays", .platform = kAndroid, .synonyms = "dual screen", .old_tab = "display", .old_heading = "GamePad screen"},
    // ---- Window, Scaling, Aspect ratio, Field of view
    {.id = "picture.fullscreen", .key = "tvFullScreen", .store = Store::Display, .env = "WWHD_FULLSCREEN", .page = Page::Picture, .section = "Window", .label = "Full screen", .synonyms = "fullscreen windowed", .old_tab = "display", .old_heading = "Window"},
    {.id = "picture.scale_filter", .key = "scaleFilter", .store = Store::Graphics, .env = "WWHD_SCALE_FILTER", .page = Page::Picture, .section = "Scaling", .label = "Picture scaling", .kind = Kind::Choice, .synonyms = "smooth sharp integer pixel", .old_tab = "display", .old_heading = "Picture scaling"},
    {.id = "picture.aspect", .key = "aspectMode", .env = "WWHD_ASPECT", .page = Page::Picture, .section = "Aspect ratio", .label = "Aspect ratio", .kind = Kind::Choice, .synonyms = "widescreen ultrawide 16:9 21:9", .old_tab = "graphics", .old_heading = "Aspect ratio"},
    {.id = "picture.fov", .key = "gameplayFovScale", .env = "WWHD_FOV_SCALE", .page = Page::Picture, .section = "Field of view", .label = "Gameplay FOV", .kind = Kind::Number, .synonyms = "field of view", .old_tab = "graphics", .old_heading = "Dynamic resolution", .def = "1"},
    // ---- Effects (today: Graphics > Effects; host graphics list)
    {.id = "picture.bloom", .key = "bloomStrength", .store = Store::Graphics, .env = "WWHD_BLOOM_STRENGTH", .page = Page::Picture, .section = "Effects", .label = "Bloom strength", .kind = Kind::Number, .synonyms = "glow", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.depth_of_field", .key = "depthOfField", .store = Store::Graphics, .env = "WWHD_DOF", .page = Page::Picture, .section = "Effects", .label = "Depth of field", .synonyms = "blur dof", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.horizon_haze", .key = "horizonHaze", .store = Store::Graphics, .env = "WWHD_HORIZON_HAZE", .page = Page::Picture, .section = "Effects", .label = "Horizon haze", .kind = Kind::Number, .synonyms = "fog", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.cloud_style", .key = "cloudStyle", .store = Store::Graphics, .env = "WWHD_CLOUD_STYLE", .page = Page::Picture, .section = "Effects", .label = "Clouds: original", .kind = Kind::Choice, .synonyms = "toon clouds", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.cloud_shadows", .key = "cloudShadows", .store = Store::Graphics, .env = "WWHD_CLOUD_SHADOWS", .page = Page::Picture, .section = "Effects", .label = "Cloud shadows", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.ao", .key = "aoMode", .store = Store::Graphics, .env = "WWHD_AO_MODE", .page = Page::Picture, .section = "Effects", .label = "AO: original", .kind = Kind::Choice, .flags = kAdvanced, .synonyms = "ambient occlusion", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.ao_hires", .key = "aoHires", .store = Store::Graphics, .env = "WWHD_AO_HIRES", .page = Page::Picture, .section = "Effects", .label = "Full-size occlusion depth", .flags = kAdvanced, .synonyms = "ambient occlusion", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.full_light", .key = "fullLight", .store = Store::Graphics, .env = "WWHD_FULL_LIGHT", .page = Page::Picture, .section = "Effects", .label = "Full-size torchlight", .flags = kAdvanced, .synonyms = "lighting", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.shadow_blur", .key = "shadowEdges", .store = Store::Graphics, .env = "WWHD_SHADOW_EDGES", .page = Page::Picture, .section = "Effects", .label = "Shadow blur", .kind = Kind::Choice, .flags = kAdvanced, .synonyms = "halo depth-aware hybrid", .old_tab = "graphics", .old_heading = "Effects", .more_keys = "shadowRims"},
    {.id = "picture.aniso", .key = "aniso", .store = Store::Graphics, .env = "WWHD_ANISO", .page = Page::Picture, .section = "Effects", .label = "16x anisotropic filtering", .synonyms = "texture filtering af", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.sharp_text", .key = "sharpText", .store = Store::Graphics, .env = "WWHD_SHARP_TEXT", .page = Page::Picture, .section = "Effects", .label = "Sharper text", .synonyms = "font", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "picture.vibrance", .key = "vibrance", .store = Store::Graphics, .env = "WWHD_VIBRANCE", .page = Page::Picture, .section = "Effects", .label = "Colour saturation", .kind = Kind::Number, .synonyms = "color vibrance vivid", .old_tab = "graphics", .old_heading = "Effects"},
    // ---- Anti-aliasing
    {.id = "picture.aa", .key = "aaOff", .store = Store::Graphics, .env = "WWHD_AA_OFF", .page = Page::Picture, .section = "Anti-aliasing", .label = "Anti-aliasing", .kind = Kind::Choice, .synonyms = "fxaa smaa taa temporal jaggies", .old_tab = "graphics", .old_heading = "Effects", .more_keys = "fxaa smaa taa"},
    {.id = "picture.sharpen", .key = "sharpen", .store = Store::Graphics, .env = "WWHD_SHARPEN", .page = Page::Picture, .section = "Anti-aliasing", .label = "Sharpening (CAS)", .kind = Kind::Number, .synonyms = "sharpen", .old_tab = "graphics", .old_heading = "Effects"},
    // ---- Stereoscopic 3D (Vulkan; gfx/vulkan/stereo.cpp load_saved_stereo_hdr)
    {.id = "picture.stereo_mode", .key = "stereoMode", .page = Page::Picture, .section = "Stereoscopic 3D", .label = "3D output", .kind = Kind::Choice, .needs = kVulkan, .synonyms = "sbs side by side vr leiasr", .old_tab = "graphics", .old_heading = "Stereoscopic 3D (experimental)"},
    {.id = "picture.stereo_depth", .key = "stereoDepth", .page = Page::Picture, .section = "Stereoscopic 3D", .label = "3D depth", .kind = Kind::Number, .needs = kVulkan, .old_tab = "graphics", .old_heading = "Stereoscopic 3D (experimental)"},
    {.id = "picture.stereo_convergence", .key = "stereoConvergence", .page = Page::Picture, .section = "Stereoscopic 3D", .label = "Convergence", .kind = Kind::Number, .flags = kAdvanced, .needs = kVulkan, .old_tab = "graphics", .old_heading = "Stereoscopic 3D (experimental)"},
    {.id = "picture.stereo_swap", .key = "stereoSwap", .page = Page::Picture, .section = "Stereoscopic 3D", .label = "Swap eyes", .flags = kAdvanced, .needs = kVulkan, .old_tab = "graphics", .old_heading = "Stereoscopic 3D (experimental)"},
    // ---- HDR (Vulkan + WWHD_HDR_OUTPUT)
    {.id = "picture.hdr", .key = "hdrEnabled", .page = Page::Picture, .section = "HDR", .label = "HDR output", .kind = Kind::Choice, .needs = kVulkan | kHdr, .synonyms = "sdr hdr10 scrgb", .old_tab = "graphics", .old_heading = "HDR output"},
    {.id = "picture.hdr_sdr_curve", .key = "hdrSdrCurve", .page = Page::Picture, .section = "HDR", .label = "SDR curve in HDR", .kind = Kind::Choice, .flags = kAdvanced, .needs = kVulkan | kHdr, .synonyms = "gamma", .old_tab = "graphics", .old_heading = "HDR output", .group = "picture.hdr"},
    {.id = "picture.hdr_format", .key = "hdrFormat", .page = Page::Picture, .section = "HDR", .label = "HDR format", .kind = Kind::Choice, .flags = kAdvanced, .needs = kVulkan | kHdr, .synonyms = "pq scrgb", .old_tab = "graphics", .old_heading = "HDR output", .group = "picture.hdr"},
    {.id = "picture.hdr_paper_white", .key = "hdrPaperWhite", .page = Page::Picture, .section = "HDR", .label = "Paper white", .kind = Kind::Number, .needs = kVulkan | kHdr, .synonyms = "nits brightness", .old_tab = "graphics", .old_heading = "HDR output", .group = "picture.hdr"},
    {.id = "picture.hdr_peak_auto", .key = "hdrPeakAuto", .page = Page::Picture, .section = "HDR", .label = "Automatic peak brightness", .needs = kVulkan | kHdr, .synonyms = "nits", .old_tab = "graphics", .old_heading = "HDR output", .group = "picture.hdr"},
    {.id = "picture.hdr_peak", .key = "hdrPeak", .page = Page::Picture, .section = "HDR", .label = "Peak brightness", .kind = Kind::Number, .needs = kVulkan | kHdr, .synonyms = "nits", .old_tab = "graphics", .old_heading = "HDR output", .group = "picture.hdr"},
    {.id = "picture.hdr_exposure", .key = "hdrExposure", .page = Page::Picture, .section = "HDR", .label = "Exposure", .kind = Kind::Number, .needs = kVulkan | kHdr, .synonyms = "ev brightness", .old_tab = "graphics", .old_heading = "HDR output", .group = "picture.hdr"},
    {.id = "picture.hdr_highlights", .key = "hdrHighlights", .page = Page::Picture, .section = "HDR", .label = "Highlight expansion", .kind = Kind::Number, .needs = kVulkan | kHdr, .old_tab = "graphics", .old_heading = "HDR output", .group = "picture.hdr"},

    // ============================================================ Performance
    // ---- Frame rate (today: Graphics > Frame rate)
    {.id = "performance.frame_rate", .key = "fps60", .store = Store::Graphics, .env = "WWHD_INTERP", .page = Page::Performance, .section = "Frame rate", .label = "Frame rate", .kind = Kind::Choice, .synonyms = "fps 60 90 120 240 interpolation true logic generated", .old_tab = "graphics", .old_heading = "Frame rate", .more_keys = "interpFps fpsGenerated t60Steps"},
    {.id = "performance.display_vrr", .key = "displayVrr", .store = Store::Graphics, .env = "WWHD_DISPLAY_VRR", .page = Page::Performance, .section = "Frame rate", .label = "My display has variable refresh (FreeSync / G-Sync / Adaptive-Sync)", .platform = kDesktop, .synonyms = "vrr freesync gsync", .old_tab = "graphics", .old_heading = "Frame rate"},
    {.id = "performance.keep_speed", .key = "fps60Paced", .store = Store::Graphics, .env = "WWHD_INTERP_PACED", .page = Page::Performance, .section = "Frame rate", .label = "Keep game speed (recommended)", .synonyms = "paced interpolation slow motion", .old_tab = "graphics", .old_heading = "Frame rate", .more_keys = "fpsHighPaced"},
    {.id = "performance.render_replay", .key = "renderReplay", .env = "WWHD_RENDER_REPLAY", .page = Page::Performance, .section = "Frame rate", .label = "Faster rendering (replays unchanged draws)", .flags = kRestart | kAdvanced, .needs = kDecompFast, .old_tab = "graphics", .old_heading = "Frame rate"},
    {.id = "performance.heat_guard", .key = "heatGuard", .store = Store::Graphics, .env = "WWHD_HEAT_GUARD", .page = Page::Performance, .section = "Frame rate", .label = "Heat guard", .kind = Kind::Choice, .platform = kAndroid, .synonyms = "thermal battery hot", .old_tab = "graphics", .old_heading = "Frame rate"},
    {.id = "performance.avoid_fastest_cores", .key = "avoidFastestCores", .env = "WWHD_AVOID_FASTEST_CORES", .page = Page::Performance, .section = "Frame rate", .label = "Keep off the fastest cores", .platform = kAndroid, .synonyms = "battery cpu power", .old_tab = "graphics", .old_heading = "Frame rate"},
    // ---- Resolution
    {.id = "performance.internal_resolution", .key = "resScale", .store = Store::Graphics, .env = "WWHD_RES_SCALE", .page = Page::Performance, .section = "Resolution", .label = "Internal resolution", .kind = Kind::Choice, .synonyms = "res scale 4k 1080p upscale", .old_tab = "graphics", .old_heading = "Internal resolution"},
    {.id = "performance.dynamic_resolution", .key = "dynResMin", .env = "WWHD_DYNRES_MIN", .page = Page::Performance, .section = "Resolution", .label = "Dynamic resolution", .kind = Kind::Choice, .synonyms = "dynres", .old_tab = "graphics", .old_heading = "Dynamic resolution"},
    // ---- Detail
    {.id = "performance.grass_distance", .key = "grassDistance", .store = Store::Graphics, .env = "WWHD_GRASS_DISTANCE", .page = Page::Performance, .section = "Detail", .label = "Grass draw distance", .kind = Kind::Choice, .needs = kVulkan, .synonyms = "lod", .old_tab = "graphics", .old_heading = "Grass draw distance"},
    // ---- Shaders
    {.id = "performance.shader_compile", .key = "backgroundShaders", .env = "WWHD_BG_SHADERS", .page = Page::Performance, .section = "Shaders", .label = "Shader compile: Off (exact)", .kind = Kind::Choice, .synonyms = "stutter async background shaders", .old_tab = "graphics", .old_heading = "Effects"},
    {.id = "performance.shader_rebuild", .key = "shader rebuild request", .store = Store::OwnFile, .page = Page::Performance, .section = "Shaders", .label = "Rebuild shader cache", .kind = Kind::Action, .flags = kRestart, .needs = kBuiltinRenderer, .old_tab = "graphics", .old_heading = "Shader cache"},
    {.id = "performance.shader_template", .page = Page::Performance, .section = "Shaders", .label = "Export shader template", .kind = Kind::Action, .flags = kAdvanced, .platform = kDesktop, .needs = kBuiltinRenderer, .old_tab = "graphics", .old_heading = "Shader cache"},
    // ---- Renderer
    {.id = "performance.renderer", .key = "renderer", .page = Page::Performance, .section = "Renderer", .label = "Renderer (takes effect after a restart)", .kind = Kind::Choice, .flags = kRestart, .platform = kDesktop, .needs = kRendererChoice, .synonyms = "metal vulkan moltenvk", .old_tab = "graphics", .old_heading = "Renderer (takes effect after a restart)"},
    {.id = "performance.gpu", .key = "vkDevice", .store = Store::Graphics, .env = "WWHD_VK_DEVICE", .page = Page::Performance, .section = "Renderer", .label = "GPU (Vulkan)", .kind = Kind::Choice, .flags = kRestart | kAdvanced, .platform = kDesktop, .needs = kVulkan, .synonyms = "graphics card device", .old_tab = "graphics", .old_heading = "GPU (Vulkan)"},
    {.id = "performance.gpu_driver", .key = "driver store", .store = Store::OwnFile, .page = Page::Performance, .section = "Renderer", .label = "GPU driver (Snapdragon / Adreno)", .kind = Kind::Choice, .flags = kRestart | kAdvanced, .platform = kAndroid, .synonyms = "turnip mesa", .old_tab = "graphics", .old_heading = "GPU driver (Snapdragon / Adreno)"},
    // ---- Presentation, Overlay
    {.id = "performance.present_mode", .key = "vkPresentMode", .store = Store::Graphics, .env = "WWHD_VK_PRESENT_MODE", .page = Page::Performance, .section = "Presentation", .label = "Presentation (Vulkan)", .kind = Kind::Choice, .synonyms = "vsync tearing latency", .old_tab = "graphics", .old_heading = "Presentation (Vulkan)"},
    {.id = "performance.overlay", .key = "perfOverlay", .page = Page::Performance, .section = "Overlay", .label = "Performance overlay", .kind = Kind::Choice, .synonyms = "fps counter frame time", .old_tab = "graphics", .old_heading = "Overlay"},
    {.id = "performance.reset_averages", .store = Store::Session, .page = Page::Performance, .section = "Overlay", .label = "Reset performance averages", .kind = Kind::Action, .flags = kAdvanced, .old_tab = "graphics", .old_heading = "Overlay"},
    {.id = "performance.profiling", .key = "detailedProfiling", .env = "WWHD_PROFILE", .page = Page::Performance, .section = "Overlay", .label = "Detailed performance profiling", .flags = kAdvanced, .old_tab = "graphics", .old_heading = "Overlay"},
    {.id = "performance.copy_report", .page = Page::Performance, .section = "Overlay", .label = "Copy performance report", .kind = Kind::Action, .needs = kClipboard, .synonyms = "bug report", .old_tab = "graphics", .old_heading = "Overlay"},
    // ---- Advanced (Vulkan)
    {.id = "performance.record_worker", .key = "vkRecordWorker", .env = "WWHD_VK_RECORD_WORKER", .page = Page::Performance, .section = "Advanced", .label = "Record graphics on a second thread", .flags = kRestart | kAdvanced, .needs = kVulkan, .synonyms = "thread", .old_tab = "graphics", .old_heading = "Advanced"},
    {.id = "performance.smooth_pacing", .key = "vkSmoothPacing", .env = "WWHD_VK_DISPLAY_PACING", .page = Page::Performance, .section = "Advanced", .label = "Smooth frame pacing", .flags = kRestart | kAdvanced, .needs = kVulkan | kSmoothDevice, .old_tab = "graphics", .old_heading = "Advanced", .group = "performance.record_worker"},

    // ============================================================ Sound (today: Audio)
    {.id = "sound.master", .key = "audioVolume", .env = "WWHD_AUDIO_VOLUME", .page = Page::Sound, .section = "Volume", .label = "Master volume", .kind = Kind::Number, .synonyms = "mute loudness", .old_tab = "audio", .old_heading = "", .def = "100"},
    {.id = "sound.music", .key = "audioMusicVolume", .page = Page::Sound, .section = "Volume", .label = "Music", .kind = Kind::Number, .synonyms = "volume", .old_tab = "audio", .old_heading = ""},
    {.id = "sound.effects", .key = "audioEffectsVolume", .page = Page::Sound, .section = "Volume", .label = "Sound effects", .kind = Kind::Number, .synonyms = "volume sfx", .old_tab = "audio", .old_heading = ""},
    {.id = "sound.voices", .key = "audioVoicesVolume", .page = Page::Sound, .section = "Volume", .label = "Voices", .kind = Kind::Number, .synonyms = "volume", .old_tab = "audio", .old_heading = ""},
    {.id = "sound.ambience", .key = "audioAmbienceVolume", .page = Page::Sound, .section = "Volume", .label = "Ambience", .kind = Kind::Number, .synonyms = "volume sea wind", .old_tab = "audio", .old_heading = ""},
    {.id = "sound.gamepad_sounds", .key = "audioGamepadSounds", .env = "WWHD_AUDIO_GAMEPAD_SOUNDS", .page = Page::Sound, .section = "GamePad sounds", .label = "GamePad sounds through main speakers", .synonyms = "speaker", .old_tab = "audio", .old_heading = ""},
    {.id = "sound.gamepad_volume", .key = "audioGamepadVolume", .env = "WWHD_AUDIO_GAMEPAD_VOLUME", .page = Page::Sound, .section = "GamePad sounds", .label = "GamePad sounds volume", .kind = Kind::Number, .old_tab = "audio", .old_heading = ""},
    {.id = "sound.menu_sounds", .key = "audioMenuSounds", .env = "WWHD_MENU_SOUNDS", .page = Page::Sound, .section = "GamePad sounds", .label = "Menu sounds", .synonyms = "ui click", .old_tab = "audio", .old_heading = ""},
    {.id = "sound.speakers", .key = "audioSpeakers", .env = "WWHD_AUDIO_SPEAKERS", .page = Page::Sound, .section = "Output", .label = "Speakers", .kind = Kind::Choice, .flags = kRestart, .needs = kSpeakerChoice, .synonyms = "surround 5.1 stereo", .old_tab = "audio", .old_heading = ""},
    {.id = "sound.test_speakers", .store = Store::Session, .page = Page::Sound, .section = "Output", .label = "Test speakers", .kind = Kind::Action, .flags = kAdvanced, .old_tab = "audio", .old_heading = ""},

    // ============================================================ System
    {.id = "system.language", .key = "language", .env = "WWHD_LANGUAGE", .page = Page::System, .section = "Language", .label = "Console language (applies on the next start)", .kind = Kind::Choice, .flags = kRestart, .synonyms = "english french spanish german text", .old_tab = "about", .old_heading = "Console language (applies on the next start)", .more_keys = "language_region"},
    {.id = "system.settings2", .key = "settings2", .env = "WWHD_SETTINGS2", .page = Page::System, .section = "Menu", .label = "Try the new Settings", .synonyms = "settings 2.0 pages tabs", .old_tab = "about", .old_heading = "About", .def = "0"},
    {.id = "system.ui_size", .key = "uiSize", .page = Page::System, .section = "Menu", .label = "UI size", .kind = Kind::Choice, .platform = kAndroid, .synonyms = "scale font interface", .old_tab = "display", .old_heading = "Interface"},
    {.id = "system.menu_brightness", .key = "hdrMenuWhite", .page = Page::System, .section = "Menu", .label = "Settings menu brightness", .kind = Kind::Number, .needs = kVulkan | kHdr, .synonyms = "hdr nits", .old_tab = "graphics", .old_heading = "HDR output"},
    {.id = "system.screenshot_gamepad", .key = "screenshotGamePad", .page = Page::System, .section = "Screenshots", .label = "Also save the GamePad screen (while it is shown)", .needs = kScreenshots, .synonyms = "screenshot png", .old_tab = "saves", .old_heading = "Screenshots", .def = "0"},
    {.id = "system.screenshot_folder", .page = Page::System, .section = "Screenshots", .label = "Open screenshots folder", .kind = Kind::Action, .needs = kScreenshots, .old_tab = "saves", .old_heading = "Screenshots"},
    {.id = "system.copy_save_report", .page = Page::System, .section = "Bug reports", .label = "Copy save for bug report", .kind = Kind::Action, .old_tab = "saves", .old_heading = "Save states"},
    {.id = "system.share_log", .page = Page::System, .section = "Bug reports", .label = "Share log", .kind = Kind::Action, .platform = kAndroid, .old_tab = "graphics", .old_heading = "Bug reports"},
    {.id = "system.share_saves", .store = Store::Session, .page = Page::System, .section = "Bug reports", .label = "Include my save files", .platform = kAndroid, .old_tab = "graphics", .old_heading = "Bug reports", .group = "system.share_log"},
    {.id = "system.log_file", .key = "logFile", .env = "WWHD_LOG_FILE", .page = Page::System, .section = "Bug reports", .label = "Write a log file", .flags = kRestart, .synonyms = "wwhd.log logging", .old_tab = "graphics", .old_heading = "Bug reports"},
    // ---- Debug (shown with Show advanced only)
    {.id = "system.uncapped", .store = Store::Session, .page = Page::System, .section = "Debug", .label = "Uncapped (debug: the game runs too fast)", .flags = kAdvanced | kDebug, .synonyms = "unlimited fps", .old_tab = "graphics", .old_heading = "Frame rate"},
    {.id = "system.full_states", .key = "full_save_states.cfg", .store = Store::StatesDir, .env = "WWHD_FULL_SAVE_STATES", .page = Page::System, .section = "Debug", .label = "Full save states (large, contain game data, don't share) - for debugging", .flags = kAdvanced | kDebug, .needs = kFullStates, .old_tab = "saves", .old_heading = "Save states"},
    {.id = "system.full_state_path", .key = "full_save_path.cfg", .store = Store::StatesDir, .page = Page::System, .section = "Debug", .label = "Full-state save path", .kind = Kind::Choice, .flags = kAdvanced | kDebug, .needs = kFullStates, .old_tab = "saves", .old_heading = "Save states"},
    {.id = "system.vertex_fallback", .key = "vkVertexFallback", .env = "WWHD_VK_VERTEX_FALLBACK", .page = Page::System, .section = "Debug", .label = "Force RGB vertex fallback", .flags = kAdvanced | kDebug | kRestart, .needs = kVulkan, .old_tab = "graphics", .old_heading = "Advanced", .def = "0"},
    {.id = "system.cpu_vertices", .key = "vkCpuVertices", .env = "WWHD_VK_CPU_VERTICES", .page = Page::System, .section = "Debug", .label = "Convert vertices on the CPU", .kind = Kind::Choice, .flags = kAdvanced | kDebug | kRestart, .needs = kVulkan, .synonyms = "powervr", .old_tab = "graphics", .old_heading = "Advanced"},
    {.id = "system.cpu_vertex_class", .key = "vkCpuVertexClasses", .env = "WWHD_VK_CPU_VERTEX_CLASSES", .page = Page::System, .section = "Debug", .label = "CPU conversion class", .kind = Kind::Choice, .flags = kAdvanced | kDebug | kRestart, .needs = kVulkan, .old_tab = "graphics", .old_heading = "Vertex conversion diagnostics", .group = "system.cpu_vertices"},
    {.id = "system.full_precision", .key = "vkFullPrecision", .env = "WWHD_VK_FULL_PRECISION", .page = Page::System, .section = "Debug", .label = "Full precision in shaders", .flags = kAdvanced | kDebug | kRestart, .needs = kVulkan, .old_tab = "graphics", .old_heading = "Advanced", .group = "system.cpu_vertices"},
    {.id = "system.no_vertex_reuse", .key = "vkNoVertexReuse", .env = "WWHD_VK_NO_VERTEX_REUSE", .page = Page::System, .section = "Debug", .label = "No vertex reuse", .flags = kAdvanced | kDebug | kRestart, .needs = kVulkan, .old_tab = "graphics", .old_heading = "Advanced", .group = "system.cpu_vertices"},

    // ============================================================ Mods (today: Mods > More, Community)
    {.id = "mods.show_experimental", .key = "mod.showExperimental", .page = Page::Mods, .section = "Mod list", .label = "Show experimental mods", .flags = kOwnPage, .old_tab = "mods", .old_heading = "Available to download"},
    {.id = "mods.auto_check", .key = "mod.catalogue.auto", .page = Page::Mods, .section = "Mod list", .label = "Check for new mods automatically", .flags = kOwnPage, .needs = kModDownloads, .synonyms = "update catalogue", .old_tab = "mods", .old_heading = "Mod list"},
    {.id = "mods.catalogue_url", .key = "mod.catalogue.url", .env = "WWHD_MOD_CATALOGUE", .page = Page::Mods, .section = "Mod list", .label = "Use this list", .kind = Kind::Action, .flags = kAdvanced | kOwnPage, .needs = kModDownloads, .synonyms = "catalogue url", .old_tab = "mods", .old_heading = "Mod list"},
    {.id = "mods.profile", .key = "profiles.json", .store = Store::OwnFile, .page = Page::Mods, .section = "Profiles", .label = "Profile", .kind = Kind::Choice, .flags = kOwnPage, .old_tab = "mods", .old_heading = "Profiles"},
    {.id = "mods.code_mods", .key = "code-mod switch", .store = Store::OwnFile, .page = Page::Mods, .section = "Code mods", .label = "Use code mods", .flags = kRestart | kOwnPage, .needs = kCodeMods, .old_tab = "mods", .old_heading = "Code-mod support"},
    {.id = "mods.classic_wind_waker", .key = "mod.classic-wind-waker.enabled", .store = Store::ModSettings, .env = "WWHD_MOD_CLASSIC_TACT", .page = Page::Mods, .section = "Speedrun", .label = "Classic Wind Waker (dive and storage)", .flags = kOwnPage, .synonyms = "speedrun storage dive", .old_tab = "mods", .old_heading = "Speedrun", .def = "0"},
    // ---- Cheats (not saved: they change the game in play; "Save in the game to keep them")
    {.id = "mods.cheat_grants", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "Give all items", .kind = Kind::Action, .flags = kOwnPage, .synonyms = "cheat hearts rupees sword figurines", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.infinite_health", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "Infinite health", .flags = kOwnPage, .synonyms = "cheat god mode", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.infinite_magic", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "Infinite magic", .flags = kOwnPage, .synonyms = "cheat", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.infinite_ammo", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "Infinite arrows and bombs", .flags = kOwnPage, .synonyms = "cheat", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.infinite_rupees", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "Infinite rupees", .flags = kOwnPage, .synonyms = "cheat money", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.infinite_bags", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "Infinite bait and spoils", .flags = kOwnPage, .synonyms = "cheat", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.infinite_breath", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "Infinite swimming", .flags = kOwnPage, .synonyms = "cheat", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.moon_jump", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "Moon jump (hold its input, L1 / Q by default: Controls; left stick steers)", .flags = kOwnPage, .synonyms = "cheat fly", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.moon_no_fall", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "No fall damage after moon jump", .flags = kOwnPage, .synonyms = "cheat", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.story_items", .store = Store::SaveFile, .page = Page::Mods, .section = "Cheats", .label = "Story items", .kind = Kind::Action, .flags = kAdvanced | kOwnPage, .synonyms = "pearls master sword", .old_tab = "mods", .old_heading = "Cheats"},
    {.id = "mods.story_cheats", .store = Store::Session, .page = Page::Mods, .section = "Cheats", .label = "All songs", .kind = Kind::Action, .flags = kAdvanced | kOwnPage, .synonyms = "triforce shards map compass key", .old_tab = "mods", .old_heading = "Story cheats (can break story events; use a spare save file)"},
};
inline constexpr size_t kOptionCount = sizeof kOptions / sizeof kOptions[0];

// Quick setup (step 2: until the presets of step 3): the most-changed options, shown again on that page
inline constexpr const char* kQuickSetup[] = {"performance.frame_rate", "controls.touch_controls", "system.ui_size",
                                              "system.language"};

inline constexpr const Option* find(std::string_view id) {
    for (const Option& o : kOptions)
        if (id == o.id) return &o;
    return nullptr;
}

}  // namespace settings_registry
