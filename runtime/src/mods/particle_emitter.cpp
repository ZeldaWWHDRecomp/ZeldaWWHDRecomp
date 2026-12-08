// SPDX-License-Identifier: MPL-2.0
#include "particle_emitter.h"
#include "guest_addr.h"
#include "runtime.h"
#include "story_particles.h"
#include <cstring>

namespace particle_emitter {
namespace {
// the game's callbacks (HD): dPa_followEcallBack's constructor (this, rate flag, follow off) and end; the smoke
// callback's constructor (this, rate flag, follow off, flag, temporary) and end. Their end stops the emitter (it dies
// out: becomeInvalidEmitter, quitImmortalEmitter) and clears its pointer.
const uint32_t kFollowCtor = GC(0x025A5894), kFollowEnd = GC(0x025A5AC8);
const uint32_t kSmokeCtor = GC(0x025A5C04), kSmokeEnd = GC(0x025A5F88);
// JPABaseEmitter (HD): its direction +0x28, rate +0x34, the global dynamics and particle scales +0x220 / +0x238
constexpr uint32_t kEmitterDirection = 0x28, kEmitterRate = 0x34, kEmitterDynamicsScale = 0x220, kEmitterParticleScale = 0x238;
bool mem2(uint32_t p, uint32_t n) { return !(p & 3) && p >= mem::kMem2Start && n <= mem::kMem2End - mem::kMem2Start && p <= mem::kMem2End - n; }
void store(uint32_t at, Vec v) { st32(at, f32_as_u32(v.x)), st32(at + 4, f32_as_u32(v.y)), st32(at + 8, f32_as_u32(v.z)); }
}  // namespace

uint32_t emitter_of(uint32_t block) {
    const uint32_t e = ld32(block + kCallback + 4);  // the callback's mpEmitter (cleared by its end)
    // and still ours: its emitter callback (+0x1E4) is this block's. An emitter the particle system freed without the
    // callback's end (a scene's particles cleared) may be reused by another effect: it is not written to then
    return mem2(e, 0x264) && ld32(e + 0x1E4) == block + kCallback ? e : 0;
}

bool start(Cpu* c, Invoke invoke, uint32_t block, const Spec& spec, Vec position, int16_t yaw, int32_t room) {
    if (!spec.enabled || !spec.effect || !invoke) return false;
    if (emitter_of(block)) return true;
    const Effect& e = *spec.effect;
    // the callback: the game's constructor, rate flag 1 (the emitter is made continuous), follow on, kept (not temporary)
    std::memset(mem::ptr(block + kCallback), 0, 0x20);
    if (e.callback == Callback::Smoke)
        invoke(c, kSmokeCtor, {block + kCallback, 1, 0, 0, 0});
    else
        invoke(c, kFollowCtor, {block + kCallback, 1, 0});
    store(block + kPosition, place(position, yaw, spec.offset));
    std::memset(mem::ptr(block + kAngle), 0, 8);
    store(block + kScale, {spec.scale, spec.scale, spec.scale});
    const uint32_t emitter = story_particles::set_kept(c, e.id, e.group, block + kPosition, block + kScale, spec.alpha, block + kCallback, room);
    if (!emitter || emitter_of(block) != emitter) {
        stop(c, invoke, block, spec);
        return false;
    }
    st32(block + kBaseRate, ld32(emitter + kEmitterRate));
    st32(block + kRunning, 1);
    return true;
}

void step(uint32_t block, const Spec& spec, Vec position, int16_t yaw) {
    const uint32_t emitter = emitter_of(block);
    if (!emitter) return;
    store(block + kPosition, place(position, yaw, spec.offset));  // the callback's execute moves the emitter there
    st32(emitter + kEmitterRate, f32_as_u32(u32_as_f32(ld32(block + kBaseRate)) * spec.rate));
    const Vec scale{spec.scale, spec.scale, spec.scale};
    store(emitter + kEmitterDynamicsScale, scale);
    store(emitter + kEmitterParticleScale, scale);
    Vec d;
    if (spec.has_direction && direction(yaw, spec.direction, d)) store(emitter + kEmitterDirection, d);
}

void stop(Cpu* c, Invoke invoke, uint32_t block, const Spec& spec) {
    if (ld32(block + kCallback) && spec.effect)  // constructed: its own end lets the emitter die out
        invoke(c, spec.effect->callback == Callback::Smoke ? kSmokeEnd : kFollowEnd, {block + kCallback});
    st32(block + kRunning, 0);
}
}  // namespace particle_emitter
