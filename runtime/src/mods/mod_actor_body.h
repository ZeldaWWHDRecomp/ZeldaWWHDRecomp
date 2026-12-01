// SPDX-License-Identifier: MPL-2.0
// Native glue of mod actor bodies (mod_actor_body_manifest.h): the hit spheres (dCcD_Sph), the ride mesh (a dBgW
// registered as moving background, carried each logic step) and the freeze state. Called only by mod_actor.cpp on
// the game thread; every native object lives in the actor's own solid heap or instance memory, so full states keep it.
#pragma once
#include "mod_actor_body_manifest.h"
#include "story_world_collision_mesh.h"
#include "story_actor_identity.h"
#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>
struct Cpu;
namespace mod_actor_body {
// What a declaration's body resolves to against its model (bones by index, the ride mesh built once).
struct Runtime {
    bool active=false;std::shared_ptr<const story_world_collision::mesh::Mesh> ride;int ride_bone=-1;
    std::array<int,MaxZones> zone_bones{-1,-1,-1,-1,-1,-1,-1,-1};unsigned zones=0;
};
bool prepare(const Spec&,bool skinned,const std::vector<std::string>& joints,const std::vector<std::string>& clips,Runtime&,std::string& why);
// Extra bytes the actor's solid heap needs for the body (its block and ride mesh).
uint32_t heap_bytes(const Runtime&);
using Call=uint32_t(*)(Cpu*,uint32_t,std::initializer_list<uint32_t>);
// One actor: its address, its native status (dCcD_Stts), its model (bones), its root matrix, the spec and runtime.
struct Context {uint32_t actor=0,stts=0,model=0,matrix=0;const Spec* spec=nullptr;const Runtime* runtime=nullptr;const story_actors::identity::Fingerprint* identity=nullptr;Call call=nullptr;};
// Instance slots (inside mod_actor's instance; only bodies use them, never world objects): the body block's address.
inline constexpr uint32_t BlockSlot=0x1110,BlockMagic=0x42445931;  // 'BDY1'
// The block (solid heap): header, the sphere source buffer, then the spheres.
inline constexpr uint32_t Frozen=0x08,ZoneMask=0x0C,RideRegistered=0x10,FreezeFlags=0x14,Search=0x18,SphereSet=0x20,SavedClip=0x30,SavedLoop=0x34,
    Source=0x40,Spheres=0x80,SphereBytes=0x130,BlockBytes=Spheres+MaxZones*SphereBytes;
uint32_t block(uint32_t actor);  // 0 when the actor has no live body block
bool heap_create(Cpu*,const Context&);  // inside the heap callback, after the model: the block and the ride body
bool create(Cpu*,const Context&);       // after the native create: spheres constructed once; an "always" ride registered
struct ZoneHit {unsigned zone=0;uint32_t attack_type=0,attack_power=0,source_pid=0,weapon=0,flags=0;Point position,reaction;};
void consume(Cpu*,const Context&,std::vector<ZoneHit>&);       // execute: the zone hits of the last collision pass
void place(Cpu*,const Context&,uint32_t play);                 // execute: spheres to their bones, into this pass
bool move_ride(Cpu*,const Context&);                            // execute end: the ride body follows the actor
void clear_hits(Cpu*,const Context&);                           // full state restore
void tint(uint32_t actor,const Spec&);                          // draw: frost light on a frozen actor's tevStr
bool frozen(uint32_t actor);
uint32_t frozen_frames(uint32_t actor);
// Freeze for `frames` (1..max) or thaw (0). The frozen-only ride is registered/released here.
bool set_frozen(Cpu*,const Context&,uint32_t frames);
// One logic step of the freeze timer; true when it thawed this step.
bool tick(Cpu*,const Context&);
bool set_zone_mask(uint32_t actor,const Runtime&,uint32_t mask);
}
