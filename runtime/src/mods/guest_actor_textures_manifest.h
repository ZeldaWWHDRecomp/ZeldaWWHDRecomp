// SPDX-License-Identifier: MPL-2.0
// A guest (code) mod's "actor_textures" manifest section (docs/mod-sdk-v3.md "Textures on native actors a
// code mod spawns"): PNGs the mod ships, each for one audited native actor ("target"), that the mod later binds
// to single live instances with wwhd_actor_texture_bind. Pure code (packages.cpp checks it when the package is
// read, guest_mods.cpp declares the textures at start-up); unit-tested in runtime/tools/guest_actor_textures_test.cpp.
#pragma once
#include <algorithm>
#include <string>
#include <vector>

#include "mod_json.h"

namespace guest_actor_textures {

inline constexpr unsigned kMaxPerPackage = 4;  // the session holds 8 texture definitions, shared with owned props
inline constexpr size_t kMaxId = 32;

struct ManifestTexture {
    std::string id;      // the mod's own name for it (what the guest passes to wwhd_actor_texture_bind)
    std::string png;     // relative path inside textures/ or assets/ of the package
    std::string target;  // the native actor it is drawn on: "Obj_Magmarock"
    unsigned sampler = 0;  // "sampler": "_a0" (default: the base colour) or "_a1" (the second texture)
};

// the native actors a texture can be declared for (each has its own audited material mapping)
inline bool target_supported(const std::string& target) { return target == "Obj_Magmarock"; }

inline bool texture_id_ok(const std::string& id) {
    if (id.empty() || id.size() > kMaxId || id.front() == '-' || id.back() == '-') return false;
    for (unsigned char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}

inline bool texture_path_ok(const std::string& path) {
    if (path.size() < 5 || path.size() > 200 || path.compare(path.size() - 4, 4, ".png") != 0) return false;
    if (path.rfind("textures/", 0) != 0 && path.rfind("assets/", 0) != 0) return false;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = std::min(path.find('/', start), path.size());
        const std::string part = path.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        start = end + 1;
    }
    for (unsigned char c : path)
        if (c < 0x20 || c == '\\' || c == ':' || c >= 0x7F) return false;
    return true;
}

// The section is optional; present, it is an array of 1..4 objects with id, png, target and an optional sampler.
inline bool parse(const mods::json::Value& manifest, std::vector<ManifestTexture>& out, std::string& why) {
    using mods::json::Value;
    out.clear();
    why.clear();
    const Value& list = manifest.get("actor_textures");
    if (list.type == Value::Null) return true;
    auto fail = [&](const std::string& reason) { out.clear(); why = reason; return false; };
    if (list.type != Value::Array || list.array.empty()) return fail("\"actor_textures\" is a non-empty list");
    if (list.array.size() > kMaxPerPackage) return fail("at most 4 actor textures per package");
    for (const Value& entry : list.array) {
        if (entry.type != Value::Object) return fail("an actor texture is an object");
        for (const auto& [key, value] : entry.object)
            if (key != "id" && key != "png" && key != "target" && key != "sampler") return fail("actor texture: unknown field \"" + key + "\"");
        ManifestTexture t{entry.get("id").string(), entry.get("png").string(), entry.get("target").string()};
        if (!texture_id_ok(t.id)) return fail("actor texture id: 1-32 lowercase letters, digits or '-'");
        if (!texture_path_ok(t.png)) return fail("actor texture " + t.id + ": png is a relative .png path inside textures/ or assets/");
        if (!target_supported(t.target)) return fail("actor texture " + t.id + ": unsupported target \"" + t.target + "\" (supported: Obj_Magmarock)");
        const Value& sampler = entry.get("sampler");
        if (sampler.type != Value::Null) {
            if (sampler.type != Value::String || (sampler.text != "_a0" && sampler.text != "_a1")) return fail("actor texture " + t.id + ": sampler is \"_a0\" or \"_a1\"");
            t.sampler = sampler.text == "_a1" ? 1 : 0;
        }
        for (const auto& old : out)
            if (old.id == t.id) return fail("duplicate actor texture id " + t.id);
        out.push_back(std::move(t));
    }
    return true;
}

}  // namespace guest_actor_textures
