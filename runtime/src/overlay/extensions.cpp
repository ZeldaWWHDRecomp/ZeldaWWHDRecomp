// Platform extensions of the settings overlay (see extensions.h): the registry. Filled on the main
// thread at start-up, sealed by the overlay's first frame or the first controller shortcut poll, read
// only afterwards.
#include "extensions.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <cstring>
#include <set>

namespace overlay::ext {
namespace {

std::atomic<bool> g_sealed{false};
std::vector<ShownTab> g_tabs;  // the built-in tabs and the added ones, in order (hidden ones left out at seal())
std::vector<ShownTab> g_page_tabs;  // Settings 2.0: the pages and the added tabs, in order
bool g_tabs_made = false;
std::atomic<bool> g_pages{false};
std::function<bool(int page)> g_page_filter;  // Settings 2.0: false hides a page that has nothing here
std::set<std::string> g_hidden;
Features g_features;
FontLoader g_font_loader;
std::vector<Shortcut> g_shortcuts;
ReleaseGate g_taken;  // the inputs a shortcut took, until each one is released
TextInput g_text_input;
std::vector<FrameLayer> g_frame_layers;
InputLayer g_input_layer;

bool too_late(const char* what) {
    if (!g_sealed.load(std::memory_order_acquire)) return false;
    fprintf(stderr, "[overlay] extension registered too late (%s): register at start-up, before the overlay runs\n", what);
    return true;
}

void make_tabs() {
    if (g_tabs_made) return;
    g_tabs_made = true;
    for (int i = 0; i < kBuiltinCount; i++) {
        ShownTab t;
        t.id = kBuiltinTabs[i].id;
        t.name = kBuiltinTabs[i].name;
        t.builtin = i;
        g_tabs.push_back(std::move(t));
    }
    for (int i = 0; i < kPageCount; i++) {
        ShownTab t;
        t.id = kPageTabs[i].id;
        t.name = kPageTabs[i].name;
        t.page = i;
        t.shown = [i] { return !g_page_filter || g_page_filter(i); };
        // the Mods page is the Mods tab (L / R step through its areas first, as there)
        if (!strcmp(kPageTabs[i].id, "mods"))
            for (int b = 0; b < kBuiltinCount; b++)
                if (!strcmp(kBuiltinTabs[b].id, "mods")) t.builtin = b;
        g_page_tabs.push_back(std::move(t));
    }
}

int find_in(const std::vector<ShownTab>& list, const std::string& id) {
    for (size_t i = 0; i < list.size(); i++)
        if (list[i].id == id) return int(i);
    return -1;
}
int find(const std::string& id) { return find_in(g_tabs, id); }
std::vector<ShownTab>& current() { return g_pages.load(std::memory_order_relaxed) ? g_page_tabs : g_tabs; }

}  // namespace

const char* page_of(const char* old_id) {
    if (!old_id) return nullptr;
    static const char* const map[][2] = {{"saves", "game"},  {"graphics", "picture"}, {"display", "picture"}, {"audio", "sound"},
                                         {"mods", "mods"},   {"controls", "controls"}, {"shortcuts", "controls"},
                                         {"about", "help"}};
    for (const auto& m : map)
        if (!strcmp(m[0], old_id)) return m[1];
    for (const BuiltinTab& p : kPageTabs)
        if (!strcmp(p.id, old_id)) return p.id;
    return nullptr;
}

namespace {
// the page tab a hidden built-in tab takes with it (only where the whole page was that tab)
bool hides_page(const std::string& old_id, const std::string& page_id) {
    return old_id == page_id || (old_id == "about" && page_id == "help");
}

}  // namespace

void add_tab(Tab tab, const char* before_id) {
    if (too_late("add_tab")) return;
    make_tabs();
    if (tab.id.empty() || find(tab.id) >= 0) {
        fprintf(stderr, "[overlay] add_tab: the tab id \"%s\" is empty or taken; not added\n", tab.id.c_str());
        return;
    }
    int at = before_id ? find(before_id) : -1;
    if (at < 0) at = find("about");
    if (at < 0) at = int(g_tabs.size());
    // the same tab among Settings 2.0's pages: before the page of before_id (or before the added tab of that id)
    int page_at = before_id ? find_in(g_page_tabs, before_id) : -1;
    if (page_at < 0 && before_id && page_of(before_id)) page_at = find_in(g_page_tabs, page_of(before_id));
    if (page_at < 0) page_at = find_in(g_page_tabs, "help");
    if (page_at < 0) page_at = int(g_page_tabs.size());
    ShownTab t;
    t.id = std::move(tab.id);
    t.name = std::move(tab.name);
    t.draw = std::move(tab.draw);
    t.shoulder = std::move(tab.shoulder);
    t.shown = std::move(tab.shown);
    g_page_tabs.insert(g_page_tabs.begin() + page_at, t);
    g_tabs.insert(g_tabs.begin() + at, std::move(t));
}

void hide_tab(const char* id) {
    if (too_late("hide_tab") || !id) return;
    g_hidden.insert(id);
}

void set_features(const Features& features) {
    if (too_late("set_features")) return;
    g_features = features;
}
const Features& features() { return g_features; }

void set_font_loader(FontLoader load) {
    if (too_late("set_font_loader")) return;
    g_font_loader = std::move(load);
}

void add_shortcut(Shortcut poll) {
    if (too_late("add_shortcut") || !poll) return;
    g_shortcuts.push_back(std::move(poll));
}

void set_text_input(TextInput begin) {
    if (too_late("set_text_input")) return;
    g_text_input = std::move(begin);
}

void add_frame_layer(FrameLayer layer) {
    if (too_late("add_frame_layer") || !layer.wanted || !layer.draw) return;
    g_frame_layers.push_back(std::move(layer));
}

void set_input_layer(InputLayer layer) {
    if (too_late("set_input_layer")) return;
    g_input_layer = std::move(layer);
}

void seal() {
    if (g_sealed.load(std::memory_order_acquire)) return;
    // The render thread's first frame and the input thread's first shortcut poll may both get here
    // first: one of them finishes the registry under the lock, the other then sees it sealed.
    static std::mutex mu;
    std::lock_guard<std::mutex> lock(mu);
    if (g_sealed.load(std::memory_order_relaxed)) return;
    make_tabs();
    g_tabs.erase(std::remove_if(g_tabs.begin(), g_tabs.end(), [](const ShownTab& t) { return g_hidden.count(t.id) != 0; }),
                 g_tabs.end());
    g_page_tabs.erase(std::remove_if(g_page_tabs.begin(), g_page_tabs.end(),
                                     [](const ShownTab& t) {
                                         if (g_hidden.count(t.id) && t.page < 0) return true;  // an added tab
                                         for (const std::string& h : g_hidden)
                                             if (t.page >= 0 && hides_page(h, t.id)) return true;
                                         return false;
                                     }),
                      g_page_tabs.end());
    g_sealed.store(true, std::memory_order_release);
}
bool sealed() { return g_sealed.load(std::memory_order_acquire); }

void set_pages(bool on) { g_pages.store(on, std::memory_order_relaxed); }
void set_page_filter(std::function<bool(int page)> shown) { g_page_filter = std::move(shown); }
bool pages() { return g_pages.load(std::memory_order_relaxed); }
bool tab_hidden(const char* id) {
    seal();
    return id && g_hidden.count(id) != 0;
}

const std::vector<ShownTab>& tabs() {
    seal();
    return current();
}
int tab_index(const std::string& id) {
    seal();
    const int at = find_in(current(), id);
    if (at >= 0 || !pages()) return at;
    const char* page = page_of(id.c_str());  // an old tab id: its page
    return page ? find_in(current(), page) : -1;
}
int builtin_tab(int index) {
    seal();
    const auto& list = current();
    return index >= 0 && index < int(list.size()) ? list[index].builtin : -1;
}
int page_tab(int index) {
    seal();
    const auto& list = current();
    return index >= 0 && index < int(list.size()) ? list[index].page : -1;
}
int next_tab(int index, int direction) {
    seal();
    const auto& list = current();
    const int n = int(list.size());
    if (n == 0) return -1;
    int next = index;
    for (int k = 0; k < n; k++) {
        next = ((next + direction) % n + n) % n;
        if (list[next].visible()) return next;
    }
    return index;
}
int shoulder(int index, int direction, const std::function<bool(int builtin, int direction)>& builtin_shoulder) {
    seal();
    const auto& list = current();
    if (index < 0 || index >= int(list.size())) return -1;
    const ShownTab& t = list[index];
    // (a Settings 2.0 page has no areas of its own, L / R move between the pages; Mods keeps its areas: builtin)
    const bool inside = t.page >= 0 && t.builtin < 0 ? false : t.builtin >= 0 ? builtin_shoulder && builtin_shoulder(t.builtin, direction)
                                       : t.shoulder && t.shoulder(direction);
    return inside ? -1 : next_tab(index, direction);
}
const FontLoader& font_loader() { seal(); return g_font_loader; }
const std::vector<Shortcut>& shortcuts() { seal(); return g_shortcuts; }
bool poll_shortcuts(PadValues& pad, bool menu_open) {
    bool took = false;
    for (const Shortcut& poll : shortcuts())
        if (poll(pad, menu_open)) {
            took = true;
            break;
        }
    g_taken.filter(pad.data(), took);
    return took;
}
const TextInput& text_input() { seal(); return g_text_input; }
const std::vector<FrameLayer>& frame_layers() { seal(); return g_frame_layers; }
const InputLayer& input_layer() { seal(); return g_input_layer; }

void reset_for_test() {
    g_sealed = false;
    g_tabs.clear();
    g_page_tabs.clear();
    g_pages = false;
    g_page_filter = nullptr;
    g_tabs_made = false;
    g_hidden.clear();
    g_features = Features{};
    g_font_loader = nullptr;
    g_shortcuts.clear();
    g_taken = ReleaseGate{};
    g_text_input = nullptr;
    g_frame_layers.clear();
    g_input_layer = InputLayer{};
}

}  // namespace overlay::ext
