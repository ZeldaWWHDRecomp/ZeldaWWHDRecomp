// SPDX-License-Identifier: MPL-2.0
// The randomizer.active and randomizer.permalink settings a guest mod reads (docs/mod-sdk-v2.md "Port settings").
#pragma once
#include "mod_json.h"
#include "../randomizer_identity.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace guestmods::randomizer_info {
// The permalink of the seed `seed_id` (the first 16 hex digits of its RPX SHA-256) in the text of
// randomizer/seeds.json. "" for a seed with none (one imported from the official randomizer), an unknown id or
// text that is no registry.
inline std::string permalink_in(const std::string& registry_text, const std::string& seed_id) {
    if (seed_id.empty()) return {};
    try {
        const mods::json::Value registry = mods::json::parse(registry_text);
        for (const auto& seed : registry.get("seeds").array)
            if (seed.get("id").string() == seed_id) return seed.get("permalink").string();
    } catch (const std::exception&) {
    }
    return {};
}
// The permalink of seed `seed_id` in the install's registry (<install>/randomizer/seeds.json): "" when there is none.
inline std::string permalink_from(const std::filesystem::path& install, const std::string& seed_id) {
    if (install.empty() || seed_id.empty()) return {};
    std::ifstream file(install / "randomizer" / "seeds.json", std::ios::binary);
    if (!file) return {};
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return permalink_in(text, seed_id);
}
// The install folder: WWHD_INSTALL_DIR, which mods::code::startup sets at launch (the folder with setup's
// install.json, also for the decomp version and a portable release); the code-mod and randomizer switches read
// seeds.json from the same folder. Empty when unknown.
inline std::filesystem::path install_folder() {
    const char* dir = std::getenv("WWHD_INSTALL_DIR");
    return dir && *dir ? std::filesystem::path(dir) : std::filesystem::path();
}
// The permalink of the game being played: "" for the game as it is or a seed without one. A game is one run (a
// different game is a restart), so it is read once.
inline const std::string& permalink() {
    static const std::string value = [] {
        if (!randomizer::compiled_seed() || !randomizer::valid_identity()) return std::string();
        return permalink_from(install_folder(), std::string(g_guest_build_rpx_sha256).substr(0, 16));
    }();
    return value;
}
}  // namespace guestmods::randomizer_info
