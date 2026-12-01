// SPDX-License-Identifier: MPL-2.0
// Textures a guest (code) mod declares for native actors it spawns (manifest "actor_textures",
// guest_actor_textures_manifest.h), bound to single live instances with wwhd_actor_texture_bind.
//
// Only audited targets with a typed material mapping are admitted; today Obj_Magmarock (proc 0x2A, archive Kyjim)
// whose parameter word carries a Rime floe magic ((params & 0x00FFFF00) == 0x00F10E00 or 0x00F10F00). Every other
// magma rock of the game is refused. A texture is declared for sampler _a0 (base colour, default) or _a1 (the rock's
// second texture, k_yogan04: the lava glow the material adds while its colour animation glows); binding both gives the instance its own look. The binding uses story_actor_textures' per-instance private slot (the
// instance's own material references in its solid heap): no shared resource, material or FTEX is written.
// A bind is admitted only in the native create window (create returned cPhs_COMPLEATE, before the process is
// queued for its first execute/draw); afterwards the shared refresh observer (native_texture_refresh.h) re-binds
// after each native material refresh while the instance still verifies, and forgets it otherwise.
// A full-state load forgets all instance bindings (host state): instances restored from a state draw the game's
// own texture until they are deleted; new instances bind again.
//
// The mod-stage pieces (guest_actor_texture_targets.h: the moving pieces and gates of mod stages) are bound by the
// port, not the mod: the native actor create (fopAc_Create 025D4C70) is observed, and each instance of a declared
// target that completes its create while Link's stage is a mod stage in the texture's "stage" scope binds that
// texture in the same create window (one mod per instance: the first declared). Nintendo's stages never bind them.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include "story_actor_textures.h"
struct Cpu;
namespace guest_actor_textures {
// wwhd_actor_texture_bind results (wwhd_guest.h)
enum Result : int32_t {
    kBound = 1,              // bound (or already bound to this texture by this mod)
    kNotAdmitted = 0,        // not an admitted instance of a supported target (wrong actor, magic or address)
    kUnknownTexture = -1,    // this mod declared no texture of that id for this actor's target
    kOutsideWindow = -2,     // not in the create window (the instance already runs/draws, or has no model yet)
    kLayoutMismatch = -3,    // the instance's model, materials or heap are not the audited private layout
    kTextureUnavailable = -4,// the texture cache could not be prepared
    kBusy = -5,              // this sampler bound already to another texture, the instance bound by another mod, or 128 instances bound
};
inline constexpr unsigned kMaxInstances = 128;
inline constexpr uint16_t kMagmarockProc = 0x2A;
inline constexpr uint32_t kMagmarockBytes = 0x768, kMagmarockModel = 0x408, kFloeMask = 0x00FFFF00,
                          kFloePave = 0x00F10E00, kFloeRelay = 0x00F10F00, kMagmarockMaterials = 12;
// Start-up only (before the session cache is allocated): the definition token from story_actor_textures::declare_png.
// sampler: 0 binds the base colour (_a0), 1 the second texture (_a1); an instance can hold one texture per sampler.
bool declare(const std::string& mod, const std::string& id, const std::string& target, unsigned sampler, uint32_t definition, std::string& why);
// A mod-stage piece's texture (target an actor of guest_actor_texture_targets.h, texture one of its textures),
// bound by the port in scope: scope_mod "*" every mod stage, else that package's stage scope_id (every one when empty).
bool declare_piece(const std::string& mod, const std::string& id, const std::string& target, const std::string& texture,
                   const std::string& scope_mod, const std::string& scope_id, uint32_t definition, std::string& why);
// any mod-stage piece texture declared (the create observer is needed)
bool pieces_declared();
// The mod stage Link is in (package, stage id), false in the game's own stages. Set at start-up.
using StageQuery = bool (*)(std::string& mod, std::string& id);
void set_stage_query(StageQuery);
// The native actor create observer: fopAc_Create, whose original the port calls first.
uint32_t create_address();
void configure_create(void (*original)(Cpu*, uint32_t));
bool install_create(const std::function<std::string(uint32_t)>& owner, const std::function<void(uint32_t, void (*)(Cpu*))>& replace);
// After a create that returned cPhs_COMPLEATE (4): binds the piece textures in scope to that instance.
void created(Cpu*, uint32_t actor);
size_t checkpoint();
void rollback(size_t) noexcept;
bool declared();
// The private solid-heap range of the instance (fopAc_ac_c::heap at +0xF4), with the model at model_field inside it.
bool solid_heap(uint32_t actor, uint32_t model_field, uint32_t& begin, uint32_t& end);
int32_t bind(Cpu*, const std::string& mod, uint32_t actor, const std::string& texture_id);
// story_actor_textures VerifyOwner for bindings this module made (the shared verifier dispatches here).
bool binding_valid(const story_actor_textures::Binding&);
// native_texture_refresh observer
void refreshed(Cpu*, uint32_t model);
void state_loaded();
size_t active();
}  // namespace guest_actor_textures
