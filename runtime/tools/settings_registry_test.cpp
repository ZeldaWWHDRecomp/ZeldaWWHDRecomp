// Settings 2.0's option registry (runtime/src/overlay/settings_registry.h): the table is consistent, and every
// option label the Settings window draws today (check / combo / slider ... with a literal label in overlay.cpp,
// controls_options.h, gyro_popup.h and mods_tab.h) has a row. Argument: the folder runtime/src/overlay.
#include "overlay/settings_registry.h"

#include <cassert>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace settings_registry;

namespace {
int g_failures = 0;
void fail(const std::string& what) {
    std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    g_failures++;
}

const char* const kOldTabs[] = {"saves", "graphics", "display", "audio", "mods", "controls", "shortcuts", "about"};

void check_table() {
    std::set<std::string> ids;
    for (const Option& o : kOptions) {
        const std::string id = o.id ? o.id : "";
        if (id.empty()) fail("an option without an id");
        if (!ids.insert(id).second) fail("duplicate id " + id);
        if (!o.label || !*o.label) fail(id + ": no label");
        if (o.page >= Page::Count) fail(id + ": bad page");
        else if (!section_valid(o.page, o.section)) fail(id + ": section \"" + o.section + "\" is not one of " + page_name(o.page) + "'s");
        // the id names its page: "<page>.<name>" (lower case, no spaces)
        std::string page = page_name(o.page);
        for (char& c : page) c = char(c == ' ' ? '_' : std::tolower((unsigned char)c));
        if (id.rfind(page + ".", 0) != 0) fail(id + ": id does not start with " + page + ".");
        bool tab = false;
        for (const char* t : kOldTabs) tab |= std::string(t) == o.old_tab;
        if (!tab) fail(id + ": unknown old tab " + o.old_tab);
        if (!(o.platform & kAllPlatforms)) fail(id + ": shown on no platform");
        if (o.env && std::string(o.env).rfind("WWHD_", 0) != 0) fail(id + ": env " + o.env + " is not WWHD_*");
        if (o.store == Store::Session && o.key) fail(id + ": a session option with a key");
        if ((o.flags & kDebug) && !(o.flags & kAdvanced)) fail(id + ": debug rows must be advanced too");
        if ((o.flags & kDebug) && !(o.page == Page::System && std::string(o.section) == "Debug")) fail(id + ": debug row outside System > Debug");
        if ((o.flags & kOwnPage) && o.page != Page::Mods) fail(id + ": only the Mods page draws its rows itself");
        if (o.def && !o.key) fail(id + ": a default without a saved key");
        if (o.group) {
            const Option* lead = find(o.group);
            if (!lead) fail(id + ": group " + o.group + " is no row");
            else if (lead->group) fail(id + ": group " + o.group + " is itself part of another row");
            else if (lead->page != o.page) fail(id + ": group " + o.group + " is on another page");
            else if (lead == &o) fail(id + ": its own group");
        }
    }
    // saved keys: unique in their store, unless the rows never show on the same platform (one key, a label per platform)
    for (size_t i = 0; i < kOptionCount; i++)
        for (size_t j = i + 1; j < kOptionCount; j++) {
            const Option &a = kOptions[i], &b = kOptions[j];
            if (!a.key || !b.key || a.store != b.store || std::string(a.key) != b.key) continue;
            if (a.platform & b.platform) fail(std::string("saved key ") + a.key + " in " + a.id + " and " + b.id);
        }
    for (const char* id : kQuickSetup)
        if (!find(id)) fail(std::string("Quick setup names unknown id ") + id);
    // every section has a row (Quick setup and Help show rows of other pages / no options)
    for (const Section& s : kSections) {
        if (s.page == Page::QuickSetup || s.page == Page::Help) continue;
        bool used = false;
        for (const Option& o : kOptions) used |= o.page == s.page && std::string(o.section) == s.name;
        if (!used) fail(std::string("empty section ") + page_name(s.page) + " > " + s.name);
    }
}

std::string read(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { fail("cannot read " + path); return {}; }
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

// the literal first argument of each widget call: the label as shown (ImGui's "##id" / "###id" part left out)
std::vector<std::string> drawn_labels(const std::string& text) {
    static const char* const calls[] = {"check(", "combo(", "slider(", "hdr_slider(", "pip_percent(", "on_switch(", "ImGui::Checkbox(",
                                        "ImGui::Combo(", "ImGui::BeginCombo(", "ImGui::SliderFloat(", "ImGui::SliderInt(",
                                        "ImGui::SliderScalar(", "ImGui::InputInt(", "text_entry::field("};
    std::vector<std::string> out;
    for (const char* call : calls) {
        const std::string c = call;
        for (size_t at = text.find(c); at != std::string::npos; at = text.find(c, at + 1)) {
            if (at > 0) {
                const char before = text[at - 1];
                // a longer name (touch_question_check, BeginCombo for "combo(") or flow::check (layout only)
                if (std::isalnum((unsigned char)before) || before == '_') continue;
                if (c[0] != 'I' && c.rfind("text_entry", 0) != 0 && before == ':') continue;
            }
            size_t p = at + c.size();
            while (p < text.size() && text[p] == ' ') p++;
            if (p >= text.size() || text[p] != '"') continue;
            const size_t end = text.find('"', p + 1);
            if (end == std::string::npos) continue;
            std::string label = text.substr(p + 1, end - p - 1);
            if (size_t hash = label.find("##"); hash != std::string::npos) label.resize(hash);
            if (!label.empty()) out.push_back(label);
        }
    }
    return out;
}

// One copy of each help text: the rows' help() calls read it from the registry (help(s2::help_of("<id>"))), so a
// literal help("...") left in the rows is an option help missing from the registry. help_of names a row with .help
// (it also fails to compile otherwise). Calls that choose between texts at run time (help(a ? "..." : "...")) stay.
void check_help(const std::string& rows) {
    const std::set<std::string> status_lines = {"not offered by this driver"};  // a status, not an option's help
    size_t from_registry = 0;
    for (size_t at = rows.find("help("); at != std::string::npos; at = rows.find("help(", at + 1)) {
        if (at > 0 && (std::isalnum((unsigned char)rows[at - 1]) || rows[at - 1] == '_' || rows[at - 1] == ':')) continue;
        size_t p = at + 5;
        while (p < rows.size() && std::isspace((unsigned char)rows[p])) p++;
        if (rows.compare(p, 13, "s2::help_of(\"") == 0) {
            const size_t q = rows.find('"', p) + 1, e = rows.find('"', q);
            const std::string id = rows.substr(q, e - q);
            const Option* o = find(id);
            if (!o || !o->help) fail("help_of(\"" + id + "\"): no row with .help");
            from_registry++;
            continue;
        }
        if (rows[p] != '"') continue;
        const size_t e = rows.find('"', p + 1);
        const std::string text = rows.substr(p + 1, e - p - 1);
        if (!status_lines.count(text)) fail("a help text not in the registry: \"" + text.substr(0, 60) + "...\"");
    }
    // help_of outside help(): kSounds, the talk rows, the vertex diagnostics
    size_t uses = 0;
    for (size_t at = rows.find("help_of(\""); at != std::string::npos; at = rows.find("help_of(\"", at + 1)) {
        uses++;
        const size_t q = at + 9, e = rows.find('"', q);
        const Option* o = find(rows.substr(q, e - q));
        if (!o || !o->help) fail("help_of(\"" + rows.substr(q, e - q) + "\"): no row with .help");
    }
    size_t with_help = 0;
    for (const Option& o : kOptions) with_help += o.help != nullptr;
    std::printf("settings registry: %zu rows with help, %zu help() calls read it, %zu help_of uses\n", with_help, from_registry, uses);
    if (from_registry < 100) fail("too few help() calls read the registry: did the source layout change?");
}

bool numeric(const char* v) {
    if (!v || !*v) return false;
    char* end = nullptr;
    std::strtod(v, &end);
    return end != v && !*end;
}
// a value as its row's kind takes it
bool fits(const Option& o, const char* v) {
    switch (o.kind) {
    case Kind::Toggle: return v && (!strcmp(v, "0") || !strcmp(v, "1"));
    case Kind::Number: return numeric(v);
    case Kind::Choice: return v && *v;
    default: return false;  // an action or a binding table has no single value
    }
}
// .def and the presets: values of their rows' kinds; each preset value and each default has a setter in overlay.cpp
// (kRowValues: {"<id>", ...}; a built-in mod's switch, key mod.<id>.enabled, goes through mods::manager)
void check_values(const std::string& rows) {
    const size_t table = rows.find("const RowValue kRowValues[] = {");
    const size_t table_end = rows.find("\n};", table);
    if (table == std::string::npos || table_end == std::string::npos) { fail("overlay.cpp: kRowValues not found"); return; }
    const std::string values = rows.substr(table, table_end - table);
    auto has_setter = [&values](const Option& o) {
        const std::string k = o.key ? o.key : "";
        if (k.rfind("mod.", 0) == 0 && k.size() > 12 && k.compare(k.size() - 8, 8, ".enabled") == 0) return true;
        return values.find(std::string("(\"") + o.id + "\",") != std::string::npos ||
               values.find(std::string("{\"") + o.id + "\",") != std::string::npos;
    };
    size_t defs = 0, resettable = 0;
    std::vector<std::string> without;
    for (const Option& o : kOptions) {
        if (o.def) {
            defs++;
            if (!fits(o, o.def)) fail(std::string(o.id) + ": .def \"" + o.def + "\" does not fit its kind");
            resettable += has_setter(o);
        } else if (o.key && (o.kind == Kind::Toggle || o.kind == Kind::Number || o.kind == Kind::Choice) && o.store != Store::Session) {
            without.push_back(o.id);
        }
    }
    for (const Preset& p : kPresets) {
        if (!p.count) fail(std::string("preset ") + p.name + " is empty");
        std::set<std::string> ids;
        for (size_t i = 0; i < p.count; i++) {
            const PresetValue& v = p.values[i];
            const Option* o = find(v.id);
            if (!o) { fail(std::string("preset ") + p.name + ": unknown id " + v.id); continue; }
            if (!ids.insert(v.id).second) fail(std::string("preset ") + p.name + ": " + v.id + " twice");
            if (!fits(*o, v.value)) fail(std::string("preset ") + p.name + ": " + v.id + " = \"" + v.value + "\" does not fit its kind");
            if (o->flags & kOwnPage) fail(std::string("preset ") + p.name + ": " + v.id + " is drawn by its page (no setter)");
            if (!has_setter(*o)) fail(std::string("preset ") + p.name + ": " + v.id + " has no setter in kRowValues");
        }
    }
    // the presets set the same options outside the gameplay features (which only Original switches off), so the
    // result of one does not depend on the preset picked before it
    auto managed = [](const Preset& p) {
        std::set<std::string> ids;
        for (size_t i = 0; i < p.count; i++)
            if (std::string(p.values[i].id).rfind("game.", 0) != 0) ids.insert(p.values[i].id);
        return ids;
    };
    for (const Preset& p : kPresets)
        if (managed(p) != managed(kPresets[0])) fail(std::string("preset ") + p.name + " sets other options than " + kPresets[0].name);
    std::printf("settings registry: %zu defaults (%zu with a setter for Reset section), %zu saved options without one:\n ",
                defs, resettable, without.size());
    for (const std::string& id : without) std::printf(" %s", id.c_str());
    std::printf("\n");
}

void check_coverage(const std::string& dir) {
    std::set<std::string> labels;
    for (const Option& o : kOptions) labels.insert(o.label);
    // drawn with a literal label but not an option of the registry: per-mod-package switches (the Community area
    // is drawn from each package's manifest) and the decomp build's greyed variant of a registered label
    const std::set<std::string> not_options = {"Trust rebuilds (developer mode)", "Show advanced",
                                               "Invert left/right (Recompiled version only for now)"};
    std::string overlay = read(dir + "/overlay.cpp");
    // Settings 2.0 draws each row with its function: every row that is no part of another and not drawn by its page
    // has one in overlay.cpp's kRowDrawers ({"<id>", r_...})
    for (const Option& o : kOptions) {
        if (o.group || (o.flags & kOwnPage)) continue;
        if (overlay.find(std::string("{\"") + o.id + "\", r_") == std::string::npos) fail(std::string(o.id) + ": no row function in kRowDrawers");
    }
    // the rows and tabs only: from the rows (r_<id>) to quit_row (the window frame, perf overlay and input code after it)
    const size_t from = overlay.find("// ---- Settings rows:"), to = overlay.find("void quit_row(");
    if (from == std::string::npos || to == std::string::npos || to < from) fail("overlay.cpp: tab range not found");
    else overlay = overlay.substr(from, to - from);
    check_help(overlay);
    check_values(overlay);
    size_t found = 0, missing = 0;
    for (const auto& [name, text] : std::vector<std::pair<std::string, std::string>>{
             {"overlay.cpp", overlay},
             {"controls_options.h", read(dir + "/controls_options.h")},
             {"gyro_popup.h", read(dir + "/gyro_popup.h")},
             {"mods_tab.h", read(dir + "/mods_tab.h")}}) {
        for (const std::string& l : drawn_labels(text)) {
            found++;
            if (labels.count(l) || not_options.count(l)) continue;
            missing++;
            fail(name + ": \"" + l + "\" has no registry row");
        }
    }
    std::printf("settings registry: %zu options, %zu drawn labels checked, %zu without a row\n", kOptionCount, found, missing);
    if (found < 100) fail("too few labels found: did the source layout change?");
}
}  // namespace

int main(int argc, char** argv) {
    check_table();
    if (argc > 1) check_coverage(argv[1]);
    else std::printf("settings registry: no source folder given, label coverage not checked\n");
    size_t per_page[size_t(Page::Count)] = {};
    for (const Option& o : kOptions) per_page[size_t(o.page)]++;
    for (size_t p = 0; p < size_t(Page::Count); p++) std::printf("  %-12s %zu\n", kPageNames[p], per_page[p]);
    if (g_failures) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("settings registry: OK\n");
    return 0;
}
