// Two copies of the game on one computer (mods/coop_local.cpp, docs/online-coop.md): where their windows go, what the
// second copy is started with and what its folder starts from. No game, window system or process here
// (runtime/tools/local_coop_test.cpp).
#pragma once
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace local_coop {

// ---------------------------------------------------------------- windows
enum Layout : int { kSideBySide = 0, kTopBottom = 1, kScreens = 2 };
struct Rect { int x = 0, y = 0, w = 0, h = 0; };

// the half (or, one per screen, the whole screen) of player `slot` (0 or 1); screens: every screen's area in one
// coordinate system with y growing downwards; screen: the one player 1's window was on
inline Rect place(int layout, int slot, int screen, const std::vector<Rect>& screens) {
    if (screens.empty()) return {};
    const int n = (int)screens.size(), at = screen >= 0 && screen < n ? screen : 0;
    Rect r = screens[layout == kScreens ? (at + slot) % n : at];
    if (layout == kSideBySide) {
        const int half = r.w / 2;
        if (slot) r.x += half, r.w -= half;
        else r.w = half;
    } else if (layout == kTopBottom) {
        const int half = r.h / 2;
        if (slot) r.y += half, r.h -= half;
        else r.h = half;
    }
    return r;
}
// WWHD_LOCAL_PLACE=<layout>:<slot>:<screen>
inline std::string encode_place(int layout, int slot, int screen) {
    return std::to_string(layout) + ":" + std::to_string(slot) + ":" + std::to_string(screen);
}
inline bool parse_place(const char* s, int& layout, int& slot, int& screen) {
    return s && std::sscanf(s, "%d:%d:%d", &layout, &slot, &screen) == 3 && layout >= kSideBySide && layout <= kScreens &&
           (slot == 0 || slot == 1) && screen >= 0;
}

// ---------------------------------------------------------------- the second copy's start
// its arguments: player 1's, without what names player 1's folders or one-off runs, plus its own folders
inline std::vector<std::string> child_args(const std::vector<std::string>& args, const std::string& user_dir,
                                           const std::string& save_dir) {
    static const char* const with_value[] = {"--save", "--user-dir", "--shader-prebuild-root", "--shader-prebuild-result",
                                             "--shader-prebuild-library"};
    static const char* const alone[] = {"--fullscreen", "--windowed", "--warm-shaders", "--mcp"};
    std::vector<std::string> out;
    for (size_t i = 0; i < args.size(); i++) {
        bool skip = false;
        for (const char* a : with_value)
            if (args[i] == a) skip = true, i++;
        for (const char* a : alone)
            if (args[i] == a) skip = true;
        if (!skip) out.push_back(args[i]);
    }
    out.insert(out.end(), {"--user-dir", user_dir, "--save", save_dir});
    return out;
}

using Vars = std::vector<std::pair<std::string, std::string>>;
// player 1's environment variables that must not reach player 2: its folders and files (some set by the program itself,
// e.g. apply_portable_mode and the prepared shader caches), its co-op session and its controller
inline bool inherited_by_child(const std::string& name) {
    static const char* const exact[] = {
        "WWHD_USER_DIR", "WWHD_STATE_DIR", "WWHD_SETTINGS", "WWHD_SETTINGS2", "WWHD_DISPLAY_SETTINGS", "WWHD_CONTROLS",
        "WWHD_LOG_FILE", "WWHD_STDOUT_FILE", "WWHD_ACHIEVEMENTS_FILE", "WWHD_SCREENSHOT_DIR", "WWHD_CAPTURE_PATH",
        "WWHD_PRESENT_CAPTURE_PATH", "WWHD_MOD_MANAGER_DIR", "WWHD_SHADER_CACHE", "WWHD_VK_SHADER_CACHE",
        "WWHD_VK_PIPELINE_CACHE_DIR", "WWHD_HEADSTART", "WWHD_MODS_TRACE", "WWHD_CONTROLLER", "WWHD_FULLSCREEN", "WWHD_TEST_LOCAL_COOP"};
    for (const char* e : exact)
        if (name == e) return false;
    return name.rfind("WWHD_COOP", 0) != 0 && name.rfind("WWHD_LOCAL_", 0) != 0;
}
// the environment of player 2: `parent` filtered, then `set` over it
inline Vars child_env(const Vars& parent, const Vars& set) {
    Vars out;
    for (const auto& v : parent)
        if (inherited_by_child(v.first) &&
            std::none_of(set.begin(), set.end(), [&](const auto& s) { return s.first == v.first; }))
            out.push_back(v);
    out.insert(out.end(), set.begin(), set.end());
    return out;
}

// ---------------------------------------------------------------- the second player's folder
struct Seed {
    std::filesystem::path from;  // player 1's file or folder (may not exist)
    std::string to;              // where in player 2's folder
};
// Makes player 2's folder from copies of player 1's, on the first use only: once `dir` exists nothing is copied again, so
// its save and settings are kept. Copies only, links followed: nothing in `dir` leads back to player 1's files. Built
// beside it and renamed, so a copy cut short is not taken for a finished folder.
inline bool seed_folder(const std::filesystem::path& dir, const std::vector<Seed>& seeds, std::string& why) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (fs::exists(dir, ec)) return true;
    const fs::path staged = dir.string() + ".new";
    fs::remove_all(staged, ec);  // (our own, left by a copy cut short)
    fs::create_directories(staged, ec);
    if (ec) { why = "cannot create " + staged.string() + ": " + ec.message(); return false; }
    for (const Seed& s : seeds) {
        if (s.from.empty() || !fs::exists(s.from, ec)) continue;
        const fs::path to = staged / s.to;
        fs::create_directories(to.parent_path(), ec);
        fs::copy(s.from, to, fs::copy_options::recursive, ec);
        if (ec) { why = "cannot copy " + s.from.string() + ": " + ec.message(); return false; }
    }
    fs::rename(staged, dir, ec);
    if (ec) { why = "cannot create " + dir.string() + ": " + ec.message(); return false; }
    return true;
}

}  // namespace local_coop
