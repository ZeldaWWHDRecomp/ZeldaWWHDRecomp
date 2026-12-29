#pragma once
// A "game_clips" model's source (story_world_manifest.h, tools/story_mods/game_clips.py): a GLB 2.0 of animations
// only, on joints named as the game character's. It carries no mesh, skin or picture of its own; the model is the
// player's game's. Checked when the package is read; the joints are checked against the model when it is prepared
// (game_clips.py refuses a clip on a joint the model doesn't have).
#include "mod_json.h"
#include <vector>

#include <cstdint>
#include <cstring>
#include <set>
#include <span>
#include <string>

namespace game_clips_source {
inline constexpr size_t kMaxClips = 64;
inline bool check(std::span<const uint8_t> b, std::string& why, std::vector<std::string>* clip_names = nullptr) {
    auto fail = [&](const char* s) { why = s; return false; };
    auto le32 = [&](size_t o) { uint32_t v; std::memcpy(&v, b.data() + o, 4); return v; };
    if (b.size() < 20 || std::memcmp(b.data(), "glTF", 4) || le32(4) != 2 || le32(8) != b.size()) return fail("the clips file is not a GLB 2.0");
    const uint32_t length = le32(12);
    if (le32(16) != 0x4E4F534A || length > b.size() - 20) return fail("the clips file has no JSON");
    mods::json::Value doc;
    try { doc = mods::json::parse(std::string(reinterpret_cast<const char*>(b.data() + 20), length)); } catch (...) { return fail("the clips file's JSON can't be read"); }
    using V = mods::json::Value;
    for (const char* key : {"meshes", "skins", "images", "textures", "materials"})
        if (doc.get(key).type == V::Array && !doc.get(key).array.empty()) return fail("the clips file holds only animations (the model is the game's): no meshes, skins or pictures");
    const auto& animations = doc.get("animations");
    if (animations.type != V::Array || animations.array.empty() || animations.array.size() > kMaxClips) return fail("the clips file needs 1 to 64 animations");
    std::set<std::string> names;
    for (const auto& a : animations.array) {
        const std::string name = a.get("name").string();
        bool ok = !name.empty() && name.size() <= 32;
        for (char c : name) ok &= (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
        if (!ok || !names.insert(name).second) return fail("each clip needs a unique name of up to 32 a-z, 0-9, _ . -");
        if (clip_names) clip_names->push_back(name);
    }
    return true;
}
}  // namespace game_clips_source
