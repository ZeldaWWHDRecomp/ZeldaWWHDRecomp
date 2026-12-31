// The common settings list (game_settings.h).
#include "game_settings.h"
#if WWHD_ONLINE
#include "coop_settings.h"
#endif
#include "game_progress_host.h"
#include "achievements_host.h"
#include "achievements_page.h"
#include "game_settings_page.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <cstdio>
#include <map>
#include <atomic>
#include <memory>
#include <mutex>

#include "input_map.h"
#include "manager.h"
#include "mods.h"
#include "camera_mouse.h"
#include "packages.h"
#include "game_settings_graphics.h"
#include "player_name.h"
#include "../aspect.h"
#include "../dynres.h"
#include "../framegen.h"
#include "../gfx/renderer.h"
#include "../gfx/gamepad_backdrop_options.h"
#include "../gfx/tall_gamepad_options.h"
#include "../gfx/auto_pip_options.h"
#include "../interp.h"
#if WWHD_DECOMP
#include "../t60/t60.h"  // (the Frame rate's true-logic choices)
#endif
#include "../input.h"
#include "../rumble.h"
#include "../platform/phone_rumble.h"
#ifdef __ANDROID__
#include "../gfx/display_modes.h"
#include "../platform/touch_options.h"
#endif
#include "../overlay/hostui.h"
#include "runtime.h"

namespace game_settings {
namespace packages = mods::packages;
namespace json = mods::json;
namespace {

std::mutex g_mu;
std::vector<Item>& registry() {
    static std::vector<Item> items;
    return items;
}
std::map<std::string, float> g_pending;  // id -> value posted, not yet applied (g_mu)

const char* const kTabOrder[] = {"camera", "controls", "screen", "graphics", "game", "online", "mods"};

// a built-in mod's switch (mods/manager.cpp: the same entry the Mods tab switches)
Item builtin_toggle(const char* tab, const char* mod_id, const char* label, const char* help) {
    Item it;
    it.id = mod_id, it.tab = tab, it.label = label, it.help = help, it.kind = Kind::Toggle;
    const std::string id = mod_id;
    it.get = [id] {
        const auto* e = mods::manager::find(id);
        return e && e->enabled() ? 1.0f : 0.0f;
    };
    it.set = [id](float v) { mods::manager::set_enabled(id, v >= 0.5f); };
    return it;
}

// a label as the page shows it: capitalised ("automatic" -> "Automatic")
std::string capital(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = char(s[0] - 'a' + 'A');
    return s;
}

std::string times(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.2fx", v);
    return b;
}

}  // namespace

void set_targeting_letterbox_mode(int mode) {
    if (mode < 0 || mode > 2) return;
    if (!mods::manager::set_enabled("target-letterbox", mode == 0)) return;
    mods::set_targeting_letterbox_mode(mode);
    hostui::set("mod.target-letterbox.mode", std::to_string(mode));
    mods::packages::remember_option("target-letterbox.mode", mode);
}
void set_camera_speed(float speed) {
    mods::set_camera_speed(speed);
    hostui::set("mod.direct-camera.speed", std::to_string(speed));
    mods::packages::remember_option("direct-camera.speed", speed);
}
void set_mouse_sensitivity(float degrees) {
    mods::set_mouse_sensitivity(degrees);
    hostui::set("mod.mouse-camera.sensitivity", std::to_string(degrees));
    mods::packages::remember_option("mouse-camera.sensitivity", degrees);
}
void set_mouse_first_person_scale(float scale) {
    mods::set_mouse_first_person_scale(scale);
    hostui::set("mod.mouse-camera.first-person", std::to_string(scale));
    mods::packages::remember_option("mouse-camera.first-person", scale);
}
void set_invert_camera_y(bool on) {
    input_map::Mapping m = input_map::current();
    if (m.invert_camera_y == on) return;
    m.invert_camera_y = on;
    input_map::set_current(m);
}
void set_invert_camera_x(bool on) {
    input_map::Mapping m = input_map::current();
    if (m.invert_camera_x == on) return;
    m.invert_camera_x = on;
    input_map::set_current(m);
}

std::vector<std::string> tabs() {
    std::lock_guard lock(g_mu);
    std::vector<std::string> out;
    for (const char* t : kTabOrder)
        for (const Item& it : registry())
            if (it.tab == t) { out.push_back(t); break; }
    for (const Item& it : registry())
        if (std::find(out.begin(), out.end(), it.tab) == out.end()) out.push_back(it.tab);
    return out;
}
std::string tab_label(const std::string& tab) {
    if (tab == "camera") return "Camera";
    if (tab == "controls") return "Controls";
    if (tab == "screen") return "Screen";
    if (tab == "graphics") return "Graphics";
    if (tab == "game") return "Game";
    if (tab == "online") return "Online";
    if (tab == "mods") return "Mods";
    return tab;
}
std::vector<const Item*> items(const std::string& tab) {
    std::lock_guard lock(g_mu);
    std::vector<const Item*> out;
    for (const Item& it : registry())
        if (it.tab == tab) out.push_back(&it);
    return out;
}
const Item* find(const std::string& id) {
    std::lock_guard lock(g_mu);
    for (const Item& it : registry())
        if (it.id == id) return &it;
    return nullptr;
}
void add(Item item) {
    std::lock_guard lock(g_mu);
    for (Item& it : registry())
        if (it.id == item.id) { it = std::move(item); return; }
    if (registry().capacity() < 256) registry().reserve(256);  // the page keeps pointers between frames: no reallocation
    if (registry().size() >= 256) return;
    registry().push_back(std::move(item));
}

float pending(const std::string& id) {
    std::lock_guard lock(g_mu);
    auto it = g_pending.find(id);
    return it == g_pending.end() ? NAN : it->second;
}

static float current(const Item& item) {
    const float p = pending(item.id);
    return std::isnan(p) ? (item.get ? item.get() : 0.0f) : p;
}

std::string value_text(const Item& item) {
    const float v = current(item);
    switch (item.kind) {
    case Kind::Toggle: return v >= 0.5f ? "On" : "Off";
    case Kind::Choice: {
        const size_t i = size_t(std::clamp(int(std::lround(v)), 0, int(item.choices.size()) - 1));
        return item.choices.empty() ? "" : item.choices[i];
    }
    case Kind::Action: return item.text ? item.text() : "";
    case Kind::Number:
        if (item.format) return item.format(v);
        char b[32];
        const bool whole = item.step >= 1 && std::fabs(item.step - std::round(item.step)) < 1e-4f && std::fabs(item.min - std::round(item.min)) < 1e-4f;
        std::snprintf(b, sizeof b, whole ? "%.0f" : "%.2f", v);
        return b;
    }
    return "";
}

float apply(const Item& item, int direction) {
    const float v = current(item);
    if (item.kind == Kind::Action) {  // A or a tap only (Left / Right do nothing)
        if (direction == 0 && item.set) hostui::post([set = item.set] { set(0); });
        return v;
    }
    float next = v;
    switch (item.kind) {
    case Kind::Toggle: next = direction == 0 ? (v >= 0.5f ? 0.0f : 1.0f) : direction > 0 ? 1.0f : 0.0f; break;
    case Kind::Choice: {
        const int n = int(item.choices.size());
        if (n) next = float(((int(std::lround(v)) + (direction == 0 ? 1 : direction)) % n + n) % n);
        break;
    }
    case Kind::Number: {
        const int d = direction == 0 ? 1 : direction;
        // snap to the step grid, so a saved in-between value (a slider's 1.37x) lands on a step
        const float steps = std::round((v - item.min) / item.step) + float(d);
        next = std::clamp(item.min + steps * item.step, item.min, item.max);
        break;
    }
    case Kind::Action: break;  // (above)
    }
    if (next == v) return v;
    {
        std::lock_guard lock(g_mu);
        g_pending[item.id] = next;
    }
    const std::string id = item.id;
    auto set = item.set;
    hostui::post([id, set, next] {
        if (set) set(next);
        std::lock_guard lock(g_mu);
        if (auto it = g_pending.find(id); it != g_pending.end() && it->second == next) g_pending.erase(it);
    });
    return next;
}

void set_fov_scale(float scale) {
    aspect::set_fov_scale(scale);
    hostui::set("gameplayFovScale", std::to_string(scale));
    hostui::graphics_changed();
}
void set_rumble(bool on) {
    rumble::set_enabled(on);
    hostui::set("rumble", on ? "1" : "0");
}
void set_move_speed_bar(bool on) {
    mods::set_move_speed_bar(on);
    hostui::set("mod.move-speed.bar", on ? "1" : "0");
    mods::packages::remember_option("move-speed.bar", on);
}

namespace {
// a change of the controls mapping (controls.json), as the Settings window's Controls tab makes it
void change_mapping(const std::function<void(input_map::Mapping&)>& fn) {
    input_map::Mapping m = input_map::current();
    fn(m);
    input_map::set_current(m);
}
std::string percent(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f%%", v * 100.0f);
    return b;
}
void register_controls() {
    using M = input_map::Mapping;
    {
        Item it;
        it.id = "controls.settings-pause-page", it.tab = "controls", it.label = "Settings page in the pause menu", it.kind = Kind::Toggle;
        it.help = "Show the settings page arrow in the pause menu. Esc / hold Select still opens Settings.";
        it.get = [] { return input_map::settings_pause_page() ? 1.0f : 0.0f; };
        it.set = [](float v) { change_mapping([v](M& m) { m.settings_pause_page = v >= 0.5f; }); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.face-buttons", it.tab = "controls", it.label = "Face buttons", it.kind = Kind::Choice;
        it.help = "Which button does A / B / X / Y: by position (right is A), by label, or automatic.";
        it.choices = {"By position", "By label", "Automatic"};
        it.get = [] {
            const M m = input_map::current();
            if (m.face_auto) return 2.0f;
            return input_map::face_layout(m) == input_map::FaceLayout::kLabels ? 1.0f : 0.0f;
        };
        it.set = [](float v) {
            change_mapping([v](M& m) {
                const int i = int(std::lround(v));
                if (i == 2) return input_map::set_face_auto(m, true);
                if (m.face_auto) input_map::set_face_auto(m, false);
                input_map::apply_face_layout(m, i == 1 ? input_map::FaceLayout::kLabels : input_map::FaceLayout::kPosition);
            });
        };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.gamecube", it.tab = "controls", it.label = "GameCube layout";
        it.help = "Controller in use: original GameCube buttons; off restores its previous bindings. Start + D-pad for HD extras.";
        it.get = [] { return input_map::active_view(input_map::current()).preset.gamecube ? 1.f : 0.f; };
        it.set = [](float v) {
            auto m = input_map::current();
            std::string guid, name;input_map::active_controller(guid,name);
            int index = guid.empty() && name.empty() ? -1 : input_map::ensure_profile(m,guid,name);
            auto view = input_map::view_for(m,index);
            bool legacy = false;
            for (const auto& c : input::controllers())
                if (c.guid == guid && c.name == name) legacy = input_map::legacy_gamecube_faces(c);
            if (v > .5f) input_map::apply_gamecube(view,legacy);
            else input_map::restore_pad_preset(view);
            input_map::store_view(m,view,index);input_map::set_current(m);
        };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.prompts", it.tab = "controls", it.label = "Button prompts", it.kind = Kind::Choice;
        it.help = "How the game's button icons look: automatic follows the controller, or the keyboard and mouse, in use.";
        for (M::Prompts p : {M::Prompts::kAuto, M::Prompts::kOriginal, M::Prompts::kXbox, M::Prompts::kPlayStation, M::Prompts::kGameCube,
                             M::Prompts::kKeyboard, M::Prompts::kNintendo})  // in the enum's order: the value is the index
            it.choices.push_back(capital(input_map::prompts_label(p)));
        it.get = [] { return float(int(input_map::current().prompts)); };
        it.set = [](float v) { change_mapping([v](M& m) { m.prompts = M::Prompts(std::clamp(int(std::lround(v)), 0, int(M::Prompts::kNintendo))); }); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.shoulder-names", it.tab = "controls", it.label = "Shoulder names", it.kind = Kind::Choice;
        it.help = "How prompts name the shoulder buttons: L / R, L1 / R1 or LB / RB.";
        for (M::ShoulderNames n : {M::ShoulderNames::kAuto, M::ShoulderNames::kNintendo, M::ShoulderNames::kNumbered, M::ShoulderNames::kXbox})
            it.choices.push_back(capital(input_map::shoulder_names_label(n)));
        it.get = [] { return float(int(input_map::current().shoulder_names)); };
        it.set = [](float v) { change_mapping([v](M& m) { m.shoulder_names = M::ShoulderNames(std::clamp(int(std::lround(v)), 0, 3)); }); };
        add(std::move(it));
    }
    {
        Item it;
        // #584: a choice now; the values 0 (Off) and 1 (Xbox) are the former toggle's off and on
        it.id = "controls.prompt-colours", it.tab = "controls", it.label = "Face button colours", it.kind = Kind::Choice;
        it.help = "Xbox or GameCube colours (green A, red B, grey X and Y) for the Xbox and Nintendo looks.";
        for (M::FaceColours f : {M::FaceColours::kOff, M::FaceColours::kXbox, M::FaceColours::kGameCube})
            it.choices.push_back(input_map::face_colours_label(f));
        it.get = [] { return float(int(input_map::current().face_colours)); };
        it.set = [](float v) { change_mapping([v](M& m) { m.face_colours = M::FaceColours(std::clamp(int(std::lround(v)), 0, 2)); }); };
        it.enabled = [] { return input_map::face_colours_apply(input_map::active_prompt_style()); };  // #584
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.prompt-text-colours", it.tab = "controls", it.label = "Coloured face button text", it.kind = Kind::Toggle;
        it.help = "Xbox, Nintendo and PlayStation action words in their button's colour; off keeps the game's white.";
        it.get = [] { return input_map::current().prompt_text_colours ? 1.0f : 0.0f; };
        it.set = [](float v) { change_mapping([v](M& m) { m.prompt_text_colours = v >= 0.5f; }); };
        it.enabled = [] { return input_map::text_colours_apply(input_map::active_prompt_style()); };  // #584
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.rumble", it.tab = "controls", it.label = "Rumble", it.kind = Kind::Toggle;
        it.help = "The controller rumbles when the game asks for it.";
        it.get = [] { return rumble::enabled() ? 1.0f : 0.0f; };
        it.set = [](float v) { set_rumble(v >= 0.5f); };
        it.enabled = [] { return input::has_rumble(); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.deadzone", it.tab = "controls", it.label = "Stick dead zone", it.kind = Kind::Number;
        it.help = "How far a stick moves before the game sees it.";
        it.min = 0.0f, it.max = 0.5f, it.step = 0.05f;
        it.get = [] { return input_map::current().deadzone; };
        it.set = [](float v) { change_mapping([v](M& m) { m.deadzone = v; }); };
        it.format = percent;
        add(std::move(it));
    }
    {
        Item it;  // issue #626: the share the held slow walk input leaves of the left stick
        it.id = "controls.slow-walk", it.tab = "controls", it.label = "Slow walk speed", it.kind = Kind::Number;
        it.help = "While the slow walk input is held (Settings > Controls), Link moves at this share of the stick's tilt.";
        it.min = input_map::kMinSlowWalk, it.max = input_map::kMaxSlowWalk, it.step = 0.1f;
        it.get = [] { return input_map::current().slow_walk_share; };
        it.set = [](float v) { change_mapping([v](M& m) { m.slow_walk_share = std::clamp(std::round(v * 100.0f) / 100.0f, input_map::kMinSlowWalk, input_map::kMaxSlowWalk); }); };
        it.format = percent;
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.skip-controller-selection", it.tab = "controls", it.label = "Skip controller selection", it.kind = Kind::Toggle;
        it.help = "At the title screen, choose the configured Wii U controller automatically.";
        it.get = [] { return input_map::current().skip_controller_selection ? 1.0f : 0.0f; };
        it.set = [](float v) { change_mapping([v](M& m) { m.skip_controller_selection = v >= 0.5f; }); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.l-turns-page", it.tab = "controls", it.label = "L turns the GamePad page", it.kind = Kind::Toggle;
        it.help = "L turns the GamePad screen between Items and Map. With Jump anywhere on, L1 only jumps in play; on: it jumps and turns the page.";
        it.get = [] { return input_map::current().l_turns_page ? 1.0f : 0.0f; };
        it.set = [](float v) { change_mapping([v](M& m) { m.l_turns_page = v >= 0.5f; }); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.talk-touch", it.tab = "controls", it.kind = Kind::Toggle;
#ifdef __ANDROID__
        it.label = "Talks and shops by touch";
        it.help = "Tap to go on, hold to go on by itself, tap an answer or a shop's item.";
#else
        it.label = "Talks and shops by mouse";
        it.help = "Click to go on, hold to go on by itself, click an answer or a shop's item.";
#endif
        it.get = [] { return mods::touch_talk_on() ? 1.0f : 0.0f; };
        it.set = [](float v) { mods::set_touch_talk_on(v >= 0.5f); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "controls.pad-hold-a", it.tab = "controls", it.label = "Hold A to go on in talks", it.kind = Kind::Toggle;
        it.help = "Keep A held and the text goes on by itself; every question waits for a new press.";
        it.get = [] { return mods::pad_hold_a_on() ? 1.0f : 0.0f; };
        it.set = [](float v) { mods::set_pad_hold_a_on(v >= 0.5f); };
        add(std::move(it));
    }
#ifdef __ANDROID__
    {
        Item it;
        it.id = "controls.rumble-on", it.tab = "controls", it.label = "Rumble on", it.kind = Kind::Choice;
        it.help = "Automatic: this device while you play by touch, the controller's motors otherwise.";
        for (int m = 0; m < phone_rumble::kModeCount; m++) it.choices.push_back(phone_rumble::label(phone_rumble::Mode(m)));
        it.get = [] { return float(phone_rumble::choice.load()); };
        it.set = [](float v) {
            const int mode = std::clamp(int(v + 0.5f), 0, phone_rumble::kModeCount - 1);
            phone_rumble::choice = phone_rumble::Mode(mode);
            hostui::set("phoneRumble", std::to_string(mode));
        };
        add(std::move(it));
    }
#endif
}
void register_screen() {
    {
        Item it;
        it.id = "screen.gamepad-background", it.tab = "screen", it.label = "Fill GamePad bars with background", it.kind = Kind::Toggle;
        it.help = "Fills unused space with the menu background or edge colours. Menus and touch positions keep their normal size.";
        it.get = [] { return gfx::gamepad_backdrop::enabled.load(std::memory_order_relaxed) ? 1.f : 0.f; };
        it.set = [](float v) { gfx::gamepad_backdrop::set_option(v >= .5f); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "screen.gamepad-native-layout", it.tab = "screen", it.label = "Native tall GamePad layout (31:27)", it.kind = Kind::Toggle;
        it.help = "Adapts GamePad menus, maps and touch to fill tall ~31:27 screens (AYN Thor) without letterboxing. Off-TV Play stays 16:9.";
        it.get = [] { return tall_gamepad::enabled() ? 1.f : 0.f; };
        it.set = [](float v) { tall_gamepad::set_option(v >= .5f); };
        add(std::move(it));
    }
    {
        // #694: Automatic picture-in-picture only (Settings > Display > GamePad screen, auto_pip_options.h)
        Item it;
        it.id = "screen.auto-pip-song-list", it.tab = "screen", it.label = "Song list while conducting", it.kind = Kind::Choice;
        it.help = "Automatic picture-in-picture: Hide keeps the song list off the TV; the PiP shortcut still shows it.";
        it.choices = {"Show", "Hide"};
        it.get = [] { return gfx::g_auto_song_list.load(std::memory_order_relaxed) ? 0.f : 1.f; };
        it.set = [](float v) { gfx::auto_pip_options::set_option(v < .5f); };
        it.enabled = [] { return gfx::g_mode.load(std::memory_order_relaxed) == gfx::kDrcAuto; };
        add(std::move(it));
    }
    {
        // HUD fades (mods/hud_fade.h; #453): Minimal HUD turns them all on, then each on its own
        Item it;
        it.id = "screen.minimal-hud", it.tab = "screen", it.label = "Minimal HUD", it.kind = Kind::Toggle;
        it.help = "Hearts, rupees, magic and buttons fade out while nothing changes. Show HUD (a shortcut) brings them back.";
        it.get = [] { return mods::hud_minimal_on() ? 1.0f : 0.0f; };
        it.set = [](float v) { mods::set_hud_minimal_on(v >= 0.5f); };
        add(std::move(it));
        static const struct { const char *id, *label, *help; } fades[] = {
            {"screen.hud-fade-hearts", "Hearts only in combat", "Shown with the sword out, locked on, after a hit or a heal, or at low life."},
            {"screen.hud-fade-rupees", "Rupees only when they change", "Shown for a few seconds after the count changed, and in shops."},
            {"screen.hud-fade-magic", "Magic only while used", "Shown for a moment when magic is used or refilled."},
            {"screen.hud-fade-buttons", "Buttons only when needed", "Shown while locked on or with an item out, and when a button offers a new action (Open, Speak...)."},
        };
        for (int e = 0; e < 4; e++) {
            Item f;
            f.id = fades[e].id, f.tab = "screen", f.label = fades[e].label, f.help = fades[e].help, f.kind = Kind::Toggle;
            f.get = [e] { return mods::hud_fade_on(e) ? 1.0f : 0.0f; };
            f.set = [e](float v) { mods::set_hud_fade_on(e, v >= 0.5f); };
            add(std::move(f));
        }
    }
    {
        Item it;
        it.id = "screen.large-picto", it.tab = "screen", it.label = "Large Picto Box view", it.kind = Kind::Toggle;
        it.help = "The finder fills the screen; the photo is what the corner marks frame.";
        it.get = [] { return mods::large_picto_on() ? 1.0f : 0.0f; };
        it.set = [](float v) { mods::set_large_picto_on(v >= 0.5f); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "screen.fov", it.tab = "screen", it.label = "Gameplay field of view", it.kind = Kind::Number;
        it.help = "100% is the original. Wider shows more of the world; cutscenes keep theirs.";
        it.min = 0.75f, it.max = 2.5f, it.step = 0.05f;
        it.get = [] { return aspect::fov_scale(); };
        it.set = [](float v) { set_fov_scale(v); };
        it.format = percent;
        add(std::move(it));
    }
    {
        Item it;
        it.id = "screen.boost-bar", it.tab = "screen", it.label = "Show boost bar", it.kind = Kind::Toggle;
        it.help = "The run/swim speed boost's stamina bar.";
        it.get = [] { return mods::move_speed_bar() ? 1.0f : 0.0f; };
        it.set = [](float v) { set_move_speed_bar(v >= 0.5f); };
        it.enabled = [] { return mods::move_speed(); };
        add(std::move(it));
    }
}
// The Settings window's main graphics options (overlay.cpp tab_graphics), through the same setters; like its
// post_changed, each change then has the host save the graphics options (hostui::graphics_changed)
void register_graphics() {
    namespace g = game_settings_graphics;
    static constexpr auto saved = [](auto fn) {
        fn();
        hostui::graphics_changed();
    };
    auto backend = [] { return render::g_backend != nullptr; };
    {
        Item it;
        it.id = "graphics.resolution", it.tab = "graphics", it.label = "Internal resolution", it.kind = Kind::Choice;
        it.help = "How sharp the game is drawn. Higher needs a faster graphics chip.";
        it.choices.assign(std::begin(g::kScaleNames), std::end(g::kScaleNames));
        it.get = [] { return float(g::scale_choice(hostui::res_scale())); };
        it.set = [](float v) {
            const float s = g::kScales[std::clamp(int(std::lround(v)), 0, int(g::kScaleCount) - 1)];
            saved([s] { hostui::set_res_scale(s); });
        };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.frame-rate", it.tab = "graphics", it.label = "Frame rate", it.kind = Kind::Choice;
        it.help = framegen::available()
            ? "40 fps and more add in-between frames; the game logic keeps its 30 steps. Generated: "
              "every other frame made on the graphics chip."
            : "40 fps and more add in-between frames; the game logic keeps its 30 steps.";
#if WWHD_DECOMP
        // the decomp build: the true-logic choices after the others (game_settings_graphics.h kTrue60, kTrue120), the
        // list mapped to the choices (the generated one only on Vulkan); live, from the next 30 Hz frame on
        it.help = framegen::available()
            ? "40 fps and more add in-between frames; the game logic keeps its 30 steps. Generated: every other frame "
              "made on the graphics chip. True logic: the game itself runs 60 (or 120) steps a second."
            : "40 fps and more add in-between frames; the game logic keeps its 30 steps. True logic: the game itself "
              "runs 60 (or 120) steps a second.";
        it.choices.clear();
        {
            int list[g::kRateCountTrue];
            const int count = g::rate_list(list, framegen::available(), true);
            for (int i = 0; i < count; i++)
                it.choices.push_back(list[i] >= g::kTrue60 ? g::kTrueRateNames[list[i] - g::kTrue60] : g::kRateNames[list[i]]);
        }
        it.get = [] {
            int list[g::kRateCountTrue];
            const int count = g::rate_list(list, framegen::available(), true);
            const int c = g::rate_choice_true(interp::mode(), interp::fps(), framegen::available() && framegen::chosen(),
                                              t60::requested_n());
            return float(g::rate_index(list, count, c));
        };
        it.set = [](float v) {
            int list[g::kRateCountTrue];
            const int count = g::rate_list(list, framegen::available(), true);
            const int c = list[std::clamp(int(std::lround(v)), 0, count - 1)];
            if (const int n = g::steps_of(c); n > 1) {
                saved([n] { interp::set_true_logic(n); });
                return;
            }
            const g::Rate r = g::rate_of(c);
            saved([r] {
                interp::set_true_logic(1);  // (any other choice: the logic at 30 steps again)
                if (r.fps) interp::set_fps(r.fps);
                interp::set_mode(r.mode);
                framegen::set_chosen(r.generated && framegen::available());
            });
        };
#else
        // 60 fps (generated, framegen.h) on Vulkan only (the last choice)
        it.choices.assign(std::begin(g::kRateNames), std::end(g::kRateNames) - (framegen::available() ? 0 : 1));
        it.get = [] { return float(g::rate_choice(interp::mode(), interp::fps(), framegen::available() && framegen::chosen())); };
        it.set = [](float v) {
            const g::Rate r = g::rate_of(int(std::lround(v)));
            saved([r] {
                if (r.fps) interp::set_fps(r.fps);
                interp::set_mode(r.mode);
                framegen::set_chosen(r.generated && framegen::available());  // (any other choice: off)
            });
        };
#endif
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.dynamic-resolution", it.tab = "graphics", it.label = "Dynamic resolution", it.kind = Kind::Choice;
        it.help = "Lowers the resolution while the graphics chip cannot keep up, and raises it again when there is room.";
        it.choices.assign(std::begin(g::kDynNames), std::end(g::kDynNames));
        it.get = [] { return float(g::dyn_choice(dynres::min_factor())); };
        it.set = [](float v) {
            const float m = g::kDynMins[std::clamp(int(std::lround(v)), 0, 2)];
            saved([m] {
                dynres::set_min(m);
                hostui::set("dynResMin", m > 0 ? std::to_string(m) : "0");
            });
        };
        it.enabled = [] { return !dynres::min_from_env(); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.bloom", it.tab = "graphics", it.label = "Bloom", it.kind = Kind::Number;
        it.help = "Glow around bright areas. 100% is the original; 0% turns it off.";
        it.min = 0.0f, it.max = 2.0f, it.step = 0.25f;
        it.get = [] { return render::bloom_strength(); };
        it.set = [](float v) { saved([v] { render::set_bloom_strength(v); }); };
        it.format = percent;
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.depth-of-field", it.tab = "graphics", it.label = "Depth of field", it.kind = Kind::Toggle;
        it.help = "The game's blur of distant objects. Off shows them sharply.";
        it.get = [] { return render::depth_of_field() ? 1.0f : 0.0f; };
        it.set = [](float v) { saved([v] { render::set_depth_of_field(v >= 0.5f); }); };
        add(std::move(it));
    }
    {
        Item it;
        // (the id stays: the Settings page's saved place) Original, Off, FXAA, SMAA or Temporal (#1033, #1056; shown in
        // render::aa::kShown's order)
        it.id = "graphics.fxaa", it.tab = "graphics", it.label = "Anti-aliasing", it.kind = Kind::Choice;
        it.help = "Smooths jagged edges. Original: the game's own, as on the Wii U. Off: none. FXAA: fast, a little soft. "
                  "SMAA: sharper, a little more work for the GPU. Temporal (experimental): smoothest on still pictures, can "
                  "leave trails behind moving things.";
        it.choices.assign(std::begin(render::aa::kShownNames), std::end(render::aa::kShownNames));
        it.get = [backend] { return backend() ? float(render::aa::shown_index(render::aa_mode())) : 0.0f; };
        it.set = [](float v) { saved([v] { render::set_aa_mode(render::aa::mode_of_shown(int(std::lround(v)))); }); };
        it.enabled = [backend] { return backend(); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.sharpen", it.tab = "graphics", it.label = "Sharpening (CAS)", it.kind = Kind::Number;
        it.help = "Crisper detail on the 3D picture, without halos; the HUD and text are not touched. 0% is off.";
        it.min = 0.0f, it.max = 1.0f, it.step = 0.1f;
        it.get = [] { return render::sharpen(); };
        it.set = [](float v) { saved([v] { render::set_sharpen(v); }); };
        it.format = percent;
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.vibrance", it.tab = "graphics", it.label = "Colour saturation", it.kind = Kind::Number;
        it.help = "Stronger or paler colours. 100% is the original; 130% is Vivid. Never clips.";
        it.min = 0.0f, it.max = 2.0f, it.step = 0.1f;
        it.get = [] { return render::vibrance(); };
        it.set = [](float v) { saved([v] { render::set_vibrance(v); }); };
        it.format = percent;
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.sharp-text", it.tab = "graphics", it.label = "Sharper text", it.kind = Kind::Toggle;
        it.help = "Crisp text edges above 1x resolution instead of soft, scaled-up letters.";
        it.get = [] { return render::sharp_text() ? 1.0f : 0.0f; };
        it.set = [](float v) { saved([v] { render::set_sharp_text(v >= 0.5f); }); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.aniso", it.tab = "graphics", it.label = "Anisotropic filtering (16x)", it.kind = Kind::Toggle;
        it.help = "Sharper ground and walls seen at a slant or far away.";
        it.get = [backend] { return backend() && render::aniso() ? 1.0f : 0.0f; };
        it.set = [](float v) { saved([v] { render::set_aniso(v >= 0.5f); }); };
        it.enabled = [backend] { return backend() && render::feature_available(render::kFeatureAniso); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.clouds", it.tab = "graphics", it.label = "Clouds", it.kind = Kind::Choice;
        it.help = "Original keeps the painted clouds; Toon draws puffy cel-shaded ones. Lite is lighter on the graphics chip.";
        it.choices.assign(std::begin(g::kCloudNames), std::end(g::kCloudNames));
        it.get = [] { return float(std::clamp(render::cloud_style(), 0, 2)); };
        it.set = [](float v) { saved([v] { render::set_cloud_style(std::clamp(int(std::lround(v)), 0, 2)); }); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.cloud-shadows", it.tab = "graphics", it.label = "Cloud shadows", it.kind = Kind::Toggle;
        it.help = "Soft shadows of the drifting clouds on the sea, islands and characters.";
        it.get = [] { return render::cloud_shadows() ? 1.0f : 0.0f; };
        it.set = [](float v) { saved([v] { render::set_cloud_shadows(v >= 0.5f); }); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "graphics.full-light", it.tab = "graphics", it.label = "Full-size torchlight", it.kind = Kind::Toggle;
        it.help = "Torches and other lights at full resolution; off: half size, as the original (blocky outlines).";
        it.get = [] { return render::full_light() ? 1.0f : 0.0f; };
        it.set = [](float v) { saved([v] { render::set_full_light(v >= 0.5f); }); };
        add(std::move(it));
    }
}
#ifdef __ANDROID__
void register_touch() {  // the Settings window's "Touch controls" (Android)
    {
        Item it;
        it.id = "screen.touch-buttons", it.tab = "screen", it.label = "Touch buttons", it.kind = Kind::Choice;
        it.help = "Automatic hides the floating buttons while a controller is connected.";
        it.choices = {"Automatic", "Always show", "Hide"};
        it.get = [] { return float(gfx::g_touch_buttons.load()); };
        it.set = [](float v) {
            gfx::g_touch_buttons = int(std::lround(v));
            hostui::set("touchButtons", std::to_string(int(std::lround(v))));
        };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "screen.touch-controls", it.tab = "screen", it.label = "On-screen controls", it.kind = Kind::Toggle;
        it.help = "The sticks and buttons drawn over the picture.";
        it.get = [] { return gfx::g_touch_controls.load() ? 1.0f : 0.0f; };
        it.set = [](float v) {
            gfx::g_touch_controls = v >= 0.5f;
            hostui::set("touchControls", v >= 0.5f ? "1" : "0");
        };
        add(std::move(it));
    }
    // touch_style.h (the Settings window's same options, saved by touch_options::set)
    using O = touch_style::Options;
    auto option = [](const char* id, const char* label, const char* help, Kind kind, std::function<float(const O&)> get,
                     std::function<void(O&, float)> put) {
        Item it;
        it.id = id, it.tab = "screen", it.label = label, it.help = help, it.kind = kind;
        it.get = [get] { return get(touch_options::get()); };
        it.set = [put](float v) {
            O o = touch_options::get();
            put(o, v);
            touch_options::set(o);
        };
        return it;
    };
    auto flexible = [] { return touch_options::get().style == touch_style::Flexible; };
    auto swiping = [] { const O o = touch_options::get(); return o.style == touch_style::Flexible && o.right == touch_style::RightSwipe; };
    {
        Item it = option("screen.touch-style", "Touch style", "Flexible: sticks appear where your thumbs land.", Kind::Choice,
                         [](const O& o) { return float(o.style); }, [](O& o, float v) { o.style = int(std::lround(v)); });
        it.choices = {"Classic", "Flexible"};
        add(std::move(it));
    }
    {
        Item it = option("screen.touch-right", "Right half", "Flexible: the right half turns the camera by swiping or as a stick.",
                         Kind::Choice, [](const O& o) { return float(o.right); }, [](O& o, float v) { o.right = int(std::lround(v)); });
        it.choices = {"Swipe camera", "Camera stick"};
        it.enabled = flexible;
        add(std::move(it));
    }
    {
        Item it = option("screen.touch-show-sticks", "Show sticks", "Flexible: off, the floating sticks work without being drawn.",
                         Kind::Toggle, [](const O& o) { return o.show_sticks ? 1.0f : 0.0f; }, [](O& o, float v) { o.show_sticks = v >= 0.5f; });
        it.enabled = flexible;
        add(std::move(it));
    }
    add(option("screen.touch-follow", "Left stick follows the thumb", "The stick comes along when your thumb slides past its edge.",
               Kind::Toggle, [](const O& o) { return o.follow ? 1.0f : 0.0f; }, [](O& o, float v) { o.follow = v >= 0.5f; }));
    {
        Item it = option("screen.touch-swipe-speed", "Swipe speed", "How far a swipe turns the camera.", Kind::Number,
                         [](const O& o) { return o.swipe_speed; }, [](O& o, float v) { o.swipe_speed = v; });
        it.min = mods::camera_swipe::kSpeedMin, it.max = mods::camera_swipe::kSpeedMax, it.step = 0.25f;
        it.format = percent;
        it.enabled = swiping;
        add(std::move(it));
    }
    {
        Item it = option("screen.touch-swipe-boat", "Swipe speed on the boat", "Swiping turns the camera this much faster while Link sails.",
                         Kind::Number, [](const O& o) { return o.swipe_boat; }, [](O& o, float v) { o.swipe_boat = v; });
        it.min = mods::camera_swipe::kBoatMin, it.max = mods::camera_swipe::kBoatMax, it.step = 0.25f;
        it.format = times;
        it.enabled = swiping;
        add(std::move(it));
    }
}
#endif
void register_game() {
    {  // the save file's name for Link (player_name.h): the page is only open in play, with a file loaded
        Item it;
        it.id = "game.link-name", it.tab = "game", it.label = "Change Link's name", it.kind = Kind::Action;
        it.help = "Gives your hero a new name on this save file, up to 16 characters. It's kept the next time you save.";
        it.text = [] { return player_name::current(); };
        it.set = [](float) { player_name::ask(); };
        it.enabled = [] { return player_name::loaded(); };
        add(std::move(it));
    }
    {  // Game progress (game_progress.cpp): its row opens its page; shown while the built-in mod is on
        static bool page = (game_progress::register_page(), true);
        (void)page;
        Item it;
        it.id = "game.progress", it.tab = "game", it.label = "Game progress", it.kind = Kind::Action;
        it.help = "What this save file has collected and what is still missing, and a map of where each thing is found.";
        it.text = [] {
            const int p = game_progress::percent();
            return p < 0 ? std::string() : std::to_string(p) + " %";
        };
        it.set = [](float) { game_settings_page::open_detail("game.progress"); };
        it.enabled = [] { return game_progress::loaded(); };
        add(std::move(it));
    }
    {  // Achievements (achievements.cpp): its row opens its page
        static bool page = (game_settings_page::register_detail("game.achievements", []() -> std::unique_ptr<game_settings_page::Detail> {
            if (!achievements::enabled()) return nullptr;
            game_progress::prepare_words();
            return std::make_unique<achievements_page::View>(achievements::view());
        }), true);
        (void)page;
        Item it;
        it.id = "game.achievements", it.tab = "game", it.label = "Achievements", it.kind = Kind::Action;
        it.help = "Goals from the story to the Savage Labyrinth, earned for good for all save games and for each one.";
        it.text = [] {
            if (!achievements::enabled()) return std::string();
            const achievements::View v = achievements::view();
            unsigned n = 0;
            for (const auto& r : v.rows) n += (v.file.empty() ? r.all : r.file) != 0;
            return std::to_string(n) + " / " + std::to_string(v.rows.size());
        };
        it.set = [](float) { game_settings_page::open_detail("game.achievements"); };
        it.enabled = [] { return achievements::enabled(); };
        add(std::move(it));
    }
    // the built-in gameplay mods (mods/manager.cpp), switched as the Mods tab switches them
    // (short names and help lines of the page's own, translated in game_settings_text.h; the Settings window
    // keeps the catalogue's longer descriptions)
    static const struct { const char *id, *label, *help; } kGame[] = {
        {"achievements", "Achievements", "Goals read from your save data, earned for good, with a pop-up (the row above)."},
        {"game-progress", "Game progress", "A percent, a checklist and a map of what this save file has found (the row above)."},
        {"fast-scenes", "Fast scene changes", "Shorter waits when the game loads a new place."},
        {"fast-forward", "Fast forward scenes and talks", "Hold the fast forward button to speed up cutscenes and dialogue."},
        {"instant-text", "Instant text", "Message boxes show their whole text at once."},
        {"no-text-pauses", "No pauses in texts", "Texts go on without their short pauses."},
        {"fix-game-bugs", "Fix original game bugs", "Fixes bugs of the original game. Off, it plays exactly like the original."},
        {"jump-anywhere", "Jump anywhere", "A button of its own makes Link jump, standing or running."},
        {"leaf-rise", "Deku Leaf: wave to rise", "While gliding, each wave of the leaf lifts Link a little."},
        {"wall-climb", "Climb any wall", "Grab and climb walls with a stamina wheel; A or B lets go."},
        {"move-speed", "Run/swim speed", "A boost for running and swimming, with a stamina bar."},
        {"lock-on", "Extended enemy lock-on", "Target enemies from further away; R3 cycles targets while locked on."},
        {"quick-use", "Quick-use locked items", "One press readies and uses an item against a locked enemy."},
        {"ladder-speed", "Faster ladders", "Link climbs ladders faster."},
        {"sidle-speed", "Faster sidling", "Link sidles along walls faster."},
        {"ivy-speed", "Faster ivy climbing", "Link climbs ivy and vines faster."},
        {"hang-speed", "Faster ledge hanging", "Link moves along ledges faster while hanging."},
        {"sail-speed", "Sailing speed", "The boat sails faster."},
        {"auto-wind", "Automatic wind", "The wind follows the boat with the normal sail too."},
    };
    {  // Quick doors: Off, Faster (the door scenes four times as fast) or Walk through (walk_doors.cpp)
        Item it;
        it.id = "quick-doors", it.tab = "game", it.label = "Quick doors", it.kind = Kind::Choice;
        it.help = "Faster: doors open and close four times as fast. Walk through: doors open as Link walks up.";
        it.choices = {"Off", "Faster", "Walk through"};
        it.get = [] { return !mods::quick_doors() ? 0.0f : mods::door_mode() == mods::kDoorWalk ? 2.0f : 1.0f; };
        it.set = [](float v) {
            const int c = std::clamp(int(std::lround(v)), 0, 2);
            if (c) {
                mods::set_door_mode(c == 2 ? mods::kDoorWalk : mods::kDoorFaster);
                hostui::set("mod.quick-doors.mode", c == 2 ? "walk" : "faster");
                mods::packages::remember_option("quick-doors.mode", float(c - 1));
            }
            mods::manager::set_enabled("quick-doors", c != 0);
        };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "quick-doors.by-a", it.tab = "game", it.label = "Walk-through doors open with A", it.kind = Kind::Toggle;
        it.help = "The doors wait for A on their Open prompt instead of opening as Link walks up.";
        it.get = [] { return mods::walk_doors_by_a() ? 1.0f : 0.0f; };
        it.set = [](float v) {
            mods::set_walk_doors_by_a(v >= 0.5f);
            hostui::set("mod.quick-doors.by-a", v >= 0.5f ? "1" : "0");
            mods::packages::remember_option("quick-doors.by-a", v >= 0.5f);
        };
        it.enabled = [] { return mods::walk_doors(); };
        add(std::move(it));
    }
    for (const auto& g : kGame) {
        const auto* e = mods::manager::find(g.id);
        if (!e || e->restart_required) continue;  // (the page applies live only)
        add(builtin_toggle("game", g.id, g.label, g.help));
    }
}
// The options of the enabled mods that ask for the item menu ("menu": true, packages.h Option): the Mods
// tab, grouped by mod and section. Values are the manager's (packages::configure saves them in the profile,
// as the Mods tab does); the mod reads them with wwhd_config_*.
void register_mod_options() {
    std::vector<packages::View> views = packages::list();
    for (const packages::View& v : views) {
        if (!v.enabled) continue;
        std::vector<const packages::Option*> shown;
        for (const packages::Option& o : v.options)
            if (o.menu && (o.type == "bool" || o.type == "enum" || o.type == "number")) shown.push_back(&o);
        std::stable_sort(shown.begin(), shown.end(), [](const packages::Option* a, const packages::Option* b) { return a->section < b->section; });
        for (const packages::Option* o : shown) {
            Item it;
            it.id = "mod." + v.id + "." + o->id, it.tab = "mods", it.owner = v.id;
            it.label = o->name.empty() ? o->id : o->name;
            it.help = (o->section.empty() ? v.name : v.name + " / " + o->section) + (o->description.empty() ? "" : ": " + o->description);
            it.next_start = !o->live;
            const std::string mod = v.id, option = o->id, type = o->type;
            const std::vector<std::string> choices = o->choices;
            // the value as the manager has it now (kept here: list() is too heavy for every frame)
            auto value = std::make_shared<std::atomic<float>>(0.0f);
            const json::Value& cur = o->value;
            if (type == "bool") it.kind = Kind::Toggle, value->store(cur.type == json::Value::Bool && cur.boolean ? 1.0f : 0.0f);
            else if (type == "enum") {
                it.kind = Kind::Choice, it.choices = choices;
                const auto at = std::find(choices.begin(), choices.end(), cur.type == json::Value::String ? cur.text : std::string());
                value->store(at == choices.end() ? 0.0f : float(at - choices.begin()));
            } else {
                it.kind = Kind::Number, it.min = float(o->minimum), it.max = float(o->maximum), it.step = float(o->step);
                value->store(cur.type == json::Value::Number ? float(cur.number) : it.min);
            }
            it.get = [value] { return value->load(); };
            it.set = [value, mod, option, type, choices](float v) {
                json::Value j = type == "bool" ? json::Value(v >= 0.5f)
                              : type == "enum" ? json::Value(choices[size_t(std::clamp(int(std::lround(v)), 0, int(choices.size()) - 1))])
                                               : json::Value(double(v));
                std::string error;
                if (packages::configure(mod, option, j, error)) value->store(v);
                else LOG("[game-settings] %s.%s not changed: %s", mod.c_str(), option.c_str(), error.c_str());
            };
            add(std::move(it));
        }
    }
}
}  // namespace

void register_builtin() {
    static bool done = false;
    if (done) return;
    done = true;
    {
        Item it;
        it.id = "camera.invert-y", it.tab = "camera", it.label = "Invert camera up/down", it.kind = Kind::Toggle;
        it.help = "The camera, first person and aiming turn the other way up and down.";
        it.get = [] { return input_map::invert_camera_y() ? 1.0f : 0.0f; };
        it.set = [](float v) { set_invert_camera_y(v >= 0.5f); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "camera.invert-x", it.tab = "camera", it.label = "Invert camera left/right", it.kind = Kind::Toggle;
        // the decomp build until its camera carries the points (mods/camera.cpp): dimmed, the saved value kept
        it.help = mods::invert_camera_x_available() ? "The camera, first person and aiming turn the other way left and right."
                                                    : "Recompiled version only for now.";
        it.get = [] { return input_map::invert_camera_x() ? 1.0f : 0.0f; };
        it.set = [](float v) { set_invert_camera_x(v >= 0.5f); };
        it.enabled = [] { return mods::invert_camera_x_available(); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "camera.stick-pitch", it.tab = "camera", it.label = "Right stick up/down", it.kind = Kind::Choice;
        it.help = "Zoom: closer and lower, as in the game. Look: the camera tilts up and down at the same distance.";
        it.choices = {"Zoom (original)", "Look up and down"};
        it.get = [] { return mods::camera_stick_pitch() ? 1.0f : 0.0f; };
        it.set = [](float v) { mods::set_camera_stick_pitch(std::lround(v) == 1); };
        add(std::move(it));
    }
    {
        Item it;  // issue #688 (mods/camera_zoom_hold.h): only with Look up and down
        it.id = "camera.zoom-hold", it.tab = "camera", it.label = "Zoom while holding", it.kind = Kind::Choice;
        it.help = "Look up and down: while this button is held, the right stick zooms as in the game. A tap of L still turns the GamePad page.";
        it.choices = {"Off", "L", "ZL (targeting)"};
        it.get = [] { return (float)mods::camera_zoom_hold(); };
        it.set = [](float v) { mods::set_camera_zoom_hold((int)std::lround(v)); };
        it.enabled = [] { return mods::camera_stick_pitch(); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "camera.aim-stick", it.tab = "camera", it.label = "First-person aiming", it.kind = Kind::Choice;
        it.help = "The stick that aims in first person. Left: as on the GameCube; the right stick then moves and zooms.";
        it.choices = {"Right stick (HD)", "Left stick (classic)"};
        it.get = [] { return mods::aim_left_stick() ? 1.0f : 0.0f; };
        it.set = [](float v) { mods::set_aim_left_stick(std::lround(v) == 1); };
        add(std::move(it));
    }
    {
        Item it = builtin_toggle("camera", "direct-camera", "Direct camera",
                                 "The right stick turns the camera at once, without the game's easing.");
        add(std::move(it));
    }
    {
        Item it;
        it.id = "direct-camera.speed", it.tab = "camera", it.label = "Camera speed", it.kind = Kind::Number;
        it.help = "How fast the direct camera turns (1.00x: the game's top speed).";
        it.min = 0.5f, it.max = 2.0f, it.step = 0.25f;
        it.get = [] { return mods::camera_speed(); };
        it.set = [](float v) { set_camera_speed(v); };
        it.format = times;
        it.enabled = [] { return mods::direct_camera(); };
        add(std::move(it));
    }
    add(builtin_toggle("camera", "mouse-camera", "Mouse camera",
                       "Click the game picture to look around and aim with the mouse, first person included; Esc lets it go."));
    {
        Item it;
        it.id = "mouse-camera.sensitivity", it.tab = "camera", it.label = "Mouse sensitivity", it.kind = Kind::Number;
        it.help = "How far the camera turns per mouse movement, the same in first person and when aiming.";
        it.min = mods::camera_mouse::kSensitivityMin, it.max = mods::camera_mouse::kSensitivityMax, it.step = 0.02f;
        it.get = [] { return mods::mouse_sensitivity(); };
        it.set = [](float v) { set_mouse_sensitivity(v); };
        it.format = [](float v) {
            char b[32];
            std::snprintf(b, sizeof b, "%.2f", v);
            return std::string(b);
        };
        it.enabled = [] { return mods::mouse_camera(); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "mouse-camera.first-person", it.tab = "camera", it.label = "First-person sensitivity", it.kind = Kind::Number;
        it.help = "A multiplier of the mouse sensitivity in first person and when aiming only (1.00x: the same as on foot).";
        it.min = mods::camera_mouse::kFirstPersonMin, it.max = mods::camera_mouse::kFirstPersonMax, it.step = 0.25f;
        it.get = [] { return mods::mouse_first_person_scale(); };
        it.set = [](float v) { set_mouse_first_person_scale(v); };
        it.format = times;
        it.enabled = [] { return mods::mouse_camera(); };
        add(std::move(it));
    }
    {
        Item it;  // issue #696 (mods/mouse_wheel.h); the old First person on R3 / wheel switch is First person
        it.id = "camera.mouse-wheel", it.tab = "camera", it.label = "Mouse wheel", it.kind = Kind::Choice;
        it.help = "Zoom: forward brings the camera closer, back further, as the game's zoom. Bindings: Wheel up / down.";
        it.choices = {"First person", "Zoom", "Bindings"};
        it.get = [] { return (float)mods::mouse_wheel_mode(); };
        it.set = [](float v) { mods::manager::set_mouse_wheel((int)std::lround(v)); };
        add(std::move(it));
    }
    {
        Item it;  // issue #696 (mods/mouse_wheel.h Style): only with Mouse wheel: Zoom
        it.id = "camera.wheel-zoom", it.tab = "camera", it.label = "Wheel zoom", it.kind = Kind::Choice;
        it.help = "Distance only: closer or further, same height and angle. Original: the game's zoom, lower as it comes closer.";
        it.choices = {"Original", "Distance only"};
        it.get = [] { return (float)mods::wheel_zoom_style(); };
        it.set = [](float v) { mods::set_wheel_zoom_style((int)std::lround(v)); };
        it.enabled = [] { return mods::mouse_wheel_mode() == 1; };
        add(std::move(it));
    }
    {
        Item it;  // issue #696 (mods/mouse_wheel.h kSmoothSeconds): only with Mouse wheel: Zoom
        it.id = "camera.wheel-smoothing", it.tab = "camera", it.label = "Wheel zoom smoothing", it.kind = Kind::Choice;
        it.help = "How long the camera takes to catch up with the wheel's zoom. Off: at once.";
        it.choices = {"Off", "0.15 s", "0.3 s", "0.5 s", "1 s"};
        it.get = [] { return (float)mods::wheel_zoom_smoothing(); };
        it.set = [](float v) { mods::set_wheel_zoom_smoothing((int)std::lround(v)); };
        it.enabled = [] { return mods::mouse_wheel_mode() == 1; };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "camera.walk-direction", it.tab = "camera", it.label = "Walking direction", it.kind = Kind::Choice;
        it.help = "Kept: Link walks on the way you pushed the stick while the camera turns.";
        it.choices = {"As the game", "Kept while you turn", "Kept while held"};
        it.get = [] { return float(mods::steer_mode()); };
        it.set = [](float v) { mods::set_steer_mode(int(std::lround(v))); };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "camera.swing", it.tab = "camera", it.label = "Camera swings behind Link", it.kind = Kind::Toggle;
        it.help = "While he runs and you leave the camera alone, it turns to look over his shoulder.";
        it.get = [] { return mods::camera_swing() ? 1.0f : 0.0f; };
        it.set = [](float v) { mods::set_camera_swing(v >= 0.5f); };
        it.enabled = [] { return mods::steer_mode() != 0; };
        add(std::move(it));
    }
    {
        Item it;
        it.id = "target-letterbox", it.tab = "camera", it.label = "Letterbox while targeting", it.kind = Kind::Choice;
        it.help = "Choose bars for enemy lock-on and free targeting. Cutscenes and scripted cameras keep their bars.";
        it.choices = {"On", "Off with enemies", "Always off"};
        it.get = [] { return float(mods::targeting_letterbox_mode()); };
        it.set = [](float v) { set_targeting_letterbox_mode(int(std::lround(v))); };
        add(std::move(it));
    }
    register_controls();
    register_screen();
#ifdef __ANDROID__
    register_touch();
#endif
    register_graphics();
    register_game();
#if WWHD_ONLINE
    mods::coop::settings_ui::register_page_items();  // the Online tab (coop_settings.cpp)
#endif
    register_mod_options();
}

}  // namespace game_settings
