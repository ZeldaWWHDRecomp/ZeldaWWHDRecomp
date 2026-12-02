// SPDX-License-Identifier: MPL-2.0
#include "mod_actor_body.h"
#include "mod_actor_native_combat.h"
#include "story_world_collision_native.h"
#include "story_world_collision_proof.h"
#include "runtime.h"
#include "guest_addr.h"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace mod_actor_body {
namespace {
using story_world_collision::proof::address;
namespace native=story_world_collision::native;
// Game functions (functions.h names)
const uint32_t SphCt=GC(0x025166F0),SphSet=GC(0x0251677C),SphShapeSet=GC(0x02018EDC),ChkTgHit=GC(0x025162A4),ClrTgHit=GC(0x0251621C),
    GetTgHitObj=GC(0x02516300),ChkAtHit=GC(0x025160DC),ClrAtHit=GC(0x02516094),GetAc=GC(0x02515BBC),SearchById=GC(0x025D54C4),CcsSet=GC(0x0200E240),PlayGet=GC(0x025200D4),
    BgRegist=GC(0x024EEA6C),BgRelease=GC(0x020087EC),BgMove=GC(0x024F43DC),New=GC(0x0273AD10);
float number(uint32_t a){return u32_as_f32(ld32(a));}
void number(uint32_t a,float v){st32(a,f32_as_u32(v));}
bool matrix(uint32_t a,float (&m)[12]){for(unsigned i=0;i<12;++i){m[i]=number(a+i*4);if(!std::isfinite(m[i])||std::fabs(m[i])>1e7f)return false;}return true;}
// A bone's world matrix from the model's joint matrices (the same table look-at reads; last calc, one draw behind).
bool bone_matrix(uint32_t model,int bone,float (&m)[12]){
    if(bone<0||!address(model,0x30))return false;const uint32_t data=ld32(model+0x2C);if(!address(data,0x30))return false;
    const uint32_t matrices=ld32(data+0x10);if(unsigned(bone)>=ld16(data+0x2C)||!address(matrices,uint32_t(bone+1)*48))return false;
    return matrix(matrices+uint32_t(bone)*48,m);
}
bool frame(const Context&x,int bone,float (&m)[12]){return (bone>=0&&bone_matrix(x.model,bone,m))||matrix(x.matrix,m);}
uint32_t registry(Cpu*c,const Context&x){const uint32_t play=x.call(c,PlayGet,{});return play?play+0x12A0:0;}
bool ride_registered(Cpu*c,const Context&x){
    if(!x.runtime||!x.runtime->ride||!native::stored(x.actor,*x.identity))return false;
    return story_world_collision::proof::registered(registry(c,x),ld32(x.actor+native::State+4),x.actor);
}
// native::created without its world-object side effects (it clears the actor's own cylinder and attention).
bool ride_register(Cpu*c,const Context&x){
    using namespace story_world_collision;
    if(!x.runtime||!x.runtime->ride||!native::stored(x.actor,*x.identity))return false;
    const uint32_t reg=registry(c,x),body=ld32(x.actor+native::State+4),b=block(x.actor);
    if(proof::registered(reg,body,x.actor)){if(b)st32(b+RideRegistered,1);return true;}
    if(!address(reg,0x1404)||ld32(body)<RegistrySlots||!slots_available(proof::occupied(reg),1,16))return false;
    if(x.call(c,BgRegist,{reg,body,x.actor})||!proof::registered(reg,body,x.actor))return false;
    if(b)st32(b+RideRegistered,1);
    LOG("[mod_actor_body] ride registered actor=%08X pid=%u body=%08X slot=%u",x.actor,ld32(x.actor+4),body,ld32(body));return true;
}
void ride_release(Cpu*c,const Context&x){
    const uint32_t b=block(x.actor);if(b)st32(b+RideRegistered,0);
    if(!ride_registered(c,x))return;const uint32_t reg=registry(c,x),body=ld32(x.actor+native::State+4);
    x.call(c,BgRelease,{reg,body});LOG("[mod_actor_body] ride released actor=%08X body=%08X",x.actor,body);
}
uint16_t semantic(const std::string& surface){return surface=="grass"?1:surface=="wood"?2:surface=="sand"?3:surface=="metal"?4:surface=="ice"?12:0;}
}
bool prepare(const Spec& spec,bool skinned,const std::vector<std::string>& joints,const std::vector<std::string>& clips,Runtime& out,std::string& why){
    Runtime r;if(!spec.active()){out=r;return true;}
    auto bone=[&](const std::string& name,int& index){index=-1;if(name.empty())return true;if(!skinned)return false;
        const auto it=std::find(joints.begin(),joints.end(),name);if(it==joints.end())return false;index=int(it-joints.begin());return true;};
    if(spec.zones.size()>MaxZones){why="more than 8 hit zones";return false;}
    for(size_t i=0;i<spec.zones.size();++i)if(!bone(spec.zones[i].bone,r.zone_bones[i])){why="hit zone bone "+spec.zones[i].bone+" is not in the model";return false;}
    r.zones=unsigned(spec.zones.size());
    if(!spec.freeze.clip.empty()&&std::find(clips.begin(),clips.end(),spec.freeze.clip)==clips.end()){why="freeze clip "+spec.freeze.clip+" is not in the model";return false;}
    if(spec.ride.enabled){
        if(!bone(spec.ride.bone,r.ride_bone)){why="ride bone "+spec.ride.bone+" is not in the model";return false;}
        using namespace story_world_collision::mesh;Mesh m;
        if(!make_shape(spec.ride.shape,{spec.ride.size.x,spec.ride.size.y,spec.ride.size.z},spec.ride.radius,spec.ride.height,0,m,why))return false;
        const uint16_t surface=semantic(spec.ride.surface);for(auto& t:m.triangles)t.semantic=surface;
        for(auto& v:m.vertices){v.x+=spec.ride.offset.x;v.y+=spec.ride.offset.y;v.z+=spec.ride.offset.z;}
        m.minimum={1e9f,1e9f,1e9f};m.maximum={-1e9f,-1e9f,-1e9f};
        for(const auto& v:m.vertices){m.minimum={std::min(m.minimum.x,v.x),std::min(m.minimum.y,v.y),std::min(m.minimum.z,v.z)};m.maximum={std::max(m.maximum.x,v.x),std::max(m.maximum.y,v.y),std::max(m.maximum.z,v.z)};}
        if(!validate(m,why))return false;r.ride=std::make_shared<const Mesh>(std::move(m));
    }
    r.active=true;out=std::move(r);why.clear();return true;
}
uint32_t heap_bytes(const Runtime& r){return r.active?BlockBytes+64+(r.ride?uint32_t(story_world_collision::mesh::allocation_bytes(*r.ride)):0u):0u;}
uint32_t block(uint32_t actor){
    if(!address(actor,BlockSlot+12))return 0;const uint32_t b=ld32(actor+BlockSlot);
    return address(b,BlockBytes)&&ld32(b)==BlockMagic&&ld32(b+4)==ld32(actor+4)&&ld32(actor+BlockSlot+4)==BlockMagic?b:0;
}
bool heap_create(Cpu*c,const Context& x){
    if(!x.runtime||!x.runtime->active)return true;
    const uint32_t b=x.call(c,New,{BlockBytes});if(!address(b,BlockBytes))return false;
    std::memset(mem::ptr(b),0,BlockBytes);st32(b,BlockMagic);st32(b+4,ld32(x.actor+4));st32(b+ZoneMask,(1u<<x.runtime->zones)-1u);st32(b+SavedClip,0xFFFFFFFFu);
    st32(x.actor+BlockSlot,b);st32(x.actor+BlockSlot+4,BlockMagic);
    if(x.runtime->ride&&!native::heap_create(c,x.actor,*x.runtime->ride,*x.identity,x.call))return false;
    return true;
}
bool create(Cpu*c,const Context& x){
    if(!x.runtime||!x.runtime->active)return true;const uint32_t b=block(x.actor);if(!b)return false;
    for(unsigned i=0;i<x.runtime->zones;++i){
        const uint32_t sph=b+Spheres+i*SphereBytes,src=b+Source;
        if(ld32(sph+0x44)==x.stts)continue;  // constructed by an earlier create pass
        x.call(c,SphCt,{sph});std::memset(mem::ptr(src),0,0x40);
        // TG 0x0F: hits report back to the attack (no NoAtHitInfSet), so the Boomerang's aim locks onto a zone as onto an enemy
        st32(src+0x10,0xFFFFFFFFu);st32(src+0x14,0x0F);st32(src+0x18,0);st32(src+0x28,6);number(src+0x3C,x.spec->zones[i].radius);
        x.call(c,SphSet,{sph,src});st32(sph+0x44,x.stts);
    }
    if(x.runtime->ride&&!x.spec->ride.frozen_only&&!ride_register(c,x))LOG("[mod_actor_body] ride of actor %08X not registered (background slots or heap); it has no ride this time",x.actor);
    return true;
}
// what the attacking zones did in the last collision pass (Link's own code takes the damage and answers the shield)
void consume_attacks(Cpu*c,const Context& x){
    const uint32_t b=block(x.actor);if(!b)return;
    if(!ld32(b+AttackZones)&&!ld32(b+AttackDone))return;uint32_t done=0;
    for(unsigned i=0;i<x.runtime->zones;++i){
        const uint32_t sph=b+Spheres+i*SphereBytes;if(ld32(sph+0x44)!=x.stts||!x.call(c,ChkAtHit,{sph}))continue;
        const uint32_t actor=x.call(c,GetAc,{sph+0x50});if(address(actor,0x330)&&ld16(actor+0xE)==profile::Link)done|=(1u<<i)|((ld32(sph+0x54)&1)?AttackBlocked:0u);
        x.call(c,ClrAtHit,{sph});
    }
    st32(b+AttackDone,done);
}
void consume(Cpu*c,const Context& x,std::vector<ZoneHit>& hits){
    const uint32_t b=block(x.actor);if(!b)return;
    for(unsigned i=0;i<x.runtime->zones;++i){
        const uint32_t sph=b+Spheres+i*SphereBytes;if(ld32(sph+0x44)!=x.stts||!x.call(c,ChkTgHit,{sph}))continue;
        const uint32_t source_id=ld32(sph+0xA0),cached=x.call(c,GetAc,{sph+0x94}),attack=x.call(c,GetTgHitObj,{sph});
        st32(b+Search,0);x.call(c,SearchById,{source_id,b+Search});const uint32_t actor=ld32(b+Search);
        bool valid=actor==cached&&address(actor,0x330)&&ld32(actor+4)==source_id&&address(attack,0x48);
        if(valid){const uint32_t status=ld32(attack+0x44);valid=address(status,0x14)&&ld32(status+0xC)==actor&&ld32(status+0x10)==source_id&&accepted_source(ld16(actor+0xE));}
        ZoneHit hit;
        if(valid){
            hit.zone=i+1;hit.attack_type=ld32(attack+0x10);hit.attack_power=ld8(attack+0x14);hit.source_pid=source_id;
            hit.weapon=uint32_t(weapon(hit.attack_type));hit.flags=hit_flags(hit.attack_type,ld32(b+Frozen)!=0,true);
            hit.position={number(sph+0xCC),number(sph+0xD0),number(sph+0xD4)};hit.reaction={number(sph+0xC0),number(sph+0xC4),number(sph+0xC8)};
            valid=std::isfinite(hit.position.x)&&std::isfinite(hit.position.y)&&std::isfinite(hit.position.z)&&std::isfinite(hit.reaction.x)&&std::isfinite(hit.reaction.y)&&std::isfinite(hit.reaction.z);
        }
        x.call(c,ClrTgHit,{sph});  // the native clear always precedes the guest callback
        if(valid)hits.push_back(hit);
    }
}
void place(Cpu*c,const Context& x,uint32_t play){
    const uint32_t b=block(x.actor);if(!b||!play)return;const uint32_t mask=ld32(b+ZoneMask),attack=x.calm?0:ld32(b+AttackZones);
    for(unsigned i=0;i<x.runtime->zones;++i){
        const uint32_t sph=b+Spheres+i*SphereBytes;const bool hit=mask&(1u<<i),hurts=attack&(1u<<i);if((!hit&&!hurts)||ld32(sph+0x44)!=x.stts)continue;
        float m[12];if(!frame(x,x.runtime->zone_bones[i],m))continue;
        const auto& zone=x.spec->zones[i];const Point p=transform(m,zone.offset);
        if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))continue;
        number(b+SphereSet,p.x);number(b+SphereSet+4,p.y);number(b+SphereSet+8,p.z);number(b+SphereSet+12,zone.radius);
        x.call(c,SphShapeSet,{sph+0x118,b+SphereSet});st32(sph+0x18,hit?0x0F:0);st32(sph+0x28,hit?0xFFFFFFFFu:0);st32(sph+0x94,6);
        st32(sph,hurts?mod_actor_native_combat::kPhysicalAtFlags:0);st32(sph+0x10,hurts?mod_actor_native_combat::kPhysicalAtType:0);st8(sph+0x14,uint8_t(hurts?attack>>16:0));  // as a combat actor's attack cylinder
        x.call(c,CcsSet,{play+0x26A4,sph});
    }
}
bool move_ride(Cpu*c,const Context& x){
    if(!x.runtime||!x.runtime->ride)return true;if(!ride_registered(c,x))return true;
    float m[12];if(!frame(x,x.runtime->ride_bone,m))return true;
    for(unsigned i=0;i<12;++i)number(x.actor+native::Matrix+i*4,m[i]);
    x.call(c,BgMove,{ld32(x.actor+native::State+4)});return true;
}
void clear_hits(Cpu*c,const Context& x){
    const uint32_t b=block(x.actor);if(!b)return;
    for(unsigned i=0;i<x.runtime->zones;++i){const uint32_t sph=b+Spheres+i*SphereBytes;if(ld32(sph+0x44)==x.stts){x.call(c,ClrTgHit,{sph});x.call(c,ClrAtHit,{sph});}}
    st32(b+AttackDone,0);
}
void tint(uint32_t actor,const Spec& spec){
    const uint32_t b=block(actor);if(!b||!ld32(b+Frozen))return;const uint32_t tev=actor+0x110;
    // the game's frozen statues (enemy_ice) and the Rime Boomerang's floes: a pale fog over the model
    const uint32_t timer=ld32(b+Tint);const float k=tint_amount(timer&0xFFFF,timer>>16);auto mix=[k](float room,float frost){return k>=1?frost:room+(frost-room)*k;};
    for(unsigned i=0;i<3;++i)st16(tev+0xA0+i*2,uint16_t(int16_t(mix(float(int16_t(ld16(tev+0xA0+i*2))),spec.freeze.tint[i]))));st16(tev+0xA6,255);
    number(tev+0xA8,mix(number(tev+0xA8),0));number(tev+0xAC,mix(number(tev+0xAC),900));
}
bool frozen(uint32_t actor){const uint32_t b=block(actor);return b&&ld32(b+Frozen)!=0;}
uint32_t frozen_frames(uint32_t actor){const uint32_t b=block(actor);return b?ld32(b+Frozen):0;}
bool set_frozen(Cpu*c,const Context& x,uint32_t frames){
    const uint32_t b=block(x.actor);if(!b||!x.spec->freeze.enabled||frames>x.spec->freeze.max_frames)return false;
    const uint32_t left=ld32(b+Frozen);const bool was=left!=0;
    if(frames&&frames<left)return true;  // a freeze never shortens a longer one (another mod's shorter freeze); 0 thaws
    st32(b+Frozen,frames);
    if(x.runtime->ride&&x.spec->ride.frozen_only){if(frames&&!was&&!ride_register(c,x))LOG("[mod_actor_body] frozen ride of actor %08X not registered",x.actor);if(!frames&&was)ride_release(c,x);}
    return true;
}
bool tick(Cpu*c,const Context& x){
    const uint32_t b=block(x.actor);if(!b)return false;const auto t=freeze_tick(ld32(b+Frozen));st32(b+Frozen,t.left);
    if(const uint32_t timer=ld32(b+Tint);t.left&&(timer&0xFFFF)<(timer>>16))st32(b+Tint,timer+1);
    if(t.thawed&&x.runtime->ride&&x.spec->ride.frozen_only)ride_release(c,x);
    return t.thawed;
}
bool set_zone_mask(uint32_t actor,const Runtime& r,uint32_t mask){
    const uint32_t b=block(actor);if(!b||(mask>>r.zones))return false;st32(b+ZoneMask,mask);return true;
}
bool set_attack(uint32_t actor,const Runtime& r,uint32_t mask,uint32_t damage){
    const uint32_t b=block(actor);if(!b||(mask>>r.zones)||(mask&&(!damage||damage>MaxAttackDamage)))return false;st32(b+AttackZones,mask?mask|damage<<16:0);return true;
}
uint32_t attack_done(uint32_t actor){const uint32_t b=block(actor);return b?ld32(b+AttackDone):0;}
}
