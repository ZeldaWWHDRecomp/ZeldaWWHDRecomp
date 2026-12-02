// SPDX-License-Identifier: MPL-2.0
// Boss bodies for original mod actors (SDK v3 preview): the manifest's "body" block and the pure rules the native
// glue (mod_actor_body.cpp) applies. A body adds, to a code-driven `kind: "mod"` actor:
//   ride       one collision mesh (box, cylinder or sphere, offset, on the actor's root or on one bone) that follows
//              the actor each logic step as moving background, so Link stands on it and is carried (dBgW +
//              dBgS_MoveBGProc_TypicalRotY, the floating world objects' riding);
//   hit_zones  up to 8 hit spheres on bones or root offsets; each Link hit reports zone, weapon and attack type to
//              the owner's on_hit (and to other mods' zone listeners when "shared");
//   freeze     a guest call stops the actor's animation and runtime motion, tints it frost blue and can make the
//              ride mesh solid only while frozen ("ride": {"when": "frozen"}).
// Nothing here touches game memory; everything is testable on the host.
#pragma once
#include "mod_json.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>
namespace mod_actor_body {
using mods::json::Value;
inline constexpr unsigned MaxZones=8;
inline constexpr float MaxZoneRadius=1000,MaxOffset=5000,MaxRideExtent=5000;
inline constexpr unsigned MaxFreezeFrames=1800;  // 60 s of 30 Hz logic
struct Point {float x=0,y=0,z=0;};
struct Zone {std::string bone;Point offset;float radius=50;};
struct Ride {bool enabled=false,frozen_only=false;std::string shape,bone,surface="stone";Point size,offset;float radius=0,height=0;};
struct Freeze {bool enabled=false;std::string clip;std::array<uint8_t,3> tint{200,232,255};unsigned max_frames=MaxFreezeFrames;};
struct Spec {
    Ride ride;std::vector<Zone> zones;Freeze freeze;bool shared=false;
    bool active()const{return ride.enabled||!zones.empty()||freeze.enabled;}
};
// The weapon a zone hit reports (wwhd_guest.h WWHD_WEAPON_*), from the attack type bits of the hitting collider.
enum class Weapon:uint32_t {Other=0,Sword=1,Boomerang=2,Arrow=3,Bomb=4,Hookshot=5,Hammer=6,Grapple=7,Fire=8,Wind=9};
// Hit flags (wwhd_guest.h WWHD_HIT_*).
enum HitFlag:uint32_t {FlagFrozen=1,FlagIce=2,FlagFire=4,FlagLight=8,FlagLink=16};
// dCcD attack type bits (the game's own enum, d_a_obj_leaves.h in the decomp)
namespace at {inline constexpr uint32_t Sword=0x2,Bomb=0x20,Boomerang=0x40,Fire=0x200,Arrow=0x4000,Hookshot=0x8000,Hammer=0x10000,
    FireArrow=0x40000,IceArrow=0x80000,LightArrow=0x100000,Wind=0x200000,Light=0x800000,Grapple=0x8000000;}
// The profiles whose hits a zone accepts: Link (his sword, hammer and spin) and the items he fires or throws.
namespace profile {inline constexpr uint16_t Link=0xA8,Hookshot=0xA9,Bomb=0x126,Boomerang=0x1B0,Grapple=0x1BE,Arrow=0x1D8;}
inline bool accepted_source(uint16_t p){return p==profile::Link||p==profile::Hookshot||p==profile::Bomb||p==profile::Boomerang||p==profile::Grapple||p==profile::Arrow;}
// The boomerang wins over the ice bit (the Rime Boomerang's frost throw is 0x80040), arrows over their element.
inline Weapon weapon(uint32_t type){
    if(type&at::Boomerang)return Weapon::Boomerang;if(type&(at::Arrow|at::FireArrow|at::IceArrow|at::LightArrow))return Weapon::Arrow;
    if(type&at::Hookshot)return Weapon::Hookshot;if(type&at::Grapple)return Weapon::Grapple;if(type&at::Bomb)return Weapon::Bomb;
    if(type&at::Hammer)return Weapon::Hammer;if(type&at::Sword)return Weapon::Sword;if(type&at::Wind)return Weapon::Wind;if(type&at::Fire)return Weapon::Fire;
    return Weapon::Other;
}
inline uint32_t hit_flags(uint32_t type,bool frozen,bool link){
    return (frozen?uint32_t(FlagFrozen):0u)|((type&at::IceArrow)?uint32_t(FlagIce):0u)|((type&(at::Fire|at::FireArrow))?uint32_t(FlagFire):0u)|
           ((type&(at::LightArrow|at::Light))?uint32_t(FlagLight):0u)|(link?uint32_t(FlagLink):0u);
}
// A point through a 3x4 row-major matrix (the game's Mtx: rotation/scale columns, translation in column 3).
inline Point transform(const float (&m)[12],Point p){
    return {m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3],m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7],m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11]};
}
// Freeze timer: frames left after one logic step; reports when it ran out this step.
struct FreezeTick {uint32_t left=0;bool thawed=false;};
inline FreezeTick freeze_tick(uint32_t left){if(!left)return {};return {left-1,left==1};}
// The frost tint of a frozen actor comes in over `frames` logic steps (0: at once): how much of it there is after `step`.
inline float tint_amount(uint32_t step,uint32_t frames){return !frames||step>=frames?1.f:float(step)/float(frames);}
// Attack zones: bits of zones (bit i = zone i+1) that hurt Link, and the damage in quarter hearts, as the combat actors' 1..4.
inline constexpr uint32_t MaxAttackDamage=4,AttackBlocked=0x100;
// seconds -> 30 Hz logic frames, bounded by the declared maximum; 0 for an invalid request.
inline uint32_t freeze_frames(float seconds,unsigned max_frames){
    if(!std::isfinite(seconds)||seconds<=0)return 0;const double frames=std::ceil(double(seconds)*30.0-1e-6);
    return frames<1?1u:frames>max_frames?0u:uint32_t(frames);
}
namespace detail {
inline bool keys(const Value&v,std::initializer_list<const char*> allowed){if(v.type!=Value::Object)return false;for(const auto&[key,value]:v.object){bool found=false;for(auto name:allowed)found|=key==name;if(!found)return false;}return true;}
inline bool scalar(const Value&v,float lo,float hi,float&out){if(v.type!=Value::Number||!std::isfinite(v.number)||v.number<lo||v.number>hi)return false;out=float(v.number);return true;}
inline bool point(const Value&v,float limit,Point&out){Point p;if(!keys(v,{"x","y","z"}))return false;
    for(auto [name,dst]:{std::pair{"x",&p.x},std::pair{"y",&p.y},std::pair{"z",&p.z}}){if(v.object.contains(name)&&!scalar(v.get(name),-limit,limit,*dst))return false;}out=p;return true;}
inline bool bone(const Value&v){if(v.type!=Value::String||v.text.empty()||v.text.size()>31)return false;const auto alpha=[](char c){return(c>='a'&&c<='z')||(c>='A'&&c<='Z');};
    if(!alpha(v.text[0]))return false;for(char c:v.text)if(!alpha(c)&&!(c>='0'&&c<='9')&&c!='_')return false;return true;}
inline bool clip(const Value&v){if(v.type!=Value::String||v.text.empty()||v.text.size()>32)return false;for(char c:v.text)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='.'||c=='-'))return false;return true;}
}
// The manifest's "body" block of a `kind: "mod"` actor. `skinned`: its model is skinned (bones and clips are checked
// against the model when the runtime declares it: mod_actor_body::prepare).
inline bool parse(const Value&v,bool skinned,Spec&out,std::string&why){
    using namespace detail;Spec s;
    if(!keys(v,{"ride","hit_zones","freeze","shared"}))return why="body takes ride, hit_zones, freeze and shared",false;
    if(v.object.contains("shared")){if(v.get("shared").type!=Value::Bool)return why="body shared must be true or false",false;s.shared=v.get("shared").boolean;}
    if(v.object.contains("ride")){
        const auto&r=v.get("ride");auto&ride=s.ride;
        if(!keys(r,{"shape","size","radius","height","offset","bone","surface","when"}))return why="body ride takes shape, size, radius, height, offset, bone, surface and when",false;
        ride.shape=r.get("shape").string();
        if(ride.shape=="box"){const auto&size=r.get("size");if(r.object.contains("radius")||r.object.contains("height")||!keys(size,{"x","y","z"})||size.object.size()!=3||!point(size,MaxRideExtent,ride.size)||ride.size.x<=0||ride.size.y<=0||ride.size.z<=0)return why="body ride box needs size x, y and z (0 < each <= 5000)",false;}
        else if(ride.shape=="cylinder"||ride.shape=="sphere"){
            if(r.object.contains("size")||!scalar(r.get("radius"),0,MaxRideExtent/2,ride.radius)||ride.radius<=0)return why="body ride radius must be 0 < r <= 2500",false;
            if(ride.shape=="cylinder"){if(!scalar(r.get("height"),0,MaxRideExtent,ride.height)||ride.height<=0)return why="body ride cylinder height must be 0 < h <= 5000",false;}
            else if(r.object.contains("height"))return why="body ride sphere takes no height",false;
        }else return why="body ride shape must be box, cylinder or sphere",false;
        if(r.object.contains("offset")&&!point(r.get("offset"),MaxOffset,ride.offset))return why="body ride offset must be within 5000 on each axis",false;
        if(r.object.contains("bone")){if(!skinned||!bone(r.get("bone")))return why="body ride bone needs a skinned model and a bone name",false;ride.bone=r.get("bone").text;}
        ride.surface=r.get("surface").string("stone");
        if(ride.surface!="stone"&&ride.surface!="grass"&&ride.surface!="wood"&&ride.surface!="sand"&&ride.surface!="metal"&&ride.surface!="ice")return why="body ride surface must be stone, grass, wood, sand, metal or ice",false;
        const std::string when=r.get("when").string("always");if(when!="always"&&when!="frozen")return why="body ride when must be always or frozen",false;
        ride.frozen_only=when=="frozen";ride.enabled=true;
    }
    if(v.object.contains("hit_zones")){
        const auto&list=v.get("hit_zones");if(list.type!=Value::Array||list.array.empty()||list.array.size()>MaxZones)return why="body hit_zones must list 1 to 8 spheres",false;
        for(const auto&z:list.array){Zone zone;
            if(!keys(z,{"bone","offset","radius"})||!scalar(z.get("radius"),0,MaxZoneRadius,zone.radius)||zone.radius<=0)return why="each hit zone needs a radius 0 < r <= 1000 (and optional bone, offset)",false;
            if(z.object.contains("bone")){if(!skinned||!bone(z.get("bone")))return why="a hit zone bone needs a skinned model and a bone name",false;zone.bone=z.get("bone").text;}
            if(z.object.contains("offset")&&!point(z.get("offset"),MaxOffset,zone.offset))return why="a hit zone offset must be within 5000 on each axis",false;
            s.zones.push_back(std::move(zone));}
    }
    if(v.object.contains("freeze")){
        const auto&f=v.get("freeze");auto&freeze=s.freeze;
        if(f.type==Value::Bool){freeze.enabled=f.boolean;}
        else{
            if(!keys(f,{"clip","tint","max_seconds"}))return why="body freeze takes clip, tint and max_seconds",false;
            if(f.object.contains("clip")){if(!skinned||!clip(f.get("clip")))return why="body freeze clip needs a skinned model and a clip id",false;freeze.clip=f.get("clip").text;}
            if(f.object.contains("tint")){const auto&t=f.get("tint");if(t.type!=Value::Array||t.array.size()!=3)return why="body freeze tint is [r, g, b] (0..255)",false;
                for(unsigned i=0;i<3;++i){float c=0;if(!scalar(t.array[i],0,255,c)||std::floor(c)!=c)return why="body freeze tint is [r, g, b] (0..255)",false;freeze.tint[i]=uint8_t(c);}}
            if(f.object.contains("max_seconds")){float seconds=0;if(!scalar(f.get("max_seconds"),0,60,seconds)||seconds<=0)return why="body freeze max_seconds must be 0 < s <= 60",false;freeze.max_frames=uint32_t(std::ceil(double(seconds)*30.0-1e-6));}
            freeze.enabled=true;
        }
    }
    if(s.ride.frozen_only&&!s.freeze.enabled)return why="body ride when frozen needs freeze",false;
    if(!s.active())return why="body declares nothing (ride, hit_zones or freeze)",false;
    out=std::move(s);why.clear();return true;
}
}
