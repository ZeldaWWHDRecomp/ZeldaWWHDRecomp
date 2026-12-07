// SPDX-License-Identifier: MPL-2.0
// A mod model's continuous emitter of one of the game's own particle effects ("emitter" on a mod actor or world
// object), made the way the game keeps its torches and smoke going: the actor sets the effect once with a follow
// callback of its own (dPa_control_c::set with a dPa_followEcallBack, or a dPa_smokeEcallBack for the toon smoke, as
// d_a_lamp's torch and d_a_obj_homensmoke's smoke do). The callback's rate flag makes the emitter continuous and its
// setup keeps it alive (becomeContinuousParticle, becomeImmortalEmitter: dPa_followEcallBack::setup); its execute
// moves the emitter to the actor's point each frame; its end (at the actor's delete) lets it die out. Only the
// resident bank's effects (common.jpc, always loaded: ids without 0x8000) are offered, so an effect never depends on
// the stage's own bank.
#pragma once
#include <array>
#include <initializer_list>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

struct Cpu;
namespace particle_emitter {

enum class Callback : uint8_t { Follow, Smoke };
struct Effect {
    std::string_view name;
    uint16_t id;      // dPa_name (resident: no 0x8000)
    uint8_t group;    // dPa_control_c::set's group: 0 normal, 1 normal P1, 2 toon
    Callback callback;
    std::string_view what;
};
// The game's own users of each: ID_AK_JT_ELEMENTSMOKE01 (d_a_obj_homensmoke, toon smoke with dPa_smokeEcallBack),
// ID_AK_JN_TORCH (d_a_lamp, d_a_syan, d_a_ep: the lamp and torch flame with dPa_followEcallBack), ID_IT_JN_KAKOMI_FIRE_A00
// (d_a_fire: a burning fire), ID_IT_JN_BM_HIBANA (d_a_bomb2: the fuse's sparks, setP1).
inline constexpr std::array<Effect, 4> kEffects{{
    {"smoke", 0x2027, 2, Callback::Smoke, "the game's toon smoke (a chimney, a smouldering fire)"},
    {"torch-flame", 0x01EA, 0, Callback::Follow, "a lamp's or torch's flame"},
    {"fire", 0x0461, 0, Callback::Follow, "a burning fire"},
    {"sparks", 0x0011, 1, Callback::Follow, "a fuse's sparks and embers"},
}};
inline const Effect* find(std::string_view name) {
    for (const auto& e : kEffects)
        if (e.name == name) return &e;
    return nullptr;
}
inline std::string names() {
    std::string s;
    for (const auto& e : kEffects) s += (s.empty() ? "" : ", ") + std::string(e.name);
    return s;
}
inline constexpr float kMinRate = 0.1f, kMaxRate = 4.f, kMinScale = 0.1f, kMaxScale = 8.f, kMaxOffset = 30000.f;

struct Vec { float x = 0, y = 0, z = 0; };
// "emitter": {effect, offset (in the actor's frame), rate (times the effect's own), scale, direction (where it blows:
// the emitter's direction, up by default), alpha}
struct Spec {
    bool enabled = false;
    const Effect* effect = nullptr;
    Vec offset{}, direction{0, 1, 0};
    bool has_direction = false;
    float rate = 1, scale = 1;
    uint8_t alpha = 255;
};
// The emitter's point: the offset turned by the actor's yaw (the game's s16 angle) around its position
inline Vec place(Vec position, int16_t yaw, Vec offset) {
    const double a = double(yaw) * 3.14159265358979323846 / 32768.0, s = std::sin(a), c = std::cos(a);
    return {float(position.x + offset.x * c + offset.z * s), float(position.y + offset.y), float(position.z - offset.x * s + offset.z * c)};
}
// A direction turned with the actor and made unit length (the emitter's direction is a unit vector); false when it has
// no length
inline bool direction(int16_t yaw, Vec d, Vec& out) {
    const Vec turned = place({0, 0, 0}, yaw, d);
    const double n = std::sqrt(double(turned.x) * turned.x + double(turned.y) * turned.y + double(turned.z) * turned.z);
    if (!(n > 1e-6)) return false;
    out = {float(turned.x / n), float(turned.y / n), float(turned.z / n)};
    return true;
}

// The emitter's block in the actor (kBlockBytes): the game's callback (dPa_smokeEcallBack is the larger, 0x20), the point
// and angle it follows, the scale passed at the set, the effect's own rate, and whether it runs.
inline constexpr uint32_t kCallback = 0, kPosition = 0x20, kAngle = 0x2C, kScale = 0x34, kBaseRate = 0x40, kRunning = 0x44, kBlockBytes = 0x48;
using Invoke = uint32_t (*)(Cpu*, uint32_t, std::initializer_list<uint32_t>);
// Sets the effect with the actor's callback in the block, once (true while it runs). room: the actor's room.
bool start(Cpu*, Invoke, uint32_t block, const Spec&, Vec position, int16_t yaw, int32_t room);
// Each step: the point it follows, its rate, scale and direction.
void step(uint32_t block, const Spec&, Vec position, int16_t yaw);
// At the actor's delete: the callback's end lets the emitter die out.
void stop(Cpu*, Invoke, uint32_t block, const Spec&);
uint32_t emitter_of(uint32_t block);  // the running emitter, 0 when it has none (its callback's end cleared it)
}  // namespace particle_emitter
