// SPDX-License-Identifier: MPL-2.0
// The audited native actors a mod's "actor_textures" can retexture inside mod stages (docs/mod-sdk-v3.md, "Textures
// on the moving pieces and gates of mod stages"): the game's moving pieces and gates the mod-stage kinds place
// (mod_stages_moving.h, mod_stages_events.h) and the push blocks among its decorations (mod_stages_decor.h). Each entry is the actor's process (proc id from the RPX's
// dStage_objectNameInf table; the class vtable live instances carry at +0xB4, measured in game and equal to the
// decomp's where it names one; the class size), the model field(s) of its class (decomp wwhd_src
// include/d/actor/<actor>.h), the model names its archive holds (the archive's BFRES), the material count of each
// model and the colour textures (BC1 sRGB in the archive) a picture may replace. Mask textures (BC4/BC5: Hmlif's e3,
// the light bridge's k1, toon ramps) are left out: the shader reads them as masks, not as colour. None of these
// models is drawn with a texture pattern (BTP) animation in the mod-stage type (Hmlif type 0 has none: its btp
// field stays 0, checked), so the material refresh only ever writes the archive's own FTEX into their slots.
// Pure data, unit-tested in runtime/tools/guest_actor_textures_test.cpp.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>

#include "guest_addr.h"

namespace guest_actor_textures {

struct TargetModel {
    uint32_t field = 0;                  // the actor's J3DModel* field
    const char* names[5] = {};           // the model (FMDL) names it may hold
    unsigned materials[5] = {};          // each name's material count
};
struct Target {
    const char* name;                    // the manifest "target": the stage actor name
    const char* kinds[2];                // mod-stage kinds that place it (a "target" alias)
    uint16_t proc;                       // process name (fopAc_ac_c +0x08)
    uint32_t (*vtable)();                // class vtable (fopAc_ac_c +0xB4), mapped for this build
    uint32_t bytes;                      // class size
    unsigned model_count;
    TargetModel models[2];
    const char* textures[3];             // replaceable colour textures, the default first
    uint32_t btp_field;                  // a btp pointer field that must stay 0 (0: none)
    const char* what;                    // for the docs and messages
};

inline constexpr unsigned kMaxTargetTextures = 3;

// The table. The kinds' archives load from the permanent packs (szs_permanent0/2), so each is the one game model.
inline constexpr Target kTargets[] = {
    {"Hmlif", {"moving_platform", nullptr}, 0x28, [] { return GD(0x100114F0); }, 0x5A4, 1, {{0x3E8, {"hmlif"}, {2}}}, {"V_me_lift"}, 0x3EC,
     "the Tower of the Gods' floating platform"},
    {"Hbrf1", {"elevator", nullptr}, 0x32, [] { return GD(0x1002A048); }, 0x400, 1, {{0x3EC, {"hbrf1"}, {1}}}, {"h_kzsabi1"}, 0, "the Wind Temple's lift"},
    {"Hami1", {"rotating_platform", nullptr}, 0x5E, [] { return GD(0x1000714C); }, 0x564, 1, {{0x3B4, {"hami1"}, {2}}}, {"h_pb01", "h_pb04"}, 0,
     "the Wind Temple's turning grate"},
    {"Htoge1", {"floor_spikes", nullptr}, 0x7A, [] { return GD(0x100407C4); }, 0x5A4, 1, {{0x3B4, {"htoge1"}, {2}}}, {"h_kkika01"}, 0,
     "the Wind Temple's floor spikes"},
    {"Trap", {"blade_trap", nullptr}, 0x87, [] { return GD(0x100317B8); }, 0x614, 1, {{0x3AC, {"htora1"}, {2}}}, {"h_torap01"}, 0, "the Blade Trap"},
    {"SMtoge", {"spike_wall", nullptr}, 0x132, [] { return GD(0x10015864); }, 0x3C4, 1, {{0x3B4, {"s_mtoge"}, {1}}}, {"0502_04"}, 0,
     "the Forsaken Fortress' spike barrier"},
    {"Hmos1", {"beamos", nullptr}, 0xE9, [] { return GD(0x1002630C); }, 0x89C, 2, {{0x3D0, {"hmos1"}, {2}}, {0x3D4, {"hmosup1"}, {2}}},
     {"h_bee1", "h_bee3", "h_bee_me2"}, 0, "the Tower of the Gods' Beamos"},
    {"Htobi1", {"shutter", nullptr}, 0x70, [] { return GD(0x1003CA3C); }, 0x458, 2, {{0x3B4, {"htobi1"}, {1}}, {0x3B8, {"htobi1"}, {1}}},
     {"os_body2"}, 0, "the Tower of the Gods' double shutter"},
    {"Htobi2", {"shutter", nullptr}, 0x70, [] { return GD(0x1003CA3C); }, 0x458, 2, {{0x3B4, {"htobi2"}, {1}}, {0x3B8, {"htobi2"}, {1}}},
     {"h_kkika04"}, 0, "the Wind Temple's shutter"},
    {"Htobi3", {"shutter", nullptr}, 0x71, [] { return GD(0x1003CC0C); }, 0x434, 1, {{0x3E8, {"htobi3"}, {2}}}, {"h_pb01", "h_pb04"}, 0,
     "the Earth Temple's shutter"},
    {"Htetu1", {"big_gate", nullptr}, 0x89, [] { return GD(0x1002B010); }, 0x444, 1, {{0x3AC, {"htetu1"}, {1}}}, {"Hsoko_tetu"}, 0,
     "the Tower of the Gods' iron gate"},
    {"Mhsg", {"drop_ladder", nullptr}, 0x55, [] { return GD(0x1002BEB8); }, 0x460, 1, {{0x3E8, {"mhsg6", "mhsg9", "mhsg12", "mhsg15", "mhsg4h"}, {1, 1, 1, 1, 1}}},
     {"Txm_Allhasigo1"}, 0, "the Earth Temple's drop ladder"},
    // the rising stairs are 15 (or 31) step actors (Obj_MsdanSub, proc 0x4F) that Msdan creates: each step is bound
    {"Msdan", {"rising_stairs", nullptr}, 0x4F, [] { return GD(0x1002D930); }, 0x400, 1, {{0x3E8, {"msdan"}, {1}}}, {"Txm_GDSdan03"}, 0,
     "the Earth Temple's rising stairs (each step)"},
    {"Gbrg00", {"light_bridge", nullptr}, 0x1AB, [] { return GD(0x10013DB4); }, 0x55C, 1, {{0x3B4, {"gbrg00"}, {3}}}, {"rainbow00"}, 0,
     "the Tower of the Gods' light bridge"},
    // the push blocks (decorations, mod_stages_decor.h): daObjMovebox (proc Obj_Movebox, class vtable from Mthd_Create, size
    // 0x7D8), its one model mpModel at +0x418 (decomp include/d/actor/d_a_obj_movebox.h), one per type's archive
    {"Kkiba", {"crate", nullptr}, 0x2B, [] { return GD(0x1002D79C); }, 0x7D8, 1, {{0x418, {"kkiba_00"}, {1}}}, {"k_taru02"}, 0,
     "the wooden crate (a push block)"},
    {"osiBLK0", {"black_block", nullptr}, 0x2B, [] { return GD(0x1002D79C); }, 0x7D8, 1, {{0x418, {"obm_osihikiblk1"}, {1}}}, {"Txm_mblk01"}, 0,
     "Dragon Roost's black push block"},
    {"Hbox2", {"golden_box", nullptr}, 0x2B, [] { return GD(0x1002D79C); }, 0x7D8, 1, {{0x418, {"hbox2"}, {1}}}, {"V_Kbox"}, 0,
     "the Tower of the Gods' golden block"},
    {"Ecube", {"mossy_block", nullptr}, 0x2B, [] { return GD(0x1002D79C); }, 0x7D8, 1, {{0x418, {"ecube"}, {1}}}, {"Ecube"}, 0,
     "the mossy stone push block (the picture's left half the sides, its right half the top)"},
};

inline const Target* target_named(const std::string& name) {
    for (const auto& t : kTargets)
        if (name == t.name) return &t;
    return nullptr;
}
inline int texture_index(const Target& t, const std::string& texture) {
    for (unsigned i = 0; i < kMaxTargetTextures && t.textures[i]; ++i)
        if (texture == t.textures[i]) return int(i);
    return -1;
}
// A manifest "target" (an actor name or a mod-stage kind) with an optional "texture" -> the actor and texture.
// A kind several actors share (shutter) is told apart by the texture. False with a reason.
inline bool resolve_target(const std::string& target, const std::string& texture, const Target*& out, std::string& resolved_texture, std::string& why) {
    out = nullptr;
    resolved_texture.clear();
    if (const Target* t = target_named(target)) {
        if (texture.empty()) {resolved_texture = t->textures[0]; out = t; return true;}
        if (texture_index(*t, texture) < 0) {
            std::string list;
            for (unsigned i = 0; i < kMaxTargetTextures && t->textures[i]; ++i) list += std::string(i ? ", " : "") + t->textures[i];
            why = "\"" + texture + "\" is not a texture " + t->name + " can show a picture on (" + list + ")";
            return false;
        }
        resolved_texture = texture;
        out = t;
        return true;
    }
    const Target* found = nullptr;
    unsigned actors = 0;
    for (const auto& t : kTargets)
        for (const char* k : t.kinds)
            if (k && target == k) {
                ++actors;
                if (texture.empty() || texture_index(t, texture) >= 0) {
                    if (found && !texture.empty()) {why = "the texture \"" + texture + "\" is on more than one " + target; return false;}
                    if (!found) found = &t;
                }
            }
    if (!actors) return false;  // not a target at all (the caller names the supported ones)
    if (texture.empty() && actors > 1) {why = "a " + target + " is one of several game actors: give \"texture\" (or the actor's name as \"target\")"; return false;}
    if (!found) {why = "\"" + texture + "\" is not a texture of a " + target; return false;}
    out = found;
    resolved_texture = texture.empty() ? found->textures[0] : texture;
    return true;
}

}  // namespace guest_actor_textures
