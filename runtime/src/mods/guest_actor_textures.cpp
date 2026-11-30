// SPDX-License-Identifier: MPL-2.0
#include "guest_actor_textures.h"
#include "guest_actor_textures_manifest.h"
#include "runtime.h"
#include "guest_addr.h"
#include <array>
#include <cstring>
#include <vector>
namespace guest_actor_textures {
namespace {
struct Definition {std::string mod, id, target; unsigned sampler = 0; uint32_t token = 0;};
std::vector<Definition> definitions;
constexpr size_t kNone = ~size_t(0);
// one texture per sampler (_a0 the base colour, _a1 the second texture), kNone where the game's stays
struct Instance {bool used = false; std::array<size_t, 2> definition{kNone, kNone}; uint32_t actor = 0, pid = 0, model = 0, begin = 0, end = 0, epoch = 0, generation = 0;};
std::array<Instance, kMaxInstances> instances{};
size_t live = 0;
uint32_t epoch = 1, serial = 0;
// The instance story_actor_textures::bind is verifying right now (its VerifyOwner callback lands in binding_valid).
const Instance* verifying = nullptr;
unsigned logged = 0;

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
bool live_instance(const Instance& i) {
    uint32_t begin = 0, end = 0;
    return identity(i.actor, i.pid) && ld32(i.actor + kMagmarockModel) == i.model && solid_heap(i.actor, kMagmarockModel, begin, end) &&
           begin == i.begin && end == i.end;
}
void forget(Instance& i) {if (i.used) {i = {}; --live;}}
struct Pending {story_actor_textures::Binding binding; unsigned slot = 0; uint32_t entry = 0, prior = 0;};
// The typed Kyjim mapping: every material's _a0 and/or _a1 slot, as the instance's textures name them. Verifies the immutable source names and FTEX of both slots.
int32_t apply(Cpu* c, const Instance& inst, bool ready_only) {
    const uint32_t a = inst.actor, model = ld32(a + kMagmarockModel);
    if (model != inst.model || !span(model, 0x144)) return kLayoutMismatch;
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
size_t find_definition(const std::string& mod, const std::string& id) {
    for (size_t i = 0; i < definitions.size(); ++i)
        if (definitions[i].mod == mod && definitions[i].id == id) return i;
    return definitions.size();
}
void note(const std::string& mod, uint32_t actor, const char* what, int32_t result) {
    if (logged >= 64) return;
    ++logged;
    LOG("[actor_textures] %s: actor=%08X %s (%d)", mod.c_str(), actor, what, int(result));
}
}  // namespace

bool declare(const std::string& mod, const std::string& id, const std::string& target, unsigned sampler, uint32_t definition, std::string& why) {
    if (!definition || !texture_id_ok(id) || !target_supported(target) || mod.empty() || sampler > 1) return why = "invalid actor texture declaration", false;
    if (find_definition(mod, id) != definitions.size()) return why = "duplicate actor texture id " + id, false;
    definitions.push_back({mod, id, target, sampler, definition});
    return true;
}
size_t checkpoint() {return definitions.size();}
void rollback(size_t n) noexcept {if (n <= definitions.size() && !live) definitions.resize(n);}
bool declared() {return !definitions.empty();}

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
    candidate.model = ld32(actor + kMagmarockModel);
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
    return i && i->used && b.actor == i->actor && b.pid == i->pid && b.epoch == i->epoch && b.epoch == epoch &&
           b.generation == i->generation && b.model == i->model && b.private_begin == i->begin && b.private_end == i->end &&
           b.slot < 2 && i->definition[b.slot] != kNone && b.material < kMagmarockMaterials && b.no_pattern_animation && live_instance(*i);
}

void refreshed(Cpu* c, uint32_t model) {
    if (!live || !model) return;
    for (auto& i : instances) {
        if (!i.used || i.model != model) continue;
        // A failed check leaves the native original references the refresh just wrote: the game's own look.
        if (!live_instance(i) || apply(c, i, true) != kBound) forget(i);
        return;
    }
}

void state_loaded() {
    instances.fill({});
    live = 0;
    if (++epoch == 0) epoch = 1;
}
size_t active() {return live;}
}  // namespace guest_actor_textures
