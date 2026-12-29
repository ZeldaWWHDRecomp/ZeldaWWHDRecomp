// SPDX-License-Identifier: MPL-2.0
// A mod stage room's point light (docs/mod-stages.md "Point lights") as the game's light record (LIGHT_INFLUENCE), the
// bytes the port keeps in guest memory and registers with dKy_plight_set. Big endian, as guest memory is.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include "mod_stages_manifest.h"

namespace mod_stages::lights {
// The HD game's LIGHT_INFLUENCE is longer than the decomp's 0x20 bytes: its dKy_setLight (0255E854), which hands every
// point light to the HD light manager (0273862C), also reads a float at +0x20 (scaled, passed beside the power). Every
// light of the game has 1.0 there (the lanterns, measured with their LIGHT_INFLUENCE in memory). A light of 0x20 bytes
// had whatever followed it there: lights cut off in a hard-edged disc, or weren't drawn at all.
inline constexpr uint32_t kBytes = 0x30;
inline constexpr uint32_t kHdField = 0x20;
inline constexpr uint32_t kIndex = 0x1C;  // the game's table index (dKy_plight_set writes it): left alone here

inline void put32(uint8_t* b, uint32_t at, uint32_t v) { b[at] = uint8_t(v >> 24), b[at + 1] = uint8_t(v >> 16), b[at + 2] = uint8_t(v >> 8), b[at + 3] = uint8_t(v); }
inline void putf(uint8_t* b, uint32_t at, float f) { uint32_t v; std::memcpy(&v, &f, 4); put32(b, at, v); }
inline void put16(uint8_t* b, uint32_t at, uint16_t v) { b[at] = uint8_t(v >> 8), b[at + 1] = uint8_t(v); }

// The light's record (kBytes at `b`) for this step: its position, its colour (s16; a lantern's red is 600, so intensity 1
// gives a full red that), power (the reach in game units) and fluctuation (a lantern's 250); off: no colour and no power.
inline void write(uint8_t* b, const Room::PointLight& l, bool on) {
    putf(b, 0x00, float(l.position.x));
    putf(b, 0x04, float(l.position.y));
    putf(b, 0x08, float(l.position.z));
    for (int k = 0; k < 3; ++k) put16(b, 0x0C + 2 * k, uint16_t(int16_t(on ? std::lround(l.colour[k] * l.intensity * 600.0 / 255.0) : 0)));
    put16(b, 0x12, 0);
    putf(b, 0x14, on ? float(l.radius_m * 100.0) : 0.0f);
    putf(b, 0x18, on ? float(l.flicker * 250.0) : 0.0f);
    putf(b, kHdField, 1.0f);
}
}  // namespace mod_stages::lights
