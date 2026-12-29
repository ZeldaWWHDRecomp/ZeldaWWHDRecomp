#include "manager.h"
#include "cutscene_skip_host.h"
#include "packages.h"
#include "mods.h"
#include "camera_mouse.h"
#include "climb.h"
#include "mouse_wheel.h"
#include "game_progress_host.h"
#include "achievements_host.h"
#include "../overlay/hostui.h"
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <string>

namespace mods::manager {
namespace {
const Entry catalogue[] = {
    {"target-letterbox", "Letterbox while targeting", "Camera",
     "Choose whether bars remain during enemy lock-on and free targeting. Cutscenes and special cameras keep their original bars.",
     "WWHD_TARGET_LETTERBOX", letterbox_while_targeting, set_letterbox_while_targeting, false, true},
    {"direct-camera", "Direct right-stick camera", "Camera",
     "Turn the camera immediately with the right stick, without the original easing.",
     "WWHD_MOD_DIRECT_CAMERA", direct_camera, set_direct_camera},
    {"camera-directed-items", "Camera-directed items (prototype)", "Gameplay",
     "Experimental initial horizontal facing for supported grounded item actions; Leaf gust also follows camera pitch. "
     "Lock-on, ongoing first-person aim and other projectile pitch stay native. New item coverage needs gameplay validation.",
     "WWHD_MOD_CAMERA_DIRECTED_ITEMS", camera_directed_items, set_camera_directed_items},
    {"mouse-camera", "Mouse camera", "Camera",
     "Click the game picture to capture the mouse. Move it to look around on foot or while sailing, to look and aim in first person "
     "(R3 look, bow, hookshot, boomerang, grappling hook, telescope, Picto Box) as in a PC shooter, or to aim the boat cannon; "
     "Esc releases it.",
     "WWHD_MOD_MOUSE_CAMERA", mouse_camera, set_mouse_camera},
    // the Mouse wheel choice's First person (issue #696, mouse_wheel.h): Controls shows the choice, not this switch
    {"first-person", "First-person shortcut", "Camera",
     "Enter first person with R3 or the mouse wheel.",
     "WWHD_MOD_FIRST_PERSON", first_person_wheel, set_first_person_wheel},
    {"lock-on", "Extended enemy lock-on", "Gameplay",
     "Extend enemy targeting range and press R3 while locked on to cycle enemy targets. "
     "Disabled keeps the original targeting behavior.",
     "WWHD_MOD_LOCK_ON", extended_lock_on, set_extended_lock_on},
    {"wall-climb", "Climb any wall", "Gameplay",
     "Grab and climb walls using a stamina wheel. A or B lets go.",
     "WWHD_CLIMB", climb_enabled, set_climb_enabled},
    {"quick-use", "Quick-use locked items", "Gameplay",
     "One press completes item preparation and use against a locked enemy. Items that already use "
     "one press keep their native action; menus and contextual interactions stay native. "
     "Outside enemy lock, native aiming is unchanged.",
     "WWHD_MOD_QUICK_USE", quick_use, set_quick_use},
    {"quick-doors", "Quick doors", "Gameplay",
     "Faster: door-opening and closing events run at four times their normal speed. Walk through: dungeon "
     "shutters and house doors open as Link walks up and he walks through without the door scene (or opens them "
     "with A); locked and boss doors keep their scene, sped up.",
     "WWHD_MOD_QUICK_DOORS", quick_doors, set_quick_doors},
    {"move-speed", "Run/swim speed", "Gameplay",
     "Boost Link's running and swimming speed, separate multipliers, held or toggled, with a stamina "
     "bar and a cooldown. Default: hold L3 (rebind it in Controls).",
     "WWHD_MOD_MOVE_SPEED", move_speed, set_move_speed},
    {"ladder-speed", "Faster ladders", "Gameplay",
     "Climb ladders faster. The climbing animation plays faster, so hands and feet stay in step.",
     "WWHD_MOD_LADDER_SPEED", ladder_speed, set_ladder_speed},
    {"sidle-speed", "Faster sidling", "Gameplay",
     "Sidle along walls faster. The animation speeds up with the movement.",
     "WWHD_MOD_SIDLE_SPEED", sidle_speed, set_sidle_speed},
    {"ivy-speed", "Faster ivy climbing", "Gameplay",
     "Climb ivy and vines faster, up, down and sideways. The climbing animation plays faster.",
     "WWHD_MOD_IVY_SPEED", ivy_speed, set_ivy_speed},
    {"hang-speed", "Faster ledge hanging", "Gameplay",
     "Move along a ledge faster while hanging from it. The animation plays faster.",
     "WWHD_MOD_HANG_SPEED", hang_speed, set_hang_speed},
    {"sail-speed", "Sailing speed", "Gameplay",
     "Sail faster, with separate multipliers for the normal sail and the Swift Sail.",
     "WWHD_MOD_SAIL_SPEED", sail_speed, set_sail_speed},
    {"auto-wind", "Automatic wind", "Gameplay",
     "Makes the normal sail behave like the Swift Sail: the wind always blows the way the boat is heading.",
     "WWHD_MOD_AUTO_WIND", auto_wind, set_auto_wind},
    {"jump-anywhere", "Jump anywhere", "Gameplay",
     "Jump from standing or running with a button (default L), optionally once more in the air. "
     "Can also turn off the automatic jumps off ledges.",
     "WWHD_MOD_JUMP", jump_anywhere, set_jump_anywhere},
    {"leaf-rise", "Deku Leaf: wave to rise", "Gameplay",
     "While Link glides on the Deku Leaf, each wave of the leaf (its button again) lifts him a little. Holding "
     "the button waves on. The height of a wave is a choice; the leaf still uses magic as usual.",
     "WWHD_MOD_LEAF_RISE", leaf_rise, set_leaf_rise},
    {"fast-forward", "Fast forward cutscenes and dialogue", "Gameplay",
     "Hold the selected button during events to play faster. Choices still wait for input.",
     "WWHD_MOD_FAST_FORWARD", fast_forward, set_fast_forward},
    {"cutscene-skip", "Skip cutscenes", "Gameplay",
     "Hold + during a cutscene to skip the rest of it. Questions to you and parts you play stop the skip.",
     "WWHD_MOD_CUTSCENE_SKIP", cutscene_skip, set_cutscene_skip},
    {"story-system", "Story system", "Story",
     "Letters, quests, the story notebook and mod charts. It comes with the Story Notebook package, which the "
     "mod manager downloads from the mod catalogue and keeps installed while this is on.",
     "WWHD_STORY_SYSTEM", story_system, set_story_system, true, true},  // on by default, as g_story_system starts
    {"game-progress", "Game progress", "Game",
     "How far your save file is: a percent and a checklist of what you have collected and what is still missing, and a "
     "map of where each thing is found. On the item menu's settings page (Game tab); optionally the percent on screen.",
     "WWHD_MOD_GAME_PROGRESS", game_progress::enabled, game_progress::set_enabled},
    {"achievements", "Achievements", "Game",
     "99 goals, from the story to the Savage Labyrinth, read from your save data and earned for good, for all save games "
     "and for each one, with a pop-up of Link holding each one up. Cheats pause them unless Earn with cheats is on.",
     "WWHD_MOD_ACHIEVEMENTS", achievements::enabled, achievements::set_enabled},
    {"fast-scenes", "Fast scene changes", "Gameplay",
     "Speed up fades and scene transitions while keeping ordinary gameplay at normal speed.",
     "WWHD_MOD_FAST_SCENES", fast_scenes, set_fast_scenes},
    {"instant-text", "Instant text", "Gameplay",
     "Message boxes show their whole text at once instead of letter by letter. A box still waits for A "
     "before the next one.",
     "WWHD_MOD_INSTANT_TEXT", instant_text, set_instant_text},
    {"no-text-pauses", "No pauses in texts", "Gameplay",
     "Leaves out the short pauses written into some texts, so the rest of the line follows at once.",
     "WWHD_MOD_NO_TEXT_PAUSES", no_text_pauses, set_no_text_pauses},
    {"fix-game-bugs", "Fix original game bugs", "Game",
     "Fixes bugs that are in the original game, such as the pause menu losing its selection cursor after a door "
     "when the map's chart was zoomed in. Off, the game behaves exactly as the original.",
     "WWHD_MOD_FIX_GAME_BUGS", fix_game_bugs, set_fix_game_bugs, false, true},
    // shown in Mods > More > Speedrun (overlay/mods_tab.h), not in the built-in list
    {"classic-wind-waker", "Classic Wind Waker (dive and storage)", "Speedrun",
     "Brings back the original GameCube Wind Waker behaviour that speedrun tricks use: the dive out of a ledge climb "
     "and dry storage. HD normally cancels the Wind Waker as soon as Link starts to fall, and puts him back into his "
     "waiting state when it ends. Takes effect at once.",
     "WWHD_MOD_CLASSIC_TACT", classic_wind_waker, set_classic_wind_waker},
};
std::string key(const Entry& entry) { return std::string("mod.")+entry.id+".enabled"; }
bool player_preferences() { return !std::getenv("WWHD_NO_HOST_INPUT"); }
constexpr const char* kMouseWheelKey = "mod.mouse-wheel";  // mouse_wheel::Mode (issue #696)
void save_mouse_wheel() {
    if (player_preferences() && !std::getenv("WWHD_MOUSE_WHEEL"))
        hostui::set(kMouseWheelKey, std::to_string(mouse_wheel_mode()).c_str());
}
const NumberOption traversal_catalogue[] = {
    {"mod.ladder-speed.factor", "ladder-speed.factor", "WWHD_MOD_LADDER_FACTOR", ladder_speed_factor, set_ladder_speed_factor},
    {"mod.sidle-speed.factor", "sidle-speed.factor", "WWHD_MOD_SIDLE_FACTOR", sidle_speed_factor, set_sidle_speed_factor},
    {"mod.ivy-speed.factor", "ivy-speed.factor", "WWHD_MOD_IVY_FACTOR", ivy_speed_factor, set_ivy_speed_factor},
    {"mod.hang-speed.factor", "hang-speed.factor", "WWHD_MOD_HANG_FACTOR", hang_speed_factor, set_hang_speed_factor},
    {"mod.sail-speed.normal", "sail-speed.normal", "WWHD_MOD_SAIL_FACTOR", sail_speed_normal_factor, set_sail_speed_normal_factor},
    {"mod.sail-speed.swift", "sail-speed.swift", "WWHD_MOD_SWIFT_SAIL_FACTOR", sail_speed_swift_factor, set_sail_speed_swift_factor},
};
}  // namespace

std::span<const NumberOption> traversal_options() { return traversal_catalogue; }
void set_traversal_option(std::string_view profile_key, float value) {
    for (const auto& option : traversal_catalogue) {
        if (profile_key != option.profile_key) continue;
        option.apply(value);
        const float applied = option.value();
        if (player_preferences()) hostui::set(option.key, std::to_string(applied));
        packages::remember_option(option.profile_key, applied);
        return;
    }
}

std::span<const Entry> entries() { return catalogue; }
bool changes_gameplay(std::string_view id) {
    static constexpr std::string_view kGameplay[] = {"camera-directed-items", "lock-on", "wall-climb", "quick-use", "quick-doors",
                                                     "move-speed", "ladder-speed", "sidle-speed", "ivy-speed", "hang-speed",
                                                     "sail-speed", "auto-wind", "jump-anywhere", "leaf-rise"};
    // (not the Story system itself: on by default, it changes nothing until a story package, which carries its own
    // "gameplay" flag, is installed)
    for (std::string_view g : kGameplay) if (g == id) return true;
    return false;
}
const Entry* find(std::string_view id) {
    for (const auto& entry : catalogue) if (id == entry.id) return &entry;
    return nullptr;
}
void load_saved() {
    if (!player_preferences()) return;
    for (const auto& entry : catalogue) {
        // An explicitly supplied zero also overrides a saved enabled preference.
        if (std::getenv(entry.startup_env) || (std::string_view(entry.id) == "target-letterbox" && std::getenv("WWHD_TARGET_LETTERBOX_MODE")) ||
            (std::string_view(entry.id) == "first-person" && std::getenv("WWHD_MOUSE_WHEEL")))
            continue;
        std::string value;
        if (hostui::get(key(entry).c_str(), value) && (value == "0" || value == "1"))
            if (entry.enabled() != (value == "1")) entry.apply(value == "1");
    }
    // Mouse wheel (issue #696): the choice, once saved; before that the old switch above gave First person (on) or
    // Bindings (off, the default)
    if (!std::getenv("WWHD_MOUSE_WHEEL") && !std::getenv("WWHD_MOD_FIRST_PERSON")) {
        std::string v;
        if (hostui::get(kMouseWheelKey, v) && v.size() == 1 && v[0] >= '0' && v[0] < '0' + mouse_wheel::kModeCount)
            set_mouse_wheel_mode(v[0] - '0');
    }
    // Test aid for the settings round trip (a run that saves player preferences): WWHD_TEST_BUILTIN_SET=<id>=<0|1>
    // switches one built-in mod as its switch in the Settings window does, saved for the next start.
    if (const char* t = std::getenv("WWHD_TEST_BUILTIN_SET")) {
        const std::string_view v = t;
        const size_t eq = v.rfind('=');
        if (eq != std::string_view::npos && (v.substr(eq + 1) == "0" || v.substr(eq + 1) == "1"))
            set_enabled(v.substr(0, eq), v.substr(eq + 1) == "1");
    }
    auto number = [](const char* key, const char* env, float lo, float hi, void (*apply)(float)) {
        if (std::getenv(env)) return;
        std::string value;
        if (!hostui::get(key, value) || value.empty()) return;
        char* end = nullptr;
        float parsed = std::strtof(value.c_str(), &end);
        if (end != value.c_str() && *end == '\0' && std::isfinite(parsed) && parsed >= lo && parsed <= hi)
            apply(parsed);
    };
    if (!std::getenv("WWHD_MOD_FF_RATE")) {
        std::string v;
        if (hostui::get("mod.fast-forward.rate", v) && (v == "2" || v == "3" || v == "4"))
            set_fast_forward_rate(unsigned(v[0] - '0'));
    }
    if (!std::getenv("WWHD_MOD_FF_BUTTON")) {
        std::string v;
        if (hostui::get("mod.fast-forward.button", v)) {
            char* end = nullptr;
            auto n = std::strtoul(v.c_str(), &end, 10);
            if (end != v.c_str() && !*end && n <= UINT32_MAX) set_fast_forward_button(uint32_t(n));
        }
    }
    if (!std::getenv("WWHD_MOD_FF_MUTE")) {
        std::string v;
        if (hostui::get("mod.fast-forward.mute", v) && (v == "0" || v == "1")) set_fast_forward_mute(v == "1");
    }
    if (!std::getenv("WWHD_TARGET_LETTERBOX") && !std::getenv("WWHD_TARGET_LETTERBOX_MODE") &&
        !letterbox_while_targeting())
        number("mod.target-letterbox.mode", "WWHD_TARGET_LETTERBOX_MODE", 1.f, 2.f,
               [](float value) { if (std::floor(value) == value) set_targeting_letterbox_mode(int(value)); });
    number("mod.lock-on.range", "WWHD_MOD_LOCK_ON_RANGE", 1.f, 3.f, set_lock_on_range);
    number("mod.leaf-rise.height", "WWHD_MOD_LEAF_HEIGHT", 25.f, 400.f, set_leaf_rise_height);
    if (!std::getenv("WWHD_MOD_PROGRESS_ON_SCREEN")) {
        std::string v;
        if (hostui::get("mod.game-progress.on-screen", v) && (v == "0" || v == "1")) game_progress::set_on_screen(v == "1");
    }
    {  // Achievements' options (overlay.cpp writes them)
        achievements::Settings a = achievements::settings();
        auto flag = [](const char* key, bool& out) {
            std::string v;
            if (hostui::get(key, v) && (v == "0" || v == "1")) out = v == "1";
        };
        flag("mod.achievements.popup", a.popup);
        flag("mod.achievements.link", a.link);
        flag("mod.achievements.jingle", a.jingle);
        flag("mod.achievements.each-file", a.each_file);
        flag("mod.achievements.with-cheats", a.with_cheats);
        std::string v;
        if (hostui::get("mod.achievements.volume", v) && !v.empty()) {
            char* end = nullptr;
            const float f = std::strtof(v.c_str(), &end);
            if (end != v.c_str() && *end == '\0' && f >= 0 && f <= 1) a.volume = f;
        }
        achievements::set_settings(a);
    }
    if (!std::getenv("WWHD_MOD_LOCK_ON_CYCLING")) {
        std::string v;
        if (hostui::get("mod.lock-on.cycling", v) && (v == "0" || v == "1"))
            set_lock_on_cycling(v == "1");
    }
    if (!std::getenv("WWHD_MOD_QUICK_USE_SPEED")) {
        std::string value;
        if (hostui::get("mod.quick-use.speed", value) && !value.empty()) {
            char* end = nullptr;
            const double parsed = std::strtod(value.c_str(), &end);
            if (end != value.c_str() && *end == '\0' &&
                (parsed == 1.0 || parsed == 1.25 || parsed == 1.5))
                set_quick_use_speed(float(parsed));
        }
    }
    number("mod.move-speed.land", "WWHD_MOD_MOVE_FACTOR", 1.f, 4.f, set_move_speed_land_factor);
    number("mod.move-speed.swim", "WWHD_MOD_MOVE_SWIM", 1.f, 4.f, set_move_speed_swim_factor);
    // A settings file from before the split stored one factor, which applied to both states.
    if (!std::getenv("WWHD_MOD_MOVE_FACTOR") && !std::getenv("WWHD_MOD_MOVE_SWIM")) {
        std::string land_v, swim_v, legacy_v;
        if (hostui::get("mod.move-speed.factor", legacy_v) && !hostui::get("mod.move-speed.land", land_v) &&
            !hostui::get("mod.move-speed.swim", swim_v)) {
            char* end = nullptr;
            const float f = std::strtof(legacy_v.c_str(), &end);
            if (end != legacy_v.c_str() && *end == '\0' && std::isfinite(f) && f >= 1.f && f <= 4.f) {
                set_move_speed_land_factor(f);
                set_move_speed_swim_factor(f);
            }
        }
    }
    number("mod.move-speed.stamina", "WWHD_MOD_MOVE_STAMINA", 0.f, 60.f, set_move_speed_stamina_seconds);
    number("mod.move-speed.cooldown", "WWHD_MOD_MOVE_COOLDOWN", 0.f, 60.f, set_move_speed_cooldown_seconds);
    std::string mode;
    if (hostui::get("mod.move-speed.mode", mode) && (mode == "0" || mode == "1"))
        set_move_speed_mode(mode == "1" ? MoveMode::kToggle : MoveMode::kHold);
    if (!std::getenv("WWHD_MOD_MOVE_BAR")) {
        std::string v;
        if (hostui::get("mod.move-speed.bar", v) && (v == "0" || v == "1")) set_move_speed_bar(v == "1");
    }
    std::string anim;
    if (!std::getenv("WWHD_MOD_MOVE_ANIM") && hostui::get("mod.move-speed.anim", anim) && valid_move_anim_id(anim))
        set_move_speed_anim(move_anim_from_id(anim));
    for (const auto& option : traversal_options()) number(option.key, option.startup_env, 1.f, 3.f, option.apply);
    number("mod.direct-camera.speed", "WWHD_MOD_CAMERA_SPEED", .5f, 2.f, set_camera_speed);
    std::string button;
    if (!std::getenv("WWHD_MOD_MOVE_BUTTON") && hostui::get("mod.move-speed.button", button)) {
        char* end = nullptr;
        auto value = std::strtoul(button.c_str(), &end, 10);
        if (end != button.c_str() && *end == '\0' && value <= UINT32_MAX) set_move_speed_button(uint32_t(value));
    }
    number("mod.mouse-camera.sensitivity", "WWHD_MOD_MOUSE_SENS", camera_mouse::kSensitivityMin, camera_mouse::kSensitivityMax,
           set_mouse_sensitivity);
    number("mod.mouse-camera.first-person", "WWHD_MOD_MOUSE_FP", camera_mouse::kFirstPersonMin, camera_mouse::kFirstPersonMax,
           set_mouse_first_person_scale);
    auto flag = [](const char* key, const char* env, void (*apply)(bool)) {
        std::string v;
        if (!std::getenv(env) && hostui::get(key, v) && (v == "0" || v == "1")) apply(v == "1");
    };
    flag("mod.jump-anywhere.double", "WWHD_MOD_JUMP_DOUBLE", set_double_jump);
    if (!std::getenv("WWHD_MOD_DOOR_MODE")) {
        std::string v;
        if (hostui::get("mod.quick-doors.mode", v) && (v == "faster" || v == "walk"))
            set_door_mode(v == "walk" ? kDoorWalk : kDoorFaster);
    }
    flag("mod.quick-doors.by-a", "WWHD_MOD_WALK_DOORS_A", set_walk_doors_by_a);
    flag("mod.jump-anywhere.no-auto", "WWHD_MOD_JUMP_NO_AUTO", set_no_auto_jump);
    std::string jump;
    if (!std::getenv("WWHD_MOD_JUMP_BUTTON") && hostui::get("mod.jump-anywhere.button", jump)) {
        char* end = nullptr;
        auto value = std::strtoul(jump.c_str(), &end, 10);
        if (end != jump.c_str() && *end == '\0' && value <= UINT32_MAX) set_jump_button(uint32_t(value));
    }
}
bool set_enabled(std::string_view id, bool on) {
    const auto* entry = find(id);
    if (!entry) return false;
    std::string error;
    if (entry->enabled() != on && !packages::builtin_change_allowed(std::string(id), on, error))
        return false;
    if (entry->enabled() != on) entry->apply(on);
    if (player_preferences()) hostui::set(key(*entry).c_str(), on ? "1" : "0");
    packages::remember_builtin(std::string(id), on);
    if (id == "first-person") save_mouse_wheel();  // the choice follows the switch
    return true;
}
bool set_mouse_wheel(int mode) {
    mode = std::clamp(mode, 0, mouse_wheel::kModeCount - 1);
    const bool fp = mode == mouse_wheel::kFirstPerson;
    std::string error;
    if (first_person_wheel() != fp && !packages::builtin_change_allowed("first-person", fp, error)) return false;
    set_mouse_wheel_mode(mode);
    if (player_preferences()) hostui::set("mod.first-person.enabled", fp ? "1" : "0");
    packages::remember_builtin("first-person", fp);
    save_mouse_wheel();
    return true;
}
void disable_all() {
    for (const auto& entry : catalogue) set_enabled(entry.id, false);
}
}  // namespace mods::manager
