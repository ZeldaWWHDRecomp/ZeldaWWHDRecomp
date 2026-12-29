// SPDX-License-Identifier: MPL-2.0
// A randomized game whose files are gone (deleted by hand, in Explorer or the Finder) while its build is still the one
// the game starts (tools/installer/randomizer_seeds.py: a seed's changed files in <install>/randomizer/seeds/<id>/out,
// its game code in code-builds, chosen by code-mods-active.json). The normal game plays instead:
//   - before the game starts (mods::code::startup, in the installed executable): the selected build is a seed's
//     whose files are gone -> the normal game's build when it is ready, else the installed executable itself;
//   - in a seed's build (main.cpp): its files are missing -> the player can switch to the normal game.
// Saves are not touched: a randomized game's are its own (randomizer-<RPX SHA-256>), the normal game's stay where
// they are.
#pragma once
#include "code_mods_io.h"
#include "mod_json.h"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>

namespace randomizer_fallback {
namespace fs = std::filesystem;
namespace json = mods::json;

constexpr const char* kRandomizerTitle = "0005000010143599";  // randomizer_compat.TITLE_ID
// set by the installed executable for the build it starts: the seed whose files were gone (the game says so once)
constexpr const char* kNoticeEnv = "WWHD_RANDOMIZER_FALLBACK";

inline bool seed_id(const std::string& id) {
    return id.size() == 16 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}
// a seed's files are there (randomizer_seeds.py listing "files": out/code/cking.rpx)
inline bool seed_files(const fs::path& install, const std::string& id) {
    std::error_code ec;
    return seed_id(id) && fs::is_regular_file(install / "randomizer" / "seeds" / id / "out" / "code" / "cking.rpx", ec);
}
inline const char* kind(bool hooks) { return hooks ? "hooks" : "plain"; }
// a build in code-builds is complete (code_mods.py cache_name: its folder is the first 16 hex digits)
inline bool build_ready(const fs::path& install, const std::string& fingerprint) {
    if (fingerprint.size() < 16) return false;
    const auto ready = mods::code::poll_build_json(install / "code-builds" / fingerprint.substr(0, 16) / "ready.json");
    return ready && ready->get("fingerprint").string() == fingerprint;
}
// the normal game's build with that code-mod support, as setup noted it (seeds.json vanilla_builds); "" none ready
inline std::string normal_build(const json::Value& registry, const fs::path& install, bool hooks) {
    const std::string fp = registry.get("vanilla_builds").get(kind(hooks)).string();
    return build_ready(install, fp) ? fp : std::string();
}

struct Missing {
    std::string seed;          // its id
    std::string normal_build;  // the normal game's ready build with the same code-mod support ("" none)
    bool hooks = false;        // the selected build's code-mod support
};

// The build code-mods-active.json selects is a randomized game's whose files are gone; nothing for any other build
// (the normal game's, a seed with its files, a build setup's seed list does not know).
inline std::optional<Missing> missing_selected(const fs::path& install) {
    const auto active = mods::code::poll_build_json(install / "code-mods-active.json");
    if (!active || active->get("state").string() != "ready") return std::nullopt;
    const std::string fp = active->get("fingerprint").string();
    const auto registry = mods::code::poll_build_json(install / "randomizer" / "seeds.json");
    if (fp.empty() || !registry) return std::nullopt;
    for (const auto& s : registry->get("seeds").array) {
        bool selected = false;
        for (const auto& [k, b] : s.get("builds").object) selected = selected || b.string() == fp;
        const std::string id = s.get("id").string();
        if (!selected || !seed_id(id)) continue;
        if (seed_files(install, id)) return std::nullopt;
        Missing m;
        m.seed = id, m.hooks = active->get("hooks").boolean;
        m.normal_build = normal_build(*registry, install, m.hooks);
        return m;
    }
    return std::nullopt;
}

inline bool write_atomic(const fs::path& path, const std::string& text, std::string& why) {
    const fs::path tmp = path.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << text;
        if (!f) return why = "cannot write " + tmp.string(), false;
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) return why = "cannot write " + path.string() + ": " + ec.message(), false;
    return true;
}

// The next start plays that build: the selection setup writes (code_mods.py rebuild), atomically. The game's
// Settings > Randomizer uses it too.
inline bool select_build(const fs::path& install, const std::string& fingerprint, std::string& why) {
    if (fingerprint.size() < 16) return why = "that build is incomplete; prepare it again in setup", false;
    const fs::path cache = install / "code-builds" / fingerprint.substr(0, 16);
    const auto ready = mods::code::poll_build_json(cache / "ready.json");
    if (!ready || ready->get("fingerprint").string() != fingerprint)
        return why = "that build is incomplete; prepare it again in setup", false;
    const bool hooks = ready->get("hooks").boolean;
    fs::path exe;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(cache / "bin", ec))
        if (e.path().filename().string().rfind("wwhd", 0) == 0) exe = e.path();
    if (exe.empty()) return why = "that build has no game executable", false;
    const char* user = std::getenv("WWHD_USER_DIR");
    const std::string text = "{\"state\": \"ready\", \"hooks\": " + std::string(hooks ? "true" : "false") +
                             ", \"fingerprint\": " + json::quote(fingerprint) + ", \"exe\": " +
                             json::quote(fs::absolute(exe, ec).string()) + ", \"user_dir\": " + json::quote(user ? user : "") +
                             "}\n";
    return write_atomic(install / "code-mods-active.json", text, why);
}

// seeds.json "playing" (what setup's Randomizer page and the decomp version read): the normal game. Nothing when the
// seed list is not there or names the normal game already.
inline bool registry_plays_normal(const fs::path& install, std::string& why) {
    const fs::path path = install / "randomizer" / "seeds.json";
    auto registry = mods::code::poll_build_json(path);
    if (!registry || registry->type != json::Value::Object) return true;
    const std::string playing = registry->get("playing").string("vanilla");
    if (playing.empty() || playing == "vanilla") return true;
    (*registry)["playing"] = "vanilla";
    return write_atomic(path, json::dump(*registry), why);
}

// The normal game is the one the next start plays: its build when it is ready (normal_build), else no build selected
// (the installed executable plays, as after an install without a cached build); seeds.json says so too.
inline bool switch_to_normal(const fs::path& install, const std::string& normal, std::string& why) {
    if (!normal.empty()) {
        if (!select_build(install, normal, why)) return false;
    } else {
        std::error_code ec;
        fs::remove(install / "code-mods-active.json", ec);
        if (ec) return why = "cannot remove " + (install / "code-mods-active.json").string() + ": " + ec.message(), false;
    }
    return registry_plays_normal(install, why);
}

// the game folder is a randomized game itself (a seed installed as a whole output folder): its meta/meta.xml title
inline bool randomized_game_folder(const fs::path& game_dir) {
    std::ifstream f(game_dir / "meta" / "meta.xml", std::ios::binary);
    if (!f) return false;
    std::ostringstream s;
    s << f.rdbuf();
    const std::string text = s.str();
    const auto tag = text.find("<title_id");
    if (tag == std::string::npos) return false;
    const auto open = text.find('>', tag);
    if (open == std::string::npos) return false;
    std::string id;
    for (size_t i = open + 1; i < text.size() && text[i] != '<'; i++)
        if (!std::isspace((unsigned char)text[i])) id += char(std::tolower((unsigned char)text[i]));
    return id == kRandomizerTitle;
}

// What a randomized game's build finds at start (main.cpp): its files match its game code; its files are not there (no
// seed folder, and the game folder is the normal game: they were deleted); or other files are (a different seed made
// in their place, or a different output folder installed as the game).
enum class SeedFiles { Ok, Missing, Mismatch };
inline SeedFiles seed_files_state(bool matches, bool overlay_found, bool game_folder_randomized) {
    if (matches) return SeedFiles::Ok;
    if (!overlay_found && !game_folder_randomized) return SeedFiles::Missing;
    return SeedFiles::Mismatch;
}
}  // namespace randomizer_fallback
