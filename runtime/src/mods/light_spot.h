// SPDX-License-Identifier: MPL-2.0
// Mods: a lamp's lit spot drawn the way the game's searchlights draw theirs (wwhd_light_spot, docs/mod-sdk-v3.md
// "Light spots"). The Forsaken Fortress searchlight (d_a_obj_search, its _draw) lights the ground, the walls and Link
// with one of HD's directed lights: hdRenderCommandMgr_c::enqueueExtra (agl::LightPrepass::setDirected) with the spot's
// apex, its direction, a colour, a second colour (sead's black), a narrow cone (inner), its reach (outer), intensity 0
// and attenuation 0.3. Its apex stands far behind the lamp on the beam's line (l_spotHeight: 154 m in its own spot
// mode), so the cone is nearly a column and the lit disc keeps its size along the beam. A mod gives the lens, the
// spot on the ground and the disc's radius; this works out the game's numbers. Pure code (light_spot_test).
#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace light_spot {

inline constexpr float kBehind = 15421.91f;   // the apex behind the lens (Search's l_spotHeight, its own spot mode)
inline constexpr float kBeyond = 1000.f;      // the reach past the spot (Search: its length - offset + 1000)
inline constexpr float kAttenuation = 0.3f;   // Search's last argument (l_value_0_3)
inline constexpr float kMinRadius = 20.f, kMaxRadius = 5000.f;  // the lit disc's radius (game units)
inline constexpr float kMaxLength = 30000.f;  // lens to spot
inline constexpr unsigned kMaxSpots = 8;      // a mod's spots in one step
// How bright: the light's colour is in floats and lights more above 1 (measured: the directed light's own "intensity"
// above 0 puts the spot out and attenuation 1 nearly so; the colour times 2 or 4 makes the same pool brighter)
inline constexpr float kMinStrength = 0.1f, kMaxStrength = 4.f;

struct Spot {
    std::array<float, 3> apex{}, direction{};  // the light's place and its unit direction
    std::array<float, 4> color{};              // red, green, blue (0..1), alpha 1
    float inner = 0, outer = 0;                // the cone's width and its reach (setDirected's inner, outer)
};

// false (with nothing set) for a spot it can't draw: the lens on the spot, too far, or the radius out of range
inline bool make(const std::array<float, 3>& lens, const std::array<float, 3>& spot, float radius, uint32_t rgb, Spot& out, float strength = 1.f) {
    if (!std::isfinite(strength) || strength < kMinStrength || strength > kMaxStrength) return false;
    const float dx = spot[0] - lens[0], dy = spot[1] - lens[1], dz = spot[2] - lens[2];
    const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!std::isfinite(length) || length < 1.f || length > kMaxLength || !std::isfinite(radius) || radius < kMinRadius || radius > kMaxRadius) return false;
    out.direction = {dx / length, dy / length, dz / length};
    out.apex = {lens[0] - out.direction[0] * kBehind, lens[1] - out.direction[1] * kBehind, lens[2] - out.direction[2] * kBehind};
    out.color = {strength * float((rgb >> 16) & 0xFF) / 255.f, strength * float((rgb >> 8) & 0xFF) / 255.f, strength * float(rgb & 0xFF) / 255.f, 1.f};
    out.inner = std::atan(radius / (kBehind + length));  // the half angle that gives the radius at the spot
    out.outer = length + kBehind + kBeyond;
    return true;
}

}  // namespace light_spot
