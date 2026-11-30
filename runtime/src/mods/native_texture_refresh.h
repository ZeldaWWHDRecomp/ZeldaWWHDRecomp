// SPDX-License-Identifier: MPL-2.0
// The one port hook on the native material refresh (027F50F8 ModelPipeline_l::updatePacketValues). Each draw of a
// model refreshes all of its private material texture references from the native runtime texture table, and the
// caller submits the materials right after this synchronous call returns. Owned per-instance textures
// (story_props for owned pots/barrels/crates, guest_actor_textures for guest-bound native actors) are re-bound by
// observers that run after the native original; each observer verifies its own instance and leaves every other
// model alone. Observers are registered at start-up, before install; no Draw-time registration.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
struct Cpu;
namespace native_texture_refresh {
using Observer = void (*)(Cpu*, uint32_t model);
uint32_t address();
void configure(void (*original)(Cpu*, uint32_t));
bool add(Observer);  // start-up only; at most 4
// Free (or already ours) at this address; install replaces it once and is idempotent.
bool available(const std::function<std::string(uint32_t)>& owner);
bool install(const std::function<std::string(uint32_t)>& owner, const std::function<void(uint32_t, void (*)(Cpu*))>& replace);
bool installed();
}  // namespace native_texture_refresh
