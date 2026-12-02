// SPDX-License-Identifier: MPL-2.0
// Settings > Randomizer: randomized games (tools/installer/randomizer_seeds.py). What this game is (seed hash words,
// permalink); a new randomized game made or a seed from the official randomizer imported while the game runs (setup's
// own work in the background: mods/randomizer_job.h); which game the next start plays (a game already built: the
// same selection setup makes, code-mods-active.json); a game that is not wanted any more removed, after a question
// (mods/randomizer_remove.h: its files go, its saves stay); and the spoiler log behind a question: the playthrough, every
// location, entrances, hints, charts and a map of the sea chart's squares with the places of the locations
// (randomizer/places.tsv, read from the player's own stage files by setup).
#include "randomizer_tab.h"

#include "../mods/code_mods.h"
#include "../mods/code_mods_io.h"
#include "../mods/mod_json.h"
#include "../mods/randomizer_fallback.h"
#include "../mods/randomizer_job.h"
#include "../mods/randomizer_remove.h"
#include "../mods/randomizer_settings_model.h"
#include "../randomizer_identity.h"
#include "../randomizer_settings.h"
#include "../randomizer_spoiler.h"
#include "extensions.h"
#include "hostui.h"
#include "imgui.h"
#include "popup.h"
#include "text_entry.h"
#include "widgets.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>
// The list of games with the phone's own records (RandomizedGames.java): the Android build, and its page test elsewhere.
#if defined(__ANDROID__) || defined(WWHD_TEST_PHONE_GAMES)
#define WWHD_PHONE_GAMES 1
#include "../platform/android_code_mods.h"
#endif

namespace randomizer_tab {
namespace {
namespace fs = std::filesystem;
namespace json = mods::json;

#ifdef WWHD_PHONE_GAMES
constexpr bool kPhone = true;
// what the phone's records say (host::android::randomizer_games), read with the list
struct PhoneGames {
    std::string storage, next;       // setup's storage (randomizer/ is in it); the game the next start plays
    std::set<std::string> playable;  // can be chosen without a build
} P;
void read_phone() {
    P = PhoneGames{};
    json::Value v;
    try {
        v = json::parse(host::android::randomizer_games());
    } catch (const std::exception&) {
    }
    P.storage = v.get("storage").string(), P.next = v.get("next").string();
    for (const auto& id : v.get("playable").array) P.playable.insert(id.string());
}
#else
constexpr bool kPhone = false;
#endif

fs::path install_dir() {
#ifdef WWHD_PHONE_GAMES
    if (!P.storage.empty()) return P.storage;  // (WWHD_INSTALL_DIR is the folder above the app process's executable there)
#endif
    if (const char* d = std::getenv("WWHD_INSTALL_DIR")) return d;
    // (Android: the seed's files are <setup storage>/randomizer/seeds/<id>/out, given with --randomizer-files)
    if (!randomizer::overlay_root().empty())
        return fs::path(randomizer::overlay_root()).parent_path().parent_path().parent_path().parent_path();
    return {};
}

std::string read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

struct Seed {
    std::string id, hash, permalink, seed, created, spoiler_log;
    bool imported = false;  // made with the official randomizer (setup's Import seed...): no permalink or spoiler log
    bool files = true;      // its files are there (deleted by hand: only Remove... is left)
    std::map<std::string, std::string> builds;  // "plain" / "hooks" -> code-builds fingerprint
    rando_settings::Description settings;       // what its settings are (setup's describe_settings)
};

// seeds.json "settings" (randomizer_seeds.py describe_settings); an empty object: setup could not read them
rando_settings::Description describe(const json::Value& v) {
    rando_settings::Description d;
    if (v.type != json::Value::Object || v.get("closest").string().empty()) return d;
    d.known = true;
    d.preset = v.get("preset").string(), d.closest = v.get("closest").string();
    for (const auto& c : v.get("changed").array)
        if (c.array.size() == 2) d.changed.emplace_back(c.array[0].string(), c.array[1].string());
    for (const auto& [k, n] : v.get("values").object) d.values[k] = int(n.number);
    return d;
}

struct State {
    bool loaded = false;
    std::vector<Seed> seeds;
    std::map<std::string, std::string> vanilla_builds;
    std::string message;
    std::vector<Seed> remove;  // the games the player is asked about (Remove...)
    bool remove_next = false;     // ... one of them is the game the next start plays
    // the spoiler view
    bool spoilers_shown = false, ask = false;
    rando_spoiler::Log log;
    std::map<std::string, rando_spoiler::Place> places;
    std::map<int, std::string> square_names;
    int square = 0;
    std::string unavailable;  // why this game can't make randomized games itself ("" it can)
} S;

// the New randomized game form (kept when the page reloads its list)
struct Form {
    int preset = 1;  // beginner, standard, everything
    char seed[128] = "", permalink[512] = "";
    bool seen_ready = false;
    bool customize = false;  // every setting shown (desktop: rando_model)
    bool customized = false; // the model was loaded once (its settings are kept from one start to the next)
    int page = 0;            // rando_settings::page_title (kPages, then starting gear and excluded locations)
    std::map<std::string, int> sliding;  // a slider being moved: sent when it is let go
    char location_filter[96] = "";       // the excluded locations' search
    std::string shown_filter;            // the search the groups were opened for
    std::string model_seed;              // the randomizer's seed name last shown in the seed field
} F;
// a start that was refused, a restart that failed: set on the main thread too (folder chooser, restart)
std::mutex g_message_mutex;
std::string g_message;
void set_message(std::string m) {
    std::lock_guard lock(g_message_mutex);
    g_message = std::move(m);
}
std::string message() {
    std::lock_guard lock(g_message_mutex);
    return g_message;
}
void clear_env(const char* name) {
#ifdef _WIN32
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}
constexpr const char* kPresets[] = {"beginner", "standard", "everything"};
constexpr const char* kPresetLabels[] = {"Beginner", "Standard", "Everything"};

// the randomized games as setup's list has them now
void read_list() {
    S.seeds.clear(), S.vanilla_builds.clear();
#ifdef WWHD_PHONE_GAMES
    read_phone();
#endif
    const fs::path reg = install_dir() / "randomizer" / "seeds.json";
    std::error_code ec;
    if (!fs::is_regular_file(reg, ec)) return;
    const auto read = mods::code::poll_build_json(reg);
    if (!read) return;
    const json::Value& v = *read;
    for (const auto& s : v.get("seeds").array) {
        Seed x;
        x.id = s.get("id").string(), x.hash = s.get("hash").string(), x.permalink = s.get("permalink").string();
        x.seed = s.get("seed").string(), x.created = s.get("created").string(), x.spoiler_log = s.get("spoiler_log").string();
        x.imported = s.get("imported").boolean;
        for (const auto& [k, b] : s.get("builds").object) x.builds[k] = b.string();
        x.settings = describe(s.get("settings"));
        x.files = randomizer_fallback::seed_files(install_dir(), x.id);
        if (randomizer_fallback::seed_id(x.id)) S.seeds.push_back(x);
    }
    for (const auto& [k, b] : v.get("vanilla_builds").object) S.vanilla_builds[k] = b.string();
}

void load() {
    S = State{};
    S.loaded = true;
    read_list();
}

const Seed* this_seed();

void start_job(randomizer_job::Request r) {
    std::string why;
    set_message(randomizer_job::start(r, why) ? std::string() : why);
}

// the official randomizer's output folder (desktop: a folder chooser; Android: the phone's folder picker, opened by
// the setup job's request itself)
void import_seed() {
    randomizer_job::Request r;
    r.import = true;
#ifdef __ANDROID__
    start_job(r);
#else
    hostui::choose_file("Choose the official randomizer's output folder", "", true, [r](std::string folder) mutable {
        r.folder = std::move(folder);
        start_job(r);  // (the main thread: the job's own lock orders it with the page)
    });
#endif
}

void restart_into_new_game() {
    hostui::post([] {
        std::string error;
        if (!mods::code::restart(error)) set_message(error);
    });
}

// test aid (WWHD_NO_HOST_INPUT runs): WWHD_TEST_RANDOMIZER_MAKE=<preset>[:<seed name>] | permalink:<link> |
// import:<folder> starts that job when the page first shows; WWHD_TEST_RANDOMIZER_RESTART=1 then chooses Restart now
// once it is ready. Both are taken out of the environment first, so the restarted game does not start them again.
void test_aid() {
    const char* make = std::getenv("WWHD_TEST_RANDOMIZER_MAKE");
    if (!make || !std::getenv("WWHD_NO_HOST_INPUT")) return;
    const std::string spec = make;
    clear_env("WWHD_TEST_RANDOMIZER_MAKE");
    randomizer_job::Request r;
    if (spec.rfind("import:", 0) == 0) r.import = true, r.folder = spec.substr(7);
    else if (spec.rfind("permalink:", 0) == 0) r.permalink = spec.substr(10);
    else {
        const auto colon = spec.find(':');
        r.preset = spec.substr(0, colon);
        if (colon != std::string::npos) r.seed = spec.substr(colon + 1);
    }
    fprintf(stderr, "[randomizer test] %s\n", spec.c_str());
    start_job(r);
}

void test_restart(const randomizer_job::Status& job) {
    static bool done = false;
    if (done || !job.ready || !std::getenv("WWHD_NO_HOST_INPUT") || !std::getenv("WWHD_TEST_RANDOMIZER_RESTART")) return;
    done = true;
    clear_env("WWHD_TEST_RANDOMIZER_RESTART");
    fprintf(stderr, "[randomizer test] restart into %s\n", job.seed.c_str());
    restart_into_new_game();
}

#ifndef __ANDROID__
// one setting of a page: a checkbox, a slider or a list, as the setup window's (setup_gui.cpp rando_rows); a change
// goes to the randomizer (a slider's when it is let go: mouse, or the controller's activate / back)
void setting_row(const rando_settings::Row& row, const rando_model::Setting& s) {
    ImGui::PushID(row.name);
    const float width = ImGui::GetFontSize() * 14.0f;
    if (s.kind == "bool") {
        bool v = s.value != 0;
        if (ImGui::Checkbox(row.label, &v)) rando_model::set(s.name, v ? 1 : 0);
    } else if (s.kind == "count") {
        auto it = F.sliding.find(s.name);
        int v = it != F.sliding.end() ? it->second : s.value;
        ImGui::SetNextItemWidth(width);
        if (ImGui::SliderInt(row.label, &v, s.lo, s.hi, "%d", ImGuiSliderFlags_AlwaysClamp)) F.sliding[s.name] = v;
        if (ImGui::IsItemDeactivated() && F.sliding.count(s.name)) {
            if (F.sliding[s.name] != s.value) rando_model::set(s.name, F.sliding[s.name]);
            F.sliding.erase(s.name);
        }
    } else {
        ImGui::SetNextItemWidth(width);
        const char* now = s.value >= 0 && s.value < int(s.choices.size()) ? s.choices[s.value].c_str() : "?";
        if (ImGui::BeginCombo(row.label, now)) {
            for (int k = 0; k < int(s.choices.size()); k++) {
                const bool selected = k == s.value;
                if (overlay::widgets::selectable(s.choices[k].c_str(), selected) && !selected) rando_model::set(s.name, k);
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }
    if (!s.in_permalink) {
        ImGui::SameLine();
        overlay::widgets::note("(yours: not in the permalink)");
    }
    ImGui::PopID();
}

// a page's choice on the line, or on the next one when the line is full (eight pages: narrow windows wrap them)
bool page_radio(int i) {
    const char* title = rando_settings::page_title(size_t(i));
    if (i) {
        const ImGuiStyle& st = ImGui::GetStyle();
        const float w = ImGui::GetFrameHeight() + st.ItemInnerSpacing.x + ImGui::CalcTextSize(title).x;
        // (the cursor is at the start of the next line here: the line's right end)
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        if (ImGui::GetItemRectMax().x + st.ItemSpacing.x + w <= right) ImGui::SameLine();
    }
    return overlay::widgets::radio(title, F.page == i);
}

// Starting gear: what every game starts with (the randomizer's default: the Hero's Sword, a shield, magic, the Swift
// Sail, two songs), a checkbox per item or a count for the progressive ones and the small keys
void draw_gear(const rando_model::State& m) {
    // (the line above the pages says what it is now)
    overlay::widgets::note("Every game also starts with the Wind Waker and Wind's Requiem. Progressive items count up "
                           "(Progressive Sword 1: the Hero's Sword, 4: the full Master Sword). Hearts and spoils are on "
                           "their own page.");
    if (ImGui::Button("The randomizer's default")) rando_model::gear("default");
    overlay::widgets::help("The Hero's Sword (none in a swordless game), a shield, magic, the Swift Sail, the Ballad of "
                           "Gales and the Song of Passing.");
    ImGui::SameLine();
    if (ImGui::Button("None")) rando_model::gear("none");
    const float width = ImGui::GetFontSize() * 10.0f;
    for (const std::string& group : rando_settings::groups(m.gear)) {
        ImGui::SeparatorText(group.c_str());
        for (const auto& g : m.gear) {
            if (g.group != group) continue;
            ImGui::PushID(g.name.c_str());
            if (g.max <= 1) {
                bool v = g.count > 0;
                bool out = v;
                if (overlay::widgets::check(g.name.c_str(), v, &out, g.max > 0) && out != v) rando_model::set_gear(g.name, out ? 1 : 0);
                if (g.max == 0) {
                    ImGui::SameLine();
                    overlay::widgets::note("(not in a swordless game)");
                }
            } else {
                const std::string key = "gear:" + g.name;
                auto it = F.sliding.find(key);
                int v = it != F.sliding.end() ? it->second : g.count;
                ImGui::SetNextItemWidth(width);
                if (ImGui::SliderInt(g.name.c_str(), &v, 0, g.max, "%d", ImGuiSliderFlags_AlwaysClamp)) F.sliding[key] = v;
                if (ImGui::IsItemDeactivated() && F.sliding.count(key)) {
                    if (F.sliding[key] != g.count) rando_model::set_gear(g.name, F.sliding[key]);
                    F.sliding.erase(key);
                }
            }
            ImGui::PopID();
        }
    }
}

// Excluded locations: places that hold no item the game needs, by place, with a search and all of a place at once
void draw_excluded(const rando_model::State& m) {
    size_t excluded = m.other_excluded.size();
    for (const auto& l : m.locations) excluded += l.excluded;
    ImGui::Text("Excluded: %zu of %zu locations", excluded, m.locations.size());
    overlay::widgets::note("An excluded location holds no item the game needs (a rupee, say), so it never has to be "
                           "visited. Only locations that could hold one (the first page) make a difference. The "
                           "randomizer's default excludes Beedle's membership rewards and the Orca's 500 hits. Excluding the "
                           "first rooms of a dungeon can leave its first small key no place: the randomizer then stops "
                           "after 3 minutes and says so.");
    if (ImGui::Button("The randomizer's default###exdefault")) rando_model::exclusions("default");
    ImGui::SameLine();
    if (ImGui::Button("None###exnone")) rando_model::exclusions("none");
    text_entry::field("Search", F.location_filter, sizeof F.location_filter, 0, "a place or a location");
    const std::string filter = F.location_filter;
    const bool refilter = filter != F.shown_filter;
    F.shown_filter = filter;
    bool any = false;
    for (const std::string& group : rando_settings::groups(m.locations)) {
        std::vector<const rando_settings::Location*> rows;
        size_t out = 0;
        for (const auto& l : m.locations)
            if (l.group == group && (rando_settings::matches(l.name, filter))) rows.push_back(&l), out += l.excluded;
        if (rows.empty()) continue;
        any = true;
        ImGui::PushID(group.c_str());
        if (refilter) ImGui::SetNextItemOpen(!filter.empty());
        const std::string head = group + "  (" + std::to_string(out) + " of " + std::to_string(rows.size()) + " excluded)###head";
        if (ImGui::CollapsingHeader(head.c_str())) {
            std::vector<std::string> names;
            for (const auto* l : rows) names.push_back(l->name);
            if (ImGui::Button(filter.empty() ? "Exclude all" : "Exclude these")) rando_model::exclude(names, true);
            ImGui::SameLine();
            if (ImGui::Button(filter.empty() ? "Exclude none" : "Exclude none of these")) rando_model::exclude(names, false);
            for (const auto* l : rows) {
                // (the place's name once, in the header)
                const std::string shown = l->name.size() > group.size() + 3 && l->name.rfind(group + " - ", 0) == 0
                                              ? l->name.substr(group.size() + 3) : l->name;
                bool v = l->excluded;
                ImGui::PushID(l->name.c_str());
                if (ImGui::Checkbox(shown.c_str(), &v)) rando_model::exclude({l->name}, v);
                ImGui::PopID();
            }
        }
        ImGui::PopID();
    }
    if (!any) overlay::widgets::note("No location has \"%s\" in its name.", filter.c_str());
    if (!m.other_excluded.empty()) {
        std::string list;
        for (const auto& n : m.other_excluded) list += (list.empty() ? "" : ", ") + n;
        overlay::widgets::note("Also excluded (a permalink's; no place above offers them): %s", list.c_str());
        if (ImGui::Button("Exclude none of them")) rando_model::exclude(m.other_excluded, false);
    }
}

// every setting of the next game, on the setup window's pages
void draw_customize(const rando_model::State& m) {
    if (!m.loaded) {
        overlay::widgets::note("%s", m.error.empty() ? "Reading the randomizer's settings..." : m.error.c_str());
        return;
    }
    if (m.preset.empty()) ImGui::TextUnformatted("These settings: custom");
    else ImGui::Text("These settings: %s (the preset)", rando_settings::preset_label(m.preset).c_str());
    ImGui::SameLine();
    overlay::widgets::note("%s", m.busy ? "(updating...)" : "");
    ImGui::TextWrapped("Entrances: %s", [&] {
        std::map<std::string, int> values;
        for (const auto& x : m.settings) values[x.name] = x.value;
        return rando_settings::entrances(values);
    }().c_str());
    {
        size_t excluded = m.other_excluded.size();
        for (const auto& l : m.locations) excluded += l.excluded;
        ImGui::TextWrapped("Starting gear: %s. Excluded locations: %zu.", rando_settings::gear_text(m.gear).c_str(), excluded);
    }
    for (int i = 0; i < int(rando_settings::kPageCount); i++)
        if (page_radio(i)) F.page = i;
    ImGui::Separator();
    if (rando_settings::is_gear_page(size_t(F.page))) draw_gear(m);
    else if (rando_settings::is_excluded_page(size_t(F.page))) draw_excluded(m);
    else {
        const auto& page = rando_settings::kPages[F.page];
        for (size_t i = 0; i < page.count; i++)
            if (const rando_model::Setting* x = m.find(page.rows[i].name)) setting_row(page.rows[i], *x);
    }
    ImGui::Separator();
    ImGui::TextWrapped("Permalink of these settings: %s", m.permalink.c_str());
    if (ImGui::Button("Copy this permalink")) {
        const std::string link = m.permalink;
        hostui::post([link] { hostui::set_clipboard(link); });
    }
    if (!m.error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.55f, 0.45f, 1.0f));
        ImGui::TextWrapped("The randomizer refused: %s", m.error.c_str());
        ImGui::PopStyleColor();
    }
}
#endif

// New randomized game / Import seed...: the form, the job's progress, its end
void draw_new_game() {
    ImGui::SeparatorText("New randomized game");
    if (!S.unavailable.empty()) {
        ImGui::TextWrapped("%s", S.unavailable.c_str());
#ifdef __ANDROID__
        overlay::widgets::note("A game set up on the phone can make randomized games here, or in the setup screen "
                               "(Randomized game...).");
#else
        overlay::widgets::note("The setup window makes them too: Randomized games (TWWHD Randomizer).");
#endif
        return;
    }
    const randomizer_job::Status job = randomizer_job::status();
    test_restart(job);
    if (!job.ready) F.seen_ready = false;
    if (job.running) {
        ImGui::TextWrapped("%s", job.stage.c_str());
        if (job.total) ImGui::ProgressBar(float(job.done) / float(job.total), ImVec2(-FLT_MIN, 0));
        else ImGui::ProgressBar(-1.0f * float(ImGui::GetTime()), ImVec2(-FLT_MIN, 0), "Working");
#ifdef __ANDROID__
        overlay::widgets::note("The phone's setup makes it in the background: you can keep playing. Its notification "
                               "shows the progress and can pause it. The first randomized game takes about as long as "
                               "the first setup.");
        if (ImGui::Button("Hide")) randomizer_job::dismiss();
#else
        overlay::widgets::note("Setup makes it in the background: you can keep playing. The first randomized game takes "
                               "a few minutes, later ones less. Your game and its saves are not changed.");
        if (ImGui::Button("Cancel")) randomizer_job::cancel();
#endif
        return;
    }
    if (job.ready) {
        if (!F.seen_ready) F.seen_ready = true, S.loaded = false;  // the new game in the list below (next frame)
        if (job.imported) ImGui::TextWrapped("The imported seed %s is ready.", job.seed.c_str());
        else ImGui::TextWrapped("Randomized game %s is ready.", job.hash.empty() ? job.seed.c_str() : job.hash.c_str());
        if (const Seed* me = this_seed(); me && me->id == job.seed) {
            // (the same settings and seed again: setup found the game made before)
            overlay::widgets::note("It is the game you play now.");
            if (ImGui::Button("OK")) randomizer_job::dismiss();
            return;
        }
        overlay::widgets::note("The next start plays it, with its own saves and save states. Your normal saves stay as "
                               "they are; this page can switch back to them.");
#ifdef __ANDROID__
        ImGui::TextWrapped("Close the app and open it again to play it.");
        if (ImGui::Button("OK")) randomizer_job::dismiss();
#else
        if (ImGui::Button("Restart now")) restart_into_new_game();
        ImGui::SameLine();
        if (ImGui::Button("Later")) randomizer_job::dismiss();
#endif
        if (const std::string m = message(); !m.empty()) overlay::widgets::note("%s", m.c_str());
        return;
    }
    if (!job.error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.55f, 0.45f, 1.0f));
        ImGui::TextWrapped("The randomized game was not made: %s", job.error.c_str());
        ImGui::PopStyleColor();
        overlay::widgets::note("The game the next start plays is unchanged.");
        if (ImGui::Button("OK")) randomizer_job::dismiss();
        return;
    }
    // (for the next game only: this game's own settings are its permalink's, shown above)
#ifndef __ANDROID__
    const rando_model::State m = F.customize ? rando_model::state() : rando_model::State{};
    const bool custom = F.customize, ready = !custom || m.loaded;
#else
    constexpr bool custom = false, ready = true;
#endif
    ImGui::TextUnformatted("Settings for a new game");
    for (int i = 0; i < 3; i++) {
        ImGui::SameLine();
#ifndef __ANDROID__
        if (custom) {  // a preset fills every setting
            if (overlay::widgets::radio(kPresetLabels[i], m.preset == kPresets[i], m.loaded)) F.preset = i, rando_model::preset(kPresets[i]);
            continue;
        }
#endif
        if (overlay::widgets::radio(kPresetLabels[i], F.preset == i)) F.preset = i;
    }
#ifndef __ANDROID__
    ImGui::SameLine();
    // (one ID for both buttons: the controller / keyboard focus stays on it when it switches)
    if (!custom && ImGui::Button("Customize...###customize")) {
        F.customize = true;
        if (!F.customized) rando_model::load();  // (the settings chosen last time, kept by the randomizer)
        F.customized = true;
        if (F.permalink[0]) rando_model::load_permalink(F.permalink), F.permalink[0] = 0;
        else if (F.seed[0]) rando_model::set_seed(F.seed);  // (the seed name typed already)
    } else if (custom && ImGui::Button("Presets only###customize")) {
        F.customize = false;
    }
    overlay::widgets::help(custom ? "Back to a preset and a seed name (the settings chosen here stay for next time)."
                                  : "Every setting, on the setup window's pages: where items can be, dungeons, "
                                    "entrances, hints, hearts and spoils, convenience, starting gear, excluded "
                                    "locations.");
    if (custom) draw_customize(m);
#endif
#ifndef __ANDROID__
    // the seed name the settings have (a pasted permalink's, say) shows in the field
    if (custom && m.loaded && m.seed != F.model_seed) {
        F.model_seed = m.seed;
        snprintf(F.seed, sizeof F.seed, "%s", m.seed.c_str());
    }
#endif
    text_entry::field("Seed name", F.seed, sizeof F.seed, 0, "empty: a new random one");
#ifndef __ANDROID__
    if (custom) {
        ImGui::SameLine();
        if (ImGui::Button("New seed")) rando_model::new_seed();
        // a pasted permalink fills the settings (and the seed name)
        const bool use = text_entry::field("Permalink", F.permalink, sizeof F.permalink, ImGuiInputTextFlags_EnterReturnsTrue,
                                           "paste one: it fills the settings and the seed");
        ImGui::SameLine();
        if ((ImGui::Button("Use this permalink") || use) && F.permalink[0]) {
            rando_model::load_permalink(F.permalink);
            F.permalink[0] = 0;
        }
    } else
#endif
    text_entry::field("Permalink", F.permalink, sizeof F.permalink, 0, "or paste one: its settings and seed");
    const bool permalink = F.permalink[0] != 0 && !custom;
    ImGui::BeginDisabled(!ready);
    const bool make = ImGui::Button("Make this game");
    ImGui::EndDisabled();
    if (make && custom) {
#ifndef __ANDROID__
        // these settings with the seed name (or a new random one), then the randomizer's permalink of them: the same
        // job a pasted permalink starts
        if (!F.seed[0]) rando_model::new_seed();
        else if (F.seed != m.seed) rando_model::set_seed(F.seed);
        rando_model::then([](const rando_model::State& st) {
            if (!st.error.empty() || st.permalink.empty()) return set_message("Not made: " + (st.error.empty() ? std::string("no permalink") : st.error));
            randomizer_job::Request r;
            r.permalink = st.permalink;
            start_job(r);
        });
#endif
    } else if (make) {
        randomizer_job::Request r;
        if (permalink) r.permalink = F.permalink;
        else r.preset = kPresets[F.preset], r.seed = F.seed;
        start_job(r);
    }
    ImGui::SameLine();
    if (ImGui::Button("Import seed...")) import_seed();
    overlay::widgets::help("A seed made with the official TWWHD Randomizer 1.2.0 (USA): choose its output folder, the one "
                           "with code, content and meta.");
    if (const std::string m = message(); !m.empty()) overlay::widgets::note("%s", m.c_str());
    overlay::widgets::note("%s Setup makes it from your installed game while you play, checks it and builds it; the "
                           "next start plays it. Each randomized game has its own saves and save states; your normal save is never "
                           "touched.",
                           custom      ? "These settings and the seed name."
                           : permalink ? "The permalink's settings (all of them: the preset above is not used) and seed."
                                       : "A preset and a seed name.");
#ifdef __ANDROID__
    overlay::widgets::note("A pasted permalink brings all its settings, entrance randomizer included.");
#else
    overlay::widgets::note("A pasted permalink brings all its settings, entrance randomizer included. Customize... shows "
                           "every setting here; the setup window has them too (hold Shift while starting Wind Waker HD on "
                           "Windows and macOS, or start it with --setup): Randomized games (TWWHD Randomizer)..., New game.");
#endif
}

const Seed* this_seed() {
    if (!randomizer::compiled_seed()) return nullptr;
    const std::string id = std::string(g_guest_build_rpx_sha256).substr(0, 16);
    for (const auto& s : S.seeds)
        if (s.id == id) return &s;
    return nullptr;
}

#ifndef WWHD_PHONE_GAMES
// the build of a game (code_mods' code-builds/<fingerprint>) with this game's code-mod choice; "" none
std::string build_of(const std::map<std::string, std::string>& builds) {
    auto it = builds.find(mods::code::enabled() ? "hooks" : "plain");
    if (it == builds.end() || it->second.empty()) return {};
    std::error_code ec;
    const fs::path cache = install_dir() / "code-builds" / it->second.substr(0, 16);
    return fs::is_regular_file(cache / "ready.json", ec) ? it->second : std::string();
}

// the next start plays that build: the selection setup writes (code_mods.py rebuild), atomically
bool select_build(const std::string& fingerprint, std::string& why) {
    return randomizer_fallback::select_build(install_dir(), fingerprint, why);
}
#endif

void load_spoilers(const Seed& s) {
    S.log = {};
    S.places.clear();
    const fs::path dir = install_dir() / "randomizer" / "seeds" / s.id;
    if (!s.spoiler_log.empty()) rando_spoiler::parse(read_file(dir / s.spoiler_log), S.log);
    S.places = rando_spoiler::parse_places(read_file(install_dir() / "randomizer" / "places.tsv"));
    S.square_names = rando_spoiler::square_names(S.places);
}

// ---- the map: the sea chart's 7 x 7 squares, a dot per location (at its spot in the square when it has one)
void draw_map() {
    const float side = std::min(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 30.0f);
    const float cell = side / 7.0f;
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    std::map<int, int> progress, total;
    for (const auto& e : S.log.all) {
        auto it = S.places.find(e.location);
        if (it == S.places.end() || it->second.square <= 0) continue;
        total[it->second.square]++;
        if (e.sphere >= 0) progress[it->second.square]++;
    }
    for (int sq = 1; sq <= 49; sq++) {
        const int col = (sq - 1) % 7, row = (sq - 1) / 7;
        const ImVec2 a(o.x + col * cell, o.y + row * cell), b(a.x + cell, a.y + cell);
        const bool sel = S.square == sq;
        dl->AddRectFilled(a, b, sel ? IM_COL32(60, 110, 160, 255) : IM_COL32(20, 60, 100, 255));
        dl->AddRect(a, b, IM_COL32(120, 170, 210, 255));
        if (total[sq]) {
            char t[16];
            snprintf(t, sizeof t, "%d", total[sq]);
            dl->AddText(ImVec2(a.x + 4, a.y + 2), IM_COL32(230, 230, 230, 255), t);
        }
        if (progress[sq]) dl->AddCircleFilled(ImVec2(b.x - 8, a.y + 8), 5, IM_COL32(240, 200, 60, 255));
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(sq);
        if (ImGui::InvisibleButton("sq", ImVec2(cell, cell))) S.square = sq;
        if (ImGui::IsItemHovered()) {
            auto n = S.square_names.find(sq);
            ImGui::SetTooltip("%s", n != S.square_names.end() ? n->second.c_str() : "(open sea)");
        }
        ImGui::PopID();
    }
    // the locations with a spot, at their place inside the square (the sea's coordinates: 100000 per square)
    for (const auto& e : S.log.all) {
        auto it = S.places.find(e.location);
        if (it == S.places.end() || !it->second.stage.empty() || !it->second.spot()) continue;
        const float fx = (it->second.x + 350000.0f) / 700000.0f, fz = (it->second.z + 350000.0f) / 700000.0f;
        if (fx < 0 || fx > 1 || fz < 0 || fz > 1) continue;
        dl->AddCircleFilled(ImVec2(o.x + fx * side, o.y + fz * side), 2.0f,
                            e.sphere >= 0 ? IM_COL32(240, 200, 60, 255) : IM_COL32(200, 200, 200, 160));
    }
    ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + side + 4));
    ImGui::Dummy(ImVec2(side, 1));
    overlay::widgets::note("Numbers: the locations in a square. Yellow: something on the way to the end.");
    if (S.square > 0) {
        auto n = S.square_names.find(S.square);
        ImGui::SeparatorText(n != S.square_names.end() ? n->second.c_str() : "Open sea");
        for (const auto& e : S.log.all) {
            auto it = S.places.find(e.location);
            if (it == S.places.end() || it->second.square != S.square) continue;
            if (e.sphere >= 0) ImGui::Text("%s: %s  (step %d)", e.location.c_str(), e.item.c_str(), e.sphere + 1);
            else ImGui::Text("%s: %s", e.location.c_str(), e.item.c_str());
        }
    }
}

void draw_spoilers() {
    if (S.log.all.empty()) {
        overlay::widgets::note("This game's spoiler log is missing.");
        return;
    }
    if (ImGui::BeginTabBar("spoiler")) {
        if (!S.places.empty() && ImGui::BeginTabItem("Map")) {
            draw_map();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Way to the end")) {
            if (!S.log.starting_island.empty()) ImGui::Text("Starting island: %s", S.log.starting_island.c_str());
            for (size_t i = 0; i < S.log.spheres.size(); i++) {
                ImGui::SeparatorText(("Step " + std::to_string(i + 1)).c_str());
                for (const auto& e : S.log.spheres[i]) ImGui::BulletText("%s: %s", e.location.c_str(), e.item.c_str());
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("All locations")) {
            std::string area;
            for (const auto& e : S.log.all) {
                const std::string a = rando_spoiler::area(e.location);
                if (a != area) ImGui::SeparatorText((area = a).c_str());
                ImGui::BulletText("%s: %s", e.location.c_str(), e.item.c_str());
            }
            ImGui::EndTabItem();
        }
        if (!S.log.entrances.empty() && ImGui::BeginTabItem("Entrances")) {
            for (const auto& [a, b] : S.log.entrances) ImGui::BulletText("%s: %s", a.c_str(), b.c_str());
            ImGui::EndTabItem();
        }
        if (!S.log.hints.empty() && ImGui::BeginTabItem("Hints")) {
            for (const auto& [who, what] : S.log.hints) {
                ImGui::TextWrapped("%s: %s", who.c_str(), what.c_str());
            }
            ImGui::EndTabItem();
        }
        if (!S.log.charts.empty() && ImGui::BeginTabItem("Charts")) {
            for (const auto& [c, i] : S.log.charts) ImGui::BulletText("%s: %s", c.c_str(), i.c_str());
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

// ---- the games: which one the next start plays, and Remove...
randomizer_remove::Worker g_remover;

// a game's own choice for the next start, "" when it has no build; and that choice made
#ifdef WWHD_PHONE_GAMES
std::future<std::string> g_choice;  // the phone checks the build first (seconds): not on the render thread
std::string g_chosen;               // its name
bool choosing() { return g_choice.valid(); }
std::string playable(const std::string& id, const std::map<std::string, std::string>&) {
    return P.playable.count(id) ? id : std::string();
}
void choose(const std::string& label, const std::string& which) {
    g_chosen = label, S.message.clear();
    g_choice = std::async(std::launch::async, [which] { return host::android::randomizer_play(which); });
}
bool next_start(const std::string& id) { return P.next == id; }
void finish_choice() {
    if (!g_choice.valid() || g_choice.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const std::string why = g_choice.get();
    read_list();
    S.message = why.empty() ? g_chosen + " starts next time. Close the app and open it again to play it." : why;
}
#else
bool choosing() { return false; }
std::string playable(const std::string&, const std::map<std::string, std::string>& builds) { return build_of(builds); }
void choose(const std::string& label, const std::string& which) {
    std::string why;
    S.message = select_build(which, why) ? label + " starts next time. Restart the game to play it." : why;
}
bool next_start(const std::string& id) { return randomizer_remove::plays_next(install_dir(), id); }
#endif
// a button in a game's row: as tall as any other on the phone, to tap
bool row_button(const char* label) { return kPhone ? ImGui::Button(label) : ImGui::SmallButton(label); }
void copy_permalink(const Seed& s) {
    const std::string link = s.permalink;
    hostui::post([link] { hostui::set_clipboard(link); });
}

std::string game_name(const Seed& s) {
    if (s.imported || s.hash.empty()) return "Imported seed " + s.id;
    return "Randomized game " + s.hash + " (" + s.id + ")";
}

// why no game can be removed now ("" it can)
std::string remove_blocked() {
    if (g_remover.status().running) return "A game is being removed.";
    if (choosing()) return "The game for the next start is being chosen.";
    if (randomizer_job::status().running) return "A randomized game is being made: games can be removed when that is done.";
    if (mods::code::status().building) return "The game code is being rebuilt for code mods: games can be removed when that is done.";
    return {};
}

void ask_remove(std::vector<Seed> games) {
    S.remove = std::move(games), S.remove_next = false;
    for (const Seed& s : S.remove) S.remove_next = S.remove_next || next_start(s.id);
    S.message.clear();
}

// a button on this line, or on the next one when the line is full
void next_button(const char* label) {
    ImGui::SameLine();
    if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2) ImGui::NewLine();
}

// The question before a removal: the mouse, the keyboard and the controller start on Cancel (popup.h).
void remove_dialog(bool open, const std::string& playing) {
    namespace popup = overlay::popup;
    if (!popup::begin("Remove randomized game##rando_remove", open)) return;
    if (S.remove.empty()) {  // (the page was read again meanwhile: a new game is ready)
        ImGui::CloseCurrentPopup();
        popup::end();
        return;
    }
    const bool one = S.remove.size() == 1;
    const bool files = one && S.remove[0].files;
    popup::body_begin();
    ImGui::PushTextWrapPos(popup::wrap_pos(32));
    if (one) {
        std::string name = game_name(S.remove[0]);
        name[0] = char(std::tolower((unsigned char)name[0]));
        ImGui::TextUnformatted(("Remove " + name + "?").c_str());
    }
    else {
        ImGui::Text("Remove these %zu randomized games?", S.remove.size());
        for (const Seed& s : S.remove) ImGui::TextUnformatted(("- " + game_name(s)).c_str());
    }
    ImGui::Spacing();
    if (files && !S.remove[0].imported) ImGui::TextUnformatted("This deletes its game files and its spoiler log. It can't be undone.");
    else if (files) ImGui::TextUnformatted("This deletes its game files. It can't be undone.");
    else if (one) ImGui::TextUnformatted("Its game files are gone already. This takes it off the list and deletes what is left in its folder.");
    else ImGui::TextUnformatted("Their game files are gone already. This takes them off the list and deletes what is left in their folders.");
    ImGui::TextUnformatted(one ? "Its saves and save states are not deleted." : "Their saves and save states are not deleted.");
    if (one && S.remove[0].imported) ImGui::TextUnformatted("To play them again, the same seed has to be imported again.");
    else if (one && !S.remove[0].permalink.empty())
        ImGui::TextUnformatted("To play them again, the same game has to be made again: keep a copy of its permalink.");
    if (S.remove_next)
        ImGui::TextUnformatted(one ? "It is the game the next start plays: the next start then plays the game as it is."
                                   : "The next start then plays the game as it is.");
    const std::string blocked = remove_blocked();
    if (!blocked.empty()) overlay::widgets::note("%s", blocked.c_str());
    ImGui::PopTextWrapPos();
    popup::body_end();
    ImGui::BeginDisabled(!blocked.empty());
    bool accept = ImGui::Button("Remove##confirm");
    ImGui::EndDisabled();
    if (one && !S.remove[0].permalink.empty()) {
        next_button("Copy its permalink");
        if (ImGui::Button("Copy its permalink")) copy_permalink(S.remove[0]);
    }
    next_button("Cancel");
    bool cancel = ImGui::Button("Cancel##remove");
    ImGui::SetItemDefaultFocus();
    if (popup::dismissed(popup::tab_back().pressed)) {  // the X, a click outside, Esc or B
        cancel = true, accept = false;
        popup::tab_back().used = popup::tab_back().pressed;
    }
    if (accept) {
        std::vector<randomizer_remove::Game> games;
        for (const Seed& s : S.remove) games.push_back({s.id, game_name(s)});
#ifdef WWHD_PHONE_GAMES
        g_remover.start(install_dir(), std::move(games), playing, !files, host::android::randomizer_release);
#else
        g_remover.start(install_dir(), std::move(games), playing, !files);
#endif
    }
    if (accept || cancel) ImGui::CloseCurrentPopup();
    popup::end();
}

void draw_games(const Seed* me) {
    // (also a randomized game the list does not know: it plays from its folder all the same)
    const std::string playing = randomizer::compiled_seed() ? std::string(g_guest_build_rpx_sha256).substr(0, 16) : std::string();
    const randomizer_remove::Status removing = g_remover.status();
    const std::string blocked = remove_blocked();
    overlay::widgets::note("Each game has its own saves and save states. Removing a randomized game deletes its files, not its saves.");
    bool ask = false;
    auto play = [&](const std::string& label, const std::string& fp) {
        ImGui::BeginDisabled(removing.running || choosing());
        if (row_button("Play from the next start")) choose(label, fp);
        ImGui::EndDisabled();
    };
    ImGui::PushID("vanilla");
    if (kPhone) ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("The game as it is");
    ImGui::SameLine();
    // (the phone's records name one game for the next start: that row says so. A choice that differs from the game
    // played now can be taken back on its row)
    const bool normal_now = !randomizer::compiled_seed(), normal_next = kPhone && next_start("vanilla");
    if (normal_now && (!kPhone || normal_next)) overlay::widgets::note("(playing now)");
    else if (normal_next) overlay::widgets::note("(the next start plays it)");
    else if (const std::string fp = playable("vanilla", S.vanilla_builds); !fp.empty()) {
        play("The game as it is", fp);
        if (normal_now) {
            ImGui::SameLine();
            overlay::widgets::note("(playing now)");
        }
    } else if (normal_now) overlay::widgets::note("(playing now)");
    else overlay::widgets::note(kPhone ? "(no build on the phone: start the setup with your game)" : "(not built: choose it in the setup window)");
    ImGui::PopID();
    std::vector<Seed> missing;
    for (const Seed& s : S.seeds) {
        ImGui::PushID(s.id.c_str());
        const std::string label = game_name(s);
        const bool now = me && me->id == s.id;
        if (!s.files && !now) missing.push_back(s);
        ImGui::Spacing();
        ImGui::TextWrapped("%s", label.c_str());
        ImGui::Indent();
        const bool next = kPhone && next_start(s.id);
        const std::string fp = !s.files || (kPhone ? next : now) ? std::string() : playable(s.id, s.builds);
        if (!fp.empty()) {
            play(label, fp);
            next_button("Remove...");
        }
        ImGui::BeginDisabled(now || !blocked.empty());
        if (row_button("Remove...")) ask_remove({s}), ask = true;
        ImGui::EndDisabled();
        const bool unbuilt = fp.empty() && !now && !next && s.files;
        if (kPhone && unbuilt && !s.permalink.empty()) {
            next_button("Copy its permalink");
            if (row_button("Copy its permalink")) copy_permalink(s);
        }
        if (fp.empty() || now) {
            const char* what = now          ? "(playing now: it can't be removed while you play it)"
                               : !s.files   ? "(its files are missing: remove it, or make or import it again)"
                               : next       ? "(the next start plays it)"
                               : !kPhone    ? "(not built: to play it, choose it in the setup window)"
                               : s.imported ? "(no build on the phone any more: import it again to play it)"
                                            : "(no build on the phone any more: make it again from its permalink to play it)";
            ImGui::SameLine();
            if (kPhone) {  // (beside the tall buttons when it fits there, else below them)
                if (ImGui::CalcTextSize(what).x > ImGui::GetContentRegionAvail().x) ImGui::NewLine();
                else ImGui::AlignTextToFramePadding();
            }
            overlay::widgets::note("%s", what);
        }
        ImGui::Unindent();
        ImGui::PopID();
    }
    if (missing.size() > 1) {
        ImGui::Spacing();
        ImGui::BeginDisabled(!blocked.empty());
        if (ImGui::Button(("Remove all " + std::to_string(missing.size()) + " whose files are missing...###missing").c_str()))
            ask_remove(missing), ask = true;
        ImGui::EndDisabled();
    }
    if (removing.running) {
        ImGui::TextWrapped("Removing %s...", removing.name.c_str());
        ImGui::ProgressBar(-1.0f * float(ImGui::GetTime()), ImVec2(-FLT_MIN, 0), (std::to_string(removing.files) + " files deleted").c_str());
    } else if (!blocked.empty() && !S.seeds.empty()) {
        overlay::widgets::note("%s", blocked.c_str());
    }
    if (!S.message.empty()) overlay::widgets::note("%s", S.message.c_str());
    if (choosing()) overlay::widgets::note("Checking that game's build...");
    remove_dialog(ask, playing);
}

void draw() {
    if (!S.loaded) {
        load();
        S.unavailable = randomizer_job::unavailable();
        test_aid();
        // test aid: WWHD_TEST_RANDOMIZER_SPOILER=<square> opens this game's spoiler log on its map with that square
        // chosen (0: none), without the question
#ifndef __ANDROID__
        // test aid: WWHD_TEST_RANDOMIZER_CUSTOMIZE=<page 0-7>[:<permalink>] shows every setting on that page (with that
        // permalink's settings; 6 starting gear, 7 excluded locations)
        if (const char* t = std::getenv("WWHD_TEST_RANDOMIZER_CUSTOMIZE"); t && std::getenv("WWHD_NO_HOST_INPUT") && !F.customized) {
            const std::string spec = t;
            F.customize = F.customized = true;
            F.page = std::clamp(std::atoi(spec.c_str()), 0, int(rando_settings::kPageCount) - 1);
            rando_model::load();
            if (const auto colon = spec.find(':'); colon != std::string::npos) rando_model::load_permalink(spec.substr(colon + 1));
        }
#endif
        if (const char* t = std::getenv("WWHD_TEST_RANDOMIZER_SPOILER"); t && this_seed()) {
            S.spoilers_shown = true;
            load_spoilers(*this_seed());
            S.square = std::atoi(t);
        }
    }
    if (randomizer_remove::Status done; g_remover.take(done)) {
        read_list();
        S.message = randomizer_remove::message(done);
    }
#ifdef WWHD_PHONE_GAMES
    finish_choice();
#endif
    const Seed* me = this_seed();
    if (me && me->imported) {
        ImGui::SeparatorText("This game");
        ImGui::Text("Imported seed %s", me->id.c_str());
        overlay::widgets::note("Made with the official TWWHD Randomizer, imported %s. Its spoiler log is in the official "
                               "randomizer's logs folder.", me->created.c_str());
    } else if (me) {
        ImGui::SeparatorText("This game");
        ImGui::Text("Randomized game %s", me->hash.c_str());
        overlay::widgets::note("Seed %s, made %s. TWWHD Randomizer 1.2.0 by SuperDude88 and contributors (MIT).", me->seed.c_str(),
                               me->created.c_str());
        ImGui::TextWrapped("Permalink: %s", me->permalink.c_str());
        // what this game's settings are: they come from its permalink, whatever the new-game choice below says
        for (const std::string& line : rando_settings::summary(me->settings)) ImGui::TextWrapped("%s", line.c_str());
        if (ImGui::Button("Copy the permalink")) {
            const std::string link = me->permalink;
            hostui::post([link] { hostui::set_clipboard(link); });
        }
    } else if (randomizer::compiled_seed()) {
        ImGui::SeparatorText("This game");
        ImGui::TextWrapped("A randomized game from an imported output folder.");
    } else {
        ImGui::SeparatorText("This game");
        ImGui::TextUnformatted("The game as it is (not randomized).");
    }

    ImGui::BeginDisabled(g_remover.status().running || choosing());  // (both change setup's list)
    draw_new_game();
    ImGui::EndDisabled();
    if (S.seeds.empty() && !randomizer::compiled_seed() && S.message.empty()) return;

    ImGui::SeparatorText("The game the next start plays");
    draw_games(me);

    if (!me || me->imported) return;
    ImGui::SeparatorText("Spoiler log");
    if (!S.spoilers_shown) {
        if (ImGui::Button("Show the spoiler log...")) S.ask = true;
        if (S.ask) {
            ImGui::TextWrapped("The spoiler log shows where every item of this game is. Show it?");
            if (ImGui::Button("Show")) S.spoilers_shown = true, S.ask = false, load_spoilers(*me);
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) S.ask = false;
        }
        return;
    }
    if (ImGui::Button("Hide the spoiler log")) S.spoilers_shown = false;
    draw_spoilers();
}

}  // namespace

void register_tab() {
    // always shown: it makes randomized games itself
    overlay::ext::Tab tab{"randomizer", "Randomizer", [] { draw(); }, nullptr};
    overlay::ext::add_tab(std::move(tab), "about");
}

}  // namespace randomizer_tab
