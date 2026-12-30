// SPDX-License-Identifier: MPL-2.0
// Effects of enemies a mod or the editor puts where the game has none (#1166). The game's particle ids from
// 0x8000 come from the room's own set (Particle.bfres "PsceneNNN.jpc", NNN from the room's file list), which
// only holds what the room's own actors use: a placed Wizzrobe on Outset found none of its effects and cast
// invisible fire. As each room's set loads, the effects missing from it are copied in from the game's other sets.
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

struct Cpu;

namespace enemy_effects {

using Bytes = std::vector<uint8_t>;

// ---- pure part (unit-tested) ----
// `room` (a JPAC1-00 set) with every id of `ids` it lacks copied from the first of `donors` that has it,
// together with the textures that effect names. Empty: nothing to add, or a set is malformed.
Bytes merge(std::span<const uint8_t> room, const std::vector<std::span<const uint8_t>>& donors,
            const std::vector<uint16_t>& ids);

// Hooks the game's room set creation. Reads the sets from `particle_szs` once; `buffer`/`size` is guest
// memory for the merged set (one room set exists at a time).
bool install(const std::string& particle_szs, uint32_t buffer, uint32_t size, void (*original)(Cpu*, uint32_t),
             const std::function<std::string(uint32_t)>& owner,
             const std::function<void(uint32_t, void (*)(Cpu*))>& replace);
inline constexpr uint32_t kBufferBytes = 0x40000;

}
