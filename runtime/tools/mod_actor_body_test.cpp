// SPDX-License-Identifier: MPL-2.0
// Boss bodies (mod_actor_body): the manifest schema, the pure rules and the native glue against fake game natives
// (hit spheres made, placed on bones and read back; the ride body built, registered, moved and released; freeze).
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "mods/mod_actor_body.h"
#include "mods/story_world_collision_native.h"
#include "runtime.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
void log_msg(const char* fmt,...){va_list a;va_start(a,fmt);std::vfprintf(stderr,fmt,a);std::fputc('\n',stderr);va_end(a);}
namespace {
using namespace mod_actor_body;
using mods::json::Value;
Value parse_json(const std::string& text){return mods::json::parse(text);}
bool parse_body(const std::string& text,bool skinned,Spec& out,std::string& why){return parse(parse_json(text),skinned,out,why);}
void map(uint32_t at,uint32_t size){
#ifdef _WIN32
    assert(VirtualAlloc(mem::ptr(at),size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
#else
    assert(mmap(mem::ptr(at),size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=MAP_FAILED);
#endif
}
constexpr uint32_t Arena=0x20000000,A=Arena+0x1000,Play=Arena+0x10000,Heap=Arena+0x20000,Model=Arena+0x30000,ModelData=Arena+0x30100,
    Bones=Arena+0x30200,Link=Arena+0x40000,Boom=Arena+0x41000,Attack=Arena+0x42000,Status=Arena+0x42100;
uint32_t cursor=Arena+0x80000,body=0,registers=0,releases=0,moves=0;
std::vector<uint32_t> ccs;std::set<uint32_t> hit_spheres;std::map<uint32_t,uint32_t> hit_by;  // sphere -> source actor
std::map<uint32_t,uint32_t> attack_by;
float number(uint32_t a){return u32_as_f32(ld32(a));}
void number(uint32_t a,float v){st32(a,f32_as_u32(v));}
uint32_t fake(Cpu*,uint32_t fn,std::initializer_list<uint32_t> args){
    const uint32_t* p=args.begin();
    switch(fn){
    case 0x025200D4:return Play;
    case 0x027EC230:return Heap;
    case 0xF0000074:return 64u<<20;  // heap free
    case 0xF000007C:return 32u<<20;  // largest block
    case 0x0273AD10:{const uint32_t at=cursor;cursor=(cursor+p[0]+31)&~31u;return at;}
    case 0x024F23F4:body=cursor;cursor+=0xC0;st32(body,256);return body;
    case 0x0200A030:assert(p[0]==body&&p[2]==1&&p[3]==A+story_world_collision::native::Matrix);return 0;
    case 0x024EEA6C:{assert(p[0]==Play+0x12A0&&p[1]==body&&p[2]==A);st32(body,0);st32(p[0],body);st32(p[0]+4,1);st32(p[0]+8,ld32(A+4));st32(p[0]+12,A);++registers;return 0;}
    case 0x020087EC:assert(p[1]==body);st32(p[0]+4,0);st32(body,256);++releases;return 0;
    case 0x024F43DC:assert(p[0]==body);++moves;return 0;
    case 0x025166F0:std::memset(mem::ptr(p[0]),0,SphereBytes);st32(p[0]+0x128,0x5350);return p[0];  // dCcD_Sph ctor
    case 0x0251677C:assert(ld32(p[0]+0x128)==0x5350);st32(p[0]+0x28,ld32(p[1]+0x10));st32(p[0]+0x18,ld32(p[1]+0x14));number(p[0]+0x124,number(p[1]+0x3C));return 0;
    case 0x02018EDC:std::memcpy(mem::ptr(p[0]),mem::ptr(p[1]),16);return 0;  // cM3dGSph::Set
    case 0x0200E240:assert(p[0]==Play+0x26A4);ccs.push_back(p[1]);return 0;
    case 0x025162A4:return hit_spheres.count(p[0]);
    case 0x0251621C:hit_spheres.erase(p[0]);return 0;
    case 0x025160DC:return attack_by.count(p[0]);
    case 0x02516094:attack_by.erase(p[0]);return 0;
    case 0x02515BBC:return attack_by.count(p[0]-0x50)?attack_by[p[0]-0x50]:hit_by.count(p[0]-0x94)?hit_by[p[0]-0x94]:0;
    case 0x02516300:return Attack;
    case 0x025D54C4:for(auto& [sph,actor]:hit_by)if(ld32(actor+4)==p[0])st32(p[1],actor);return 1;
    }
    std::fprintf(stderr,"unexpected native %08X\n",fn);assert(false);return 0;
}
void manifest_tests(){
    Spec s;std::string why;
    assert(parse_body(R"({"ride":{"shape":"box","size":{"x":800,"y":40,"z":200},"offset":{"y":120},"surface":"wood"},
        "hit_zones":[{"bone":"head","radius":40,"offset":{"z":20}},{"radius":60}],"freeze":{"clip":"frozen","tint":[180,220,255],"max_seconds":10},"shared":true})",true,s,why));
    assert(s.ride.enabled&&!s.ride.frozen_only&&s.ride.size.x==800&&s.ride.offset.y==120&&s.ride.surface=="wood");
    assert(s.zones.size()==2&&s.zones[0].bone=="head"&&s.zones[0].offset.z==20&&s.zones[1].radius==60&&s.zones[1].bone.empty());
    assert(s.freeze.enabled&&s.freeze.clip=="frozen"&&s.freeze.tint[0]==180&&s.freeze.max_frames==300&&s.shared);
    assert(parse_body(R"({"freeze":true})",false,s,why)&&s.freeze.enabled&&s.freeze.max_frames==MaxFreezeFrames&&s.freeze.tint[1]==232);
    assert(parse_body(R"({"ride":{"shape":"cylinder","radius":100,"height":50,"when":"frozen"},"freeze":{}})",false,s,why)&&s.ride.frozen_only);
    const char* bad[]={
        R"({})",R"({"spin":1})",R"({"ride":{"shape":"cone","radius":1}})",R"({"ride":{"shape":"box","size":{"x":1,"y":1}}})",
        R"({"ride":{"shape":"box","size":{"x":6000,"y":1,"z":1}}})",R"({"ride":{"shape":"sphere","radius":10,"height":3}})",
        R"({"ride":{"shape":"box","size":{"x":1,"y":1,"z":1},"surface":"lava"}})",R"({"ride":{"shape":"sphere","radius":10,"when":"frozen"}})",
        R"({"hit_zones":[]})",R"({"hit_zones":[{"radius":0}]})",R"({"hit_zones":[{"radius":1},{"radius":1},{"radius":1},{"radius":1},{"radius":1},{"radius":1},{"radius":1},{"radius":1},{"radius":1}]})",
        R"({"hit_zones":[{"radius":10,"offset":{"x":9000}}]})",R"({"freeze":{"max_seconds":61}})",R"({"freeze":{"tint":[1,2]}})",R"({"freeze":{"tint":[1,2,300]}})",
        R"({"shared":1,"freeze":true})",R"({"freeze":false})"};
    for(const char* text:bad){Spec t;why.clear();assert(!parse_body(text,true,t,why)&&!why.empty());}
    // bones and clips need a skinned model
    assert(!parse_body(R"({"hit_zones":[{"bone":"head","radius":10}]})",false,s,why));
    assert(!parse_body(R"({"freeze":{"clip":"frozen"}})",false,s,why));
}
void rule_tests(){
    assert(weapon(0x2)==Weapon::Sword&&weapon(0x40)==Weapon::Boomerang&&weapon(0x80040)==Weapon::Boomerang&&weapon(0x4000)==Weapon::Arrow);
    assert(weapon(0x80000)==Weapon::Arrow&&weapon(0x20)==Weapon::Bomb&&weapon(0x8000)==Weapon::Hookshot&&weapon(0x10000)==Weapon::Hammer&&weapon(0x8000000)==Weapon::Grapple);
    assert(weapon(0x200000)==Weapon::Wind&&weapon(0x200)==Weapon::Fire&&weapon(0x80)==Weapon::Other);
    assert(hit_flags(0x80040,false,true)==(FlagIce|FlagLink)&&hit_flags(0x40000,true,false)==(FlagFire|FlagFrozen)&&hit_flags(0x100000,false,false)==FlagLight);
    assert(freeze_frames(1,MaxFreezeFrames)==30&&freeze_frames(0.01f,100)==1&&freeze_frames(61,MaxFreezeFrames)==0&&freeze_frames(-1,100)==0&&freeze_frames(NAN,100)==0);
    assert(freeze_tick(0).left==0&&!freeze_tick(0).thawed&&freeze_tick(1).thawed&&freeze_tick(5).left==4&&!freeze_tick(5).thawed);
    const float m[12]={0,0,1,10, 0,1,0,20, -1,0,0,30};const Point p=transform(m,{1,2,3});assert(p.x==13&&p.y==22&&p.z==29);
    assert(accepted_source(0xA8)&&accepted_source(0x1B0)&&!accepted_source(0x100));
}
void prepare_tests(){
    Spec s;std::string why;Runtime r;
    assert(parse_body(R"({"ride":{"shape":"box","size":{"x":800,"y":40,"z":200},"offset":{"y":100},"bone":"body","surface":"ice"},"hit_zones":[{"bone":"head","radius":40},{"radius":60}],"freeze":{"clip":"frozen"}})",true,s,why));
    assert(prepare(s,true,{"root","body","head"},{"idle","frozen"},r,why)&&r.active&&r.zones==2&&r.zone_bones[0]==2&&r.zone_bones[1]==-1&&r.ride_bone==1);
    assert(r.ride&&r.ride->minimum.y==80&&r.ride->maximum.y==120&&r.ride->minimum.x==-400&&r.ride->triangles.front().semantic==12);
    assert(heap_bytes(r)>BlockBytes);Runtime none;assert(heap_bytes(none)==0);
    Runtime bad;assert(!prepare(s,true,{"root","body"},{"idle","frozen"},bad,why)&&why.find("head")!=std::string::npos);
    assert(!prepare(s,true,{"root","body","head"},{"idle"},bad,why)&&why.find("frozen")!=std::string::npos);
}
void native_tests(){
    map(Arena,0x100000);map(0x101D4000,0x4000);
    for(unsigned code=0;code<32;++code)st32(0x101D51CC+code*4,code);  // the game's attribute conversion (identity is enough)
    st32(Heap+0xC,Heap+0x100);st32(Heap+0x100+0x74,0xF0000074);st32(Heap+0x100+0x7C,0xF000007C);
    st32(A+4,77);st16(A+0xE,0x7FFE);st8(A+0x326,3);
    const float root[12]={1,0,0,1000, 0,1,0,50, 0,0,1,-2000};for(unsigned i=0;i<12;++i)number(A+0x56C+i*4,root[i]);
    // the model: two bones; bone 1 ("head") 300 units above the root
    st32(Model+0x2C,ModelData);st32(ModelData+0x10,Bones);st16(ModelData+0x2C,2);
    for(unsigned b=0;b<2;++b){const float m[12]={1,0,0,1000, 0,1,0,50+300.f*b, 0,0,1,-2000};for(unsigned i=0;i<12;++i)number(Bones+b*48+i*4,m[i]);}
    Spec s;std::string why;Runtime r;story_actors::identity::Fingerprint identity{};identity[0]=9;
    assert(parse_body(R"({"ride":{"shape":"box","size":{"x":800,"y":40,"z":200},"when":"frozen"},"hit_zones":[{"bone":"head","radius":40,"offset":{"y":10}},{"radius":60,"offset":{"x":100}}],"freeze":{"max_seconds":2},"shared":true})",true,s,why));
    assert(prepare(s,true,{"root","head"},{"idle"},r,why));
    const Context x{A,A+0x3B8,Model,A+0x56C,&s,&r,&identity,fake};
    assert(block(A)==0&&!frozen(A));
    assert(heap_create(nullptr,x));const uint32_t b=block(A);assert(b&&ld32(b+ZoneMask)==3);
    assert(story_world_collision::native::stored(A,identity));
    assert(create(nullptr,x)&&registers==0);  // "when": "frozen": not solid yet
    const uint32_t s0=b+Spheres,s1=s0+SphereBytes;assert(ld32(s0+0x44)==A+0x3B8&&ld32(s1+0x28)==0xFFFFFFFFu&&number(s1+0x124)==60);
    assert(create(nullptr,x));  // a second create pass keeps the spheres
    place(nullptr,x,Play);assert(ccs.size()==2&&ccs[0]==s0&&ccs[1]==s1);
    assert(number(s0+0x118)==1000&&number(s0+0x11C)==360&&number(s0+0x120)==-2000&&number(s0+0x124)==40);
    assert(number(s1+0x118)==1100&&number(s1+0x11C)==50);
    assert(set_zone_mask(A,r,1)&&!set_zone_mask(A,r,4));ccs.clear();place(nullptr,x,Play);assert(ccs.size()==1&&ccs[0]==s0);
    // hits: Link's sword on zone 1, the boomerang on zone 2, an enemy's (refused) also on zone 2 later
    st32(Link+4,500);st16(Link+0xE,0xA8);st32(Boom+4,501);st16(Boom+0xE,0x1B0);
    st32(Attack+0x44,Status);st32(Status+0xC,Link);st32(Status+0x10,500);st32(Attack+0x10,0x2);st8(Attack+0x14,1);
    hit_spheres={s0};hit_by={{s0,Link}};st32(s0+0xA0,500);number(s0+0xCC,1000);number(s0+0xD0,360);number(s0+0xD4,-2000);
    std::vector<ZoneHit> hits;consume(nullptr,x,hits);assert(hits.size()==1&&hits[0].zone==1&&hits[0].weapon==uint32_t(Weapon::Sword)&&hits[0].flags==FlagLink&&hits[0].position.y==360&&hit_spheres.empty());
    st32(Status+0xC,Boom);st32(Status+0x10,501);st32(Attack+0x10,0x80040);hit_spheres={s1};hit_by={{s1,Boom}};st32(s1+0xA0,501);
    hits.clear();consume(nullptr,x,hits);assert(hits.size()==1&&hits[0].zone==2&&hits[0].weapon==uint32_t(Weapon::Boomerang)&&hits[0].flags==(FlagIce|FlagLink)&&hits[0].attack_type==0x80040);
    st16(Boom+0xE,0x100);hit_spheres={s1};hits.clear();consume(nullptr,x,hits);assert(hits.empty()&&hit_spheres.empty());  // not Link's
    // freeze: frozen-only ride registered, moved with the root, released at the thaw; the hit flag says frozen
    assert(!set_frozen(nullptr,x,61));assert(set_frozen(nullptr,x,2)&&frozen(A)&&frozen_frames(A)==2&&registers==1);
    assert(move_ride(nullptr,x)&&moves==1&&number(A+story_world_collision::native::Matrix+12)==1000);
    number(A+0x56C+12,1200);assert(move_ride(nullptr,x)&&moves==2&&number(A+story_world_collision::native::Matrix+12)==1200);
    st16(Boom+0xE,0x1B0);hit_spheres={s1};hits.clear();consume(nullptr,x,hits);assert(hits.size()==1&&(hits[0].flags&FlagFrozen));
    for(unsigned k=0;k<3;++k)st16(A+0x110+0xA0+k*2,100);number(A+0x110+0xA8,400);number(A+0x110+0xAC,2100);st32(b+Tint,10u<<16|5u);tint(A,s);assert(ld16(A+0x110+0xA0)==150&&number(A+0x110+0xA8)==200&&number(A+0x110+0xAC)==1500);  // half of the frost, half of the room's fog
    st32(b+Tint,0);tint(A,s);assert(ld16(A+0x110+0xA0)==200&&ld16(A+0x110+0xA4)==255&&number(A+0x110+0xAC)==900);
    assert(!tick(nullptr,x)&&frozen_frames(A)==1&&tick(nullptr,x)&&!frozen(A)&&releases==1);
    assert(move_ride(nullptr,x)&&moves==2);  // released: no moves
    st16(A+0x110+0xA0,7);tint(A,s);assert(ld16(A+0x110+0xA0)==7);  // not frozen: untouched
    assert(set_frozen(nullptr,x,30)&&registers==2&&set_frozen(nullptr,x,10)&&frozen_frames(A)==30&&set_frozen(nullptr,x,45)&&frozen_frames(A)==45);  // never shortened
    assert(set_frozen(nullptr,x,0)&&!frozen(A)&&releases==2);
    // attacking zones: attack and hit words per sphere, what they did, nothing while frozen or in a scene
    assert(!set_attack(A,r,4,1)&&!set_attack(A,r,1,0)&&!set_attack(A,r,1,5)&&set_attack(A,r,2,3)&&set_zone_mask(A,r,1));ccs.clear();place(nullptr,x,Play);
    assert(ccs.size()==2&&ld32(s0)==0&&ld32(s0+0x18)==0xF&&ld32(s1)==0xF&&ld32(s1+0x10)==0x800&&ld8(s1+0x14)==3&&ld32(s1+0x18)==0&&ld32(s1+0x28)==0);
    attack_by={{s1,Link}};st32(s1+0x54,1);consume_attacks(nullptr,x);assert(attack_done(A)==(2|AttackBlocked)&&attack_by.empty());st32(s1+0x54,0);consume_attacks(nullptr,x);assert(attack_done(A)==0);
    attack_by={{s1,Boom}};consume_attacks(nullptr,x);assert(attack_done(A)==0);attack_by={{s1,Link}};consume_attacks(nullptr,x);assert(attack_done(A)==2);
    {Context calm=x;calm.calm=true;ccs.clear();place(nullptr,calm,Play);assert(ccs.size()==1&&ccs[0]==s0);}
    assert(set_attack(A,r,0,0));ccs.clear();place(nullptr,x,Play);assert(ccs.size()==1);
    assert(tint_amount(0,30)==0&&tint_amount(15,30)==.5f&&tint_amount(30,30)==1&&tint_amount(0,0)==1);
    clear_hits(nullptr,x);assert(attack_done(A)==0);
    // a stale block (another process id) is not this actor's
    st32(A+4,78);assert(block(A)==0&&!frozen(A));
}
}
int main(){
    manifest_tests();rule_tests();prepare_tests();native_tests();
    std::puts("mod_actor_body ok");return 0;
}
