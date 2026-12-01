// SPDX-License-Identifier: MPL-2.0
// A mod's "actor_textures" manifest section (docs/mod-sdk-v3.md "Textures on native actors a code mod spawns" and
// "Textures on the moving pieces and gates of mod stages"): PNGs the mod ships, each for one audited native actor
// ("target"). Obj_Magmarock textures (code mods only) are bound by the mod to single live instances with
// wwhd_actor_texture_bind; the mod-stage pieces' textures (guest_actor_texture_targets.h, code or content mods) are
// bound by the port to every instance created in their mod stages ("stage"). Pure code (packages.cpp checks it when
// the package is read, guest_mods.cpp declares the textures at start-up); unit-tested in
// runtime/tools/guest_actor_textures_test.cpp.
#pragma once
#include <algorithm>
#include <string>
#include <vector>

#include "guest_actor_texture_targets.h"
#include "mod_json.h"

namespace guest_actor_textures {

inline constexpr unsigned kMaxPerPackage = 8;  // the session holds 8 texture definitions, shared with owned props
inline constexpr size_t kMaxId = 32;
inline constexpr const char* kMagmarock = "Obj_Magmarock";

struct ManifestTexture {
    std::string id;      // the mod's own name for it (what the guest passes to wwhd_actor_texture_bind)
    std::string png;     // relative path inside textures/ or assets/ of the package
    std::string target;  // the native actor it is drawn on: "Obj_Magmarock" or a mod-stage piece's actor name (an alias resolved)
    unsigned sampler = 0;  // Obj_Magmarock: "sampler": "_a0" (default: the base colour) or "_a1" (the second texture)
    std::string texture;   // a mod-stage piece: the game texture the picture replaces ("texture", default the piece's first)
    // a mod-stage piece: where the port binds it: scope_mod "*" any mod stage; else that package's stage scope_id, or
    // every stage of that package when scope_id is empty
    std::string scope_mod, scope_id;
};

// the native actors a texture can be declared for (each has its own audited material mapping)
inline bool target_supported(const std::string& target) { return target == kMagmarock || target_named(target) != nullptr; }
inline bool automatic(const std::string& target) { return target != kMagmarock && target_named(target) != nullptr; }
inline std::string supported_targets() {
    std::string out = kMagmarock;
    for (const auto& t : kTargets) {
        out += std::string(", ") + t.name;
        if (t.kinds[0] && (&t == &kTargets[0] || std::strcmp(t.kinds[0], (&t)[-1].kinds[0]) != 0)) out += std::string(" (") + t.kinds[0] + ")";
    }
    return out;
}
// a package or stage id in a "stage" scope: 1-64 lowercase letters, digits, '-', '_' or '.'
inline bool scope_part_ok(const std::string& s) {
    if (s.empty() || s.size() > 64) return false;
    for (unsigned char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return false;
    return true;
}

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

// The section is optional; present, it is an array of 1..8 objects with id, png, target and, for Obj_Magmarock, an
// optional sampler; for a mod-stage piece an optional texture and stage. `mod` is the package's id (the default scope).
inline bool parse(const mods::json::Value& manifest, std::vector<ManifestTexture>& out, std::string& why, const std::string& mod = {}) {
    using mods::json::Value;
    out.clear();
    why.clear();
    const Value& list = manifest.get("actor_textures");
    if (list.type == Value::Null) return true;
    auto fail = [&](const std::string& reason) { out.clear(); why = reason; return false; };
    if (list.type != Value::Array || list.array.empty()) return fail("\"actor_textures\" is a non-empty list");
    if (list.array.size() > kMaxPerPackage) return fail("at most 8 actor textures per package");
    // the package's own stage ids (a "stage" without a package, and the default scope)
    std::vector<std::string> own_stages;
    if (manifest.get("stages").type == Value::Array)
        for (const Value& st : manifest.get("stages").array) if (st.type == Value::Object && st.get("id").type == Value::String) own_stages.push_back(st.get("id").text);
    for (const Value& entry : list.array) {
        if (entry.type != Value::Object) return fail("an actor texture is an object");
        for (const auto& [key, value] : entry.object)
            if (key != "id" && key != "png" && key != "target" && key != "sampler" && key != "texture" && key != "stage") return fail("actor texture: unknown field \"" + key + "\"");
        ManifestTexture t{entry.get("id").string(), entry.get("png").string(), entry.get("target").string()};
        if (!texture_id_ok(t.id)) return fail("actor texture id: 1-32 lowercase letters, digits or '-'");
        if (!texture_path_ok(t.png)) return fail("actor texture " + t.id + ": png is a relative .png path inside textures/ or assets/");
        const Value& texture = entry.get("texture");
        const Value& stage = entry.get("stage");
        if (t.target != kMagmarock) {
            if (entry.get("sampler").type != Value::Null) return fail("actor texture " + t.id + ": \"sampler\" is for Obj_Magmarock (a mod-stage piece takes \"texture\")");
            if (texture.type != Value::Null && texture.type != Value::String) return fail("actor texture " + t.id + ": texture is a game texture name");
            const Target* target = nullptr;
            std::string resolved, reason;
            if (!resolve_target(t.target, texture.type == Value::String ? texture.text : std::string(), target, resolved, reason))
                return fail("actor texture " + t.id + ": " + (reason.empty() ? "unsupported target \"" + t.target + "\" (supported: " + supported_targets() + ")" : reason));
            t.target = target->name;
            t.texture = resolved;
            if (stage.type == Value::Null) {
                if (own_stages.empty()) return fail("actor texture " + t.id + ": \"stage\" names the mod stage it is for (\"<package>/<stage>\", or \"*\" for every mod stage): this package has no stages");
                t.scope_mod = mod;
            } else if (stage.type != Value::String) {
                return fail("actor texture " + t.id + ": stage is \"<stage>\", \"<package>/<stage>\" or \"*\"");
            } else if (stage.text == "*") {
                t.scope_mod = "*";
            } else {
                const size_t slash = stage.text.find('/');
                if (slash == std::string::npos) {
                    if (std::find(own_stages.begin(), own_stages.end(), stage.text) == own_stages.end())
                        return fail("actor texture " + t.id + ": this package has no stage \"" + stage.text + "\" (another package's: \"<package>/<stage>\")");
                    t.scope_mod = mod;
                    t.scope_id = stage.text;
                } else {
                    t.scope_mod = stage.text.substr(0, slash);
                    t.scope_id = stage.text.substr(slash + 1);
                    if (!scope_part_ok(t.scope_mod) || !scope_part_ok(t.scope_id)) return fail("actor texture " + t.id + ": stage is \"<stage>\", \"<package>/<stage>\" or \"*\"");
                }
            }
            for (const auto& old : out)
                if (old.target == t.target && old.texture == t.texture && old.scope_mod == t.scope_mod && old.scope_id == t.scope_id)
                    return fail("actor texture " + t.id + ": " + old.id + " already gives " + t.target + "'s " + t.texture + " a picture there");
        } else if (texture.type != Value::Null || stage.type != Value::Null) {
            return fail("actor texture " + t.id + ": \"texture\" and \"stage\" are for the mod-stage pieces (Obj_Magmarock takes \"sampler\")");
        }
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
