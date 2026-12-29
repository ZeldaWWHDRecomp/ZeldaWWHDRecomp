// SPDX-License-Identifier: MPL-2.0
#include "guest_actor_textures.h"
#include "guest_actor_texture_targets.h"
#include "guest_actor_textures_manifest.h"
#include "runtime.h"
#include "guest_addr.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <vector>
namespace guest_actor_textures {
namespace {
// a mod-stage piece's texture: target (the actor), texture (its game texture) and scope; piece < 0 for Obj_Magmarock
struct Definition {std::string mod, id, target; unsigned sampler = 0; uint32_t token = 0; int piece = -1, slot = 0; std::string scope_mod, scope_id;};
std::vector<Definition> definitions;
size_t pieces = 0;
constexpr size_t kNone = ~size_t(0);
constexpr int kMagmarockTarget = -1;
// Obj_Magmarock: one texture per sampler (_a0 the base colour, _a1 the second texture); a piece: one per texture of
// its target (guest_actor_texture_targets.h). kNone where the game's stays.
struct Instance {bool used = false; int target = kMagmarockTarget; std::array<size_t, kMaxTargetTextures> definition{kNone, kNone, kNone};
                 uint32_t actor = 0, pid = 0, begin = 0, end = 0, epoch = 0, generation = 0; std::array<uint32_t, 2> model{0, 0};};
std::array<Instance, kMaxInstances> instances{};
size_t live = 0;
StageQuery stage_query = nullptr;
void (*create_original)(Cpu*, uint32_t) = nullptr;
bool create_hooked = false;
uint32_t epoch = 1, serial = 0;
// The instance story_actor_textures::bind is verifying right now (its VerifyOwner callback lands in binding_valid).
const Instance* verifying = nullptr;
unsigned logged = 0;  // Obj_Magmarock lines this session (the pieces have their own per visit)

// Kyjim (kyjim_00): 12 materials, two samplers each: _a0 the base colour (k_yogan03 on lambert2*, k_yogan01 on
// lambert3*), _a1 k_yogan04. No texture pattern (BTP) animation in the archive; its BRK/BCK leave the references.
constexpr const char* kModel = "kyjim_00";
constexpr const char* kMaterialBase[2] = {"k_yuganj_0308_00_lambert2_v", "k_yuganj_0308_00_lambert3_v"};
constexpr const char* kBaseTexture[2] = {"k_yogan03", "k_yogan01"};
constexpr const char* kSecondTexture = "k_yogan04";

bool span(uint32_t p, uint32_t n) {return n && !(p & 3) && p >= mem::kMem2Start && uint64_t(p) + n <= mem::kMem2End;}
uint32_t relative(uint32_t p) {if (!span(p, 4)) return 0; const int32_t delta = int32_t(ld32(p)); const int64_t q = int64_t(p) + delta; if (!delta || q < mem::kMem2Start || q >= mem::kMem2End) return 0; return uint32_t(q);}
bool name(uint32_t p, const char* expected) {const size_t n = std::strlen(expected); if (!p || uint64_t(p) + n + 1 > mem::kMem2End) return false; return std::memcmp(mem::ptr(p), expected, n + 1) == 0;}
// 0: lambert2 (top), 1: lambert3 (side), -1: not a Kyjim material
int material_kind(uint32_t p) {
    for (int k = 0; k < 2; ++k) {
        const size_t n = std::strlen(kMaterialBase[k]);
        if (!p || uint64_t(p) + n + 4 > mem::kMem2End || std::memcmp(mem::ptr(p), kMaterialBase[k], n)) continue;
        const char* rest = reinterpret_cast<const char*>(mem::ptr(p + uint32_t(n)));
        if (!rest[0]) return k;
        if (rest[0] == '_' && rest[1] >= '2' && rest[1] <= '6' && rest[2] == '_' && !rest[3]) return k;
    }
    return -1;
}
bool floe(uint32_t a) {const uint32_t m = ld32(a + 0xB0) & kFloeMask; return m == kFloePave || m == kFloeRelay;}
// A live Obj_Magmarock floe process (by its process id, proc name, class vtable and parameter word).
bool identity(uint32_t a, uint32_t pid) {
    return span(a, kMagmarockBytes) && pid && pid != 0xFFFFFFFFu && ld32(a + 4) == pid && ld16(a + 8) == kMagmarockProc &&
           ld32(a + 0xB4) == GD(0x1002C330) && floe(a);
}
// A live instance of a piece target (process id, proc name, class vtable, size; its btp field empty).
bool piece_identity(uint32_t a, uint32_t pid, const Target& t) {
    return span(a, t.bytes) && pid && pid != 0xFFFFFFFFu && ld32(a + 4) == pid && ld16(a + 8) == t.proc && t.vtable &&
           ld32(a + 0xB4) == t.vtable() && (!t.btp_field || !ld32(a + t.btp_field));
}
// why the last piece check failed (for the log)
const char* why_failed = "";
int32_t failed(const char* why, int32_t result) {why_failed = why; return result;}
bool live_instance(const Instance& i) {
    uint32_t begin = 0, end = 0;
    if (i.target == kMagmarockTarget)
        return identity(i.actor, i.pid) && ld32(i.actor + kMagmarockModel) == i.model[0] && solid_heap(i.actor, kMagmarockModel, begin, end) &&
               begin == i.begin && end == i.end;
    const Target& t = kTargets[i.target];
    if (!piece_identity(i.actor, i.pid, t)) return failed("the process is gone or no longer the audited one", 0) != 0;
    for (unsigned m = 0; m < t.model_count; ++m) {
        if (ld32(i.actor + t.models[m].field) != i.model[m]) return failed("its model field holds another model", 0) != 0;
        if (!solid_heap(i.actor, t.models[m].field, begin, end) || begin != i.begin || end != i.end) return failed("its model left its solid heap", 0) != 0;
    }
    return true;
}
// the model's FMDL name among the names the target's model slot may hold: its material count, or 0
unsigned model_materials(uint32_t model, const TargetModel& slot) {
    if (!span(model, 0x144)) return 0;
    const uint32_t fmdl = ld32(model + 0x14);
    if (!span(fmdl, 0x28) || ld32(fmdl) != 0x464D444C) return 0;
    const uint32_t n = relative(fmdl + 4);
    for (unsigned k = 0; k < 5 && slot.names[k]; ++k)
        if (name(n, slot.names[k])) return slot.materials[k];
    return 0;
}
void forget(Instance& i) {if (i.used) {i = {}; --live;}}
struct Pending {story_actor_textures::Binding binding; unsigned slot = 0; uint32_t entry = 0, prior = 0;};
// The typed Kyjim mapping: every material's _a0 and/or _a1 slot, as the instance's textures name them. Verifies the immutable source names and FTEX of both slots.
int32_t apply(Cpu* c, const Instance& inst, bool ready_only) {
    const uint32_t a = inst.actor, model = ld32(a + kMagmarockModel);
    if (model != inst.model[0] || !span(model, 0x144)) return kLayoutMismatch;
    const uint32_t fmdl = ld32(model + 0x14);
    if (!span(fmdl, 0x28) || ld32(fmdl) != 0x464D444C || !name(relative(fmdl + 4), kModel)) return kLayoutMismatch;
    const uint32_t materials = ld32(model + 0x34), count = ld16(model + 0x2A);
    if (count != kMagmarockMaterials || !span(materials, count * 0x3C)) return kLayoutMismatch;
    std::array<Pending, kMagmarockMaterials * 2> pending{};
    unsigned seen[2] = {0, 0}, n = 0;
    story_actor_textures::Texture texture[2];
    for (unsigned s = 0; s < 2; ++s) {
        if (inst.definition[s] == kNone) continue;
        const uint32_t token = definitions[inst.definition[s]].token;
        if (ready_only ? !story_actor_textures::cached_ready(token, texture[s]) : !story_actor_textures::cached(c, token, texture[s]))
            return kTextureUnavailable;
    }
    for (uint32_t m = 0; m < count; ++m) {
        const uint32_t material = materials + m * 0x3C, resource = ld32(material), refs = ld32(material + 0x2C);
        if (!span(resource, 0x2C) || ld32(resource) != 0x464D4154 || ld8(resource + 0x11) != 2 || !span(refs, 8)) return kLayoutMismatch;
        const int kind = material_kind(relative(resource + 4));
        if (kind < 0) return kLayoutMismatch;
        ++seen[kind];
        const uint32_t names = relative(resource + 0x28);
        if (!span(names, 16) || !name(relative(names), kBaseTexture[kind]) || !name(relative(names + 8), kSecondTexture)) return kLayoutMismatch;
        const uint32_t original = relative(names + 4), second = relative(names + 12);
        if (!span(original, 0xA0) || ld32(original) != 0x46544558 || !span(second, 0xA0) || ld32(second) != 0x46544558) return kLayoutMismatch;
        for (unsigned s = 0; s < 2; ++s) {
            if (inst.definition[s] == kNone) continue;
            auto& p = pending[n++];
            p.binding = {a, inst.pid, inst.epoch, inst.generation, model, m, s, resource, s ? second : original, inst.begin, inst.end, true};
            p.slot = s;
            p.entry = refs + s * 4;
            p.prior = ld32(p.entry);
        }
    }
    if (seen[0] != 6 || seen[1] != 6 || !n) return kLayoutMismatch;
    // story_actor_textures verifies the allocation and calls back into binding_valid for this instance; roll back
    // every slot already written if a later one refuses (no native calls happen while binding).
    const Instance* previous = verifying;
    verifying = &inst;
    for (unsigned i = 0; i < n; ++i)
        if (!story_actor_textures::bind(pending[i].binding, texture[pending[i].slot])) {
            for (unsigned j = 0; j < i; ++j) st32(pending[j].entry, pending[j].prior);
            verifying = previous;
            return kLayoutMismatch;
        }
    verifying = previous;
    return kBound;
}
// A piece's mapping: in each of its models (only `only` when nonzero: the model the native refresh just wrote), every
// material sampler whose texture name is one the instance has a picture for. The model names, their material counts
// and each slot's source FTEX are verified; a full bind needs each bound texture found at least once.
int32_t apply_piece(Cpu* c, const Instance& inst, bool ready_only, uint32_t only) {
    const Target& t = kTargets[inst.target];
    const uint32_t a = inst.actor;
    story_actor_textures::Texture texture[kMaxTargetTextures];
    for (unsigned k = 0; k < kMaxTargetTextures; ++k) {
        if (inst.definition[k] == kNone) continue;
        const uint32_t token = definitions[inst.definition[k]].token;
        if (ready_only ? !story_actor_textures::cached_ready(token, texture[k]) : !story_actor_textures::cached(c, token, texture[k]))
            return failed("the picture is not ready in the texture cache", kTextureUnavailable);
    }
    std::array<Pending, 32> pending{};
    unsigned n = 0, found[kMaxTargetTextures] = {};
    for (unsigned mi = 0; mi < t.model_count; ++mi) {
        const uint32_t model = ld32(a + t.models[mi].field);
        if (model != inst.model[mi]) return failed("its model field holds another model", kLayoutMismatch);
        if (only && model != only) continue;
        const unsigned expected = model_materials(model, t.models[mi]);
        const uint32_t materials = ld32(model + 0x34), count = ld16(model + 0x2A);
        if (!expected) return failed("its model is not one of the audited models", kLayoutMismatch);
        if (count != expected || !span(materials, count * 0x3C)) return failed("its model's material count is not the audited one", kLayoutMismatch);
        for (uint32_t m = 0; m < count; ++m) {
            const uint32_t material = materials + m * 0x3C, resource = ld32(material), refs = ld32(material + 0x2C);
            if (!span(resource, 0x2C) || ld32(resource) != 0x464D4154) return failed("a material is not an FMAT", kLayoutMismatch);
            const unsigned samplers = ld8(resource + 0x11);
            if (!samplers || samplers > 8 || ld8(resource + 0x10) != samplers || !span(refs, samplers * 4)) return failed("a material's sampler and texture counts differ", kLayoutMismatch);
            const uint32_t names = relative(resource + 0x28);
            if (!span(names, samplers * 8)) return failed("a material's texture names are out of range", kLayoutMismatch);
            for (unsigned s = 0; s < samplers; ++s) {
                const uint32_t texture_name = relative(names + s * 8);
                for (unsigned k = 0; k < kMaxTargetTextures; ++k) {
                    if (inst.definition[k] == kNone || !name(texture_name, t.textures[k])) continue;
                    const uint32_t original = relative(names + s * 8 + 4);
                    if (!span(original, 0xA0) || ld32(original) != 0x46544558 || n == pending.size()) return failed("a texture slot's game FTEX is not an FTEX", kLayoutMismatch);
                    auto& p = pending[n++];
                    p.binding = {a, inst.pid, inst.epoch, inst.generation, model, m, s, resource, original, inst.begin, inst.end, true};
                    p.slot = k;
                    p.entry = refs + s * 4;
                    p.prior = ld32(p.entry);
                    ++found[k];
                }
            }
        }
    }
    if (!only)
        for (unsigned k = 0; k < kMaxTargetTextures; ++k)
            if (inst.definition[k] != kNone && !found[k]) return failed("the texture name is not in its model", kLayoutMismatch);
    const Instance* previous = verifying;
    verifying = &inst;
    for (unsigned i = 0; i < n; ++i)
        if (!story_actor_textures::bind(pending[i].binding, texture[pending[i].slot])) {
            for (unsigned j = 0; j < i; ++j) st32(pending[j].entry, pending[j].prior);
            verifying = previous;
            return failed("the instance no longer verifies (process, model or heap)", kLayoutMismatch);
        }
    verifying = previous;
    return kBound;
}
int32_t apply_any(Cpu* c, const Instance& inst, bool ready_only, uint32_t only) {
    return inst.target == kMagmarockTarget ? apply(c, inst, ready_only) : apply_piece(c, inst, ready_only, only);
}
size_t find_definition(const std::string& mod, const std::string& id) {
    for (size_t i = 0; i < definitions.size(); ++i)
        if (definitions[i].mod == mod && definitions[i].id == id) return i;
    return definitions.size();
}
void note(const std::string& mod, uint32_t actor, const char* what, int32_t result) {
    if (logged > 64) return;
    if (logged++ == 64) {LOG("[actor_textures] %s: further Obj_Magmarock lines not logged in this session", mod.c_str()); return;}
    LOG("[actor_textures] %s: actor=%08X %s (%d)", mod.c_str(), actor, what, int(result));
}
}  // namespace

bool declare(const std::string& mod, const std::string& id, const std::string& target, unsigned sampler, uint32_t definition, std::string& why) {
    if (!definition || !texture_id_ok(id) || target != kMagmarock || mod.empty() || sampler > 1) return why = "invalid actor texture declaration", false;
    if (find_definition(mod, id) != definitions.size()) return why = "duplicate actor texture id " + id, false;
    definitions.push_back({mod, id, target, sampler, definition});
    return true;
}
bool declare_piece(const std::string& mod, const std::string& id, const std::string& target, const std::string& texture,
                   const std::string& scope_mod, const std::string& scope_id, uint32_t definition, std::string& why) {
    const Target* t = target_named(target);
    const int slot = t ? texture_index(*t, texture) : -1;
    if (!definition || !texture_id_ok(id) || !t || slot < 0 || mod.empty() || scope_mod.empty() || (scope_mod == "*" && !scope_id.empty()))
        return why = "invalid actor texture declaration", false;
    if (find_definition(mod, id) != definitions.size()) return why = "duplicate actor texture id " + id, false;
    Definition d{mod, id, target, 0, definition, int(t - kTargets), slot, scope_mod, scope_id};
    definitions.push_back(std::move(d));
    ++pieces;
    return true;
}
size_t checkpoint() {return definitions.size();}
void rollback(size_t n) noexcept {
    if (n > definitions.size() || live) return;
    for (size_t i = n; i < definitions.size(); ++i) if (definitions[i].piece >= 0) --pieces;
    definitions.resize(n);
}
bool declared() {return !definitions.empty();}
bool pieces_declared() {return pieces != 0;}
void set_stage_query(StageQuery q) {stage_query = q;}

bool solid_heap(uint32_t actor, uint32_t model_field, uint32_t& begin, uint32_t& end) {
    begin = end = 0;
    if (!span(actor, model_field + 4)) return false;
    const uint32_t heap = ld32(actor + 0xF4);
    if (heap < mem::kMem2Start || heap > mem::kMem2End - 0x24 || (heap & 3)) return false;
    const uint32_t vt = ld32(heap + 0xC);
    if (vt != GD(0x10145B38) || !span(vt, 0x70) || ld32(vt + 0x5C) != GC(0x02755280) || ld32(vt + 0x6C) != GC(0x02755298) || ld32(vt + 0x64) != GC(0x02755288)) return false;
    const uint32_t start = ld32(heap + 0x1C), size = ld32(heap + 0x20);
    if (size < 0x9C || size > 0x200000 || start < mem::kMem2Start || uint64_t(start) + size > mem::kMem2End) return false;
    const uint32_t model = ld32(actor + model_field);
    if (model < start + 0x9C || uint64_t(model) + 0x144 > uint64_t(start) + size) return false;
    begin = start + 0x9C;
    end = start + size;
    return true;
}

int32_t bind(Cpu* c, const std::string& mod, uint32_t actor, const std::string& texture_id) {
    const size_t d = find_definition(mod, texture_id);
    if (d == definitions.size() || definitions[d].target != "Obj_Magmarock") return kUnknownTexture;
    if (!span(actor, kMagmarockBytes)) return kNotAdmitted;
    const uint32_t pid = ld32(actor + 4);
    if (!identity(actor, pid)) return kNotAdmitted;
    // mInitState (+0x0C) reaches 2 when the process is queued for its first execute/draw: before that, the
    // create that returned cPhs_COMPLEATE has built the model and nothing has drawn it.
    if (int8_t(ld8(actor + 0xC)) >= 2 || int8_t(ld8(actor + 0xC)) < 0 || !ld32(actor + kMagmarockModel)) return kOutsideWindow;
    for (auto& i : instances)
        if (i.used && !live_instance(i)) forget(i);
    const unsigned sampler = definitions[d].sampler;
    Instance* slot = nullptr;
    for (auto& i : instances) {
        if (i.used && i.actor == actor && i.pid == pid) {
            if (i.definition[sampler] != kNone && i.definition[sampler] != d) return kBusy;
            for (size_t other : i.definition)
                if (other != kNone && definitions[other].mod != mod) return kBusy;  // one mod per instance
            slot = &i;
            break;
        }
    }
    const bool fresh = !slot;
    if (fresh)
        for (auto& i : instances)
            if (!i.used) {slot = &i; break;}
    if (!slot) return kBusy;
    Instance candidate = fresh ? Instance{} : *slot;
    candidate.used = true;
    candidate.definition[sampler] = d;
    candidate.actor = actor;
    candidate.pid = pid;
    candidate.model = {ld32(actor + kMagmarockModel), 0};
    candidate.epoch = epoch;
    if (fresh) candidate.generation = ++serial ? serial : ++serial;
    if (!solid_heap(actor, kMagmarockModel, candidate.begin, candidate.end)) {note(mod, actor, "refused: model outside its own heap", kLayoutMismatch); return kLayoutMismatch;}
    const int32_t r = apply(c, candidate, false);
    if (r != kBound) {
        note(mod, actor, r == kTextureUnavailable ? "refused: texture unavailable" : "refused: material layout", r);
        if (!fresh) forget(*slot);
        return r;
    }
    if (fresh) ++live;
    *slot = candidate;
    note(mod, actor, ("bound " + texture_id).c_str(), r);
    return kBound;
}

bool binding_valid(const story_actor_textures::Binding& b) {
    const Instance* i = verifying;
    if (!i || !i->used || b.actor != i->actor || b.pid != i->pid || b.epoch != i->epoch || b.epoch != epoch || b.generation != i->generation ||
        b.private_begin != i->begin || b.private_end != i->end || !b.no_pattern_animation)
        return false;
    if (i->target == kMagmarockTarget)
        return b.model == i->model[0] && b.slot < 2 && i->definition[b.slot] != kNone && b.material < kMagmarockMaterials && live_instance(*i);
    const Target& t = kTargets[i->target];
    bool own = false;
    for (unsigned m = 0; m < t.model_count; ++m) own = own || (b.model && b.model == i->model[m]);
    return own && b.slot < 8 && b.material < 8 && live_instance(*i);
}

// ---- the mod-stage pieces: bound by the port when their create completes in a mod stage in scope ----
namespace {
const Target* piece_target(uint32_t a) {
    if (!span(a, 0x3B0)) return nullptr;
    const uint16_t proc = ld16(a + 8);
    for (const auto& t : kTargets) {
        if (t.proc != proc || !span(a, t.bytes)) continue;
        const uint32_t model = ld32(a + t.models[0].field);
        if (model_materials(model, t.models[0])) return &t;
    }
    return nullptr;
}
bool in_scope(const Definition& d, const std::string& mod, const std::string& stage) {
    return d.scope_mod == "*" || (d.scope_mod == mod && (d.scope_id.empty() || d.scope_id == stage));
}
// What became of each piece texture during one visit of a mod stage (Link entering it until he leaves it or a state
// is loaded), so the log says for every texture in scope that never bound why not: no instance created, refused (the
// check that failed) or lost at a material refresh. Lines about one texture are limited per visit, the summary isn't.
struct Watch {unsigned created = 0, bound = 0, refused = 0, lost = 0, lines = 0; std::string reason;};
std::vector<Watch> watch;
std::string visit_mod, visit_stage;
bool visiting = false;
constexpr unsigned kLinesPerVisit = 6;
void piece_log(size_t d, uint32_t actor, const std::string& what) {
    if (d >= watch.size()) return;
    Watch& w = watch[d];
    const Definition& def = definitions[d];
    if (w.lines > kLinesPerVisit) return;
    if (w.lines++ == kLinesPerVisit) {LOG("[actor_textures] %s:%s: further lines about it not logged until Link leaves the stage", def.mod.c_str(), def.id.c_str()); return;}
    LOG("[actor_textures] %s:%s: %s actor=%08X %s", def.mod.c_str(), def.id.c_str(), def.target.c_str(), actor, what.c_str());
}
void refuse(size_t d, uint32_t actor, const std::string& why) {
    if (d >= watch.size()) return;
    ++watch[d].refused;
    watch[d].reason = why;
    piece_log(d, actor, "not bound: " + why);
}
void end_visit() {
    if (!visiting) return;
    visiting = false;
    for (size_t d = 0; d < definitions.size() && d < watch.size(); ++d) {
        const Definition& def = definitions[d];
        if (def.piece < 0 || !in_scope(def, visit_mod, visit_stage)) continue;
        const Watch& w = watch[d];
        const std::string where = visit_mod + "/" + visit_stage;
        if (!w.bound)
            LOG("[actor_textures] %s:%s: %s never bound in %s: %s", def.mod.c_str(), def.id.c_str(), def.target.c_str(), where.c_str(),
                w.created ? (std::to_string(w.created) + " instance(s) created, refused: " + w.reason).c_str()
                          : "no instance was created while Link was there (none placed in the rooms he was in)");
        else if (w.lost)
            LOG("[actor_textures] %s:%s: %s bound %u time(s) in %s, %u lost the picture: %s", def.mod.c_str(), def.id.c_str(), def.target.c_str(), w.bound,
                where.c_str(), w.lost, w.reason.c_str());
        else
            LOG("[actor_textures] %s:%s: %s bound %u time(s) in %s", def.mod.c_str(), def.id.c_str(), def.target.c_str(), w.bound, where.c_str());
    }
}
// called with every completed create: a change of stage ends the visit (its summary) and starts the next
void visit() {
    std::string mod, stage;
    const bool in_mod = stage_query && stage_query(mod, stage);
    if (in_mod && visiting && mod == visit_mod && stage == visit_stage) return;
    end_visit();
    if (!in_mod) return;
    visiting = true;
    visit_mod = mod, visit_stage = stage;
    watch.assign(definitions.size(), Watch{});
    std::string list;
    for (const auto& def : definitions)
        if (def.piece >= 0 && in_scope(def, mod, stage)) list += (list.empty() ? "" : ", ") + def.mod + ":" + def.id + " (" + def.target + " " + kTargets[def.piece].textures[def.slot] + ")";
    if (!list.empty()) LOG("[actor_textures] %s/%s: pictures in scope: %s", mod.c_str(), stage.c_str(), list.c_str());
}
void create_hook(Cpu* c) {
    const uint32_t actor = c->r[3];
    create_original(c, create_address());
    if (c->r[3] != 4) return;  // cPhs_COMPLEATE: the create built the model and nothing has drawn it
    const Cpu returned = *c;
    created(c, actor);
    *c = returned;
}
}  // namespace

uint32_t create_address() {return GC(0x025D4C70);}
void configure_create(void (*original)(Cpu*, uint32_t)) {if (!create_original) create_original = original;}
bool install_create(const std::function<std::string(uint32_t)>& owner, const std::function<void(uint32_t, void (*)(Cpu*))>& replace) {
    if (create_hooked) return true;
    if (!create_original || !pieces || !owner(create_address()).empty()) return false;
    replace(create_address(), create_hook);
    create_hooked = true;
    return true;
}

namespace {
// Instances that lived through a full-state load: found once (the first draw after the load walks the actor queue)
// and bound when the native refresh of one of their models runs, as the per-draw re-bind does.
struct Restored {uint32_t actor = 0, pid = 0; std::array<uint32_t, 2> model{0, 0};};
std::vector<Restored> restored;
bool rescan = false;
int32_t admit(Cpu* c, uint32_t actor, bool late);
void collect_restored() {
    restored.clear();
    std::string mod, stage;
    if (!stage_query || !stage_query(mod, stage)) return;
    uint32_t n = ld32(GD(0x101F3328));  // g_fopAcTg_Queue (turbo.cpp)
    for (unsigned k = 0; n && k < 4096 && restored.size() < kMaxInstances; ++k, n = ld32(n + 8)) {
        if (!span(n, 0x10)) break;
        const uint32_t a = ld32(n + 0xC);
        const Target* t = a ? piece_target(a) : nullptr;
        if (!t) continue;
        Restored r{a, ld32(a + 4)};
        for (unsigned m = 0; m < t->model_count; ++m) r.model[m] = ld32(a + t->models[m].field);
        restored.push_back(r);
    }
}
}  // namespace

void created(Cpu* c, uint32_t actor) {admit(c, actor, false);}

namespace {
int32_t admit(Cpu* c, uint32_t actor, bool late) {
    if (!pieces || !stage_query) return kNotAdmitted;
    visit();
    const Target* t = piece_target(actor);
    std::string mod, stage;
    if (!t) {
        // an instance of a target's process whose model is not an audited one: say so for the textures in scope
        if (!span(actor, 0x3B0) || !stage_query(mod, stage)) return kNotAdmitted;
        const uint16_t proc = ld16(actor + 8);
        for (size_t d = 0; d < definitions.size(); ++d)
            if (definitions[d].piece >= 0 && kTargets[definitions[d].piece].proc == proc && in_scope(definitions[d], mod, stage)) {
                if (d < watch.size()) ++watch[d].created;
                refuse(d, actor, "its model is not the audited one (FMDL name)");
            }
        return kNotAdmitted;
    }
    if (!stage_query(mod, stage)) return kNotAdmitted;  // the game's own stages keep the game's look
    const int target = int(t - kTargets);
    // the textures in scope: the first declared one's mod owns the instance; one texture per game texture
    Instance candidate{};
    std::string owner;
    std::vector<size_t> scope;
    for (size_t d = 0; d < definitions.size(); ++d) {
        const Definition& def = definitions[d];
        if (def.piece != target || !in_scope(def, mod, stage)) continue;
        if (d < watch.size()) ++watch[d].created;
        if (owner.empty()) owner = def.mod;
        if (def.mod != owner) {refuse(d, actor, "the instance shows " + owner + "'s pictures"); continue;}
        if (candidate.definition[def.slot] == kNone) {candidate.definition[def.slot] = d; scope.push_back(d);}
    }
    if (scope.empty()) return kNotAdmitted;
    auto refused = [&](const std::string& why, int32_t r) {for (size_t d : scope) refuse(d, actor, why); return r;};
    const uint32_t pid = ld32(actor + 4);
    if (!piece_identity(actor, pid, *t)) {
        // the audit's process facts did not hold (its vtable, btp field or size): the game's look stays
        char facts[96];
        std::snprintf(facts, sizeof facts, "proc %X vtable %08X (audited %08X), btp field %08X", unsigned(ld16(actor + 8)), ld32(actor + 0xB4), t->vtable(),
                      t->btp_field ? ld32(actor + t->btp_field) : 0u);
        return refused(std::string("the audit's process facts do not hold: ") + facts, kNotAdmitted);
    }
    const int8_t state = int8_t(ld8(actor + 0xC));
    if (!late && (state >= 2 || state < 0)) return refused("outside the create window", kOutsideWindow);
    for (auto& i : instances)
        if (i.used && !live_instance(i)) forget(i);
    Instance* slot = nullptr;
    for (auto& i : instances)
        if (i.used && i.actor == actor && i.pid == pid) return kBound;  // bound already
    for (auto& i : instances)
        if (!i.used) {slot = &i; break;}
    if (!slot) return refused("128 instances are bound", kBusy);
    candidate.used = true;
    candidate.target = target;
    candidate.actor = actor;
    candidate.pid = pid;
    candidate.epoch = epoch;
    candidate.generation = ++serial ? serial : ++serial;
    for (unsigned m = 0; m < t->model_count; ++m) {
        uint32_t begin = 0, end = 0;
        candidate.model[m] = ld32(actor + t->models[m].field);
        if (!candidate.model[m] || !solid_heap(actor, t->models[m].field, begin, end) || (m && (begin != candidate.begin || end != candidate.end)))
            return refused("its model is outside its own solid heap", kLayoutMismatch);
        candidate.begin = begin;
        candidate.end = end;
    }
    const int32_t r = apply_piece(c, candidate, false, 0);
    if (r != kBound) return refused(why_failed, r);
    *slot = candidate;
    ++live;
    for (size_t d : scope) {
        if (d < watch.size()) ++watch[d].bound;
        piece_log(d, actor, std::string(late ? "bound (restored) in " : "bound in ") + mod + "/" + stage);
    }
    return kBound;
}
}  // namespace


void refreshed(Cpu* c, uint32_t model) {
    if (!model) return;
    if (rescan) {rescan = false; collect_restored();}
    if (!restored.empty())
        for (size_t k = 0; k < restored.size(); ++k)
            if (restored[k].model[0] == model || restored[k].model[1] == model) {
                const Restored r = restored[k];
                restored.erase(restored.begin() + long(k));
                // right after the native refresh of its model wrote the archive's references (the per-draw re-bind's moment)
                if (ld32(r.actor + 4) == r.pid) admit(c, r.actor, true);
                return;
            }
    if (!live) return;
    for (auto& i : instances) {
        if (!i.used || (i.model[0] != model && i.model[1] != model)) continue;
        // A failed check leaves the native original references the refresh just wrote: the game's own look.
        if (!live_instance(i) || apply_any(c, i, true, model) != kBound) {
            if (i.target != kMagmarockTarget)
                for (size_t d : i.definition)
                    if (d != kNone && d < watch.size()) {
                        ++watch[d].lost;
                        watch[d].reason = why_failed;
                        piece_log(d, i.actor, std::string("lost its picture at a material refresh: ") + why_failed);
                    }
            forget(i);
        }
        return;
    }
}

void state_loaded() {
    end_visit();
    instances.fill({});
    live = 0;
    restored.clear();
    rescan = pieces != 0;
    if (++epoch == 0) epoch = 1;
}
size_t active() {return live;}
}  // namespace guest_actor_textures
