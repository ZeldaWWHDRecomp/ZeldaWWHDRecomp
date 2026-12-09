#include <optional>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include "game_archive_copies.h"
#include "mod_actor_scene_room.h"
#include "mod_actor.h"
#include "particle_emitter.h"
#include <unordered_map>
#include "light_spot.h"
#include "story_world_collision_proof.h"
#include "story_world_collision_native.h"
#include <map>
#include <mutex>
#include "story_world_placement.h"
#include "story_world_motion.h"
#include "story_world_grapple.h"
#include "mod_actor_carry.h"
#include "native_actor_carry.h"
#include "mod_actor_combat_core.h"
#include "mod_actor_native_combat.h"
#include "mod_actor_knockback.h"
#include "mod_actor_attention.h"
#include "mod_actor_camera.h"
#include "story_enemy_ownership.h"
#include "story_enemy_projectiles.h"
#include "story_actor_identity.h"
#include "story_item_models.h"
#include "native_actor_profiles.h"
#include "mod_actor_shadow_proof.h"
#include "mod_actor_budget.h"
#include "actor_model_cache.h"
#include "mod_actor_motion.h"
#include "mod_actor_look_bounds.h"
#include "mod_actor_body.h"
#include "mod_actor_clip.h"
#include "mod_actor_pose.h"
#include "story_mail.h"
#include "guest_heap_query.h"
#include "runtime.h"
#include "guest_addr.h"
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <array>
#include <algorithm>
#include <vector>
#include <set>
namespace mod_actor { namespace {
// The extension is guest memory: model, resource phase and collision survive full states.
constexpr uint32_t Phase=0x3AC,Model=0x3B4,Stts=0x3B8,Cyl=0x3F4,Name=0x524,Safe=0x564,Matrix=0x56C,Source=0x59C,Talk=0x5E0,TalkStatus=0x5E4,HeapBaseline=0x630,HeapStarted=0x650,Morf=0x654,LookObject=0x658,LookVtable=0x660,LookAngles=0x670,Motion=0x67C,SavedMotion=0x74C,SceneLease=0x81C,SavedClip=0x820,SavedFrame=0x824,SavedLoop=0x828,ClipIndex=0x82C,ClipLoop=0x830,Radius=0x834,Height=0x838,CollisionFlags=0x83C,BehaviorHandle=0x840,Userdata=0x850,HitSequence=0x950,Ground=0x954,GroundReady=0x9A8,BehaviorCreated=0x9AC,HitPacket=0x9B0,PostObject=0x9F0,PostVtable=0x9F8,HeadAnchor=0xA08,UpperAnchor=0xA14,Combat=0xA20,AttackStts=0xA48,AttackCyl=0xA84,AttackSource=0xBB4,Heart=0xBF8,Knockback=0xC18,KnockbackLeft=0xC24,Quarantined=0xC28,CombatIdentity=0xC40,Acch=0xC80,AcchCircles=0xE44,AcchOld=0xF04,AcchSpeed=0xF10,AcchReady=0xF1C,Carry=0xF40,PieceSecond=0xF60,PieceAnimation=0xF64,CarryMotion=0xF70,Emitter=0x1040,Size=kInstanceBytes; // PieceSecond: a game piece's second model, PieceAnimation: its texture animation (pieces never carry)
// The rig block: what code does with a skinned model (the last step of its clip, the speed a scene or a freeze gives back),
// in the actor's own solid heap, so full states keep it. Its address is in the instance's last words (the body block's
// address is before them, mod_actor_body.h BlockSlot).
constexpr uint32_t RigSlot=0x1118,RigMagic=0x52494731,StepFrom=0x08,StepTo=0x0C,StepFlags=0x10,SceneSpeed=0x14,FreezeSpeed=0x18,Speed=0x1C,
    ShadedLight=0x20,LitLight=0x2C,LooksUsed=0x38,Posed=0x3C,Looks=0x40,LookBytes=0x18,Poses=Looks+look::kMaxMaterials*LookBytes,PoseBytes=44; // 'RIG1'
uint32_t rig_bytes(size_t bones){return Poses+uint32_t(bones)*PoseBytes;}
enum:uint32_t {StepFirst=1,StepWrapped=2,StepFinished=4,StepPlayed=8,StepBackwards=16};
struct Decl {std::string mod,archive;story_notebook::ManifestActor spec;int index;std::function<void()> talked;story_notebook::WorldPoint minimum,maximum;bool skinned=false;std::vector<std::string> clips;ModelRig rig;int head=-1,upper=-1;bool hits=false,posed=false;CombatRewardSink reward;story_actors::identity::Fingerprint fingerprint{};std::function<bool()> carry_break;TalkProvider talk_provider;std::shared_ptr<const story_world_collision::mesh::Mesh> collision;unsigned visual_role=0;std::vector<story_actors::identity::Fingerprint> visual_fingerprints;story_actors::identity::Fingerprint first_layout_fingerprint{};bool has_first_layout=false;bool removed=false;mod_actor_body::Runtime body;};
std::recursive_mutex world_mutex;std::string world_game_directory;PlacementProvider placement_provider;
std::map<std::pair<std::string,int>,story_world_placement::Index> placement_indexes;
std::vector<Decl> declarations;
std::map<std::string,std::vector<std::string>> piece_sets; // game piece set archive -> its models (slot i+1 = models[i])
std::map<std::string,std::vector<std::string>> piece_animations; // game piece set archive -> its texture animations (slot models.size()+1+j)
std::map<std::pair<std::string,int>,PieceDraw> piece_draws;
// a placed piece, or the distant view of an island ground (a visual variant whose model is in a piece set)
const story_actors::identity::Fingerprint& world_identity(uint32_t a,const Decl&d);
// any declaration whose model is a registered part set: a game piece, an island ground's distant view, a kit model (also as a distant model)
const PieceDraw* piece_draw(const Decl& d){auto found=piece_draws.find({d.archive,d.index});return found==piece_draws.end()?nullptr:&found->second;}
std::map<std::pair<std::string,std::string>,std::shared_ptr<const story_world_collision::mesh::Mesh>> collision_models;
struct ArchiveMeasurement {const Decl* declaration=nullptr;uint32_t heap=0,info=0;};
thread_local ArchiveMeasurement* archive_measurement=nullptr;
uint32_t scratch=0,heap_callback=0,look_callback=0,post_callback=0;BehaviorSink behavior_sink;CreateFailureSink create_failure_sink;std::set<std::pair<uint32_t,uint32_t>> restored;bool installed=false,world_profile_ready=false,editor_live=false;uint32_t grapple_storage_address=0;bool grapple_installed=false;
void(*original)(Cpu*,uint32_t)=nullptr;
uint32_t(*invoke)(Cpu*,uint32_t,std::initializer_list<uint32_t>)=nullptr;
uint32_t talk_actor=0;std::u16string text;std::function<void()> talk_completed;bool custom_talk=false;
uint32_t call(Cpu*c,uint32_t f,std::initializer_list<uint32_t> a){return invoke(c,f,a);}
struct KeepCpu{Cpu* cpu;Cpu saved;explicit KeepCpu(Cpu*c):cpu(c),saved(*c){}~KeepCpu(){*cpu=saved;}};
uint32_t heap_size(Cpu*c,uint32_t h){return guest_heap::size(c,h,invoke);}
uint32_t heap_free(Cpu*c,uint32_t h){return guest_heap::free_size(c,h,invoke);}

bool talk_trace(){const char* value=std::getenv("WWHD_MOD_ACTOR_TALK_TRACE");return value&&std::strcmp(value,"1")==0;}
bool heap_trace(){const char* value=std::getenv("WWHD_MOD_ACTOR_HEAPS");return value&&std::strcmp(value,"1")==0;}
using HeapSnapshot=std::array<std::pair<uint32_t,uint32_t>,4>;
HeapSnapshot heaps(Cpu*c){HeapSnapshot out{};const uint32_t getter[]={GC(0x025E3268),GC(0x025E2FBC),GC(0x025EE048),GC(0x025EE060)};for(unsigned i=0;i<4;++i){out[i].first=call(c,getter[i],{});out[i].second=heap_free(c,out[i].first);}return out;}
// WWHD_MOD_ACTOR_HEAPS=1 also samples the four game heaps every 15 logic ticks: their size, free bytes and the
// lowest free seen in the current stage and room (the building budget's measurements; nothing else reads it)
// the heaps the game loads archives into (backing) and builds their resource tables in (table): measured only while
// the game hands them over (a stage's heap may be gone later), the lowest free per stage and room
struct SeenHeap{uint32_t pointer=0;std::string name;uint32_t size=0,free=0,low=~0u,total=0;};
std::vector<SeenHeap> seen_heaps;
void seen_heap(Cpu*c,uint32_t h,const char* use){if(!guest_heap::readable(h,0x10))return;KeepCpu keep(c);SeenHeap* s=nullptr;for(auto&x:seen_heaps)if(x.pointer==h)s=&x;
    if(!s){if(seen_heaps.size()>=24)return;seen_heaps.push_back({h,std::string(use)+std::to_string(seen_heaps.size())});s=&seen_heaps.back();LOG("[heap_sample] new heap %08X used for %s",h,use);}
    s->size=heap_size(c,h);s->free=heap_free(c,h);s->total=call(c,GC(0x027EC1FC),{h});s->low=std::min(s->low,s->free);}
void heap_sample_now(Cpu*c){
    static unsigned tick=0,samples=0;static std::string where;static std::array<uint32_t,4> low{},size{};
    if(++tick%15)return;KeepCpu keep(c);const char* names[]={"archive","game","zelda","command"};
    const uint32_t play=GD(0x1046F0B0),link=ld32(play+GI(0x5B34));
    const std::string stage(reinterpret_cast<const char*>(mem::ptr(play+0x5134)),strnlen(reinterpret_cast<const char*>(mem::ptr(play+0x5134)),8));
    const int room=(!(link&3)&&link>=mem::kMem2Start&&link<=mem::kMem2End-0x330&&ld16(link+0xE)==0xA8)?int(int8_t(ld8(link+0x326))):-1;
    const std::string key=stage+"/"+std::to_string(room);const HeapSnapshot now=heaps(c);
    auto dump=[&](const char* what){for(unsigned i=0;i<4;++i)LOG("[heap_sample] %s where=%s heap=%s pointer=%08X size=%u free=%u low=%u used_peak=%u tick=%u",what,where.c_str(),names[i],now[i].first,size[i],now[i].second,low[i],size[i]>low[i]?size[i]-low[i]:0,tick);
        for(const auto&h:seen_heaps)if(h.low!=~0u)LOG("[heap_sample] %s where=%s heap=%s pointer=%08X size=%u free=%u low=%u total_free=%u tick=%u (at its last use)",what,where.c_str(),h.name.c_str(),h.pointer,h.size,h.free,h.low,h.total,tick);};
    if(key!=where){if(!where.empty())dump("leave");where=key;samples=0;for(unsigned i=0;i<4;++i){low[i]=now[i].second;size[i]=heap_size(c,now[i].first);}for(auto&h:seen_heaps)h.low=~0u;}
    for(unsigned i=0;i<4;++i)low[i]=std::min(low[i],now[i].second);
    if(++samples%20==0)dump("at");
}
void report_heaps(uint32_t a,const char* stage,const HeapSnapshot& before,const HeapSnapshot& after){const char* names[]={"archive","game","zelda","command"};for(unsigned i=0;i<4;++i)LOG("[mod_actor_heaps] actor=%08X stage=%s heap=%s pointer=%08X free_before=%u free_after=%u delta=%lld",a,stage,names[i],after[i].first,before[i].second,after[i].second,static_cast<long long>(before[i].second)-after[i].second);}
constexpr uint32_t RecordStart=512,RecordStride=28;
static_assert(RecordStart+128*RecordStride<=kScratchBytes);
uint32_t record(size_t i){return scratch+RecordStart+uint32_t(i)*RecordStride;}
// A declaration added while the game runs (the world editor) whose archive is loaded already: the
// archive's measurements were taken when it loaded, for the declarations of that time.
void inherit_measurements(size_t i){if(!scratch||i>=declarations.size())return;for(size_t j=0;j<declarations.size();++j)if(j!=i&&declarations[j].archive==declarations[i].archive)for(uint32_t field:{8u,12u})st32(record(i)+field,std::max(ld32(record(i)+field),ld32(record(j)+field)));}
void model_cost(const Decl* own,uint32_t field,uint32_t bytes){for(size_t i=0;i<declarations.size();++i)if(declarations[i].archive==own->archive){const uint32_t at=record(i)+field;st32(at,std::max(ld32(at),bytes));}}
bool check_budget(Cpu*c,uint32_t actor,std::string& why){
    std::vector<budget::Record> records;records.reserve(declarations.size());
    for(size_t i=0;i<declarations.size();++i){const auto& d=declarations[i];const uint32_t r=record(i),a=ld32(r);
        const bool active=a&&ld32(a+4)==ld32(r+4)&&own_profile(ld16(a+0xE))&&ld8(a+0x3AA)==1&&ld32(a+0xB0)==i+1;
        std::memcpy(mem::ptr(scratch+400),d.archive.c_str(),d.archive.size()+1);st32(scratch+472,scratch+400);st32(scratch+476,GD(0x10012504));
        const bool loaded=call(c,GC(0x02612504),{ld32(GD(0x101F4F7C)),scratch+472})!=0;
        records.push_back({d.mod,d.archive,(d.visual_role&&active?int(int8_t(ld8(a+0x326))):int(d.spec.room)),ld32(r+8),ld32(r+12),ld32(r+16),ld32(r+24)+uint32_t(d.spec.grapple_points.size())*(story_world_grapple::kProxyBytes+64),loaded,active,piece_sets.contains(d.archive),d.rig.high});
    }
    budget::Usage usage;const int room=int8_t(ld8(actor+0x326));
    const bool ok=budget::check(records,room,usage,why);
    if(heap_trace())LOG("[mod_actor_budget] actor=%08X room=%d game_heap_bytes=%llu limit=%llu accepted=%u",actor,room,static_cast<unsigned long long>(usage.room),static_cast<unsigned long long>(budget::RoomLimit),unsigned(ok));
    return ok;
}
Decl* declaration(uint32_t a){auto t=ld32(a+0xB0);return t&&t<=declarations.size()?&declarations[t-1]:nullptr;}
// a boss body's native context (mod_actor_body.h); defined below the instance layout users
mod_actor_body::Context body_context(uint32_t a,const Decl&d);
// ---- the framing camera (mod_actor_camera.h)
camera::Frame camera_frame_state;uint32_t camera_raised_body=0;float camera_saved_distance=0;
// the player's camera body (dCam_getBody): play + 0x5AF8 is the camera info array (0x34 bytes each), play + 0x5B30
// the player's camera index; the dCamera_c is at its camera process + 0x248
uint32_t camera_body(uint32_t play){
    if(!play)return 0;const int8_t index=int8_t(ld8(play+GI(0x5B30)));if(index<0||index>3)return 0;
    const uint32_t process=ld32(play+GI(0x5AF8)+uint32_t(index)*0x34);
    return process>=mem::kMem2Start&&process<=mem::kMem2End-0x8E0-0x248?process+0x248:0;
}
void camera_release(uint32_t play,uint32_t process){
    const uint32_t body=camera_body(play);if(!body)return;
    if(ld32(body+camera::LockId)==process)st32(body+camera::LockId,0xFFFFFFFFu);  // the game's ForceLockOff(id)
    if(camera_raised_body==body)st32(body+camera::LockOffDistance,f32_as_u32(camera_saved_distance));
    camera_raised_body=0;
}
// a camera type of the game by its name (dCamera_c::GetCameraTypeFromCameraName), or NoType
uint32_t camera_type_index(const std::string& name){
    if(name.empty()||name.size()>=camera::TypeNameBytes)return camera::NoType;
    const uint32_t count=ld32(GD(0x10049348));if(count==0||count>=camera::NoType)return camera::NoType;
    for(uint32_t i=0;i<count;++i){const uint32_t at=GD(0x10049350)+i*camera::TypeStride;bool same=true;
        for(size_t k=0;k<=name.size()&&same;++k)same=ld8(at+uint32_t(k))==(k<name.size()?uint8_t(name[k]):0);if(same)return i;}
    return camera::NoType;
}
void camera_apply(uint32_t play,uint32_t a,camera::Point local){
    const uint32_t body=camera_body(play);if(!body)return;
    const auto focus=camera::world({u32_as_f32(ld32(a+0x314)),u32_as_f32(ld32(a+0x318)),u32_as_f32(ld32(a+0x31C))},int16_t(ld16(a+0x32A)),local);
    for(unsigned i=0;i<3;++i){const float v=i==0?focus.x:i==1?focus.y:focus.z;st32(a+0x37C+i*4,f32_as_u32(v));st32(a+0x390+i*4,f32_as_u32(v));}  // eyePos, attention_info.position
    if(camera_raised_body!=body){camera_saved_distance=u32_as_f32(ld32(body+camera::LockOffDistance));camera_raised_body=body;}
    if(camera_frame_state.type!=camera::NoType&&ld32(body+camera::ForcedType)==camera::NoType){  // the game's SetTypeForce(type, actor)
        st32(body+camera::ForcedType,camera_frame_state.type);st32(body+camera::ForcedTarget,a);}
    if(!camera_frame_state.lock){if(ld32(body+camera::LockId)==ld32(a+4))st32(body+camera::LockId,0xFFFFFFFFu);return;}
    if(camera_saved_distance<camera::kFrameDistance)st32(body+camera::LockOffDistance,f32_as_u32(camera::kFrameDistance));
    st32(body+camera::LockId,ld32(a+4));st32(body+camera::LockActor,a);st32(body+camera::LockTimer,0);  // the game's ForceLockOn(id)
}
bool valid_actor(uint32_t a){
    if(a<0x10000000u||a>=0xC0000000u||!scratch||!own_profile(ld16(a+0xE))||ld8(a+0x3AA)!=1)return false;
    const uint32_t token=ld32(a+0xB0);if(!token||token>declarations.size())return false;
    if(ld16(a+0xE)!=(declarations[token-1].spec.world_profile()?kWorldProfile:kProfile))return false;
    if((declarations[token-1].spec.combat_enabled||declarations[token-1].spec.carry_enabled)&&!story_actors::identity::matches(mem::ptr(a+CombatIdentity),declarations[token-1].fingerprint))return false;
    if(declarations[token-1].visual_role&&!story_actors::identity::matches(mem::ptr(a+CombatIdentity),declarations[token-1].fingerprint))return false;
    return ld32(record(token-1))==a&&ld32(record(token-1)+4)==ld32(a+4);
}
float number(uint32_t at){return u32_as_f32(ld32(at));}
// Actor cull distances (cullSizeFar, a multiple of the game's own, about 5000 units): an island ground or a kit
// model is seen from anywhere in its square (up to about 70000 units away), a distant view from the squares
// around its own (up to about 150000).
constexpr float kGroundCullFar=16.f,kDistantCullFar=32.f;
// A model's own "cull_far" reaches past the clipper's far plane (mDoLib_clipper, the J3D draw's own cut): it draws with
// the clipper's far set to its distance (about 5000 units a cull unit), as the distant views draw with the sea's far.
constexpr float kCullUnit=5000.f;
void number(uint32_t at,float value){st32(at,f32_as_u32(value));}
story_notebook::WorldPoint point(uint32_t at){return {number(at),number(at+4),number(at+8)};}
void point(uint32_t at,story_notebook::WorldPoint value){number(at,value.x);number(at+4,value.y);number(at+8,value.z);}
motion::Point motion_point(story_notebook::WorldPoint p){return {p.x,p.y,p.z};}
combat::Config combat_config(const Decl&d){const auto&v=d.spec.combat;return {v.health,float(v.invulnerability_frames),float(v.flinch.frames),float(v.stun.frames),float(v.death.frames),float(v.attack.active_frames),float(v.attack.cooldown_frames)};}
combat::State read_combat(uint32_t a){const uint32_t p=a+Combat;return {ld32(p),ld32(p+4),ld32(p+8),ld32(p+12),ld32(p+16),number(p+20),number(p+24),number(p+28),number(p+32),number(p+36)};}
void write_combat(uint32_t a,const combat::State&s){const uint32_t p=a+Combat;const uint32_t words[]={s.version,s.phase,s.health,s.last_sequence,s.reward};for(unsigned i=0;i<5;++i)st32(p+i*4,words[i]);const float timers[]={s.invulnerability_left,s.reaction_left,s.death_left,s.active_left,s.cooldown_left};for(unsigned i=0;i<5;++i)number(p+20+i*4,timers[i]);}
bool combat_blocked(uint32_t a){return ld32(a+Quarantined)||ld32(a+SceneLease)||ld16(a+0xF8)==1;}
void transform(uint32_t);
MotionState read_motion(uint32_t);void write_motion(uint32_t,const MotionState&);
carry::State read_carry(uint32_t a){const uint32_t p=a+Carry;return {ld32(p),ld32(p+4),ld32(p+8),ld32(p+12),ld32(p+16),number(p+20),number(p+24),number(p+28)};}
void write_carry(uint32_t a,const carry::State&s){const uint32_t p=a+Carry;st32(p,s.version);st32(p+4,s.phase);st32(p+8,s.pid);st32(p+12,s.link_pid);st32(p+16,s.frames);number(p+20,s.vx);number(p+24,s.vy);number(p+28,s.vz);}
bool carry_busy(uint32_t a){return declaration(a)->spec.carry_enabled&&(ld32(a+Carry+4)!=0||(ld32(a+0x2E0)&0x2000));}
bool carry_link(Cpu*c,uint32_t link,uint32_t a){
    if(a<mem::kMem2Start||a>mem::kMem2End-Size||!valid_actor(a)||!declaration(a)->spec.carry_enabled||link<mem::kMem2Start||link>mem::kMem2End-0x65F4||ld16(link+0xE)!=0xA8||ld32(link+0x65A0)!=ld32(a+4)||ld32(link+0x65A4)!=a)return false;
    KeepCpu saved(c);const uint32_t play=call(c,GC(0x025200D4),{});if(!play||ld32(play+GI(0x5B34))!=link)return false;
    st32(scratch+80,0);call(c,GC(0x025D54C4),{ld32(a+4),scratch+80});return ld32(scratch+80)==a;
}
// Denial-only authority: the actual Link keep must match a retained SDK tuple.
// Native search distinguishes a live private actor from a stale/recycled tuple.
// Neither bad configuration nor stale identity grants actor mutation.
bool clear_invalid_carry_keep(Cpu*c,uint32_t link,uint32_t a,bool stale_only=false){
    if(!c||!scratch||a<mem::kMem2Start||a>mem::kMem2End-Size||link<mem::kMem2Start||link>mem::kMem2End-0x65F4||ld16(link+0xE)!=0xA8||ld32(link+0x65A4)!=a)return false;
    const uint32_t pid=ld32(link+0x65A0);if(!pid||pid==0xFFFFFFFFu)return false;
    bool retained=false;for(size_t i=0;i<declarations.size();++i)if(ld32(record(i))==a&&ld32(record(i)+4)==pid){retained=true;break;}if(!retained)return false;
    KeepCpu saved(c);const uint32_t play=call(c,GC(0x025200D4),{});if(!play||ld32(play+GI(0x5B34))!=link)return false;
    st32(scratch+80,0);call(c,GC(0x025D54C4),{pid,scratch+80});const uint32_t resolved=ld32(scratch+80);
    // A stale SDK tuple cannot authorize writes to a retail process reusing its
    // address. A genuinely current retail keep is delegated normally.
    if(resolved==a&&(stale_only||!own_profile(ld16(a+0xE))||ld32(a+4)!=pid))return false;
    // Native clearData only writes this keep's PID/pointer. With the keep empty,
    // freeGrabItem cannot dereference/cancel either the invalid or recycled actor.
    call(c,GC(0x023DC63C),{link+0x65A0});return ld32(link+0x65A0)==0xFFFFFFFFu&&ld32(link+0x65A4)==0;
}
bool carry_attach_allowed(Cpu*c,uint32_t link,uint32_t a){
    if(!carry_link(c,link,a)||!(ld32(a+0x2E0)&0x2000)||ld32(a+SceneLease)||ld32(a+Quarantined))return false;
    const auto state=read_carry(a);return carry::valid(state,ld32(a+4))&&(state.phase==0||(state.phase==1&&state.link_pid==ld32(link+4)));
}
bool deny_carry(uint32_t a){
    if(a<mem::kMem2Start||a>mem::kMem2End-Size||!own_profile(ld16(a+0xE)))return false;
    if(!valid_actor(a))return true;const auto*d=declaration(a);const auto state=read_carry(a);
    return !d->spec.carry_enabled||(ld32(a+0x2E0)&0x2000)||ld32(a+SceneLease)||ld32(a+Quarantined)||!carry::valid(state,ld32(a+4))||state.phase!=0;
}
// The hit cylinder's TG flags: set, hit by enemy/player/other attacks. A combat actor (an enemy) also reports hits
// back to the attack (no cCcD_TgSPrm_NoAtHitInfSet 0x10), as the game's enemies do: the plain Boomerang's aim
// line locks a target only through that report (daBoomerang_c::rockLineCallback is the line's AT hit callback).
template<class D> uint32_t target_sprm(const D* d){return d->spec.combat_enabled?0x0Fu:0x1Fu;}
void carry_quarantine(uint32_t a){auto state=read_carry(a);carry::quarantine(state);write_carry(a,state);st32(a+Quarantined,1);st32(a+0x39C,0);}
void carry_attach(Cpu*c){
    const uint32_t link=c->r[3];if(link>=mem::kMem2Start&&link<=mem::kMem2End-0x65F4){const uint32_t candidate=ld32(link+0x65A4);if(candidate>=mem::kMem2Start&&candidate<=mem::kMem2End-Size){
        const bool private_actor=own_profile(ld16(candidate+0xE));
        if(private_actor&&!carry_attach_allowed(c,link,candidate)){
            if(clear_invalid_carry_keep(c,link,candidate)){Cpu reset=*c;reset.r[3]=link;original(&reset,GC(0x023DCF8C));original(c,GC(0x0240A41C));}return;
        }
        if(!private_actor&&clear_invalid_carry_keep(c,link,candidate,true)){Cpu reset=*c;reset.r[3]=link;original(&reset,GC(0x023DCF8C));original(c,GC(0x0240A41C));return;}
    }}original(c,GC(0x0240A41C));KeepCpu returned(c);
    if(link<mem::kMem2Start||link>mem::kMem2End-0x65F4)return;const uint32_t a=ld32(link+0x65A4);
    if(!carry_link(c,link,a)||!(ld32(a+0x2E0)&0x2000))return;
    auto state=read_carry(a);if(!carry::valid(state,ld32(a+4))){carry_quarantine(a);return;}
    if(state.phase==0){if(!carry::hold(state,ld32(a+4),ld32(link+4))){carry_quarantine(a);return;}write_motion(a+CarryMotion,read_motion(a+Motion));auto stopped=read_motion(a+Motion);stopped.enabled=false;write_motion(a+Motion,stopped);write_carry(a,state);}
    else if(state.phase!=1||state.link_pid!=ld32(link+4)){carry_quarantine(a);return;}
    st32(a+0x39C,0);transform(a);
}
void carry_release(Cpu*c){
    const uint32_t link=c->r[3];uint32_t a=0;carry::State state;bool own=false,thrown=false;float forward=0,up=0;int16_t yaw=0;
    if(link>=mem::kMem2Start&&link<=mem::kMem2End-0x65F4){a=ld32(link+0x65A4);own=carry_link(c,link,a);if(own){state=read_carry(a);own=carry::valid(state,ld32(a+4))&&state.phase==1&&state.link_pid==ld32(link+4);if(own){forward=number(a+0x370);up=number(a+0x340);yaw=int16_t(ld16(a+0x322));thrown=ld32(link+0x65F0)==0x71&&std::fabs(forward-19.f)<.01f&&std::fabs(up-34.f)<.01f;}}}
    if(a>=mem::kMem2Start&&a<=mem::kMem2End-Size&&own_profile(ld16(a+0xE))&&!own){if(clear_invalid_carry_keep(c,link,a))original(c,GC(0x023DCF8C));return;}
    if(!own&&a>=mem::kMem2Start&&a<=mem::kMem2End-Size&&clear_invalid_carry_keep(c,link,a,true)){original(c,GC(0x023DCF8C));return;}
    original(c,GC(0x023DCF8C));KeepCpu returned(c);
    if(!own||!valid_actor(a))return;
    if(ld32(link+0x65A4)==a||(ld32(a+0x2E0)&0x2000)||!carry::release(state,thrown,forward,up,yaw)){carry_quarantine(a);return;}
    write_carry(a,state);if(!thrown)write_motion(a+Motion,read_motion(a+CarryMotion));
}
bool source_identity(const mod_actor_native_combat::SourceIdentity&i){return valid_actor(i.actor)&&declaration(i.actor)->spec.combat_enabled&&ld32(i.actor+4)==i.pid&&i.generation==ld32(i.actor+0xB0)&&i.epoch==i.pid&&i.heart_state==i.actor+Heart;}
mod_actor_knockback::Context knockback_context(uint32_t a){return {a,ld32(a+4),a+Acch,a+AcchCircles,a+AcchOld,a+AcchSpeed};}
bool knockback_identity(const mod_actor_knockback::Context&x){return valid_actor(x.actor)&&(declaration(x.actor)->spec.combat_enabled||declaration(x.actor)->spec.carry_enabled)&&ld32(x.actor+4)==x.pid&&x.acch==x.actor+Acch&&x.circles==x.actor+AcchCircles&&x.old_position==x.actor+AcchOld&&x.speed==x.actor+AcchSpeed;}
attention::Priority combat_priority(uint32_t a){if(!valid_actor(a))return attention::Priority::None;const auto*d=declaration(a);if(!d->spec.combat_enabled||combat_blocked(a))return attention::Priority::None;const auto state=read_combat(a);if(!combat::valid(state,combat_config(*d))||!combat::alive(state))return attention::Priority::None;switch(d->spec.combat.target_priority){case 0:return attention::Priority::Low;case 1:return attention::Priority::Normal;case 2:return attention::Priority::High;default:return attention::Priority::None;}}
story_enemy_ownership::ModCollider classify_combat_collider(uint32_t object){
    using Role=story_enemy_ownership::ModCollider;
    if(object<0x10000000u||object>=0xC0000000u-0x130)return Role::Foreign;
    const auto classify_owned=[&](uint32_t a)->Role{
        const auto*d=declaration(a);if(!d||!d->spec.combat_enabled||!valid_actor(a)||combat_blocked(a))return Role::Invalid;
        const auto state=read_combat(a);if(!combat::valid(state,combat_config(*d))||!combat::alive(state))return Role::Invalid;
        const uint32_t expected=object==a+Cyl?a+Stts:object==a+AttackCyl?a+AttackStts:0;
        if(!expected||ld32(object+0x44)!=expected||ld32(expected+0xC)!=a||ld32(expected+0x10)!=ld32(a+4))return Role::Invalid;
        if(object==a+Cyl)return Role::Body;
        if(!combat::attacking(state)||ld32(object)!=mod_actor_native_combat::kPhysicalAtFlags||ld32(object+0x10)!=mod_actor_native_combat::kPhysicalAtType||ld8(object+0x14)!=d->spec.combat.attack.damage||ld8(object+0x6F)!=0)return Role::Invalid;
        return Role::Attack;
    };
    // Claimed exact objects remain denial-owned when their Stts is damaged.
    // A retail process genuinely reusing the allocation is left untouched.
    if(scratch)for(size_t i=0;i<declarations.size();++i){if(!declarations[i].spec.combat_enabled)continue;const uint32_t a=ld32(record(i));if(a<0x10000000u||a>=0xC0000000u-Size||!own_profile(ld16(a+0xE))||(object!=a+Cyl&&object!=a+AttackCyl))continue;
        if(ld32(record(i)+4)!=ld32(a+4)){const auto*current=declaration(a);if(current&&!current->spec.combat_enabled)continue;}
        return classify_owned(a);
    }
    const uint32_t status=ld32(object+0x44);if(status<0x10000000u||status>=0xC0000000u-0x14)return Role::Foreign;
    const uint32_t a=ld32(status+0xC);if(a<0x10000000u||a>=0xC0000000u-Size||!own_profile(ld16(a+0xE)))return Role::Foreign;
    const auto*d=declaration(a);if(d&&!d->spec.combat_enabled)return Role::Foreign;
    return classify_owned(a);
}
// Opt-in proof bookkeeping only: bounded host storage, never simulation state.
struct HeadingProof {uint32_t actor=0,process=0;uint64_t serial=0;bool selected=false;};
std::array<HeadingProof,128> heading_proofs{};
bool heading_enabled(){static const bool enabled=[](){const char*v=std::getenv("WWHD_MOD_ACTOR_HEADING_TRACE");return v&&std::strcmp(v,"1")==0;}();return enabled;}
uint64_t heading_start(){static const uint64_t start=[](){const char*v=std::getenv("WWHD_MOD_ACTOR_HEADING_START");return v?std::min<uint64_t>(std::strtoull(v,nullptr,10),1000000):0;}();return start;}
HeadingProof* heading_proof(uint32_t actor){if(!heading_enabled())return nullptr;const uint32_t process=ld32(actor+4);for(auto&entry:heading_proofs)if(entry.actor==actor&&entry.process==process)return &entry;for(auto&entry:heading_proofs)if(!entry.actor){entry={actor,process,0,false};return &entry;}return nullptr;}
void heading_execute(uint32_t actor){auto*p=heading_proof(actor);if(!p||!p->selected)return;const auto position=point(actor+0x314);const auto morf=ld32(actor+Morf);
    LOG("[mod_actor_heading] phase=execute actor=%08X process=%u serial=%llu yaw=%d pos=%.6f,%.6f,%.6f clipframe=%.6f",actor,p->process,static_cast<unsigned long long>(p->serial),int(int16_t(ld16(actor+0x32A))),double(position.x),double(position.y),double(position.z),morf?double(number(morf+0x9C)):0.);
}
struct HeadingExecuteScope {uint32_t actor;bool complete=false;explicit HeadingExecuteScope(uint32_t a):actor(a){static unsigned remaining=1024;if(auto*p=heading_proof(a)){++p->serial;p->selected=p->serial>=heading_start()&&remaining;if(p->selected)--remaining;}}~HeadingExecuteScope(){if(complete)heading_execute(actor);}};
void heading_movement(uint32_t actor,int before,const motion::Move&m){auto*p=heading_proof(actor);if(!p||!p->selected)return;
    LOG("[mod_actor_heading] phase=path actor=%08X process=%u serial=%llu before=%d after=%d target=%.9f traveled=%.9f status=%u",actor,p->process,static_cast<unsigned long long>(p->serial),before,int(int16_t(ld16(actor+0x32A))),double(m.yaw),double(m.traveled),unsigned(m.status));
}
void heading_draw(uint32_t actor,int before,uint32_t model){static unsigned remaining=2048;auto*p=heading_proof(actor);if(!p||!p->selected||!remaining)return;--remaining;
    const uint32_t joints=ld32(model+0x2C),matrix=joints?ld32(joints+0x10):0;const double yaw=matrix?std::atan2(double(number(matrix+8)),double(number(matrix+40))):0.;
    LOG("[mod_actor_heading] phase=draw actor=%08X process=%u serial=%llu before=%d after=%d rootyaw=%.9f rootvalid=%u",actor,p->process,static_cast<unsigned long long>(p->serial),before,int(int16_t(ld16(actor+0x32A))),yaw,unsigned(matrix!=0));
}
// flags: 1 loop, 2 finished, 4 enabled, 0x100 back and forth, 0x200 walking back, 0x400 pauses,
// 0x800 standing in a pause; bits 16..31 the pause timer
MotionState read_motion(uint32_t at){MotionState m;m.count=ld32(at);m.next=ld32(at+4);m.speed=number(at+8);const auto flags=ld32(at+12);m.loop=flags&1;m.finished=flags&2;m.enabled=flags&4;m.bounce=flags&0x100;m.reverse=flags&0x200;m.pauses=flags&0x400;m.waiting=flags&0x800;m.timer=flags>>16;for(unsigned i=0;i<16;++i)m.points[i]=point(at+16+12*i);return m;}
void write_motion(uint32_t at,const MotionState&m){st32(at,m.count);st32(at+4,m.next);number(at+8,m.speed);st32(at+12,(m.loop?1:0)|(m.finished?2:0)|(m.enabled?4:0)|(m.bounce?0x100:0)|(m.reverse?0x200:0)|(m.pauses?0x400:0)|(m.waiting?0x800:0)|(std::min(m.timer,0xFFFFu)<<16));for(unsigned i=0;i<16;++i)point(at+16+12*i,m.points[i]);}
bool emit(Cpu*c,uint32_t a,BehaviorEvent event,const Hit*hit=nullptr){
    if(!valid_actor(a))return false;Identity id;const auto*d=declaration(a);id={d->mod,d->spec.id,ld32(a+0xB0),ld32(a+4)};
    if(d->visual_role||!behavior_sink)return true;behavior_sink(c,a,event,hit);return resolve(c,id)==a&&(!(d->spec.combat_enabled||d->spec.carry_enabled)||!ld32(a+Quarantined));
}
void pre_joint(Cpu*c){
    const uint32_t self=c->r[3],a=self?ld32(self+4):0,index=c->r[4],info=c->r[5];
    if(valid_actor(a)&&info>=0x10000000u&&info<0xC0000000u){const auto*d=declaration(a);constexpr double scale=32768.0/motion::Pi,rad=motion::Pi/32768.;
        const bool head=int(index)==d->head,upper=int(index)==d->upper;
        if(head||upper){const auto& limits=d->spec.look_at;const double yaw_limit=(head?limits.yaw_degrees:limits.upper_yaw_degrees)*motion::Pi/180;
            double yaw=int16_t(ld16(info+0xE))*rad+number(a+LookAngles+(head?0:8));yaw=std::clamp(yaw,-yaw_limit,yaw_limit);
            st16(info+0xE,uint16_t(int32_t(yaw*scale)));
            if(head){const double pitch_limit=limits.pitch_degrees*motion::Pi/180;double pitch=int16_t(ld16(info+0xC))*rad-number(a+LookAngles+4);pitch=std::clamp(pitch,-pitch_limit,pitch_limit);st16(info+0xC,uint16_t(int32_t(pitch*scale)));}
            const uint32_t anchor=a+(head?HeadAnchor:UpperAnchor);for(unsigned k=0;k<3;++k)number(anchor+4*k,float(int16_t(ld16(info+0xC+2*k))*rad));
        }
    }c->r[3]=1;
}
uint32_t rig_block(uint32_t a){const uint32_t b=ld32(a+RigSlot);return story_world_collision::proof::address(b,Poses)&&ld32(b)==RigMagic&&ld32(b+4)==ld32(a+4)&&ld32(a+RigSlot+4)==RigMagic?b:0;}
// ---- bones moved by code (mod_actor_pose.h): in the rig block, per actor
pose::Bone read_pose(uint32_t b,unsigned i){const uint32_t p=b+Poses+i*PoseBytes;pose::Bone x;x.flags=ld32(p);x.weight=number(p+4);for(unsigned k=0;k<4;++k)x.rotation[k]=number(p+8+4*k);for(unsigned k=0;k<3;++k)x.translation[k]=number(p+24+4*k);x.scale=number(p+36);return x;}
void write_pose(uint32_t b,unsigned i,const pose::Bone& x){const uint32_t p=b+Poses+i*PoseBytes;st32(p,x.flags);number(p+4,x.weight);for(unsigned k=0;k<4;++k)number(p+8+4*k,x.rotation[k]);for(unsigned k=0;k<3;++k)number(p+24+4*k,x.translation[k]);number(p+36,x.scale);}
// One pass of the game's clip evaluation over a posed actor's skeleton (game thread): where each bone is in the actor's
// space, and the clip's own values of the bones that were changed. The game blends the next clip from the values it keeps,
// so they are put back after the pass: code's part never goes into a blend, and never in twice.
struct PosePass {
    struct Kept {unsigned bone;pose::Local local;};
    uint32_t actor=0;std::array<pose::Place,kMaxBones> places;std::array<Kept,kMaxBones> kept;unsigned count=0,bones=0;
} pose_pass;
pose::Local read_local(uint32_t morf,unsigned i){pose::Local l;const uint32_t t=ld32(morf+0xA8)+i*32,q=ld32(morf+0xAC)+i*16;for(unsigned k=0;k<4;++k)l.rotation[k]=number(q+4*k);for(unsigned k=0;k<3;++k){l.scale[k]=number(t+4*k);l.translation[k]=number(t+0x14+4*k);}return l;}
void write_local(uint32_t morf,unsigned i,const pose::Local& l){const uint32_t t=ld32(morf+0xA8)+i*32,q=ld32(morf+0xAC)+i*16;for(unsigned k=0;k<4;++k)number(q+4*k,l.rotation[k]);for(unsigned k=0;k<3;++k){number(t+4*k,l.scale[k]);number(t+0x14+4*k,l.translation[k]);}}
void pose_joint(uint32_t a,const Decl& d,uint32_t b,uint32_t morf,unsigned i){
    if(i>=d.rig.joint_parents.size()||i>=kMaxBones)return;auto& pass=pose_pass;if(i==0){pass.actor=a;pass.count=0;pass.bones=0;}
    if(pass.actor!=a||pass.bones!=i)return;
    const int parent=d.rig.joint_parents[i];const pose::Place above=parent>=0?pass.places[size_t(parent)]:pose::Place{};
    const auto clip=read_local(morf,i);const auto bone=read_pose(b,i);auto now=clip;
    if(bone.flags&&bone.weight>0){now=pose::apply(clip,bone,above);pass.kept[pass.count++]={i,clip};write_local(morf,i,now);}
    pass.places[i]=pose::child(above,now);pass.bones=i+1;
}
void pose_done(uint32_t a,uint32_t morf){
    auto& pass=pose_pass;if(pass.actor!=a)return;
    while(pass.count){const auto& k=pass.kept[--pass.count];write_local(morf,k.bone,k.local);}
    // where code put the bones decides whether the actor is in view: around all of them, as far as the skin reaches
    if(pass.bones)if(const auto*d=declaration(a);d&&d->rig.reach>0){for(unsigned k=0;k<3;++k){float low=1e30f,high=-1e30f;for(unsigned i=0;i<pass.bones;++i){low=std::min(low,pass.places[i].position[k]);high=std::max(high,pass.places[i].position[k]);}
        const float scale=number(a+0x330+k*4);number(a+0x34C+k*4,(low-d->rig.reach)*scale);number(a+0x358+k*4,(high+d->rig.reach)*scale);}}
    pass.actor=0;
}
void step_joint(uint32_t a,uint32_t morf,unsigned i);  // (below morph_from)
void post_joint(Cpu*c){
    const uint32_t self=c->r[3],a=self?ld32(self+4):0,index=c->r[4];
    if(valid_actor(a)){const auto*d=declaration(a);const uint32_t rig=rig_block(a);const bool head=int(index)==d->head,upper=int(index)==d->upper;const uint32_t morf=ld32(a+Morf),quaternions=morf?ld32(morf+0xAC):0;
        if((head||upper)&&quaternions&&index<d->rig.joint_names.size()){const uint32_t at=quaternions+index*16,anchor=a+(head?HeadAnchor:UpperAnchor);look_bounds::Quaternion input,output;look_bounds::Euler reference;for(unsigned k=0;k<4;++k)input[k]=number(at+4*k);for(unsigned k=0;k<3;++k)reference[k]=number(anchor+4*k);const auto&limits=d->spec.look_at;
            if(look_bounds::project(input,reference,(head?limits.yaw_degrees:limits.upper_yaw_degrees)*motion::Pi/180,limits.pitch_degrees*motion::Pi/180,head,output)){for(unsigned k=0;k<4;++k)if(output[k]!=input[k])number(at+4*k,float(output[k]));}
            else {if(!std::all_of(reference.begin(),reference.end(),[](double v){return std::isfinite(v);}))reference={0,0,0};const auto fallback=look_bounds::quaternion(reference);for(unsigned k=0;k<4;++k)number(at+4*k,float(fallback[k]));}
        }
        if(morf&&index<d->rig.joint_step.size()&&d->rig.joint_step[index])step_joint(a,morf,index);
        if(rig&&ld32(rig+Posed)&&morf)pose_joint(a,*d,rig,morf,index);
    }c->r[3]=1;
}
void result(Cpu*c,uint32_t r){c->r[3]=r;}
void fail_create(uint32_t actor){const uint32_t token=ld32(actor+0xB0);if(scratch&&token&&token<=128)st8(scratch+256+token-1,1);if(auto*d=declaration(actor);d&&d->spec.combat_enabled){st32(actor+Quarantined,1);number(actor+Combat+32,0);st32(actor+0x39C,0);}LOG("[mod_actor] create failed actor=%08X token=%u; retry deferred until room reload",actor,token);}
// A create phase that failed for a reason the editor should say (once per failure; fail_create keeps it from retrying).
void create_failed(uint32_t a,const std::string& why){const auto*d=declaration(a);fail_create(a);if(!d)return;LOG("[mod_actor] %s:%s is not in the game: %s",d->mod.c_str(),d->spec.id.c_str(),why.c_str());if(create_failure_sink)create_failure_sink(d->mod,d->spec.id,why);}
// The game's resource table (ResourceControlHD at 101F4F28, its archive pool at +0x14) and its load task (ResLoadTask
// at 101F4F54: one reference per resLoad request, its reference tree at +0xE0, a reference node's count at +0x18).
// Both key archives by the CRC of the name (0273B264), and both trees are searched with 0260ACC8.
uint32_t archive_hash(Cpu*c,uint32_t name){return call(c,GC(0x0273B264),{name,uint32_t(std::strlen(reinterpret_cast<const char*>(mem::ptr(name))))});}
uint32_t find_node(Cpu*c,uint32_t tree,uint32_t hash){st32(scratch+480,hash);return call(c,GC(0x0260ACC8),{tree,ld32(tree),scratch+480});}
bool archive_mounted(Cpu*c,uint32_t name){const uint32_t control=ld32(GD(0x101F4F28));return control&&find_node(c,control+0x14,archive_hash(c,name))!=0;}
// dComIfG_resLoad completes when the load task has run the request, also when the archive could not be mounted (its
// file could not be read, or the backing heap refused it): the table then has no archive, only the task's reference
// for this request. The game's release of the last reference ends in deleteRes (02607138), which reads the table's
// node without a check, so dComIfG_resDelete in the delete phase crashed on such an actor (SIGBUS at 0, #281).
// Release exactly what the request made: one reference; on the last one, forget the request's id (0260F61C) as
// deleteRes does after the archive and heaps that were never made here. The phase goes back to 0, as after a load
// that never completed, so the delete phase's dComIfG_resDelete has nothing to release, like the game's own actors
// whose resLoad failed; a later create (room reload, the editor) requests the archive anew.
void release_unmounted(Cpu*c,uint32_t a){
    const uint32_t task=ld32(GD(0x101F4F54)),hash=archive_hash(c,a+Name);
    if(const uint32_t node=task?find_node(c,task+0xE0,hash):0){const uint32_t count=ld32(node+0x18);if(count>1)st32(node+0x18,count-1);else call(c,GC(0x0260F61C),{task,hash});}
    st32(a+Phase+4,0);
}
void transform(uint32_t a){
    constexpr float radians=float(3.14159265358979323846/32768.0);
    const float x=float(int16_t(ld16(a+0x328)))*radians;
    const float y=float(int16_t(ld16(a+0x32A)))*radians;
    const float z=float(int16_t(ld16(a+0x32C)))*radians;
    const float cx=std::cos(x),sx=std::sin(x),cy=std::cos(y),sy=std::sin(y),cz=std::cos(z),sz=std::sin(z);
    // Native mDoMtx_ZXYrotS builds RY * RX * RZ (025F1AA4); translation stays in world space.
    const float m[12]={cy*cz+sy*sx*sz,-cy*sz+sy*sx*cz,sy*cx,u32_as_f32(ld32(a+0x314)),
                      cx*sz,cx*cz,-sx,u32_as_f32(ld32(a+0x318)),
                      -sy*cz+cy*sx*sz,sy*sz+cy*sx*cz,cy*cx,u32_as_f32(ld32(a+0x31C))};
    for(int i=0;i<12;++i)st32(a+Matrix+i*4,f32_as_u32(m[i]));
    if(const auto* d=declaration(a)){
        const float minimum[]={d->minimum.x,d->minimum.y,d->minimum.z},maximum[]={d->maximum.x,d->maximum.y,d->maximum.z};
        for(unsigned i=0;i<3;++i){const float scale=u32_as_f32(ld32(a+0x330+i*4));st32(a+0x34C+i*4,f32_as_u32(minimum[i]*scale));st32(a+0x358+i*4,f32_as_u32(maximum[i]*scale));}
    }
    const uint32_t model=ld32(a+Model);
    for(const uint32_t m:{model,declaration(a)&&piece_draw(*declaration(a))?ld32(a+PieceSecond):0u})if(m){for(int i=0;i<3;++i)st32(m+0xBC+i*4,ld32(a+0x330+i*4));for(int i=0;i<12;++i)st32(m+0xC8+i*4,ld32(a+Matrix+i*4));}
}
// Native morf evaluation temporarily selects a calculator and frame on shared
// archive resources. Restore those exact words before another instance can draw.
struct PoseScope {
    uint32_t root=0,animation=0,root_value=0,frame=0,calculator=0,current_model=0;
    explicit PoseScope(uint32_t morf){
        const uint32_t model=ld32(morf+0x90),data=model?ld32(model+0xAC):0;
        root=data?ld32(data+8):0;animation=ld32(morf+0x94);
        if(root)root_value=ld32(root+0x14);if(animation)frame=ld32(animation);
        calculator=ld32(GD(0x104B4628));current_model=ld32(GD(0x104B462C));
    }
    ~PoseScope(){if(root)st32(root+0x14,root_value);if(animation)st32(animation,frame);st32(GD(0x104B4628),calculator);st32(GD(0x104B462C),current_model);}
};
uint32_t create_morf(Cpu* c,uint32_t data,uint32_t animation){
    // guest_call opens a0x40-byte PPC frame; its outgoing stack arguments are
    // below the incoming SP. Keep the caller's bytes intact after construction.
    if(c->r[1]<0x40)return 0;
    const uint32_t args=c->r[1]-0x40+8;std::array<uint32_t,4> saved{};
    for(unsigned i=0;i<4;++i)saved[i]=ld32(args+i*4);
    struct Restore{uint32_t at;std::array<uint32_t,4> words;~Restore(){for(unsigned i=0;i<4;++i)st32(at+i*4,words[i]);}} restore{args,saved};
    st32(args,0);st32(args+4,0);st32(args+8,0x80000);st32(args+12,0);
    c->f[1].ps0=1.0;
    return call(c,GC(0x025E4F64),{0,data,0,0,animation,2,0,0xFFFFFFFFu});
}
// ---- the looks of a skinned model's materials (mod_actor_look.h): in the rig block, per actor
look::Material read_look(uint32_t b,unsigned i){const uint32_t p=b+Looks+i*LookBytes;look::Material m;for(unsigned k=0;k<3;++k)m.colour[k]=number(p+4*k);m.glow=number(p+12);m.texture=ld32(p+16);m.hidden=ld32(p+20)!=0;return m;}
void write_look(uint32_t b,unsigned i,const look::Material& m){const uint32_t p=b+Looks+i*LookBytes;for(unsigned k=0;k<3;++k)number(p+4*k,m.colour[k]);number(p+12,m.glow);st32(p+16,m.texture);st32(p+20,m.hidden);}
void looks_create(uint32_t a,uint32_t b){const auto*d=declaration(a);bool used=false;for(unsigned i=0;i<look::kMaxMaterials;++i){const bool named=d&&i<d->rig.materials.size();const auto m=named?d->rig.materials[i].look:look::Material{};write_look(b,i,m);used|=!m.plain();}st32(b+LooksUsed,used);}
// models drawn with a changed look -> their actor; filled by draw, read where the game refreshes a model's material values
std::map<uint32_t,uint32_t> looked;
uint32_t model_material(uint32_t model,unsigned slot){  // the shared model data's material of this slot
    const uint32_t data=ld32(model+look::ModelData);if(!story_world_collision::proof::address(data,0x14)||slot>=ld32(data+look::DataMaterialCount))return 0;
    const uint32_t m=ld32(data+look::DataMaterials)+slot*look::MaterialBytes;return story_world_collision::proof::address(m,look::MaterialBytes)?m:0;
}
// After the game wrote the room's light into the materials, before the model is drawn: keep that light, hide what is hidden.
// The shape flags belong to the model data all its actors share, so they are shown again after the draw.
struct LookScope {
    std::array<uint32_t,look::kMaxMaterials*2> hidden{};unsigned count=0;
    LookScope(uint32_t a,uint32_t model){
        const uint32_t b=rig_block(a);if(!b||!ld32(b+LooksUsed)){if(!looked.empty())looked.erase(model);return;}
        const auto*d=declaration(a);looked[model]=a;
        if(const uint32_t m=model_material(model,0))for(unsigned k=0;k<3;++k){number(b+ShadedLight+4*k,number(m+look::MaterialColours+look::ShadedColour*16+4*k));number(b+LitLight+4*k,number(m+look::MaterialColours+look::LitColour*16+4*k));}
        for(unsigned i=0;i<d->rig.materials.size();++i)if(read_look(b,i).hidden)for(unsigned slot:d->rig.materials[i].slots){const uint32_t m=model_material(model,slot),shape=m?ld32(m+look::MaterialShape):0;
            if(shape&&ld8(shape+look::ShapeShown)&&count<hidden.size()){st8(shape+look::ShapeShown,0);hidden[count++]=shape;}}
    }
    ~LookScope(){while(count)st8(hidden[--count]+look::ShapeShown,1);}
};
void material_values(uint32_t a,uint32_t model){
    const auto*d=declaration(a);const uint32_t b=rig_block(a);if(!b||!ld32(b+LooksUsed))return;
    const uint32_t packets=ld32(model+look::ModelPackets),count=ld16(model+look::ModelPacketCount);if(!count||count>64||!story_world_collision::proof::address(packets,count*look::PacketBytes))return;
    for(unsigned i=0;i<d->rig.materials.size();++i){const auto m=read_look(b,i);
        for(unsigned slot:d->rig.materials[i].slots){const uint32_t material=model_material(model,slot);if(!material||slot>=count)continue;
            for(const auto&[index,light]:{std::pair{look::ShadedColour,ShadedLight},std::pair{look::LitColour,LitLight}})for(unsigned k=0;k<3;++k)number(material+look::MaterialColours+index*16+4*k,look::light(number(b+light+4*k),m.colour[k],m.glow));
            st32(material+look::MaterialChanged,ld32(material+look::MaterialChanged)|(1u<<look::ShadedColour)|(1u<<look::LitColour));
            if(m.texture&&m.texture<=d->rig.textures.size()){const uint32_t first=ld32(packets),texture=first+uint32_t(d->rig.textures[m.texture-1].offset),words=ld32(packets+slot*look::PacketBytes+look::PacketTextures);
                if(story_world_collision::proof::address(texture,0xC0)&&ld32(texture)==0x46544558&&story_world_collision::proof::address(words,4))st32(words,texture);}  // 'FTEX': the colour texture is the material's first
            if(d->rig.ramps.size()==look::kRamps){std::array<float,3> shaded,lit;for(unsigned k=0;k<3;++k){shaded[k]=number(b+ShadedLight+4*k);lit[k]=number(b+LitLight+4*k);}
                if(const unsigned ramp=look::ramp(shaded,lit,m)){const uint32_t texture=ld32(packets)+uint32_t(d->rig.ramps[ramp-1]),words=ld32(packets+slot*look::PacketBytes+look::PacketTextures);
                    if(story_world_collision::proof::address(texture,0xC0)&&ld32(texture)==0x46544558&&story_world_collision::proof::address(words,8))st32(words+look::RampWord,texture);}}  // the toon ramp is its second
        }}
}
bool rig_create(Cpu*c,uint32_t a){
    const uint32_t bytes=rig_bytes(declaration(a)->rig.joint_names.size()),b=call(c,GC(0x0273AD10),{bytes});if(!story_world_collision::proof::address(b,bytes))return false;
    std::memset(mem::ptr(b),0,bytes);st32(b,RigMagic);st32(b+4,ld32(a+4));number(b+SceneSpeed,1);number(b+FreezeSpeed,1);number(b+Speed,1);looks_create(a,b);st32(a+RigSlot,b);st32(a+RigSlot+4,RigMagic);return true;
}
// How a clip plays (mDoExt_McaMorf's frame control: rate +0x98, frame +0x9C, end +0xA2, state +0xA7 with 1 stopped, 2 looped).
// The game sets the rate to 0 when a clip played once reaches its end, so the speed asked for is kept in the block.
struct Playback {float speed=1,start=0;bool restart=false;};
float clip_end(uint32_t morf){return float(int16_t(ld16(morf+0xA2)));}
float asked_speed(uint32_t a){const uint32_t b=rig_block(a);return b?number(b+Speed):1.f;}
void set_speed(uint32_t a,uint32_t morf,float speed){number(morf+0x98,speed);if(const uint32_t b=rig_block(a))number(b+Speed,speed);}
// the clip's next step is its first one (its start frame counts as passed)
void clip_started(uint32_t a,float frame){if(const uint32_t b=rig_block(a)){number(b+StepFrom,frame);number(b+StepTo,frame);st32(b+StepFlags,StepFirst);}}
// A clip switch with a blend: the game's morph (mDoExt_McaMorf's joint calc) moves each held joint toward the new clip by
// ratio = (morph now - morph before) / (1 - morph before) at each draw, an incremental chase that is exact only for a
// pose that stands still: a clip moving fast under it (a bird's down-stroke) is trailed far behind, and the morph's end
// hands over to the clip in one frame (Nine's wings snapped there). The port makes it a crossfade instead: the pose
// held when the clip changed (`from`: the joints' rotations and transforms) is put back before each draw's calc and the
// morph before is 0, so the calc gives from -> the clip's pose this frame at the morph's weight, which reaches the clip
// itself at 1 (mod_actor_pose.h crossfade, tested against the game's chase). Skinned models (their rig's joints).
struct MorphFrom { uint32_t process=0; std::vector<uint8_t> quats,transforms; };
std::map<uint32_t,MorphFrom> morph_from;  // by actor
void morph_from_take(uint32_t a,uint32_t morf){
    const auto*d=declaration(a);const uint32_t q=ld32(morf+0xAC),t=ld32(morf+0xA8);
    const size_t n=d?std::min<size_t>(d->rig.joint_parents.size(),kMaxBones):0;
    if(!n||!q||!t){morph_from.erase(a);return;}
    auto& f=morph_from[a];f.process=ld32(a+4);f.quats.resize(n*16);f.transforms.resize(n*32);
    std::memcpy(f.quats.data(),mem::ptr(q),n*16);std::memcpy(f.transforms.data(),mem::ptr(t),n*32);
}
void morph_from_put(uint32_t a,uint32_t morf){  // before a calc of the actor's model
    const auto it=morph_from.find(a);if(it==morph_from.end())return;
    if(it->second.process!=ld32(a+4)||!(number(morf+0xB0)<1.f)){morph_from.erase(it);return;}
    const uint32_t q=ld32(morf+0xAC),t=ld32(morf+0xA8);if(!q||!t){morph_from.erase(it);return;}
    std::memcpy(mem::ptr(q),it->second.quats.data(),it->second.quats.size());std::memcpy(mem::ptr(t),it->second.transforms.data(),it->second.transforms.size());
    number(morf+0xB4,0.f);
}
// A STEP-keyed joint (a face's painted state, ModelRig::joint_step) at a clip change: the crossfade (morph_from) would move it
// halfway from the held pose to the clip's, and two states that swap places (open eyes out of the head, shut eyes into it)
// both sit inside the head for the blend: a blank face for its frames. The game changes such faces at once (an NPC's btp
// pattern is never blended), so the joint takes the clip's own place: the blended value is from + (clip - from) * weight,
// so clip = from + (blended - from) / weight. On the first draw (weight 0) it keeps the held place; one frame later it is
// the clip's.
void step_joint(uint32_t a,uint32_t morf,unsigned i){
    static const bool blend=[]{const char*v=std::getenv("WWHD_STEP_JOINTS_BLEND");return v&&*v=='1';}();  // test aid: blended as before
    if(blend)return;
    const auto it=morph_from.find(a);if(it==morph_from.end()||it->second.process!=ld32(a+4))return;
    const float w=number(morf+0xB0);if(!(w>1e-3f)||!(w<1.f)||it->second.transforms.size()<size_t(i+1)*32)return;
    auto be=[&](size_t at){const uint8_t* p=it->second.transforms.data()+at;return u32_as_f32(uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3]);};
    auto l=read_local(morf,i);
    for(unsigned k=0;k<3;++k){
        const float from_t=be(size_t(i)*32+0x14+4*k),from_s=be(size_t(i)*32+4*k);
        l.translation[k]=from_t+(l.translation[k]-from_t)/w;
        l.scale[k]=from_s+(l.scale[k]-from_s)/w;
    }
    write_local(morf,i,l);
}
bool animate(Cpu*c,uint32_t a,const std::string&clip,float blend,bool loop,const Playback& how={}){
    KeepCpu keep(c);
    auto*d=declaration(a);const auto it=std::find(d->clips.begin(),d->clips.end(),clip);const uint32_t morf=ld32(a+Morf);
    if(!morf||it==d->clips.end()||!std::isfinite(blend)||blend<0||blend>900)return false;
    const uint32_t index=uint32_t(it-d->clips.begin());if(!how.restart&&ld32(a+ClipIndex)==index&&bool(ld32(a+ClipLoop))==loop)return true;
    const uint32_t animation=call(c,GC(0x026066C4),{ld32(GD(0x101F4F28)),a+Safe,uint32_t(d->index)+1+index});if(!animation)return false;
    PoseScope scope(morf);c->f[1].ps0=blend;c->f[2].ps0=how.speed;c->f[3].ps0=0;c->f[4].ps0=-1;
    call(c,GC(0x025E4A98),{morf,animation,loop?2u:0u,0});st32(a+ClipIndex,index);st32(a+ClipLoop,loop);
    if(blend>0)morph_from_take(a,morf);else morph_from.erase(a);
    // setAnm starts a clip played backwards at its end; the frames a loop covers are always the whole clip
    set_speed(a,morf,how.speed);if(how.start>0)number(morf+0x9C,std::min(how.start,clip_end(morf)));
    clip_started(a,number(morf+0x9C));return true;
}
// the clip's frame moves on, and the step is kept for clip_passed
void clip_step(Cpu*c,uint32_t a,uint32_t morf){
    const uint32_t b=rig_block(a);const float from=number(morf+0x9C);const bool stopped=ld8(morf+0xA7)&1,backwards=number(morf+0x98)<0;
    call(c,GC(0x025E535C),{morf,a+0x314,0,0});
    if(!b)return;const uint32_t state=ld8(morf+0xA7);
    const bool first=(ld32(b+StepFlags)&(StepFirst|StepPlayed))==StepFirst;
    number(b+StepFrom,from);number(b+StepTo,number(morf+0x9C));
    st32(b+StepFlags,StepPlayed|(first?StepFirst:0u)|((state&2)?StepWrapped:0u)|((state&1)&&!stopped?StepFinished:0u)|(backwards?StepBackwards:0u));
}
// a step without the clip moving on (a frozen actor)
void clip_held(uint32_t a,uint32_t morf){if(const uint32_t b=rig_block(a);b&&ld32(b+StepFlags)&StepPlayed){number(b+StepFrom,number(morf+0x9C));number(b+StepTo,number(morf+0x9C));st32(b+StepFlags,StepPlayed);}}
// This step's matrices right away (mDoExt_McaMorf::calc), for the mod's `posed` callback, the hit zones and the ride body: the
// draw computes them again, so a blend must not go on a second time.
void pose_evaluate(Cpu*c,uint32_t a,uint32_t morf){
    KeepCpu keep(c);PoseScope scope(morf);if(!scope.root)return;
    morph_from_put(a,morf);call(c,GC(0x025E55A0),{morf});pose_done(a,morf);number(morf+0xB4,number(morf+0xB0));
}
// WWHD_MOD_ACTOR_POSE_CHECK=1: how far the bones' places computed here are from the game's own matrices (once a second)
void pose_check(uint32_t a,uint32_t model){
    static const bool on=[]{const char*v=std::getenv("WWHD_MOD_ACTOR_POSE_CHECK");return v&&*v=='1';}();static unsigned n=0;if(!on||++n%30)return;
    const uint32_t joints=ld32(model+0x2C),matrices=joints?ld32(joints+0x10):0;if(!matrices)return;double worst=0;unsigned at=0;
    for(unsigned i=0;i<pose_pass.bones;++i){const auto& p=pose_pass.places[i].position;for(unsigned r=0;r<3;++r){double v=number(a+Matrix+r*16+12);for(unsigned k=0;k<3;++k)v+=double(number(a+Matrix+r*16+k*4))*p[k]*number(a+0x330+k*4);const double e=std::fabs(v-number(matrices+i*48+r*16+12));if(e>worst){worst=e;at=i;}}}
    LOG("[mod_actor_pose] check actor=%08X bones=%u posed=%u worst=%.4f units at bone %u",a,pose_pass.bones,unsigned(ld32(rig_block(a)+Posed)),worst,at);
}
constexpr uint32_t WorldMotion=0x10C0,WorldMotionMagic=0x574D5431;
using WaterState=story_world_motion::State;
float water_radius(const Decl&d){float radius=0;for(const auto&p:d.collision->vertices)radius=std::max(radius,std::sqrt(p.x*p.x+p.y*p.y+p.z*p.z));return radius;}
WaterState water_state(uint32_t actor){WaterState state;state.initialized=ld32(actor+WorldMotion)==WorldMotionMagic&&ld32(actor+WorldMotion+4)==ld32(actor+4)&&ld32(actor+WorldMotion+8)==1;auto read=[&](uint32_t offset){const auto p=point(actor+WorldMotion+offset);return story_world_motion::Point{p.x,p.y,p.z};};state.position=read(12);state.rotation=read(24);state.velocity=read(36);state.residual=read(48);return state;}
void water_state(uint32_t actor,const WaterState&state){st32(actor+WorldMotion,WorldMotionMagic);st32(actor+WorldMotion+4,ld32(actor+4));st32(actor+WorldMotion+8,state.initialized?1:0);auto write=[&](uint32_t offset,story_world_motion::Point p){point(actor+WorldMotion+offset,{p.x,p.y,p.z});};write(12,state.position);write(24,state.rotation);write(36,state.velocity);write(48,state.residual);}
// This bound encloses every allowed wave/tilt pose, so horizontal sweeps cannot
// miss a protruding corner when the native wave changes during movement.
bool world_bounds(const Decl&d,story_notebook::WorldPoint center,story_world_placement::Bounds&bounds){
    using namespace story_world_placement;const auto&g=*d.collision;
    if(d.spec.water_object()){const float radius=water_radius(d),y=d.spec.position.y-d.spec.buoyancy.draft;bounds={{center.x-radius,y-2048-radius,center.z-radius},{center.x+radius,y+2048+radius,center.z+radius}};return valid(bounds);}
    return transform_bounds({{g.minimum.x,g.minimum.y,g.minimum.z},{g.maximum.x,g.maximum.y,g.maximum.z}},{center.x,center.y,center.z},{d.spec.rotation.x,d.spec.rotation.y,d.spec.rotation.z},{1,1,1},bounds);
}
story_world_placement::Index world_environment(Cpu*c,uint32_t actor,const Decl&d){
    using namespace story_world_placement;const auto key=std::make_pair(d.spec.stage,int(d.spec.room));auto found=placement_indexes.find(key);if(found==placement_indexes.end())found=placement_indexes.emplace(key,placement_provider?placement_provider(d.spec.stage,int(d.spec.room)):load_native_room(world_game_directory,d.spec.stage,int(d.spec.room))).first;
    Index index=found->second;
    for(size_t i=0;i<declarations.size();++i){const auto&other=declarations[i];if(&other==&d||!other.collision||other.spec.stage!=d.spec.stage||other.spec.room!=d.spec.room)continue;auto pos=other.spec.position;const uint32_t a=ld32(record(i));if(valid_actor(a)&&story_world_collision::native::stored(a,other.fingerprint))pos=point(a+0x314);Bounds bounds;if(world_bounds(other,pos,bounds))index.bounds.push_back({d.spec.stage,int(d.spec.room),"world_object",other.mod+":"+other.spec.id,bounds});}
    const uint32_t ship=ld32(GD(0x10474BEC));if(story_world_collision::proof::address(ship,0x1500)&&ld8(ship+0x3AA)==1&&int8_t(ld8(ship+0x326))==int(d.spec.room)){const auto p=point(ship+0x314);index.bounds.push_back({d.spec.stage,int(d.spec.room),"ship","ship",{{p.x-300,-1000000,p.z-300},{p.x+300,1000000,p.z+300}}});} // the moving ship: 300 units plus the clearance (kept at its old 350)
    (void)c;(void)actor;return index;
}
bool water_step(Cpu*c,uint32_t actor,Decl&d,bool initialize){
    std::lock_guard guard(world_mutex);using namespace story_world_motion;using story_world_placement::Bounds;
    if(!d.spec.water_object())return true;if(!d.collision||water_radius(d)>2000)return false;
    WaterState state=initialize?WaterState{}:water_state(actor);if(!initialize&&!state.initialized)return false;
    Config config;const auto&spec=d.spec;config.origin={spec.position.x,spec.position.y,spec.position.z};config.base_rotation={spec.rotation.x,spec.rotation.y,spec.rotation.z};config.draft=spec.buoyancy.draft;config.damping=spec.buoyancy.damping;config.max_tilt=spec.buoyancy.max_tilt;config.drifting=spec.behaviour=="drifting";config.wind_speed=spec.drift.wind_speed;config.current_x=spec.drift.current.x;config.current_z=spec.drift.current.z;config.max_speed=spec.drift.max_speed;config.anchored=spec.anchor.enabled;config.anchor={spec.anchor.point.x,spec.anchor.point.y,spec.anchor.point.z};config.anchor_radius=spec.anchor.radius;
    std::string why;if(!story_world_motion::valid(config,why)||(!initialize&&!valid_state(config,state,why)))return false;
    const Point previous=initialize?config.origin:state.position;
    Bounds envelope;if(!world_bounds(d,{previous.x,previous.y,previous.z},envelope))return false;
    const auto environment=world_environment(c,actor,d);
    const auto initial=story_world_placement::check(spec.stage,int(spec.room),envelope,environment);
    if(std::any_of(initial.begin(),initial.end(),[](const auto&conflict){return conflict.kind=="coverage"||conflict.kind=="invalid";}))return false;
    const float radius=std::max(100.f,water_radius(d));
    auto sample=[&](float x,float z){Cpu probe=*c;probe.f[1].ps0=x;probe.f[2].ps0=z;call(&probe,GC(0x0246BA0C),{});return float(probe.f[1].ps0);};
    Samples samples{sample(previous.x,previous.z),sample(previous.x-radius,previous.z),sample(previous.x+radius,previous.z),sample(previous.x,previous.z-radius),sample(previous.x,previous.z+radius),radius};
    for(float height:{samples.center,samples.left,samples.right,samples.front,samples.back})if(!std::isfinite(height)||std::fabs(height)>2048)return false;
    Point wind{};if(config.drifting&&config.wind_speed>0){call(c,GC(0x0257DB28),{actor+WorldMotion+60});auto p=point(actor+WorldMotion+60);wind={p.x,p.y,p.z};}
    if(!step(config,samples,wind,1.f/30.f,state,why))return false;
    const auto swept=story_world_placement::sweep(spec.stage,int(spec.room),envelope,{state.position.x-previous.x,0,state.position.z-previous.z},environment);
    // A nearby ship is transient. Recreate the body at its validated authored
    // placement and hold drift until the ship clears its conservative envelope.
    if(initialize&&swept.blocked&&std::any_of(swept.conflicts.begin(),swept.conflicts.end(),[](const auto&conflict){return conflict.kind!="ship";}))return false;
    if(swept.blocked){state.position.x=previous.x+swept.allowed_delta.x;state.position.z=previous.z+swept.allowed_delta.z;state.velocity.x=swept.allowed_delta.x*30;state.velocity.z=swept.allowed_delta.z*30;state.residual.x=state.residual.z=0;}
    if(config.anchored&&std::hypot(double(state.position.x)-config.anchor.x,double(state.position.z)-config.anchor.z)>config.anchor_radius){state.position.x=previous.x;state.position.z=previous.z;state.velocity.x=state.velocity.z=0;state.residual.x=state.residual.z=0;}
    water_state(actor,state);point(actor+0x314,{state.position.x,state.position.y,state.position.z});for(unsigned i=0;i<3;++i){const float degrees=i==0?state.rotation.x:i==1?state.rotation.y:state.rotation.z;st16(actor+0x328+i*2,uint16_t(int32_t(degrees*32768.f/180.f)));}
    const char*trace=std::getenv("WWHD_WORLD_COLLISION_TRACE");if(trace&&std::strcmp(trace,"1")==0&&ld32(actor+story_world_collision::native::State+12)%30==0)LOG("[world_motion] actor=%08X id=%s x=%.4f y=%.4f z=%.4f pitch=%.4f roll=%.4f vx=%.4f vz=%.4f wave=%.4f wind_x=%.4f wind_z=%.4f blocked=%u",actor,spec.id.c_str(),double(state.position.x),double(state.position.y),double(state.position.z),double(state.rotation.x),double(state.rotation.z),double(state.velocity.x),double(state.velocity.z),double(samples.center),double(wind.x),double(wind.z),unsigned(swept.blocked));
    return true;
}
bool grapple_update(Cpu*c,uint32_t actor,Decl&d){
    if(d.spec.grapple_points.empty())return true;if(!grapple_installed)return false;
    std::array<story_world_grapple::Target,8> targets{};const float sx=number(actor+0x330),sy=number(actor+0x334),sz=number(actor+0x338);constexpr float rad=3.14159265358979323846f/180;
    for(size_t i=0;i<d.spec.grapple_points.size();++i){const auto&t=d.spec.grapple_points[i];const float x=t.position.x*sx,y=t.position.y*sy,z=t.position.z*sz;auto&out=targets[i];out.position={number(actor+Matrix)*x+number(actor+Matrix+4)*y+number(actor+Matrix+8)*z+number(actor+Matrix+12),number(actor+Matrix+16)*x+number(actor+Matrix+20)*y+number(actor+Matrix+24)*z+number(actor+Matrix+28),number(actor+Matrix+32)*x+number(actor+Matrix+36)*y+number(actor+Matrix+40)*z+number(actor+Matrix+44)};
        const float vx=sx*std::sin(t.yaw*rad),vz=sz*std::cos(t.yaw*rad);out.yaw=std::atan2(number(actor+Matrix)*vx+number(actor+Matrix+8)*vz,number(actor+Matrix+32)*vx+number(actor+Matrix+40)*vz)/rad;}
    return story_world_grapple::update(c,actor,ld32(actor+4),d.fingerprint,std::span<const story_world_grapple::Target>(targets.data(),d.spec.grapple_points.size()));
}
void retire_world(Cpu*c,uint32_t actor){story_world_grapple::destroy(c,actor,ld32(actor+4));story_world_collision::native::destroy(c,actor,call);}
// A game piece's animated second part (an island's water): its texture animation from resource slot `slot`, bound to the
// second model's data, looping from its first frame, advanced in execute and set in draw_piece.
bool piece_animation_create(Cpu*c,uint32_t a,uint32_t data,uint32_t slot){
    const uint32_t animation=call(c,GC(0x026066C4),{ld32(GD(0x101F4F28)),a+Safe,slot});const uint32_t btk=animation?call(c,GC(0x025E7C6C),{0}):0;st32(a+PieceAnimation,btk);
    c->f[1].ps0=1;return btk&&call(c,GC(0x025E7CE0),{btk,data,animation,1,2,0,0xFFFFFFFFu,0});
}
void heap(Cpu*c){uint32_t a=c->r[3];auto*d=declaration(a);if(!d){result(c,0);return;}st32(a+Safe,a+Name);st32(a+Safe+4,GD(0x10012504));const std::string filename=d->archive+".bmd";uint32_t data=call(c,GC(0x026066C4),{ld32(GD(0x101F4F28)),a+Safe,uint32_t(d->index)});LOG("[mod_actor] %s:%s archive=%s named_resource=%s data=%08X",d->mod.c_str(),d->spec.id.c_str(),d->archive.c_str(),filename.c_str(),data);uint32_t current=call(c,GC(0x027EC230),{}),before=heap_free(c,current);uint32_t model=0;
if(data&&d->skinned){
    auto idle=std::find(d->clips.begin(),d->clips.end(),d->spec.animation.empty()?"idle":d->spec.animation);const size_t clip=idle==d->clips.end()?0:size_t(idle-d->clips.begin());
    const uint32_t animation=d->clips.empty()?0:call(c,GC(0x026066C4),{ld32(GD(0x101F4F28)),a+Safe,uint32_t(d->index)+1+uint32_t(clip)});
    const uint32_t morf=(animation||d->clips.empty())?create_morf(c,data,animation):0;st32(a+Morf,morf);st32(a+ClipIndex,d->clips.empty()?0xFFFFFFFFu:uint32_t(clip));st32(a+ClipLoop,1);if(morf&&d->head>=0){st32(morf+0xC0,a+LookObject);st32(morf+0xC4,a+PostObject);}
    else if(morf&&std::find(d->rig.joint_step.begin(),d->rig.joint_step.end(),true)!=d->rig.joint_step.end())st32(morf+0xC4,a+PostObject);  // step joints (a face) need the per-bone call too
    if(morf&&ld32(morf+0xA8)&&ld32(morf+0xAC)&&!ld32(morf+0xBC))model=ld32(morf+0x90);
}else if(data)model=call(c,GC(0x025E38E0),{data,0x80000});if(model)if(const auto*piece=piece_draw(*d)){uint32_t second=0;if(piece->second_index>0){second=call(c,GC(0x026066C4),{ld32(GD(0x101F4F28)),a+Safe,uint32_t(piece->second_index)});const uint32_t m2=second?call(c,GC(0x025E38E0),{second,0x80000}):0;if(!m2){result(c,0);return;}st32(a+PieceSecond,m2);}if(piece->animation>0&&!piece_animation_create(c,a,piece->animated==0?data:second,uint32_t(piece->animation))){result(c,0);return;}}uint32_t after=heap_free(c,current);LOG("[mod_actor] %s:%s model heap=%08X free_before=%u free_after=%u model_bytes=%u",d->mod.c_str(),d->spec.model.c_str(),current,before,after,before>=after?before-after:0);st32(a+Model,model);st32(a+0x368,model);st32(a+0x348,model?model+0xC8:0);if(d->visual_role==2&&model){const uint32_t animation=call(c,GC(0x026066C4),{ld32(GD(0x101F4F28)),a+Safe,uint32_t(d->index)+1});const uint32_t btk=animation?call(c,GC(0x025E7C6C),{0}):0;st32(a+0x854,btk);c->f[1].ps0=1;if(!btk||!call(c,GC(0x025E7CE0),{btk,data,animation,1,2,0,0xFFFFFFFFu,0})){result(c,0);return;}const uint32_t play=call(c,GC(0x025200D4),{});number(btk+4,play?float(ld16(play+GI(0x5D00))%100):0.f);}if(d->spec.water_object()&&!water_step(c,a,*d,true)){result(c,0);return;}transform(a);const auto proof_kind=story_world_collision::proof::selected(d->mod,d->spec);const bool proof_ok=model&&story_world_collision::proof::heap_create(c,a,proof_kind,call)&&(!d->spec.world_object()||(d->collision&&story_world_collision::native::heap_create(c,a,*d->collision,d->fingerprint,call)))&&mod_actor_body::heap_create(c,body_context(a,*d))&&(!ld32(a+Morf)||rig_create(c,a));result(c,proof_ok);}
void create(Cpu*c){uint32_t a=c->r[3];auto*d=declaration(a);if(!d){result(c,5);return;}if(!ld8(a+0x3AA)){call(c,GC(0x025D4ED0),{a});std::memset(mem::ptr(a+Phase),0,Size-Phase);if(d->spec.combat_enabled){combat::State state;if(!combat::initialize(state,combat_config(*d))){result(c,5);return;}write_combat(a,state);const auto captured=story_actors::identity::record(d->fingerprint);std::memcpy(mem::ptr(a+CombatIdentity),captured.data(),captured.size());}if(d->spec.carry_enabled){carry::State state;state.pid=ld32(a+4);write_carry(a,state);const auto captured=story_actors::identity::record(d->fingerprint);std::memcpy(mem::ptr(a+CombatIdentity),captured.data(),captured.size());}if(d->visual_role){const auto captured=story_actors::identity::record(d->fingerprint);std::memcpy(mem::ptr(a+CombatIdentity),captured.data(),captured.size());const float scale[]={d->spec.scale.x,d->spec.scale.y,d->spec.scale.z};for(unsigned i=0;i<3;++i)number(a+0x330+i*4,scale[i]);if(d->visual_role==1)number(a+0x364,kDistantCullFar);}if(!d->visual_role)if(const float far=story_notebook::cull_far_of(d->spec,d->skinned,kGroundCullFar);far>0){number(a+0x364,far);if(d->spec.cull_far>0)LOG("[mod_actor] %s:%s draws up to cull_far %.0f",d->mod.c_str(),d->spec.id.c_str(),double(far));}
number(a+Radius,d->spec.collision_radius);number(a+Height,d->spec.collision_height);st32(a+CollisionFlags,d->visual_role?0:1|(d->spec.pushable?2:0));st32(a+LookObject,a+LookVtable);st32(a+LookObject+4,a);st32(a+LookVtable+0xC,look_callback);st32(a+PostObject,a+PostVtable);st32(a+PostObject+4,a);st32(a+PostVtable+0xC,post_callback);MotionState motion_;motion_.count=unsigned(d->spec.path.points.size());motion_.speed=d->spec.path.speed;motion_.loop=d->spec.path.loop;motion_.bounce=d->spec.path.back_and_forth;motion_.pauses=d->spec.path.pauses;motion_.enabled=motion_.count>=2;for(unsigned i=0;i<motion_.count;++i)motion_.points[i]=d->spec.path.points[i];write_motion(a+Motion,motion_);std::memcpy(mem::ptr(a+Name),d->archive.c_str(),d->archive.size()+1);call(c,GC(0x0200BD2C),{a+Stts});call(c,GC(0x02515DA0),{a+Stts+0x1C});st32(a+Stts+0x18,GD(0x1004AE88));st32(a+Stts+0x1C,GD(0x1004AEC0));call(c,GC(0x02515FB8),{a+Cyl});st32(a+Cyl+0x114,GD(0x100015A8));st32(a+Cyl+0x110,GD(0x1001251C));call(c,GC(0x02018590),{a+Cyl+0x118});st32(a+Cyl+0x3C,GD(0x1004B108));st32(a+Cyl+0x114,GD(0x1004B160));st32(a+Cyl+0x12C,GD(0x1004B150));}
if(heap_trace()&&!ld32(a+HeapStarted)){const auto before=heaps(c);for(unsigned i=0;i<4;++i){st32(a+HeapBaseline+i*8,before[i].first);st32(a+HeapBaseline+i*8+4,before[i].second);}st32(a+HeapStarted,1);}
uint32_t phase=call(c,GC(0x02520460),{a+Phase,a+Name});if(phase!=4){if(phase>=5)create_failed(a,"its model archive "+d->archive+" did not load (the file could not be read or the game heap had no room for it)");result(c,phase);return;}if(!ld32(a+Model)){
    if(!archive_mounted(c,a+Name)){release_unmounted(c,a);create_failed(a,"its model archive "+d->archive+" did not load (the file could not be read or the game heap refused it)");result(c,5);return;}
    if(heap_trace()){HeapSnapshot before{};for(unsigned i=0;i<4;++i)before[i]={ld32(a+HeapBaseline+i*8),ld32(a+HeapBaseline+i*8+4)};report_heaps(a,"archive_load",before,heaps(c));}
    const auto before=heap_trace()?heaps(c):HeapSnapshot{};
    // the editor changed the placement's model while this actor was being made: it loaded the old model's archive (its
    // name was taken at the start) and the declaration now names the new one. The editor makes it again from the new
    // spec right away; not said as a failure (it was "its model could not be made in the game heap", issue #281).
    if(std::strncmp(reinterpret_cast<const char*>(mem::ptr(a+Name)),d->archive.c_str(),64)!=0){LOG("[mod_actor] %s:%s model changed while it was made (%.64s, now %s): made again",d->mod.c_str(),d->spec.id.c_str(),reinterpret_cast<const char*>(mem::ptr(a+Name)),d->archive.c_str());fail_create(a);result(c,5);return;}
    if(!call(c,GC(0x025D63E8),{a,heap_callback,uint32_t(0x40000+rig_bytes(kMaxBones)+64+mod_actor_body::heap_bytes(d->body)+(d->collision?story_world_collision::mesh::allocation_bytes(*d->collision):0))})){create_failed(a,"its model could not be made in the game heap");result(c,5);return;}
    if(heap_trace())report_heaps(a,"model_create",before,heaps(c));
}
const uint32_t token=ld32(a+0xB0),account=record(token-1),solid=ld32(a+0xF4),parent=solid?ld32(solid+0x24):0;
if(heap_trace())LOG("[mod_actor_budget] solid=%08X parent=%08X base_bytes=%u",solid,parent,ld32(account+24));
if(!solid||parent<0x10000000u||parent>=0xC0000000u||!ld32(account+8)||!ld32(account+12)||!ld32(account+24)){fail_create(a);LOG("[mod_actor_budget] missing native allocation measurements");result(c,5);return;}
st32(account,a);st32(account+4,ld32(a+4));st32(account+16,heap_size(c,solid));st32(account+20,uint32_t(int8_t(ld8(a+0x326))));
std::string budget_error;
if(heap_free(c,parent)<budget::SolidReserve||!check_budget(c,a,budget_error)){st32(account,0);LOG("[mod_actor_budget] rejected %s:%s (%s)",d->mod.c_str(),d->spec.id.c_str(),budget_error.empty()?"solid parent reserve below 1 MiB":budget_error.c_str());create_failed(a,budget_error.empty()?"the game heap keeps less than 1 MiB free":budget_error);result(c,5);return;}
call(c,GC(0x02515F14),{a+Stts,d->spec.pushable?100u:255u,0,a});for(unsigned i=0;i<0x44;i+=4)st32(a+Source+i,0);st32(a+Source+0x18,0x19);if(d->hits){st32(a+Source+0x10,d->spec.combat_enabled?0xFFFFFFFFu:2u);st32(a+Source+0x14,target_sprm(d));st32(a+Source+0x28,6);}call(c,GC(0x02516518),{a+Cyl,a+Source});st32(a+Cyl+0x44,a+Stts);st8(a+0x389,5);st8(a+0x38B,6);st32(a+0x39C,0xA|(d->spec.prompt=="check"?0x20000000u:0u));if(heap_trace())LOG("[mod_actor] ready actor=%08X model=%08X pos=(%.2f,%.2f,%.2f) scale=(%.2f,%.2f,%.2f) cull=%u",a,ld32(a+Model),double(u32_as_f32(ld32(a+0x314))),double(u32_as_f32(ld32(a+0x318))),double(u32_as_f32(ld32(a+0x31C))),double(u32_as_f32(ld32(a+0x330))),double(u32_as_f32(ld32(a+0x334))),double(u32_as_f32(ld32(a+0x338))),unsigned(ld8(a+0x2DB)));if(d->spec.combat_enabled){
    call(c,GC(0x0200BD2C),{a+AttackStts});call(c,GC(0x02515DA0),{a+AttackStts+0x1C});st32(a+AttackStts+0x18,GD(0x1004AE88));st32(a+AttackStts+0x1C,GD(0x1004AEC0));call(c,GC(0x02515F14),{a+AttackStts,255,0,a});
    call(c,GC(0x02515FB8),{a+AttackCyl});st32(a+AttackCyl+0x114,GD(0x100015A8));st32(a+AttackCyl+0x110,GD(0x1001251C));call(c,GC(0x02018590),{a+AttackCyl+0x118});st32(a+AttackCyl+0x3C,GD(0x1004B108));st32(a+AttackCyl+0x114,GD(0x1004B160));st32(a+AttackCyl+0x12C,GD(0x1004B150));
    const auto&at=d->spec.combat.attack;if(!mod_actor_native_combat::write_attack_source(a+AttackSource,{at.radius,at.height,at.forward_offset,at.y_offset,at.damage})){fail_create(a);result(c,5);return;}call(c,GC(0x02516518),{a+AttackCyl,a+AttackSource});st32(a+AttackCyl+0x44,a+AttackStts);st32(a+0x39C,4);st8(a+0x38A,3);
}if(d->spec.world_object()&&!story_world_collision::native::created(c,a,world_identity(a,*d),call)){retire_world(c,a);fail_create(a);result(c,5);return;}if(d->spec.world_object()&&!grapple_update(c,a,*d)){retire_world(c,a);fail_create(a);result(c,5);return;}if(d->mod=="world-objects-w0"&&!story_world_collision::proof::created(c,a,call)){fail_create(a);result(c,5);return;}if(d->spec.carry_enabled){st32(a+0x39C,0x10);st8(a+0x38C,8);}if(d->visual_role)st32(a+0x39C,0);if(d->body.active&&!mod_actor_body::create(c,body_context(a,*d))){fail_create(a);result(c,5);return;}if(!ld32(a+BehaviorCreated)){st32(a+BehaviorCreated,1);emit(c,a,BehaviorEvent::CreateNew);}result(c,4);}
void destroy(Cpu*c){uint32_t a=c->r[3];if(const auto*d=declaration(a);d&&d->spec.emitter.enabled&&!d->visual_role)particle_emitter::stop(c,call,a+Emitter,d->spec.emitter);if(camera::stop(camera_frame_state,a,ld32(a+4))==camera::Step::Release)camera_release(call(c,GC(0x025200D4),{}),ld32(a+4));if(own_profile(ld16(a+0xE)))retire_world(c,a);if(auto*d=declaration(a);d&&d->mod=="world-objects-w0")story_world_collision::proof::destroy(c,a,call);if(!valid_actor(a)){const uint32_t play=call(c,GC(0x025200D4),{}),link=play?ld32(play+GI(0x5B34)):0;if(clear_invalid_carry_keep(c,link,a)){Cpu reset=*c;reset.r[3]=link;original(&reset,GC(0x023DCF8C));}}if(valid_actor(a)&&declaration(a)->spec.carry_enabled){const uint32_t play=call(c,GC(0x025200D4),{}),link=play?ld32(play+GI(0x5B34)):0;if(carry_link(c,link,a))call(c,GC(0x023DCF8C),{link});if(ld32(a+AcchReady)){mod_actor_knockback::destroy(c,knockback_context(a));st32(a+AcchReady,0);}}for(auto&entry:heading_proofs)if(entry.actor==a)entry={};restored.erase({a,ld32(a+4)});emit(c,a,BehaviorEvent::Destroy);if(ld32(a+GroundReady)){call(c,GC(0x0237A940),{a+Ground,0});st32(a+GroundReady,0);}if(auto*d=declaration(a);d&&d->spec.combat_enabled){if(ld32(a+AcchReady)){mod_actor_knockback::destroy(c,knockback_context(a));st32(a+AcchReady,0);}call(c,GC(0x02515A70),{a+AttackCyl,2});call(c,GC(0x02515860),{a+AttackStts,2});}mod_actor_shadow_proof::forget_model(ld32(a+Model));const uint32_t token=ld32(a+0xB0);if(token&&token<=declarations.size()&&ld32(record(token-1))==a)st32(record(token-1),0);const auto before=heap_trace()?heaps(c):HeapSnapshot{};if(talk_actor==a){story_mail::unsay();talk_actor=0;text.clear();talk_completed={};custom_talk=false;}call(c,GC(0x02515A70),{a+Cyl,2});call(c,GC(0x02515860),{a+Stts,2});call(c,GC(0x025204C8),{a+Phase,a+Name});if(heap_trace())report_heaps(a,"resource_delete",before,heaps(c));result(c,1);}
void is_delete(Cpu*c){result(c,1);}
motion::Blocker link_blocker(uint32_t player){
    motion::Blocker blocker;const uint32_t shape=player+0x765C+0x118;
    const auto p=point(shape);blocker.position=motion_point(p);blocker.radius=number(shape+12);blocker.height=number(shape+16);
    blocker.enabled=motion::valid(blocker.position)&&std::isfinite(blocker.radius)&&blocker.radius>0&&blocker.radius<=1000&&std::isfinite(blocker.height)&&blocker.height>0&&blocker.height<=2000;return blocker;
}
void knockback_movement(Cpu*c,uint32_t a,uint32_t play,uint32_t player){
    const auto*d=declaration(a);if(!d->spec.combat_enabled||combat_blocked(a))return;
    const auto state=read_combat(a);float remaining=number(a+KnockbackLeft);if(state.phase!=uint32_t(combat::Phase::Flinch)){number(a+KnockbackLeft,0);return;}if(remaining==0)return;
    const auto speed=point(a+Knockback);if(!std::isfinite(remaining)||remaining<0||remaining>30||!motion::valid(motion_point(speed))||std::hypot(speed.x,speed.z)>1500.01f){fail_create(a);return;}
    const auto blocker=link_blocker(player);if(!blocker.enabled){number(a+KnockbackLeft,0);return;}
    if(!ld32(a+AcchReady)){if(!mod_actor_knockback::initialize(c,knockback_context(a),number(a+Radius),number(a+Height))){fail_create(a);return;}st32(a+AcchReady,1);}
    const auto from=point(a+0x314);const auto proposed=motion::Point{from.x+speed.x/30,from.y,from.z+speed.z/30};const auto clipped=motion::sweep(motion_point(from),proposed,number(a+Radius),number(a+Height),blocker);
    if(!clipped.valid){number(a+KnockbackLeft,0);return;}
    const bool moved=mod_actor_knockback::move(c,knockback_context(a),play,{clipped.position.x,clipped.position.y,clipped.position.z},50,40,[&](mod_actor_knockback::Point corrected){const auto result=motion::sweep(motion_point(from),{corrected.x,corrected.y,corrected.z},number(a+Radius),number(a+Height),blocker);return result.valid&&!result.blocked;});
    number(a+KnockbackLeft,moved?std::max(0.f,remaining-1):0);
}
void movement(Cpu*c,uint32_t a,uint32_t play,uint32_t player){
    auto state=read_motion(a+Motion);if(!state.enabled||ld16(a+0xF8)==1)return;
    motion::Path path;path.count=state.count;path.speed=state.speed;path.loop=state.loop;path.bounce=state.bounce;for(unsigned i=0;i<16;++i)path.points[i]=motion_point(state.points[i]);
    motion::PathState cursor{state.next,state.finished,state.reverse};
    auto*own=declaration(a);
    if(state.pauses&&!state.finished){  // strolling pauses: it stands for a while now and then
        motion::Pauses p{state.waiting,state.timer,uint32_t(state.next*2654435761u)^ld32(a+0x314)^1u};
        const bool walking=motion::pause_step(p);state.waiting=p.waiting;state.timer=p.timer;write_motion(a+Motion,state);
        if(!walking){const std::string idle=own->spec.path.idle_clip.empty()?"idle":own->spec.path.idle_clip;if(std::find(own->clips.begin(),own->clips.end(),idle)!=own->clips.end())animate(c,a,idle,6,true);return;}
    }const auto from=motion_point(point(a+0x314));
    const auto blocker=link_blocker(player);
    // A malformed native Link cylinder is an admission failure, never a guessed
    // radius that could permit passing through Link.
    if(!blocker.enabled)return;
    const int heading_before=int16_t(ld16(a+0x32A));
    const auto moved=motion::advance(path,cursor,from,1.f/30,number(a+Radius),number(a+Height),blocker,[&](motion::Point old,motion::Point proposed){
        if(motion::horizontal(old,proposed)<1e-6)return old;
        if(!ld32(a+GroundReady)){call(c,GC(0x0237AABC),{a+Ground});st32(a+GroundReady,1);}
        point(a+Ground+0x24,{proposed.x,old.y+100,proposed.z});st32(a+Ground+8,ld32(a+4));
        call(c,GC(0x02008974),{play+0x12A0,a+Ground});const float y=float(c->f[1].ps0);
        if(!std::isfinite(y)||std::fabs(y-old.y)>30)return old;
        const int room=int(call(c,GC(0x024EF130),{play+0x12A0,a+Ground+0x14}));if(room!=int(int8_t(ld8(a+0x326))))return old;
        return motion::Point{proposed.x,y,proposed.z};
    });
    state.next=cursor.next;state.finished=cursor.finished;state.reverse=cursor.reverse;write_motion(a+Motion,state);
    if(moved.status!=motion::Status::Invalid){
        point(a+0x314,{moved.position.x,moved.position.y,moved.position.z});
        if(moved.has_direction&&moved.traveled>0){
            // Restorable game-step heading; rendering never advances this turn.
            // Quantize the target first so an exact half-turn has a stable sign.
            constexpr double radians=motion::Pi/32768;
            const auto target=int16_t(uint16_t(int32_t(std::lround(double(moved.yaw)/radians))));
            const double current=int16_t(ld16(a+0x32A))*radians;
            const double turned=motion::approach(current,target*radians,8*motion::Pi/180);
            st16(a+0x32A,uint16_t(int32_t(std::lround(turned/radians))));
        }
    }
    heading_movement(a,heading_before,moved);
    auto*d=own;const auto& walk_clip=d->spec.path.walk_clip,&idle_clip=d->spec.path.idle_clip;
    const std::string clip=moved.traveled>0.001f?(walk_clip.empty()?"walk":walk_clip):(idle_clip.empty()?"idle":idle_clip);
    if(std::find(d->clips.begin(),d->clips.end(),clip)!=d->clips.end())animate(c,a,clip,6,true);
}
void look(Cpu*c,uint32_t a,uint32_t player){
    auto*d=declaration(a);if(d->head<0)return;
    auto head=point(a+0x37C);const uint32_t model=ld32(a+Model),block=model?ld32(model+0x2C):0,matrices=block?ld32(block+0x10):0;
    if(matrices&&unsigned(d->head)<ld16(block+0x2C)){const uint32_t m=matrices+uint32_t(d->head)*48;const story_notebook::WorldPoint candidate{number(m+12),number(m+28),number(m+44)};if(motion::valid(motion_point(candidate))&&std::hypot(candidate.x-head.x,candidate.z-head.z)<2000)head=candidate;}
    const auto& spec=d->spec.look_at;constexpr float rad=float(motion::Pi/180);motion::LookLimits limits{spec.yaw_degrees*rad,spec.pitch_degrees*rad,spec.rate_degrees*rad,spec.radius,d->upper>=0,spec.upper_yaw_degrees*rad,spec.upper_fraction};
    motion::LookState state{number(a+LookAngles),number(a+LookAngles+4),number(a+LookAngles+8)};
    auto target=point(player+0x37C);if(!motion::valid(motion_point(target)))target=point(player+0x314);
    if(motion::look_at(motion_point(head),motion_point(target),float(int16_t(ld16(a+0x32A)))*float(motion::Pi/32768),1.f/30,limits,state)){number(a+LookAngles,state.head_yaw);number(a+LookAngles+4,state.head_pitch);number(a+LookAngles+8,state.upper_yaw);} (void)c;
}
bool consume_hit(Cpu*c,uint32_t a,uint32_t player){
    auto*d=declaration(a);const uint32_t cyl=a+Cyl;
    const bool reported=call(c,GC(0x025162A4),{cyl})!=0;if(!reported)return true;
    const uint32_t source_id=ld32(cyl+0xA0),cached=call(c,GC(0x02515BBC),{cyl+0x94}),attack=call(c,GC(0x02516300),{cyl});
    st32(scratch+80,0);call(c,GC(0x025D54C4),{source_id,scratch+80});const uint32_t actor=ld32(scratch+80);
    Hit hit;bool verified_projectile=false;bool valid=d->hits&&(actor==player||d->spec.combat_enabled)&&actor==cached&&actor>=0x10000000u&&ld32(actor+4)==source_id&&attack>=0x10000000u&&attack<0xC0000000u;
    if(valid){const uint32_t status=ld32(attack+0x44);valid=status>=0x10000000u&&status<0xC0000000u&&ld32(status+0xC)==actor&&ld32(status+0x10)==source_id;
        if(valid){hit.attack_type=ld32(attack+0x10);hit.attack_power=ld8(attack+0x14);hit.source_kind=1;hit.source_process_id=source_id;hit.position=point(cyl+0xCC);hit.reaction=point(cyl+0xC0);verified_projectile=d->spec.combat_enabled&&actor!=player&&story_enemy_projectiles::owns_attack(attack);const bool permitted=d->spec.combat_enabled?((actor==player||verified_projectile)&&story_enemy_ownership::pair_policy(attack,cyl)==story_enemy_ownership::PairPolicy::Delegate):bool(hit.attack_type&2);valid=permitted&&motion::valid(motion_point(hit.position))&&motion::valid(motion_point(hit.reaction));}}
    call(c,GC(0x0251621C),{cyl}); // complete native clear ALWAYS precedes guest callback
    if(!valid||ld32(a+HitSequence)==0xFFFFFFFFu)return true;hit.sequence=ld32(a+HitSequence)+1;st32(a+HitSequence,hit.sequence);
    if(d->spec.combat_enabled){const bool stun_only=verified_projectile&&(hit.attack_type==0x40||hit.attack_type==0x8000);if(!stun_only&&!hit.attack_power)return emit(c,a,BehaviorEvent::Hit,&hit);auto state=read_combat(a);const auto result=stun_only?combat::stun_hit(state,combat_config(*d),hit.sequence,combat_blocked(a)):combat::hit(state,combat_config(*d),hit.sequence,hit.attack_power,actor==player&&(hit.attack_type&0x10000),combat_blocked(a));if(result==combat::HitResult::Invalid){fail_create(a);return false;}write_combat(a,state);if(!combat::alive(state))st32(a+0x39C,0);
        if(result==combat::HitResult::Damaged||result==combat::HitResult::Lethal||result==combat::HitResult::Stunned){const auto&reaction=result==combat::HitResult::Lethal?d->spec.combat.death:state.phase==uint32_t(combat::Phase::Stunned)?d->spec.combat.stun:d->spec.combat.flinch;if(!reaction.clip.empty())animate(c,a,reaction.clip,0,false);if(result==combat::HitResult::Damaged&&reaction.knockback_frames){const auto from=point(player+0x314),to=point(a+0x314);const float length=std::hypot(to.x-from.x,to.z-from.z);if(length>0.001f){point(a+Knockback,{(to.x-from.x)/length*reaction.knockback_speed,0,(to.z-from.z)/length*reaction.knockback_speed});number(a+KnockbackLeft,float(reaction.knockback_frames));}}}
    }
    return emit(c,a,BehaviorEvent::Hit,&hit);
}
mod_actor_body::Context body_context(uint32_t a,const Decl&d){return {a,a+Stts,ld32(a+Model),a+Matrix,&d.spec.body,&d.body,&d.fingerprint,call,ld32(a+SceneLease)!=0||mod_actor_body::frozen(a)};}
ZoneSink zone_sink;
// the freeze ran out or was lifted: the clip it replaced plays again
void thaw(Cpu*c,uint32_t a){
    const auto*d=declaration(a);const uint32_t b=mod_actor_body::block(a);if(!d||!b)return;const uint32_t saved=ld32(b+mod_actor_body::SavedClip);st32(b+mod_actor_body::SavedClip,0xFFFFFFFFu);
    if((ld32(b+mod_actor_body::FreezeFlags)&mod_actor_body::FreezeClip)&&saved<d->clips.size())animate(c,a,d->clips[saved],6,ld32(b+mod_actor_body::SavedLoop)!=0,{rig_block(a)?number(rig_block(a)+FreezeSpeed):1.f});
    LOG("[mod_actor_body] %s:%s thawed",d->mod.c_str(),d->spec.id.c_str());
}
bool freeze_actor(Cpu*c,uint32_t a,float seconds,const FreezeLook* how=nullptr){
    auto*d=declaration(a);if(!d||!d->body.active||!d->spec.body.freeze.enabled||ld32(a+SceneLease)||carry_busy(a)||!std::isfinite(seconds)||seconds<0)return false;
    uint32_t frames=0;if(seconds>0&&!(frames=mod_actor_body::freeze_frames(seconds,d->spec.body.freeze.max_frames)))return false;
    const std::string clip=how?how->clip:d->spec.body.freeze.clip;
    if(how&&(!std::isfinite(how->blend_frames)||how->blend_frames<0||how->blend_frames>60||how->tint_frames>150||(!clip.empty()&&std::find(d->clips.begin(),d->clips.end(),clip)==d->clips.end())))return false;
    const bool was=mod_actor_body::frozen(a);const auto body=body_context(a,*d);const uint32_t b=mod_actor_body::block(a);
    if(!b||!mod_actor_body::set_frozen(c,body,frames))return false;
    if(frames&&!was){st32(b+mod_actor_body::FreezeFlags,clip.empty()?0:mod_actor_body::FreezeClip);st32(b+mod_actor_body::Tint,how?how->tint_frames<<16:0);
        if(!clip.empty()){st32(b+mod_actor_body::SavedClip,ld32(a+ClipIndex));st32(b+mod_actor_body::SavedLoop,ld32(a+ClipLoop));if(rig_block(a))number(rig_block(a)+FreezeSpeed,asked_speed(a));animate(c,a,clip,how?how->blend_frames:0,true);}
        LOG("[mod_actor_body] %s:%s frozen for %u frames",d->mod.c_str(),d->spec.id.c_str(),frames);}
    if(!frames&&was)thaw(c,a);
    return true;
}
// Zone hits of the last collision pass: shared bodies tell the zone listeners first, then the owner's on_hit.
bool consume_zones(Cpu*c,uint32_t a){
    auto*d=declaration(a);if(!d->body.active||!d->body.zones)return true;
    std::vector<mod_actor_body::ZoneHit> hits;mod_actor_body::consume(c,body_context(a,*d),hits);
    for(const auto&z:hits){
        if(ld32(a+HitSequence)==0xFFFFFFFFu)return true;Hit hit;hit.sequence=ld32(a+HitSequence)+1;st32(a+HitSequence,hit.sequence);
        hit.attack_type=z.attack_type;hit.attack_power=z.attack_power;hit.source_kind=1;hit.source_process_id=z.source_pid;
        hit.position={z.position.x,z.position.y,z.position.z};hit.reaction={z.reaction.x,z.reaction.y,z.reaction.z};hit.zone=z.zone;hit.weapon=z.weapon;hit.flags=(z.flags&~uint32_t(mod_actor_body::FlagFrozen))|(mod_actor_body::frozen(a)?uint32_t(mod_actor_body::FlagFrozen):0u);  // frozen as delivered (an earlier zone of this pass may have frozen it)
        LOG("[mod_actor_body] %s:%s zone %u hit weapon=%u attack_type=0x%X flags=0x%X",d->mod.c_str(),d->spec.id.c_str(),z.zone,z.weapon,z.attack_type,z.flags);
        if(d->spec.body.shared&&zone_sink){const uint32_t pid=ld32(a+4);try{zone_sink(c,a,hit);}catch(...){}if(!valid_actor(a)||ld32(a+4)!=pid)return false;}
        if(!emit(c,a,BehaviorEvent::Hit,&hit))return false;
    }
    return true;
}
bool combat_step(Cpu*c,uint32_t a){
    auto*d=declaration(a);if(!d->spec.combat_enabled)return true;if(!valid_actor(a)||ld32(a+Quarantined)){fail_create(a);return false;}auto state=read_combat(a);const auto previous=state.phase;
    if(!combat::tick(state,combat_config(*d),1,combat_blocked(a))){fail_create(a);st32(a+0x39C,0);return false;}write_combat(a,state);
    if(previous!=state.phase&&state.phase==uint32_t(combat::Phase::Alive))animate(c,a,"idle",0,true);
    if(combat::reserve_reward(state)){
        write_combat(a,state);const uint32_t pid=ld32(a+4);CombatReward result=CombatReward::Failed;
        try{if(d->reward)result=d->reward();}catch(...){}
        if(!valid_actor(a)||ld32(a+4)!=pid)return false;
        combat::settle_reward(state,result!=CombatReward::Failed);write_combat(a,state);
        if(result==CombatReward::Committed&&d->spec.native_heart_drop)mod_actor_native_combat::request_heart(c,a+Heart,{a,pid,ld32(a+0xB0),pid,a+Heart},a+0x314,int8_t(ld8(a+0x326)));
    }
    st32(a+0x39C,combat::alive(state)&&!combat_blocked(a)?4:0);return true;
}
void attack_collision(Cpu*c,uint32_t a,uint32_t play){
    const auto*d=declaration(a);if(!d->spec.combat_enabled||combat_blocked(a)||!combat::attacking(read_combat(a)))return;
    const auto&at=d->spec.combat.attack;const float angle=float(int16_t(ld16(a+0x32A)))*float(motion::Pi/32768);auto center=point(a+0x314);center.x+=std::sin(angle)*at.forward_offset;center.z+=std::cos(angle)*at.forward_offset;center.y+=at.y_offset;
    point(a+AttackSource+0x30,center);call(c,GC(0x020182E0),{a+AttackCyl+0x118,a+AttackSource+0x30});call(c,GC(0x02515E50),{a+AttackStts+0x1C});call(c,GC(0x0200E240),{play+0x26A4,a+AttackCyl});
}
bool carry_acch_bound(uint32_t a){
    // Same immutable native context contract as mod_actor_knockback::bound.
    // Full states retain native objects; validate every borrowed write target
    // before CrrPos, never repair a foreign pointer by silently reinitializing it.
    return ld32(a+Acch+0x2C)==a+0x314&&ld32(a+Acch+0x30)==a+AcchOld&&ld32(a+Acch+0x34)==a+AcchSpeed&&ld32(a+Acch+0x38)==0&&ld32(a+Acch+0x3C)==0&&ld32(a+Acch+0x80)==a&&ld32(a+Acch+8)==ld32(a+4)&&ld32(a+Acch+0x84)==mod_actor_knockback::kCircles&&ld32(a+Acch+0x88)==a+AcchCircles;
}
bool carry_step(Cpu*c,uint32_t a,uint32_t play,uint32_t player){
    auto*d=declaration(a);if(!d->spec.carry_enabled)return false;
    auto state=read_carry(a);if(!valid_actor(a)||!carry::valid(state,ld32(a+4))||ld32(a+Quarantined)){carry_quarantine(a);return true;}
    if(state.phase==0&&(ld32(a+0x2E0)&0x2000)){st32(a+0x39C,0);return true;}
    if(state.phase!=1&&(ld32(a+0x2E0)&0x2000)){carry_quarantine(a);return true;}
    if(state.phase==1){if(state.link_pid!=ld32(player+4)||!carry_link(c,player,a)||!(ld32(a+0x2E0)&0x2000)){carry_quarantine(a);return true;}st32(a+0x39C,0);return true;}
    if(state.phase==3&&state.frames==0){if(call(c,GC(0x025D57E0),{a})){state.frames=1;write_carry(a,state);}}
    if(state.phase!=2){st32(a+0x39C,state.phase==0&&!ld32(a+SceneLease)?0x10:0);return state.phase!=0;}
    st32(a+0x39C,0);if(ld32(a+SceneLease)||!carry::advance(state)){carry_quarantine(a);return true;}
    if(!ld32(a+AcchReady)){if(!mod_actor_knockback::initialize(c,knockback_context(a),number(a+Radius),number(a+Height))){carry_quarantine(a);return true;}st32(a+AcchReady,1);}
    const auto before=point(a+0x314);story_notebook::WorldPoint desired{before.x+state.vx,before.y+state.vy,before.z+state.vz};
    if(!motion::valid(motion_point(desired))||!carry_acch_bound(a)){carry_quarantine(a);return true;}
    point(a+AcchOld,before);point(a+AcchSpeed,{state.vx,state.vy,state.vz});point(a+0x314,desired);call(c,GC(0x024F08A8),{a+Acch,play+0x12A0});const auto accepted=point(a+0x314);
    if(!valid_actor(a)||!carry_acch_bound(a)||!motion::valid(motion_point(accepted))||std::hypot(accepted.x-before.x,accepted.z-before.z)>51||std::fabs(accepted.y-before.y)>100){point(a+0x314,before);carry_quarantine(a);return true;}
    const bool ground=state.vy<=0&&(ld32(a+Acch+0x28)&0x20);const bool wall=std::hypot(accepted.x-desired.x,accepted.z-desired.z)>.5f;
    if(wall&&!ground&&!d->spec.carry_break_on_impact){state.vx=state.vz=0;write_carry(a,state);return true;}
    if(ground||wall){carry::impact(state,d->spec.carry_break_on_impact);write_carry(a,state);if(d->spec.carry_break_on_impact){bool committed=false;try{if(d->carry_break)committed=d->carry_break();}catch(...){}if(!valid_actor(a))return true;if(!committed){carry_quarantine(a);return true;}if(call(c,GC(0x025D57E0),{a}))state.frames=1;write_carry(a,state);}else write_motion(a+Motion,read_motion(a+CarryMotion));}
    else write_carry(a,state);return true;
}
mod_actor_scene_room::Rooms scene_rooms;
// the scene's actors in the stage's layer meanwhile (mod_actor_scene_room.h): fopAcM_setStageLayer / fopAcM_setRoomLayer
// (fpcM_ChangeLayerID, done by the process manager's next priority pass), the rooms' scene ids (getStatusProcID)
bool (*room_scene_check)(Cpu*,int)=nullptr;  // tests: a stand-in (set_room_scene_check)
bool room_scene_alive(Cpu*c,int room){
    if(room_scene_check)return room_scene_check(c,room);
    if(room<0||room>63)return false;const uint32_t id=ld32(GD(0x1047E8F0)+uint32_t(room)*0x22C);
    return id&&id!=0xFFFFFFFFu&&call(c,GC(0x025DC80C),{id})!=0;  // fopScnM_SearchByID
}
void scene_layer_begin(Cpu*c,uint32_t a){
    if(scene_rooms.holds(ld32(a+4)))return;const int room=int8_t(ld8(a+0x2EC+0x12));  // home.roomNo
    if(!room_scene_alive(c,room))return;call(c,GC(0x025D537C),{a});scene_rooms.moved(ld32(a+4),room);
}
void scene_layer_end(Cpu*c,uint32_t a){  // its execute while no scene holds it
    int room=-1;const auto back=scene_rooms.release(ld32(a+4),[&](int n){return room_scene_alive(c,n);},room);
    if(back==mod_actor_scene_room::Back::Room)call(c,GC(0x025D5418),{a,uint32_t(room)});
    else if(back==mod_actor_scene_room::Back::Delete){const auto*d=declaration(a);LOG("[mod-actor] %s:%s: its room %d was unloaded while a scene held it; it goes (made again when the room loads)",d?d->mod.c_str():"",d?d->spec.id.c_str():"",room);call(c,GC(0x025D57E0),{a});}
}
// A continuous game effect ("emitter", particle_emitter.h): set once with the actor's own callback (its block at
// Emitter), moved with the actor each step; a refused set (its bank's effect missing, the particle system busy) is
// tried again a second later. The callback's end at the actor's delete lets it die out.
static_assert(0x1040+particle_emitter::kBlockBytes+4<=kInstanceBytes,"the emitter's block fits the actor");
void emitter_step(Cpu*c,uint32_t a,const Decl&d){
    const auto& e=d.spec.emitter;const uint32_t block=a+Emitter;
    const particle_emitter::Vec at{number(a+0x314),number(a+0x318),number(a+0x31C)};const int16_t yaw=int16_t(ld16(a+0x32A));
    if(!particle_emitter::emitter_of(block)){
        const uint32_t wait=ld32(block+particle_emitter::kBlockBytes);if(wait){st32(block+particle_emitter::kBlockBytes,wait-1);return;}
        const bool was=ld32(block+particle_emitter::kRunning)!=0;
        if(!particle_emitter::start(c,call,block,e,at,yaw,int(int8_t(ld8(a+0x326))))){st32(block+particle_emitter::kBlockBytes,30);if(!was)LOG("[mod_actor] %s:%s emitter %s refused (tried again in a second)",d.mod.c_str(),d.spec.id.c_str(),std::string(e.effect->name).c_str());return;}
        LOG("[mod_actor] %s:%s emitter %s runs (emitter %08X)",d.mod.c_str(),d.spec.id.c_str(),std::string(e.effect->name).c_str(),particle_emitter::emitter_of(block));
    }
    particle_emitter::step(block,e,at,yaw);
    // WWHD_PARTICLE_TRACE=1: each emitter's state every 5 s (its emitter, flags +0x254, max frame +0x5C, rate +0x34)
    static const bool trace=std::getenv("WWHD_PARTICLE_TRACE")!=nullptr;
    if(trace){static std::unordered_map<uint32_t,unsigned> steps;unsigned&n=steps[a];if(n++%150==0){const uint32_t em=particle_emitter::emitter_of(block);
        LOG("[mod_actor] %s:%s emitter %s state: emitter %08X flags %08X max_frame %d rate %.2f",d.mod.c_str(),d.spec.id.c_str(),std::string(e.effect->name).c_str(),em,em?ld32(em+0x254):0,em?int32_t(ld32(em+0x5C)):0,em?double(u32_as_f32(ld32(em+0x34))):0.0);}}
}
// a lamp's lit spot ("light_spot", light_spot.h): its spot and lens from the actor's frame into the world, each step
void queue_light_spot(uint32_t a,const story_notebook::ManifestLightSpot& ls){
    if(!ls.enabled||light_spot::queue().next.size()>=light_spot::kMaxQueued)return;
    const std::array<float,3> at={number(a+0x314),number(a+0x318),number(a+0x31C)};
    const int16_t pitch=int16_t(ld16(a+0x328)),yaw=int16_t(ld16(a+0x32A));
    light_spot::Spot s;
    if(light_spot::make(light_spot::from_actor(at,pitch,yaw,{ls.lens.x,ls.lens.y,ls.lens.z}),light_spot::from_actor(at,pitch,yaw,{ls.spot.x,ls.spot.y,ls.spot.z}),ls.radius,ls.rgb,s,ls.strength))
        light_spot::queue().next.push_back(s);
}
void execute(Cpu*c){uint32_t a=c->r[3];auto*d=declaration(a);if(!d){result(c,1);return;}if(d->spec.emitter.enabled&&!d->visual_role)emitter_step(c,a,*d);if(valid_actor(a))queue_light_spot(a,d->spec.light_spot);if(!ld32(a+SceneLease)&&scene_rooms.holds(ld32(a+4)))scene_layer_end(c,a);if(d->visual_role){if(valid_actor(a)){st32(a+CollisionFlags,0);st32(a+0x39C,0);if(d->visual_role==2&&ld32(a+0x854))call(c,GC(0x025E742C),{ld32(a+0x854)});transform(a);}result(c,1);return;}if(d->spec.world_object()){
    bool unchanged=true;auto expected=d->spec.position;auto rotation=d->spec.rotation;
    if(d->spec.water_object()){const auto state=water_state(a);unchanged=state.initialized;expected={state.position.x,state.position.y,state.position.z};rotation={state.rotation.x,state.rotation.y,state.rotation.z};}
    const float position[]={expected.x,expected.y,expected.z},angles[]={rotation.x,rotation.y,rotation.z},scale[]={d->spec.scale.x,d->spec.scale.y,d->spec.scale.z};
    for(unsigned i=0;i<3;++i){const float p=number(a+0x314+i*4);unchanged&=std::isfinite(p)&&std::fabs(p-position[i])<=.01f;unchanged&=std::isfinite(angles[i])&&std::fabs(angles[i])<=360.f&&ld16(a+0x328+i*2)==uint16_t(int32_t(angles[i]*32768.f/180.f));unchanged&=number(a+0x330+i*4)==scale[i];}
    unchanged&=!read_motion(a+Motion).enabled&&ld32(a+CollisionFlags)==0;
    if(!unchanged){retire_world(c,a);fail_create(a);result(c,1);return;}
}if(d->spec.world_object()&&!story_world_collision::native::stored(a,world_identity(a,*d))){retire_world(c,a);fail_create(a);result(c,1);return;}if(piece_draw(*d)&&ld32(a+PieceAnimation))call(c,GC(0x025E742C),{ld32(a+PieceAnimation)});HeadingExecuteScope heading_scope(a);uint32_t play=call(c,GC(0x025200D4),{});if(!play||!ld32(play+GI(0x5B34))){result(c,1);return;}const uint32_t player=ld32(play+GI(0x5B34));if(restored.erase({a,ld32(a+4)})){call(c,GC(0x0251621C),{a+Cyl});if(d->body.active)mod_actor_body::clear_hits(c,body_context(a,*d));if(!emit(c,a,BehaviorEvent::CreateRestored)){result(c,1);return;}}if(d->body.active){mod_actor_body::consume_attacks(c,body_context(a,*d));if(mod_actor_body::tick(c,body_context(a,*d)))thaw(c,a);}if(!combat_step(c,a)||!emit(c,a,BehaviorEvent::Execute)||!consume_hit(c,a,player)||!consume_zones(c,a)){result(c,1);return;}const bool body_frozen=d->body.active&&mod_actor_body::frozen(a);const bool carry_motion=carry_step(c,a,play,player);knockback_movement(c,a,play,player);if(!carry_motion&&!body_frozen&&(!d->spec.combat_enabled||read_combat(a).phase==uint32_t(combat::Phase::Alive)))movement(c,a,play,player);if(!body_frozen)look(c,a,player);if(const uint32_t morf=ld32(a+Morf)){if(!body_frozen||(ld32(mod_actor_body::block(a)+mod_actor_body::FreezeFlags)&mod_actor_body::FreezeClip))clip_step(c,a,morf);else clip_held(a,morf);}if(ld32(a+CollisionFlags)&2)for(unsigned i=0;i<3;++i)st32(a+0x314+i*4,f32_as_u32(u32_as_f32(ld32(a+0x314+i*4))+u32_as_f32(ld32(a+Stts+i*4))));call(c,GC(0x02515E50),{a+Stts+0x1C});for(unsigned i=0;i<3;++i){float v=u32_as_f32(ld32(a+0x314+i*4))+(i==1?(d->spec.carry_enabled?30.f:number(a+Height)*0.7f):0);st32(a+0x37C+i*4,f32_as_u32(v));st32(a+0x390+i*4,f32_as_u32(v));}
    switch(camera::step(camera_frame_state,a,ld32(a+4))){case camera::Step::Apply:camera_apply(play,a,camera_frame_state.local);break;case camera::Step::Release:camera_release(play,ld32(a+4));break;default:break;}
    call(c,GC(0x020182E0),{a+Cyl+0x118,a+0x314});c->f[1].ps0=number(a+Radius);call(c,GC(0x020184DC),{a+Cyl+0x118});c->f[1].ps0=number(a+Height);call(c,GC(0x02018428),{a+Cyl+0x118});st32(a+Cyl+0x18,d->hits?target_sprm(d):0);st32(a+Cyl+0x28,d->spec.combat_enabled?0xFFFFFFFFu:d->hits?2u:0u);st32(a+Cyl+0x94,d->hits?6:0);if(!carry_busy(a)&&(ld32(a+CollisionFlags)&1)&&(!d->spec.combat_enabled||combat::alive(read_combat(a))))call(c,GC(0x0200E240),{play+0x26A4,a+Cyl});attack_collision(c,a,play);
if(ld16(a+0xF8)==1){
    const uint32_t player=ld32(play+GI(0x5B34));
    if(player){const float dx=u32_as_f32(ld32(player+0x314))-u32_as_f32(ld32(a+0x314)),dz=u32_as_f32(ld32(player+0x31C))-u32_as_f32(ld32(a+0x31C));st16(a+0x32A,uint16_t(int32_t(std::atan2(dx,dz)*32768.0/3.14159265358979323846)));}
    // Guest talk state is independent of native message IDs: zero is a successful messageSet result.
    // 0 = inactive, 1 = native message started, 2 = closed, waiting for event reset.
    if(!talk_actor&&ld32(a+Talk)!=2&&story_mail::can_say()){
        const bool resumed=ld32(a+Talk)==1;TalkSelection selection;
        if(d->talk_provider){bool accepted=false;try{accepted=d->talk_provider(a,resumed,selection);}catch(...){}
            if(!accepted){story_mail::unsay();talk_completed={};custom_talk=false;talk_actor=0;text.clear();st32(a+Talk,2);
                // Cancel only our actual native talk owner; passive cached IDs
                // alone never permit resetting a foreign or idle event.
                const uint32_t control=play+0x51D0,pid=ld32(a+4);
                if(ld8(control+0xC2)==1&&(ld32(control+0xC4)==pid||ld32(control+0xC8)==pid||ld32(control+0xCC)==pid))st16(control+0xE8,ld16(control+0xE8)|8);
                if(!emit(c,a,BehaviorEvent::TalkCancel)){result(c,1);return;}result(c,1);return;}}
        talk_actor=a;custom_talk=bool(d->talk_provider);talk_completed=std::move(selection.completed);
        if(!resumed){animate(c,a,"talk",6,true);if(!emit(c,a,BehaviorEvent::TalkBegin)){result(c,1);return;}}story_mail::append_utf16(custom_talk?selection.lines:d->spec.lines,true,text);story_mail::say(0x2CF3,&text);
        uint32_t message=0;
        if(!resumed){message=call(c,GC(0x025F7DB0),{ld32(GD(0x101F4B5C)),0x2CF3,a+0x37C});
            if(message!=0xFFFFFFFFu)st32(a+Talk,1);
            else {story_mail::unsay();talk_actor=0;text.clear();talk_completed={};custom_talk=false;st32(a+Talk,2);animate(c,a,"idle",6,true);if(!emit(c,a,BehaviorEvent::TalkCancel)){result(c,1);return;}}}
        if(talk_trace())LOG("[mod_actor_talk] %s actor=%08X message=%08X state=%u",resumed?"resume":"start",a,message,ld32(a+Talk));
    }else if(talk_actor==a){
        const uint32_t status=call(c,GC(0x025F795C),{ld32(GD(0x101F4B5C))});
        if(talk_trace()&&ld32(a+TalkStatus)!=status){LOG("[mod_actor_talk] status actor=%08X state=%u status=%u",a,ld32(a+Talk),status);st32(a+TalkStatus,status);}
        if(status==0xE){
            // Native NPC next_msgStatus chooses ENDS at DISPLAYED; the native window then handles A.
            call(c,GC(0x025F74D0),{ld32(GD(0x101F4B5C)),0x10});
        }else if(status==0x12){
            call(c,GC(0x025F74D0),{ld32(GD(0x101F4B5C)),0x13});
            st16(play+0x51D0+0xE8,ld16(play+0x51D0+0xE8)|8);
            story_mail::unsay();talk_actor=0;text.clear();st32(a+Talk,2);
            if(talk_trace())LOG("[mod_actor_talk] finish actor=%08X command=%u event_flags=%04X",a,unsigned(ld16(a+0xF8)),unsigned(ld16(play+0x51D0+0xE8)));
            auto completed=std::move(talk_completed);const bool custom=custom_talk;custom_talk=false;
            animate(c,a,"idle",6,true);if(!emit(c,a,BehaviorEvent::TalkEnd)){result(c,1);return;}if(custom){if(completed)completed();}else if(d->talked)d->talked();
        }
    }
}else {
    if(talk_actor==a){if(talk_trace())LOG("[mod_actor_talk] cancel actor=%08X",a);story_mail::unsay();talk_actor=0;text.clear();talk_completed={};custom_talk=false;animate(c,a,"idle",6,true);if(!emit(c,a,BehaviorEvent::TalkCancel)){result(c,1);return;}}
    st32(a+Talk,0);st32(a+TalkStatus,0);st16(a+0xFA,ld16(a+0xFA)|1);
}
if(d->mod=="world-objects-w0"){story_world_collision::proof::pose(c,a,call);transform(a);if(!story_world_collision::proof::move(c,a,call)){result(c,1);return;}}else{if(d->spec.water_object()&&!water_step(c,a,*d,false)){retire_world(c,a);fail_create(a);result(c,1);return;}transform(a);if(const uint32_t morf=ld32(a+Morf),rig=morf?rig_block(a):0;rig&&(ld32(rig+Posed)||d->posed)){pose_evaluate(c,a,morf);pose_check(a,ld32(a+Model));if(d->posed&&!emit(c,a,BehaviorEvent::Posed)){result(c,1);return;}}if(d->body.active){const auto body=body_context(a,*d);mod_actor_body::place(c,body,play);mod_actor_body::move_ride(c,body);}if(d->spec.world_object()&&!story_world_collision::native::move(c,a,world_identity(a,*d),call)){retire_world(c,a);fail_create(a);result(c,1);return;}if(d->spec.world_object()&&!grapple_update(c,a,*d)){retire_world(c,a);fail_create(a);result(c,1);return;}}heading_scope.complete=true;result(c,1);}
void trace_pose(uint32_t actor,uint32_t model,uint32_t morf){
    static int remaining=[](){const char* value=std::getenv("WWHD_MOD_ACTOR_POSE_TRACE");return value?std::clamp(std::atoi(value),0,120):0;}();
    if(!remaining||!morf)return;const uint32_t joints=ld32(model+0x2C),matrix=joints?ld32(joints+0x10):0;const unsigned count=joints?ld16(joints+0x2C):0;
    if(!matrix||!count||count>kMaxBones)return;--remaining;
    const uint32_t data=ld32(model+0xAC),resource=data?ld32(data+8):0;
    LOG("[mod_actor_pose_identity] actor=%08X model=%08X morf=%08X modeldata=%08X resource=%08X",actor,model,morf,data,resource);
    for(unsigned j=0;j<count;++j){float m[12];for(unsigned k=0;k<12;++k)m[k]=u32_as_f32(ld32(matrix+j*48+k*4));
        LOG("[mod_actor_pose] actor=%08X model=%08X frame=%.6f joint=%u matrix=%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f",actor,model,double(u32_as_f32(ld32(morf+0x9C))),j,double(m[0]),double(m[1]),double(m[2]),double(m[3]),double(m[4]),double(m[5]),double(m[6]),double(m[7]),double(m[8]),double(m[9]),double(m[10]),double(m[11]));}
}
// A distant view, an island ground or a kit model (an island, a ruin) is seen from across its square as the
// game's islands are: it draws with the sea's far distance as the clipper's far plane, and create gives it ten
// times the cull distance (cullSizeFar); a world object without it is culled about 250 m away. The camera's own
// far plane and the sea's fog still apply, so far off it is the fogged silhouette the game's islands are.
// A distant view's fog, as the game's distant islands look (d_a_lod_bg): the room's fog ends a little over 300 m
// away, where the room's own models give way to the distant views; a distant view begins to haze there and is
// fully hazed at eight times that, so an island two squares away is a pale shape on the horizon, not gone.
inline void distant_fog(uint32_t tevstr){const float end=ldf32(tevstr+0xAC);if(!(end>0))return;number(tevstr+0xA8,end);number(tevstr+0xAC,end*8.f);}
struct DistantClipScope {
 Cpu*c;uint32_t clip=0,previous=0;
 DistantClipScope(Cpu*cpu,bool enabled,float far=500000.f):c(cpu){if(enabled){clip=GD(0x1048CFF0);previous=ld32(clip+0x54);if(!(far>u32_as_f32(previous))){clip=0;return;}number(clip+0x54,far);try{call(c,GC(0x0283801C),{clip});}catch(...){st32(clip+0x54,previous);throw;}}}
 ~DistantClipScope(){if(clip){st32(clip+0x54,previous);try{call(c,GC(0x0283801C),{clip});}catch(...){}}}
};
// Coast BTK is seeded from the retail phase, then its native controller advances
// on actor updates. New islands have no retail shore-sound actor to tick the shared clock.
struct CoastDrawScope {
 uint32_t opa=0,xlu=0;bool active=false;
 CoastDrawScope(Cpu*c,uint32_t actor,uint32_t model,bool enabled){if(!enabled)return;const uint32_t play=call(c,GC(0x025200D4),{}),btk=ld32(actor+0x854);const uint32_t data=ld32(model+0xAC);if(!play||!btk||!data)return;const float phase=ldf32(btk+4);c->f[1].ps0=phase;call(c,GC(0x025E7FC4),{btk,data});const char*trace=std::getenv("WWHD_WORLD_VISUAL_TRACE");const unsigned tick=ld32(actor+Userdata);if(trace&&std::strcmp(trace,"1")==0&&(tick<4||tick%300==0))LOG("[world_foam] actor=%08X phase=%.3f sample_frame=%.3f binding=%08X backend=%08X",actor,double(phase),double(ldf32(btk+4)),ld32(data+0x44),btk+0x10);opa=ld32(GD(0x104B4634));xlu=ld32(GD(0x104B4638));st32(GD(0x104B4634),ld32(play+GI(0x5D70)));st32(GD(0x104B4638),ld32(play+GI(0x5D74)));active=true;}
 ~CoastDrawScope(){if(active){st32(GD(0x104B4634),opa);st32(GD(0x104B4638),xlu);}}
};
// A game piece draws like the island draws it (daBg_Draw 02079D08): each part with its background light
// set (settingTevStruct BG0..BG3, no position) on the actor's own tevstr, which knows the room it is in,
// on the background draw lists.
struct BackgroundLists {
 uint32_t opa=0,xlu=0;bool active=false;
 BackgroundLists(uint32_t play){if(!play)return;opa=ld32(GD(0x104B4634));xlu=ld32(GD(0x104B4638));st32(GD(0x104B4634),ld32(play+GI(0x5D70)));st32(GD(0x104B4638),ld32(play+GI(0x5D74)));active=true;}
 ~BackgroundLists(){if(active){st32(GD(0x104B4634),opa);st32(GD(0x104B4638),xlu);}}
 // the actors' own draw lists while it lives (a part drawn as a model actor's), then the background lists again
 struct Pause {BackgroundLists& l;uint32_t bo=0,bx=0;Pause(BackgroundLists& lists):l(lists){if(l.active){bo=ld32(GD(0x104B4634));bx=ld32(GD(0x104B4638));st32(GD(0x104B4634),l.opa);st32(GD(0x104B4638),l.xlu);}}
  ~Pause(){if(l.active){st32(GD(0x104B4634),bo);st32(GD(0x104B4638),bx);}}};
};
void draw_piece(Cpu*c,uint32_t a,const PieceDraw&piece){
    const uint32_t env=call(c,GC(0x02555D0C),{});BackgroundLists lists(call(c,GC(0x025200D4),{}));
    const uint32_t models[2]={ld32(a+Model),ld32(a+PieceSecond)};
    if(heap_trace()){static std::set<uint32_t> seen;if(seen.insert(a).second)LOG("[game_pieces] draw actor=%08X models=%08X,%08X lights=%d,%d",a,models[0],models[1],piece.light[0],piece.light[1]);}
    // an animated second part (an island's water): its texture animation at the current frame, as the island's own (daBg_Draw)
    const unsigned animated=piece.animated==0?0u:1u;
    if(const uint32_t btk=ld32(a+PieceAnimation);btk&&models[animated]&&piece.animation>0)if(const uint32_t data=ld32(models[animated]+0xAC)){c->f[1].ps0=ldf32(btk+4);call(c,GC(0x025E7FC4),{btk,data});}
    for(unsigned k=0;k<2;++k){if(!models[k])continue;
        // light 0: a kit model's own-texture part, lit and listed as a model actor is (draw below)
        if(piece.light[k]==0){BackgroundLists::Pause pause(lists);call(c,GC(0x025626A4),{env,0u,a+0x314,a+0x110});call(c,GC(0x02562F5C),{env,models[k],a+0x110});call(c,GC(0x025E2DE0),{models[k],0});continue;}
        call(c,GC(0x025626A4),{env,uint32_t(piece.light[k]),0u,a+0x110});call(c,GC(0x02562F5C),{env,models[k],a+0x110});call(c,GC(0x025E2DE0),{models[k],0});}
}
void draw(Cpu*c){uint32_t a=c->r[3];const auto*d=declaration(a);if(!d||!valid_actor(a)){result(c,1);return;}if(d->visual_role||!d->spec.distant.model.empty()){const uint32_t play=call(c,GC(0x025200D4),{}),link=play?ld32(play+GI(0x5B34)):0;const int room=link?int(int8_t(ld8(link+0x326))):-1;const float x=link?ldf32(link+0x314):NAN,z=link?ldf32(link+0x31C):NAN;const int square=std::isfinite(x)&&std::isfinite(z)?1+int(std::clamp(std::lround(z/100000.f),-3L,3L)+3)*7+int(std::clamp(std::lround(x/100000.f),-3L,3L)+3):-1;const bool visible=d->visual_role==1?room==int(int8_t(ld8(a+0x326)))&&square>0&&square!=int(d->spec.room):(!d->visual_role||room==int(int8_t(ld8(a+0x326))))&&square==int(d->spec.room);if(!visible){result(c,1);return;}}const int heading_before=int16_t(ld16(a+0x32A));if(!emit(c,a,BehaviorEvent::Draw)){result(c,1);return;}uint32_t m=ld32(a+Model);if(const auto*piece=piece_draw(*d)){if(m){DistantClipScope far_clip(c,d->visual_role==1||d->spec.background_drawn());draw_piece(c,a,*piece);}result(c,1);return;}if(m){uint32_t env=call(c,GC(0x02555D0C),{});call(c,GC(0x025626A4),{env,d->visual_role==2?2u:0u,d->visual_role==2?0u:a+0x314,a+0x110});if(d->body.active)mod_actor_body::tint(a,d->spec.body);if(d->visual_role==1)distant_fog(a+0x110);call(c,GC(0x02562F5C),{env,m,a+0x110});LookScope look_scope(a,m);DistantClipScope far_clip(c,d->visual_role==1||d->spec.cull_far>1,d->visual_role==1?500000.f:d->spec.cull_far*kCullUnit);CoastDrawScope coast_scope(c,a,m,d->visual_role==2);if(d->visual_role==2&&!coast_scope.active){result(c,1);return;}if(d->visual_role){const char*trace=std::getenv("WWHD_WORLD_VISUAL_TRACE");if(trace&&std::strcmp(trace,"1")==0){const uint32_t tick=ld32(a+Userdata)+1;st32(a+Userdata,tick);if(tick==1||tick%300==0)LOG("[world_visual] draw mod=%s id=%s role=%u actor=%08X pid=%u room=%d model=%08X",d->mod.c_str(),d->spec.id.c_str(),d->visual_role,a,ld32(a+4),int(int8_t(ld8(a+0x326))),m);}}mod_actor_shadow_proof::begin_model(m);if(const uint32_t morf=ld32(a+Morf)){PoseScope scope(morf);if(scope.root){morph_from_put(a,morf);call(c,GC(0x025E54D8),{morf});pose_done(a,morf);}}else call(c,GC(0x025E2DE0),{m,0});trace_pose(a,m,ld32(a+Morf));heading_draw(a,heading_before,m);mod_actor_shadow_proof::end_model();}result(c,1);}
void resource_table(Cpu*c){
    const uint32_t info=c->r[3],key=c->r[4],heap=c->r[5];
    const uint32_t chars=key?ld32(key):0;
    
    const Decl* found=nullptr;
    if(chars)for(const auto& d:declarations)if(std::strncmp(reinterpret_cast<const char*>(mem::ptr(chars)),d.archive.c_str(),64)==0){found=&d;break;}
    if(!found&&chars)if(const auto*copy=game_archive_copies::find(reinterpret_cast<const char*>(mem::ptr(chars)))){
        // a game archive's renamed copy (game_archive_copies.h): the model at 1, its clips from 2, its textures after them, by
        // name as the game's own loader registers them (models "<name>.bmd", clips "<name>.bck", textures "<name>.bti")
        const Cpu incoming=*c;const uint32_t count=game_archive_copies::slots(*copy);
        call(c,GC(0x02604470),{info,count,heap});call(c,GC(0x026044E0),{info,count,heap});
        st32(scratch+200,scratch+128);st32(scratch+204,GD(0x10012504));
        auto load=[&](uint32_t fn,const std::string& name,uint32_t index){if(name.size()>=64)return;std::memcpy(mem::ptr(scratch+128),name.c_str(),name.size()+1);call(c,fn,{info,index,index,scratch+200,heap});};
        load(GC(0x02608308),copy->model+".bmd",1);
        for(size_t i=0;i<copy->clips.size();++i)load(GC(0x0260873C),copy->clips[i]+".bck",uint32_t(2+i));
        for(size_t i=0;i<copy->textures.size();++i)load(GC(0x02609A3C),copy->textures[i]+".bti",uint32_t(2+copy->clips.size()+i));
        for(size_t i=0;i<copy->btps.size();++i)load(GC(0x02608B90),copy->btps[i]+".btp",uint32_t(2+copy->clips.size()+copy->textures.size()+i));
        LOG("[game_copy] %s: the copy of %s, its model %s and %zu clips (%zu of the game's), %zu textures",copy->name.c_str(),copy->archive.c_str(),copy->model.c_str(),copy->clips.size(),copy->clips.size(),copy->textures.size());
        *c=incoming;return;
    }
    if(!found){if(!story_item_models::resource_table(c))original(c,GC(0x02604550));return;}
    const Cpu incoming=*c;
    if(archive_measurement&&archive_measurement->declaration==found){archive_measurement->heap=heap;archive_measurement->info=info;}
    const uint32_t before=heap_trace()?heap_free(c,heap):0;
    if(const auto set=piece_sets.find(found->archive);set!=piece_sets.end()){
        // a game piece set: every model of the set, slot i+1 = models[i] (scratch+128: 64 bytes)
        st32(scratch+200,scratch+128);st32(scratch+204,GD(0x10012504));
        const auto anims=piece_animations.find(found->archive);const size_t animation_count=anims==piece_animations.end()?0:anims->second.size();
        const uint32_t count=uint32_t(set->second.size()+animation_count)+1;call(c,GC(0x02604470),{info,count,heap});call(c,GC(0x026044E0),{info,count,heap});
        for(size_t i=0;i<set->second.size();++i){const std::string name=set->second[i]+".bmd";if(name.size()>=64)continue;std::memcpy(mem::ptr(scratch+128),name.c_str(),name.size()+1);call(c,GC(0x02608308),{info,uint32_t(i+1),uint32_t(i+1),scratch+200,heap});}
        // the animated parts' texture animations (an island's water), after the models
        for(size_t j=0;j<animation_count;++j){const std::string name=anims->second[j]+".btk";if(name.size()>=64)continue;std::memcpy(mem::ptr(scratch+128),name.c_str(),name.size()+1);const uint32_t index=uint32_t(set->second.size()+j+1);call(c,GC(0x02608F80),{info,index,index,scratch+200,heap});}
        if(heap_trace()){const uint32_t after=heap_free(c,heap);LOG("[mod_actor_heaps] archive=%s stage=resource_table heap=%08X free_before=%u free_after=%u delta=%lld models=%zu",found->archive.c_str(),heap,before,after,static_cast<long long>(before)-after,set->second.size());}
        *c=incoming;return;
    }
    const std::string filename=found->archive+".bmd";
    std::memcpy(mem::ptr(scratch+128),filename.c_str(),filename.size()+1);
    st32(scratch+200,scratch+128);st32(scratch+204,GD(0x10012504));
    const uint32_t count=uint32_t(found->index)+1+uint32_t(found->clips.size())+uint32_t(found->visual_role==2);
    call(c,GC(0x02604470),{info,count,heap});call(c,GC(0x026044E0),{info,count,heap});
    const uint32_t model_before=heap_trace()?heap_free(c,heap):0;
    call(c,GC(0x02608308),{info,uint32_t(found->index),uint32_t(found->index),scratch+200,heap});
    for(size_t i=0;i<found->clips.size();++i){
        const std::string clip=found->clips[i]+".bck";std::memcpy(mem::ptr(scratch+128),clip.c_str(),clip.size()+1);
        const uint32_t index=uint32_t(found->index)+1+uint32_t(i);call(c,GC(0x0260873C),{info,index,index,scratch+200,heap});
    }
    if(found->visual_role==2){const std::string coast=found->archive+".btk";std::memcpy(mem::ptr(scratch+128),coast.c_str(),coast.size()+1);const uint32_t index=uint32_t(found->index)+1;call(c,GC(0x02608F80),{info,index,index,scratch+200,heap});}
    if(heap_trace()){const uint32_t after=heap_free(c,heap);LOG("[mod_actor_heaps] archive=%s stage=resource_model heap=%08X free_before=%u free_after=%u delta=%lld",found->archive.c_str(),heap,model_before,after,static_cast<long long>(model_before)-after);}
    if(heap_trace()){const uint32_t after=heap_free(c,heap);LOG("[mod_actor_heaps] archive=%s stage=resource_table heap=%08X free_before=%u free_after=%u delta=%lld",found->archive.c_str(),heap,before,after,static_cast<long long>(before)-after);}
    LOG("[mod_actor] native archive table %s index=%d model=%08X",found->archive.c_str(),found->index,ld32(info+0x60)?ld32(ld32(info+0x60)+uint32_t(found->index)*4):0);
    *c=incoming;
}
void backing_archive_wrapper(Cpu*c){
    const uint32_t manager=c->r[3],key=c->r[4],allocation_heap=c->r[6],chars=key?ld32(key):0;const Decl* own=nullptr;
    if(heap_trace()){const Cpu keep=*c;LOG("[heap_sample] load %.32s heap=%08X free=%u total_free=%u size=%u",chars?reinterpret_cast<const char*>(mem::ptr(chars)):"",allocation_heap,heap_free(c,allocation_heap),guest_heap::readable(allocation_heap,0x10)?call(c,GC(0x027EC1FC),{allocation_heap}):0,heap_size(c,allocation_heap));seen_heap(c,allocation_heap,"backing");*c=keep;}
    if(chars)for(const auto& d:declarations)if(std::strncmp(reinterpret_cast<const char*>(mem::ptr(chars)),d.archive.c_str(),64)==0){own=&d;break;}
    if(!own){if(!story_item_models::backing_archive_wrapper(c))original(c,GC(0x02612E64));return;}
    const Cpu incoming=*c;const uint32_t before=heap_free(c,allocation_heap);
    const bool cached=call(c,GC(0x02612504),{manager,key})!=0;
    // room for the archive itself and the game's reserve: the archive's own size (its file), or without the file the most
    // an archive of its kind may take (a game piece or kit model set PieceRoomLimit, a model ModelLimit). The limit is
    // the room's budget for all its pieces together; as the need of one 3 MB kit model or 5 MB building set it refused
    // them with up to 32 MiB free (issue #281: a watched kit model's new version, and island buildings, "backing heap
    // reserve prevents loading" until something else freed room). Test: WWHD_TEST_BACKING_FREE=<bytes> caps the free
    // space the check sees (a fuller heap).
    static const uint64_t test_free=[]{const char*e=std::getenv("WWHD_TEST_BACKING_FREE");return e?std::strtoull(e,nullptr,10):0ull;}();
    const uint64_t seen=test_free?std::min<uint64_t>(before,test_free):before;
    const uint64_t own_bytes=budget::archive_need(actor_model_cache::archive_for("/vol/content/Common/Object/"+own->archive+".szs"));
    const uint64_t need=budget::BackingReserve+(own_bytes?own_bytes:piece_sets.contains(own->archive)?budget::PieceRoomLimit:own->rig.high?budget::DetailedModelLimit:budget::ModelLimit);
    if(!cached&&seen<need){*c=incoming;result(c,0);LOG("[mod_actor_budget] backing heap reserve prevents loading %s (%llu bytes free, %llu needed: the archive and a reserve of %s)",own->archive.c_str(),static_cast<unsigned long long>(seen),static_cast<unsigned long long>(need),budget::mib(budget::BackingReserve).c_str());return;}
    *c=incoming;
    original(c,GC(0x02612E64));const Cpu returned=*c;
    const uint32_t after=heap_free(c,allocation_heap);
    uint32_t resource=0,buffer=0,bytes=0,owner=0;
    if(returned.r[3]){resource=call(c,GC(0x026123FC),{manager,key});if(resource){buffer=ld32(resource+0x14);bytes=ld32(resource+0x18);if(buffer)owner=call(c,GC(0x02755FEC),{ld32(GD(0x101F8B4C)),buffer});}}
    if(returned.r[3]&&before>after)model_cost(own,8,before-after);
    if(heap_trace())LOG("[mod_actor_heaps] archive=%s stage=archive_backing heap=%08X free_before=%u free_after=%u delta=%lld resource=%08X buffer=%08X buffer_bytes=%u buffer_owner=%08X",own->archive.c_str(),allocation_heap,before,after,static_cast<long long>(before)-after,resource,buffer,bytes,owner);
    *c=returned;
}
void archive_wrapper(Cpu*c){
    const uint32_t key=c->r[4],chars=key?ld32(key):0;const Decl* own=nullptr;
    if(chars)for(const auto& d:declarations)if(std::strncmp(reinterpret_cast<const char*>(mem::ptr(chars)),d.archive.c_str(),64)==0){own=&d;break;}
    if(!own){if(!story_item_models::archive_wrapper(c))original(c,GC(0x02604EB4));return;}
    ArchiveMeasurement current{own,0,0};ArchiveMeasurement* previous=archive_measurement;archive_measurement=&current;
    try{original(c,GC(0x02604EB4));}catch(...){archive_measurement=previous;throw;}
    archive_measurement=previous;const Cpu returned=*c;
    if(returned.r[3]&&current.heap){const uint32_t size=heap_size(c,current.heap),free=heap_free(c,current.heap);model_cost(own,12,size);if(heap_trace())LOG("[mod_actor_heaps] archive=%s stage=archive_adjusted heap=%08X info=%08X size=%u free=%u used=%u",own->archive.c_str(),current.heap,current.info,size,free,size>=free?size-free:0);}
    *c=returned;
}
void base_allocated(uint32_t token,uint32_t,uint32_t bytes){if(token&&token<=declarations.size())st32(record(token-1)+24,bytes);}
}
size_t checkpoint(){std::lock_guard guard(world_mutex);return declarations.size();}
void rollback(size_t count) noexcept{std::lock_guard guard(world_mutex);if(!installed&&count<=declarations.size())declarations.resize(count);}
void configure(void(*o)(Cpu*,uint32_t),uint32_t(*i)(Cpu*,uint32_t,std::initializer_list<uint32_t>),uint32_t s,uint32_t grapple_storage){original=o;invoke=i;scratch=s;grapple_storage_address=grapple_storage;native_actor_profiles::configure(o,i);declarations.reserve(128);
    if(grapple_storage)story_world_grapple::configure(o,i,grapple_storage,[](uint32_t parent,uint32_t pid,const story_actors::identity::Fingerprint&identity){return story_world_collision::proof::address(parent,Size)&&valid_actor(parent)&&ld32(parent+4)==pid&&declaration(parent)->fingerprint==identity&&story_world_collision::native::stored(parent,identity);});}
bool live_ready(){return installed;}
// (only once the mod actors are set up: without code-mod support or mod actors nothing calls the game for us; the heap
// trace then has nothing to sample)
void heap_sample(Cpu*c){if(c&&invoke&&heap_trace())heap_sample_now(c);}
void editor_enable(){if(!installed)editor_live=true;}
namespace {
// declare's checks, shared with redeclare so both validate identically: false for a spec the
// model can't serve; head/upper are the look_at joints
bool checked(const story_notebook::ManifestActor&spec,const std::string&archive,int index,story_notebook::WorldPoint minimum,story_notebook::WorldPoint maximum,bool skinned,const std::vector<std::string>&clips,const ModelRig&rig,int&head,int&upper){
    if(!spec.world_object()&&!spec.grapple_points.empty())return false;
    if(spec.world_object()&&((spec.behaviour!="static"&&!spec.water_object())||skinned||spec.carry_enabled||spec.combat_enabled||spec.pushable||spec.look_at.enabled||!spec.path.points.empty()||!spec.animation.empty()))return false;
    if(clips.size()>clip::kMaxClips||(!skinned&&!clips.empty())||(!spec.animation.empty()&&std::find(clips.begin(),clips.end(),spec.animation)==clips.end()))return false;
    for(size_t i=0;i<clips.size();++i)if(!story_mail::valid_id(clips[i])||std::find(clips.begin(),clips.begin()+i,clips[i])!=clips.begin()+i)return false;
    if(rig.joint_names.size()!=rig.joint_parents.size()||rig.joint_names.size()>kMaxBones||rig.materials.size()>look::kMaxMaterials||rig.textures.size()>look::kMaxTextures||(!rig.ramps.empty()&&rig.ramps.size()!=look::kRamps))return false;
    head=-1;upper=-1;
    if(spec.look_at.enabled){if(!skinned||rig.joint_look_compatible.size()!=rig.joint_names.size()||std::fabs(std::remainder(spec.rotation.x,360.f))>1e-4||std::fabs(std::remainder(spec.rotation.z,360.f))>1e-4||spec.scale.x<=0||std::fabs(spec.scale.x-spec.scale.y)>1e-4||std::fabs(spec.scale.x-spec.scale.z)>1e-4)return false;const auto find=[&](const std::string&name){const auto it=std::find(rig.joint_names.begin(),rig.joint_names.end(),name);return it==rig.joint_names.end()?-1:int(it-rig.joint_names.begin());};head=find(spec.look_at.head);if(head<0||!rig.joint_look_compatible[size_t(head)])return false;
        if(!spec.look_at.upper_bone.empty()){upper=find(spec.look_at.upper_bone);if(upper<0||upper>=head||!rig.joint_look_compatible[size_t(upper)])return false;int parent=rig.joint_parents[size_t(head)];unsigned limit=0;while(parent>=0&&parent!=upper&&++limit<=32){if(size_t(parent)>=rig.joint_parents.size())return false;parent=rig.joint_parents[size_t(parent)];}if(parent!=upper)return false;}}
    const float lo[]={minimum.x,minimum.y,minimum.z},hi[]={maximum.x,maximum.y,maximum.z};for(unsigned i=0;i<3;++i)if(!std::isfinite(lo[i])||!std::isfinite(hi[i])||lo[i]>hi[i])return false;
    if(archive.empty()||archive.size()>63||index<0||index>16)return false;
    if(spec.combat_enabled){if(!skinned||spec.defeated_flag.empty()||spec.combat.stun.clip.empty()||spec.combat.death.clip.empty()||spec.pushable||spec.collision_radius>200||spec.collision_height>400||std::find(clips.begin(),clips.end(),"idle")==clips.end())return false;for(const auto*reaction:{&spec.combat.flinch,&spec.combat.stun,&spec.combat.death})if(!reaction->clip.empty()&&std::find(clips.begin(),clips.end(),reaction->clip)==clips.end())return false;}
    if(spec.carry_enabled&&(spec.combat_enabled||spec.pushable||spec.look_at.enabled||!std::isfinite(spec.collision_radius)||!std::isfinite(spec.collision_height)||spec.collision_radius<=0||spec.collision_radius>100||spec.collision_height<=0||spec.collision_height>200||spec.rotation.x!=0||spec.rotation.z!=0||spec.scale.x!=1||spec.scale.y!=1||spec.scale.z!=1||!spec.lines.empty()||!spec.then.empty()||(spec.carry_break_on_impact&&spec.broken_flag.empty())))return false;
    return true;
}
}
bool register_piece_set(const std::string&archive,std::vector<std::string> models,std::vector<std::string> animations){
    std::lock_guard guard(world_mutex);if(archive.size()!=31||models.empty()||models.size()>16||animations.size()>16)return false;
    for(const auto&m:models)if(m.empty()||m.size()>31)return false;
    for(const auto&m:animations)if(m.empty()||m.size()>31||std::find(models.begin(),models.end(),m)==models.end())return false;
    auto found=piece_sets.find(archive);if(found!=piece_sets.end()){const auto anims=piece_animations.find(archive);return found->second==models&&(anims==piece_animations.end()?animations.empty():anims->second==animations);}
    piece_sets.emplace(archive,std::move(models));if(!animations.empty())piece_animations.emplace(archive,std::move(animations));return true;
}
bool set_piece_draw(const std::string&archive,int index,PieceDraw draw){
    std::lock_guard guard(world_mutex);auto set=piece_sets.find(archive);if(set==piece_sets.end())return false;const int n=int(set->second.size());
    if(index<1||index>n||(draw.second_index!=-1&&(draw.second_index<1||draw.second_index>n||draw.second_index==index)))return false;
    const auto anims=piece_animations.find(archive);const int k=anims==piece_animations.end()?0:int(anims->second.size());
    if(draw.animation!=-1&&((draw.animated==1&&draw.second_index<1)||draw.animated<0||draw.animated>1||draw.animation<=n||draw.animation>n+k))return false;
    // 0: an object's light (only a first part: a kit model's own-texture part); 1..4: the background light sets
    if(draw.light[0]<0||draw.light[0]>4||draw.light[1]<1||draw.light[1]>4)return false;
    piece_draws[{archive,index}]=draw;return true;
}
bool camera_framed(std::string& mod,std::string& actor,uint32_t& type,bool& lock){  // game thread
    if(!camera_frame_state.active)return false;const Decl*d=valid_actor(camera_frame_state.actor)?declaration(camera_frame_state.actor):nullptr;
    mod=d?d->mod:std::string();actor=d?d->spec.id:std::string();type=camera_frame_state.type;lock=camera_frame_state.lock;return true;}
bool has_collision(const std::string&mod,const std::string&model){std::lock_guard guard(world_mutex);return collision_models.contains({mod,model});}
bool register_collision(const std::string&mod,const std::string&model,std::shared_ptr<const story_world_collision::mesh::Mesh> collision){
    std::lock_guard guard(world_mutex);std::string why;if(!collision||!story_world_collision::mesh::validate(*collision,why))return false;collision_models[{mod,model}]=std::move(collision);return true;
}
namespace {
bool collision_geometry(const std::string&mod,const story_notebook::ManifestActor&spec,std::shared_ptr<const story_world_collision::mesh::Mesh>&out){
    if(!spec.world_object()){out.reset();return true;}
    using namespace story_world_collision;mesh::Mesh geometry;std::string why;
    if(!spec.collision_mesh.empty()){auto found=collision_models.find({mod,spec.collision_mesh});if(found==collision_models.end())return false;geometry=*found->second;}
    else{const std::array<std::string,6> surfaces{"stone","grass","wood","sand","metal","wall"};const auto at=std::find(surfaces.begin(),surfaces.end(),spec.collision_surface);if(at==surfaces.end()||!mesh::make_shape(spec.collision_shape,{spec.collision_size.x,spec.collision_size.y,spec.collision_size.z},spec.collision_radius,spec.collision_height,uint16_t(at-surfaces.begin()),geometry,why))return false;}
    geometry.minimum={INFINITY,INFINITY,INFINITY};geometry.maximum={-INFINITY,-INFINITY,-INFINITY};
    for(auto&p:geometry.vertices){p.x*=spec.scale.x;p.y*=spec.scale.y;p.z*=spec.scale.z;geometry.minimum.x=std::min(geometry.minimum.x,p.x);geometry.minimum.y=std::min(geometry.minimum.y,p.y);geometry.minimum.z=std::min(geometry.minimum.z,p.z);geometry.maximum.x=std::max(geometry.maximum.x,p.x);geometry.maximum.y=std::max(geometry.maximum.y,p.y);geometry.maximum.z=std::max(geometry.maximum.z,p.z);}
    if(!mesh::validate(geometry,why)||mesh::allocation_bytes(geometry)>512*1024)return false;
    if(spec.water_object())for(const auto&p:geometry.vertices)if(std::sqrt(p.x*p.x+p.y*p.y+p.z*p.z)>2000)return false;
    if(spec.grapple_points.size()>8)return false;
    std::set<std::string> targets;float radius=0;for(const auto&p:geometry.vertices)radius=std::max(radius,std::sqrt(p.x*p.x+p.y*p.y+p.z*p.z));
    for(const auto&target:spec.grapple_points){const auto&p=target.position;const float x=p.x*spec.scale.x,y=p.y*spec.scale.y,z=p.z*spec.scale.z;
        if(!story_mail::valid_id(target.id)||!targets.insert(target.id).second||!std::isfinite(target.yaw)||std::fabs(target.yaw)>360||std::max({std::fabs(p.x),std::fabs(p.y),std::fabs(p.z)})>mesh::MaxExtent||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||x<geometry.minimum.x||x>geometry.maximum.x||y<geometry.minimum.y||y>geometry.maximum.y||z<geometry.minimum.z||z>geometry.maximum.z||(spec.water_object()&&std::sqrt(x*x+y*y+z*z)>radius))return false;}
    out=std::make_shared<const mesh::Mesh>(std::move(geometry));return true;
}
story_actors::identity::Fingerprint declaration_fingerprint(const Decl&d,bool first_layout=false,bool*available=nullptr){
    std::string identity=d.mod+std::string(1,'\0')+d.archive;if(d.visual_role)identity+=std::string(d.visual_role==2?"native-coast.v1":"world-visual.v1")+char(d.visual_role);
    if(available)*available=!first_layout;
    if(d.collision){std::vector<uint8_t> bytes;std::string why;bool built=false;
        if(first_layout){std::array<uint8_t,9> raw{0,1,2,3,4,5,6,7,8};built=story_world_collision::mesh::build_native_v1(*d.collision,raw,uint16_t(d.spec.room),bytes,why);if(available)*available=built;}
        else{std::array<uint8_t,story_world_collision::mesh::Surfaces> raw{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14};built=story_world_collision::mesh::build_native(*d.collision,raw,uint16_t(d.spec.room),bytes,why);}
        if(built)identity+=mods::hash::sha256_text(std::string(bytes.begin(),bytes.end()));}
    return story_actors::identity::fingerprint(identity,d.spec);
}
// A world object's fingerprints: the current one and, for collision the first native layout (before water and the
// later surfaces) could hold, that layout's. A full save state made with that layout keeps its objects' collision
// built that way; such a body is still accepted (its own surfaces) until the room loads again.
void set_fingerprints(Decl&d){
    d.fingerprint=declaration_fingerprint(d);d.has_first_layout=false;
    if(d.collision&&d.spec.world_object()){bool ok=false;const auto fp=declaration_fingerprint(d,true,&ok);if(ok&&fp!=d.fingerprint){d.first_layout_fingerprint=fp;d.has_first_layout=true;}}
}
// The identity the actor's stored native collision matches: the current one, or the first layout's (logged once).
const story_actors::identity::Fingerprint& world_identity(uint32_t a,const Decl&d){
    const auto& id=story_world_collision::native::accepted(a,d.fingerprint,d.has_first_layout?&d.first_layout_fingerprint:nullptr);
    if(&id==&d.fingerprint)return id;
    static std::set<uint32_t> told;if(told.insert(ld32(a+4)).second)LOG("[world_collision] actor=%08X %s:%s keeps its collision from an older full save state; it is built anew when the room loads again",a,d.mod.c_str(),d.spec.id.c_str());
    return d.first_layout_fingerprint;
}
}
void configure_world_objects(const std::string& directory,PlacementProvider provider){std::lock_guard guard(world_mutex);if(world_game_directory!=directory||provider||placement_provider){world_game_directory=directory;placement_indexes.clear();}placement_provider=std::move(provider);}
bool room_height_range(const std::string&stage,int room,float&low,float&high,std::string&why){
    std::lock_guard guard(world_mutex);using namespace story_world_placement;
    if(stage.empty()||room<0||room>63)return why="no such room",false;
    const auto key=std::make_pair(stage,room);
    auto found=placement_indexes.find(key);if(found==placement_indexes.end())found=placement_indexes.emplace(key,placement_provider?placement_provider(stage,room):load_native_room(world_game_directory,stage,room)).first;
    bool any=false;low=0;high=0;
    for(const auto&v:found->second.bounds){if(v.kind!="collision"||v.stage!=stage||v.room!=room||!valid(v.bounds))continue;
        if(!any)low=v.bounds.minimum.y,high=v.bounds.maximum.y,any=true;else low=std::min(low,v.bounds.minimum.y),high=std::max(high,v.bounds.maximum.y);}
    if(!any)return why="the room's collision is not known (no game files, or the room has none)",false;
    return true;
}
namespace {
// a world object's collision placed in the world; `keep` chooses the triangles by their surface (none: all)
story_world_placement::Solid placed_solid(const story_world_collision::mesh::Mesh&g,const story_notebook::ManifestActor&a,bool(*keep)(uint16_t)=nullptr){
    using story_world_placement::Point;std::vector<Point> v;v.reserve(g.vertices.size());for(const auto&p:g.vertices)v.push_back({p.x,p.y,p.z});
    std::vector<std::array<uint16_t,3>> t;t.reserve(g.triangles.size());for(const auto&x:g.triangles)if(!keep||keep(x.semantic))t.push_back(x.indices);
    // the geometry is already scaled (collision_geometry): placed with the actor's position and turn only
    return story_world_placement::place_solid(v,t,{a.position.x,a.position.y,a.position.z},{a.rotation.x,a.rotation.y,a.rotation.z},{1,1,1});
}
// a body of water's open water: where Link swims, wades or stands under a fall (a lava pool's lava alike)
bool open_water(uint16_t s){return s==story_world_collision::mesh::SurfaceWater||s==10||s==11||s==story_world_collision::mesh::SurfaceLava;}
// ground Link and the game's ground check stand on (not water, which he passes through, nor a void, nor lava's
// surface: he burns in it, and things placed on it would sink)
bool standing_ground(uint16_t s){return s!=story_world_collision::mesh::SurfaceWater&&s!=story_world_collision::mesh::SurfaceVoid&&s!=story_world_collision::mesh::SurfaceLava;}
}
// an actor the editor removed keeps its declaration (an undo brings it back) but is no ground for the editor's checks
void set_removed(uint32_t token,bool removed){std::lock_guard guard(world_mutex);if(token&&token<=declarations.size())declarations[token-1].removed=removed;}
bool object_grounds(const std::string&stage,const std::vector<story_notebook::WorldPoint>&above,std::vector<float>&heights,std::vector<bool>&found){
    std::lock_guard guard(world_mutex);heights.assign(above.size(),0);found.assign(above.size(),false);bool any=false;
    for(const auto&d:declarations){
        // a static object's own collision (an island ground, a terrace, a pier, a house); a body of water is no
        // ground of its own (its banks lie on another's), a floating or drifting object moves
        if(d.removed||!d.collision||d.spec.stage!=stage||d.spec.behaviour!="static"||d.spec.water_body())continue;
        // only an object under one of the points is placed (a ray's many steps ask one or two places at a time)
        story_world_placement::Bounds b;if(!world_bounds(d,d.spec.position,b))continue;
        if(std::none_of(above.begin(),above.end(),[&](const story_notebook::WorldPoint&p){return p.x>=b.minimum.x&&p.x<=b.maximum.x&&p.z>=b.minimum.z&&p.z<=b.maximum.z&&p.y>=b.minimum.y;}))continue;
        const auto solid=placed_solid(*d.collision,d.spec,standing_ground);
        for(size_t i=0;i<above.size();++i){float h=0;
            if(story_world_placement::ground_under(solid,{above[i].x,above[i].y,above[i].z},h)&&(!found[i]||h>heights[i]))heights[i]=h,found[i]=true,any=true;}
    }
    return any;
}
bool world_object_query(const std::string&mod,const story_notebook::ManifestActor&spec,bool wireframe,mods::json::Value& result,std::string&why,std::shared_ptr<const story_world_collision::mesh::Mesh> geometry){
    std::lock_guard guard(world_mutex);using namespace story_world_placement;using mods::json::Value;
    result=Value{};result["conflicts"].type=Value::Array;
    if(geometry){std::string w;if(!spec.world_object()||!story_world_collision::mesh::validate(*geometry,w))return why="the collision to check is not valid: "+w,false;}
    else if(!spec.world_object()||!collision_geometry(mod,spec,geometry))return why="collision mesh is unavailable or exceeds its limits; prepare it before placing",false;
    Bounds local{{geometry->minimum.x,geometry->minimum.y,geometry->minimum.z},{geometry->maximum.x,geometry->maximum.y,geometry->maximum.z}},bounds;
    if(!transform_bounds(local,{spec.position.x,spec.position.y,spec.position.z},{spec.rotation.x,spec.rotation.y,spec.rotation.z},{1,1,1},bounds))return why="invalid collision transform",false;
    if(spec.water_object()){float radius=0;for(const auto&p:geometry->vertices)radius=std::max(radius,std::sqrt(p.x*p.x+p.y*p.y+p.z*p.z));const float y=spec.position.y-spec.buoyancy.draft;bounds={{spec.position.x-radius,y-2048-radius,spec.position.z-radius},{spec.position.x+radius,y+2048+radius,spec.position.z+radius}};}
    const auto key=std::make_pair(spec.stage,int(spec.room));
    auto found=placement_indexes.find(key);if(found==placement_indexes.end())found=placement_indexes.emplace(key,placement_provider?placement_provider(spec.stage,int(spec.room)):load_native_room(world_game_directory,spec.stage,int(spec.room))).first;
    // a standing object by its own collision (issue #281: an L-shaped extension's box may cover a villager, a route or
    // a start point that its triangles don't reach); a floating or drifting one by its whole motion envelope
    std::optional<Solid> own_solid;if(!spec.water_object())own_solid=placed_solid(*geometry,spec);
    auto conflicts=check(spec.stage,int(spec.room),bounds,found->second,kClearance,own_solid?&*own_solid:nullptr);
    // A game piece is an island's own building: it stands on the island's ground and against its slopes the
    // way its original did, so the room's walls and ground don't count; everything else (the layout's
    // villagers, routes, doors, chests, cutscene areas and start points, the room's square, other world
    // objects) as for any world object.
    // A body of water (the editor's water tool: a pond, a river, a waterfall) lies on the island's ground: its floor
    // and banks meet the ground and the walls, so they don't count either; everything else does.
    if(spec.game_piece()||spec.water_body())conflicts.erase(std::remove_if(conflicts.begin(),conflicts.end(),[](const Conflict&x){return x.kind=="collision";}),conflicts.end());
    const uint64_t own_allocation=story_world_collision::mesh::allocation_bytes(*geometry)+spec.grapple_points.size()*(story_world_grapple::kProxyBytes+64);
    uint64_t allocation=own_allocation;size_t grapple_count=spec.grapple_points.size();
    for(const auto&d:declarations){
        if(!d.collision||d.spec.stage!=spec.stage||d.spec.room!=spec.room||(d.mod==mod&&d.spec.id==spec.id))continue;
        allocation+=story_world_collision::mesh::allocation_bytes(*d.collision)+d.spec.grapple_points.size()*(story_world_grapple::kProxyBytes+64);grapple_count+=d.spec.grapple_points.size();
        // bodies of water of one mod may meet (a waterfall at its river's step, a river running into a pond)
        if(spec.water_body()&&d.spec.water_body()&&d.mod==mod)continue;
        // parts of one composition (the same mod's static objects with one origin, story_world_manifest.h)
        if(d.mod==mod&&story_notebook::one_composition(spec,d.spec))continue;
        Bounds other;
        if(!world_bounds(d,d.spec.position,other))return why="invalid existing object bounds",false;
        const std::string other_id=d.mod+":"+d.spec.id;const char* whose=d.mod==mod?"this mod's world object":"another mod's world object";
        if(spec.water_object()||d.spec.water_object()){
            // a floating or drifting body: its whole motion envelope keeps clear
            Index placed;placed.coverage.push_back({spec.stage,int(spec.room),true,true,true,{}});placed.bounds.push_back({spec.stage,int(spec.room),"world_object",other_id,other});
            auto overlapping=check(spec.stage,int(spec.room),bounds,placed);for(auto&x:overlapping)if(x.kind=="world_object")x.message=whose;conflicts.insert(conflicts.end(),overlapping.begin(),overlapping.end());
        }else{
            // two static objects: their own collision, so one may stand on the other's walkable top (an island
            // ground, a platform) and only a real overlap of their solid geometry is in the way; a body of water lies
            // on or in the other (its floor and banks in the ground), so only what rises through its water counts
            bool hit=false;
            if(spec.water_body()!=d.spec.water_body()){const bool own=spec.water_body();
                hit=water_blocked(placed_solid(own?*geometry:*d.collision,own?spec:d.spec,open_water),placed_solid(own?*d.collision:*geometry,own?d.spec:spec));}
            else hit=solids_overlap(placed_solid(*geometry,spec),placed_solid(*d.collision,d.spec));
            if(hit)conflicts.push_back({"world_object",other_id,whose,other_id});
        }
    }
    if(grapple_count>16)conflicts.push_back({"grapple","room","Room grapple targets exceed the limit of 16"});
    if(allocation>2*1024*1024)conflicts.push_back({"memory","room","Room collision allocation exceeds 2 MiB"});
    for(const auto&conflict:conflicts){Value item;item["kind"]=conflict.kind;item["id"]=conflict.id;item["message"]=conflict.message;if(!conflict.native.empty())item["native"]=conflict.native;if(conflict.move>0)item["move"]=double(conflict.move);
        if(conflict.reach>0){Value at;at["x"]=double(conflict.at.x);at["y"]=double(conflict.at.y);at["z"]=double(conflict.at.z);item["at"]=at;item["reach"]=double(conflict.reach);}
        if(!conflict.path.empty()){item["path"].type=Value::Array;for(const auto&p:conflict.path){Value v;v["x"]=double(p.x);v["y"]=double(p.y);v["z"]=double(p.z);item["path"].array.push_back(v);}}
        // the model's own triangles in the way (issue #281): their indices in its collision mesh and, for the editor to
        // tint them, their corners in the world (the first kMarkedFaces)
        if(own_solid&&!conflict.triangles.empty()){constexpr size_t kMarkedFaces=512;item["triangle_count"]=int(conflict.triangles.size());item["triangles"].type=Value::Array;item["faces"].type=Value::Array;
            for(size_t k=0;k<conflict.triangles.size()&&k<kMarkedFaces;++k){const uint32_t j=conflict.triangles[k];if(j>=own_solid->triangles.size())continue;item["triangles"].array.push_back(int(j));
                Value face;face.type=Value::Array;for(uint16_t c:own_solid->triangles[j]){const Point q=own_solid->vertices[c];Value v;v["x"]=double(q.x);v["y"]=double(q.y);v["z"]=double(q.z);face.array.push_back(std::move(v));}item["faces"].array.push_back(std::move(face));}}
        result["conflicts"].array.push_back(std::move(item));}
    auto point_json=[](Point p){Value v;v["x"]=double(p.x);v["y"]=double(p.y);v["z"]=double(p.z);return v;};
    result["grapple_target_count"]=int(spec.grapple_points.size());result["room_grapple_target_count"]=int(grapple_count);
    result["minimum"]=point_json(bounds.minimum);result["maximum"]=point_json(bounds.maximum);result["vertices"]=int(geometry->vertices.size());result["triangles"]=int(geometry->triangles.size());result["allocation_bytes"]=double(own_allocation);result["room_allocation_bytes"]=double(allocation);result["clear"]=conflicts.empty();
    if(wireframe){
        result["points"].type=Value::Array;result["edges"].type=Value::Array;
        constexpr float rad=3.14159265358979323846f/180;const float x=spec.rotation.x*rad,y=spec.rotation.y*rad,z=spec.rotation.z*rad,cx=std::cos(x),sx=std::sin(x),cy=std::cos(y),sy=std::sin(y),cz=std::cos(z),sz=std::sin(z);
        for(const auto&p:geometry->vertices)result["points"].array.push_back(point_json({(cy*cz+sy*sx*sz)*p.x+(-cy*sz+sy*sx*cz)*p.y+sy*cx*p.z+spec.position.x,cx*sz*p.x+cx*cz*p.y-sx*p.z+spec.position.y,(-sy*cz+cy*sx*sz)*p.x+(sy*sz+cy*sx*cz)*p.y+cy*cx*p.z+spec.position.z}));
        std::set<std::pair<uint16_t,uint16_t>> edges;for(const auto&t:geometry->triangles)for(unsigned i=0;i<3;++i)edges.insert(std::minmax(t.indices[i],t.indices[(i+1)%3]));
        for(const auto&[a,b]:edges){Value edge;edge.type=Value::Array;edge.array.push_back(int(a));edge.array.push_back(int(b));result["edges"].array.push_back(std::move(edge));}
        result["grapple_targets"].type=Value::Array;
        for(const auto&target:spec.grapple_points){const Point p{target.position.x*spec.scale.x,target.position.y*spec.scale.y,target.position.z*spec.scale.z};Value item;item["id"]=target.id;item["position"]=point_json({(cy*cz+sy*sx*sz)*p.x+(-cy*sz+sy*sx*cz)*p.y+sy*cx*p.z+spec.position.x,cx*sz*p.x+cx*cz*p.y-sx*p.z+spec.position.y,(-sy*cz+cy*sx*sz)*p.x+(sy*sz+cy*sx*cz)*p.y+cy*cx*p.z+spec.position.z});const float vx=spec.scale.x*std::sin(target.yaw*rad),vz=spec.scale.z*std::cos(target.yaw*rad);item["yaw"]=double(std::atan2((cy*cz+sy*sx*sz)*vx+sy*cx*vz,(-sy*cz+cy*sx*sz)*vx+cy*cx*vz)/rad);result["grapple_targets"].array.push_back(std::move(item));}

    }
    return true;
}
bool set_talk_provider(const std::string&mod,const std::string&id,TalkProvider provider){
    for(auto&d:declarations)if(d.mod==mod&&d.spec.id==id){if(d.spec.combat_enabled||d.spec.carry_enabled)return false;d.talk_provider=std::move(provider);return true;}return false;
}
uint32_t declare(const std::string&mod,const story_notebook::ManifestActor&spec,const std::string&archive,int index,std::function<void()> talked,story_notebook::WorldPoint minimum,story_notebook::WorldPoint maximum,bool skinned,std::vector<std::string> clips,ModelRig rig){
    std::lock_guard guard(world_mutex);int head=-1,upper=-1;
    if(spec.world_profile()&&installed&&!world_profile_ready)return 0;
    if(spec.world_object()&&installed&&(!world_profile_ready||(!spec.grapple_points.empty()&&!grapple_installed)))return 0;
    if(spec.world_object()){mods::json::Value status;std::string why;if(!world_object_query(mod,spec,false,status,why)||!status.get("clear").boolean){if(why.empty()&&!status.get("conflicts").array.empty())why=status.get("conflicts").array.front().get("message").string();LOG("[world_collision] placement rejected %s:%s (%s)",mod.c_str(),spec.id.c_str(),why.c_str());return 0;}}
    if(!checked(spec,archive,index,minimum,maximum,skinned,clips,rig,head,upper)||declarations.size()>=128)return 0;
    declarations.push_back({mod,archive,spec,index,std::move(talked),minimum,maximum,skinned,std::move(clips),std::move(rig),head,upper,spec.combat_enabled,{}});if(!collision_geometry(mod,spec,declarations.back().collision)){declarations.pop_back();return 0;}{auto&back=declarations.back();std::string why;if(!mod_actor_body::prepare(spec.body,skinned,back.rig.joint_names,back.clips,back.body,why)){LOG("[mod_actor_body] %s:%s body refused: %s",mod.c_str(),spec.id.c_str(),why.c_str());declarations.pop_back();return 0;}}set_fingerprints(declarations.back());if(installed)inherit_measurements(declarations.size()-1);return uint32_t(declarations.size());
}
bool redeclare(uint32_t token,const story_notebook::ManifestActor&spec,const std::string&archive,int index,story_notebook::WorldPoint minimum,story_notebook::WorldPoint maximum,bool skinned,std::vector<std::string> clips,ModelRig rig,bool apply){
    std::lock_guard guard(world_mutex);if(!token||token>declarations.size())return false;auto&d=declarations[token-1];if(d.spec.id!=spec.id)return false;
    if(installed&&!spec.grapple_points.empty()&&!grapple_installed)return false;
    // combat and carry keep install-time hooks, reward/break sinks and saved identities: a restart applies them
    if(d.spec.combat_enabled||spec.combat_enabled||d.spec.carry_enabled||spec.carry_enabled||d.spec.body.active()||spec.body.active())return false;
    int head=-1,upper=-1;if(!checked(spec,archive,index,minimum,maximum,skinned,clips,rig,head,upper))return false;
    std::shared_ptr<const story_world_collision::mesh::Mesh> collision;if(!collision_geometry(d.mod,spec,collision))return false;
    if(spec.world_object()){mods::json::Value status;std::string why;if(!world_object_query(d.mod,spec,false,status,why)||!status.get("clear").boolean)return false;}
    if(d.spec.world_object()!=spec.world_object())return false;
    if(d.visual_role){auto proposed=d;proposed.spec=spec;proposed.archive=archive;proposed.collision=collision;const auto fp=declaration_fingerprint(proposed);if(std::find(d.visual_fingerprints.begin(),d.visual_fingerprints.end(),fp)==d.visual_fingerprints.end()&&d.visual_fingerprints.size()>=128)return false;}
    if(!apply)return true;
    d.spec=spec;d.archive=archive;d.index=index;d.minimum=minimum;d.maximum=maximum;d.skinned=skinned;d.clips=std::move(clips);d.rig=std::move(rig);d.head=head;d.upper=upper;
    d.collision=std::move(collision);set_fingerprints(d);if(d.visual_role&&std::find(d.visual_fingerprints.begin(),d.visual_fingerprints.end(),d.fingerprint)==d.visual_fingerprints.end())d.visual_fingerprints.push_back(d.fingerprint);if(installed)inherit_measurements(size_t(token-1));return true;
}
// Render-only variants share the prepared model/heap lifecycle, with no interaction body.
bool visual_role(uint32_t token,bool distant){std::lock_guard guard(world_mutex);if(!token||token>declarations.size())return false;auto&d=declarations[token-1];if(d.skinned||d.spec.world_object()||d.spec.carry_enabled||d.spec.combat_enabled||!d.spec.grapple_points.empty())return false;auto next=d;next.visual_role=distant?1:2;const auto fp=declaration_fingerprint(next);if(std::find(d.visual_fingerprints.begin(),d.visual_fingerprints.end(),fp)==d.visual_fingerprints.end()&&d.visual_fingerprints.size()>=128)return false;d.visual_role=next.visual_role;d.fingerprint=fp;if(std::find(d.visual_fingerprints.begin(),d.visual_fingerprints.end(),fp)==d.visual_fingerprints.end())d.visual_fingerprints.push_back(fp);return true;}
bool owns_visual(uint32_t actor,uint32_t token){std::lock_guard guard(world_mutex);if(!token||token>declarations.size()||!declarations[token-1].visual_role||!story_world_collision::proof::address(actor,Size)||ld16(actor+0xE)!=kProfile||ld8(actor+0x3AA)!=1||ld32(actor+0xB0)!=token||ld32(record(token-1))!=actor||ld32(record(token-1)+4)!=ld32(actor+4))return false;for(const auto&fp:declarations[token-1].visual_fingerprints)if(story_actors::identity::matches(mem::ptr(actor+CombatIdentity),fp))return true;return false;}
// W0 observation only: delegate the native rider correction exactly once.
void proof_correction(Cpu*c){
    const uint32_t body=c->r[3],owner_actor=c->r[4],position=c->r[7];
    const bool own=story_world_collision::proof::address(owner_actor,Size)&&valid_actor(owner_actor)&&
        declaration(owner_actor)->mod=="world-objects-w0"&&story_world_collision::proof::stored(owner_actor)&&ld32(owner_actor+0x854)==body&&
        story_world_collision::proof::address(position,12);
    const auto before=own?point(position):story_notebook::WorldPoint{};
    original(c,GC(0x024EE708));
    if(own){const auto after=point(position);const uint32_t count=ld32(owner_actor+0x894)+1;st32(owner_actor+0x894,count);
        if(count<=8||count%120==0)LOG("[world_w0] native_correction actor=%08X body=%08X count=%u position=%08X before=(%.5f,%.5f,%.5f) after=(%.5f,%.5f,%.5f)",owner_actor,body,count,position,double(before.x),double(before.y),double(before.z),double(after.x),double(after.y),double(after.z));}
}
bool install(const std::function<std::string(uint32_t)>&owner,const std::function<void(uint32_t,void(*)(Cpu*))>&replace){if(installed)return true;const bool has_proof=std::any_of(declarations.begin(),declarations.end(),[](const Decl&d){return story_world_collision::proof::selected(d.mod,d.spec)!=story_world_collision::proof::Kind::None;});if(has_proof&&std::any_of(declarations.begin(),declarations.end(),[](const Decl&d){return story_world_collision::proof::selected(d.mod,d.spec)==story_world_collision::proof::Kind::None;})){LOG("[world_w0] proof requires an isolated set of fixture actors");return false;}if(has_proof&&!owner(GC(0x024EE708)).empty())return false;const bool has_carry=std::any_of(declarations.begin(),declarations.end(),[](const Decl&d){return d.spec.carry_enabled;});if(has_carry){for(const auto&d:declarations)if(d.spec.carry_break_on_impact&&!d.carry_break)return false;if(!native_actor_carry::configure(original,invoke)||!native_actor_carry::register_guard("mod-actor-carry",deny_carry)||!native_actor_carry::available(owner)||!owner(GC(0x0240A41C)).empty()||!owner(GC(0x023DCF8C)).empty()||!mod_actor_knockback::configure(invoke,knockback_identity))return false;}const bool has_combat=std::any_of(declarations.begin(),declarations.end(),[](const Decl&d){return d.spec.combat_enabled;});if(has_combat&&(!attention::configure(original,combat_priority)||!attention::available(owner)||!mod_actor_native_combat::configure(invoke,source_identity)||!mod_actor_knockback::configure(invoke,knockback_identity)))return false;if((declarations.empty()&&!editor_live&&!game_archive_copies::any())||!scratch||!invoke||!original||!native_actor_profiles::available(owner)||!owner(GC(0x02604550)).empty()||!owner(GC(0x02604EB4)).empty()||!owner(GC(0x02612E64)).empty())return false;std::memset(mem::ptr(scratch+256),0,kScratchBytes-256);uint32_t native=ld32(GD(0x101F3EE0)+0xB6*4);if(!native)return false;for(unsigned i=0;i<0x30;i+=4)st32(scratch+i,ld32(native+i));if(has_proof){const uint32_t raft=ld32(GD(0x101F3EE0)+0x44*4);if(!raft)return false;st32(scratch+4,ld32(raft+4));st16(scratch+0x20,ld16(raft+0x20));LOG("[world_w0] schedule list=%u list_priority=%u priority=%u",unsigned(ld16(scratch+4)),unsigned(ld16(scratch+6)),unsigned(ld16(scratch+0x20)));}st16(scratch+8,kProfile);st32(scratch+0x10,Size);st32(scratch+0x14,0);st32(scratch+0x18,0);st32(scratch+0x24,scratch+0x30);st32(scratch+0x28,0x44100);st8(scratch+0x2C,0);st8(scratch+0x2D,14);void(*methods[])(Cpu*)={create,destroy,execute,is_delete,draw};for(unsigned i=0;i<5;++i)st32(scratch+0x30+i*4,dispatch::register_host(methods[i],"mod_actor_method"));LOG("[mod_actor] profile=%08X execute=%08X class_bytes=%u",scratch,ld32(scratch+0x38),Size);heap_callback=dispatch::register_host(heap,"mod_actor_heap");look_callback=dispatch::register_host(pre_joint,"mod_actor_look_joint");post_callback=dispatch::register_host(post_joint,"mod_actor_look_post_joint");if(!native_actor_profiles::add(kProfile,scratch,base_allocated))return false;{const uint32_t world=scratch+208,raft=ld32(GD(0x101F3EE0)+0x44*4);if(!raft&&std::any_of(declarations.begin(),declarations.end(),[](const Decl&d){return d.spec.world_profile();}))return false;if(raft){for(unsigned i=0;i<0x30;i+=4)st32(world+i,ld32(scratch+i));st32(world+4,ld32(raft+4));st16(world+0x20,ld16(raft+0x20));st16(world+8,kWorldProfile);if(!native_actor_profiles::add(kWorldProfile,world,base_allocated))return false;world_profile_ready=true;}}if(grapple_storage_address&&world_profile_ready&&story_world_grapple::available(owner)){if(!story_world_grapple::install(owner,replace))return false;grapple_installed=true;}else if(std::any_of(declarations.begin(),declarations.end(),[](const Decl&d){return !d.spec.grapple_points.empty();}))return false;if(!native_actor_profiles::install(owner,replace))return false;replace(GC(0x02604550),resource_table);replace(GC(0x02604EB4),archive_wrapper);replace(GC(0x02612E64),backing_archive_wrapper);if(has_combat){story_enemy_ownership::set_mod_collider_verifier(classify_combat_collider);if(!attention::install(owner,replace))return false;}if(has_carry){if(!native_actor_carry::install(owner,replace))return false;replace(GC(0x0240A41C),carry_attach);replace(GC(0x023DCF8C),carry_release);}if(has_proof)replace(GC(0x024EE708),proof_correction);installed=true;return true;}
bool set_carry_break(const std::string&mod,const std::string&id,std::function<bool()>cb){if(installed||!cb)return false;for(auto&d:declarations)if(d.mod==mod&&d.spec.id==id&&d.spec.carry_break_on_impact){d.carry_break=std::move(cb);return true;}return false;}

void set_behavior_sink(BehaviorSink sink){behavior_sink=std::move(sink);}void set_create_failure_sink(CreateFailureSink sink){create_failure_sink=std::move(sink);}
void quarantine_combat(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);if(!a)return;if(declaration(a)->spec.combat_enabled)fail_create(a);if(declaration(a)->spec.carry_enabled){const uint32_t play=call(c,GC(0x025200D4),{}),link=play?ld32(play+GI(0x5B34)):0;if(carry_link(c,link,a))call(c,GC(0x023DCF8C),{link});carry_quarantine(a);}}
bool set_combat_reward(const std::string&mod,const std::string&id,CombatRewardSink sink){for(auto&d:declarations)if(d.mod==mod&&d.spec.id==id&&d.spec.combat_enabled&&!d.reward&&sink){d.reward=std::move(sink);return true;}return false;}
uint32_t declaration_token(const std::string&mod,const std::string&id){for(size_t i=0;i<declarations.size();++i)if(declarations[i].mod==mod&&declarations[i].spec.id==id)return uint32_t(i+1);return 0;}
bool identify(Cpu*c,uint32_t actor,Identity&out){if(!valid_actor(actor))return false;const auto*d=declaration(actor);Identity candidate{d->mod,d->spec.id,ld32(actor+0xB0),ld32(actor+4)};if(resolve(c,candidate)!=actor)return false;out=std::move(candidate);return true;}
uint32_t resolve(Cpu*c,const Identity&id){
    KeepCpu keep(c);
    if(!scratch||!id.token||id.token>declarations.size())return 0;const auto&d=declarations[id.token-1];if(d.mod!=id.mod||d.spec.id!=id.id)return 0;
    const uint32_t actor=ld32(record(id.token-1));if(!valid_actor(actor)||ld32(actor+4)!=id.process_id)return 0;
    st32(scratch+80,0);call(c,GC(0x025D54C4),{id.process_id,scratch+80});return ld32(scratch+80)==actor?actor:0;
}
bool combat_snapshot(Cpu*c,const Identity&id,CombatState&out){
    const uint32_t a=resolve(c,id);if(!a)return false;const auto*d=declaration(a);if(!d->spec.combat_enabled)return false;
    const auto s=read_combat(a);if(!combat::valid(s,combat_config(*d)))return false;
    CombatState next;next.health=s.health;next.max_health=d->spec.combat.health;next.phase=s.phase;next.flags=(combat::alive(s)?1u:0u)|(combat::attacking(s)?2u:0u)|(ld32(a+SceneLease)?4u:0u)|((ld32(a+Quarantined)||s.reward==uint32_t(combat::Reward::Failed))?8u:0u);next.last_damage_sequence=s.last_sequence;next.reward_status=s.reward;mod_actor_native_combat::HeartState heart{};if(mod_actor_native_combat::read_heart_state(a+Heart,heart))next.native_drop_status=uint32_t(heart.disposition);
    next.invulnerability_frames=uint32_t(std::ceil(s.invulnerability_left));next.reaction_frames=uint32_t(std::ceil(s.reaction_left));next.attack_active_frames=uint32_t(std::ceil(s.active_left));next.attack_cooldown_frames=uint32_t(std::ceil(s.cooldown_left));out=next;return true;
}
bool attack_begin(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);if(!a)return false;const auto*d=declaration(a);if(!d->spec.combat_enabled)return false;auto s=read_combat(a);if(!combat::begin_attack(s,combat_config(*d),combat_blocked(a)))return false;write_combat(a,s);return true;}
bool attack_cancel(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);if(!a)return false;const auto*d=declaration(a);if(!d->spec.combat_enabled||combat_blocked(a))return false;auto s=read_combat(a);if(!combat::valid(s,combat_config(*d)))return false;combat::cancel_attack(s);write_combat(a,s);return true;}
bool snapshot(Cpu*c,const Identity&id,State&out){const uint32_t a=resolve(c,id);if(!a)return false;auto*d=declaration(a);out.position=point(a+0x314);out.rotation={float(int16_t(ld16(a+0x328)))*180.f/32768,float(int16_t(ld16(a+0x32A)))*180.f/32768,float(int16_t(ld16(a+0x32C)))*180.f/32768};out.collision_radius=number(a+Radius);out.collision_height=number(a+Height);out.collision_enabled=ld32(a+CollisionFlags)&1;out.pushable=ld32(a+CollisionFlags)&2;out.scene_owned=ld32(a+SceneLease)!=0;out.frozen=d->body.active&&mod_actor_body::frozen(a);const unsigned index=ld32(a+ClipIndex);out.animation=index<d->clips.size()?d->clips[index]:std::string();const uint32_t morf=ld32(a+Morf);out.animation_frame=morf?number(morf+0x9C):0;return true;}
bool set_position(Cpu*c,const Identity&id,story_notebook::WorldPoint p){const uint32_t a=resolve(c,id);if(!a||declaration(a)->spec.world_object()||carry_busy(a)||ld32(a+SceneLease)||!motion::valid(motion_point(p)))return false;point(a+0x314,p);transform(a);return true;}
bool rotation_impl(uint32_t a,story_notebook::WorldPoint r){if((declaration(a)->spec.look_at.enabled||declaration(a)->spec.combat_enabled||declaration(a)->spec.carry_enabled)&&(std::fabs(std::remainder(r.x,360.f))>1e-4||std::fabs(std::remainder(r.z,360.f))>1e-4))return false;if(!std::isfinite(r.x)||!std::isfinite(r.y)||!std::isfinite(r.z)||r.x<-360||r.x>360||r.y<-360||r.y>360||r.z<-360||r.z>360)return false;st16(a+0x328,uint16_t(int32_t(r.x*32768/180)));st16(a+0x32A,uint16_t(int32_t(r.y*32768/180)));st16(a+0x32C,uint16_t(int32_t(r.z*32768/180)));transform(a);return true;}
bool camera_frame(Cpu*c,const Identity&id,const std::string& type_name,story_notebook::WorldPoint local,bool lock){
    const uint32_t a=resolve(c,id);if(!a||declaration(a)->spec.world_object())return false;
    const uint32_t type=type_name.empty()?camera::NoType:camera_type_index(type_name);if(!type_name.empty()&&type==camera::NoType)return false;
    if(type==camera::NoType&&!lock){if(camera::stop(camera_frame_state,a,ld32(a+4))==camera::Step::Release)camera_release(call(c,GC(0x025200D4),{}),ld32(a+4));return true;}
    if(camera_frame_state.active&&camera_frame_state.actor!=a){const uint32_t old=camera_frame_state.process;camera_frame_state={};camera_release(call(c,GC(0x025200D4),{}),old);}
    return camera::request(camera_frame_state,a,ld32(a+4),{local.x,local.y,local.z},type,lock);
}
bool set_rotation(Cpu*c,const Identity&id,story_notebook::WorldPoint r){const uint32_t a=resolve(c,id);return a&&!declaration(a)->spec.world_object()&&!carry_busy(a)&&!ld32(a+SceneLease)&&rotation_impl(a,r);}
bool set_scale(Cpu*c,const Identity&id,story_notebook::WorldPoint s){
    const uint32_t a=resolve(c,id);if(!a||carry_busy(a)||ld32(a+SceneLease))return false;const auto*d=declaration(a);if(!d)return false;
    if(const char*why=scale_refusal(d->spec,s)){static std::set<std::pair<std::string,std::string>> told;if(told.insert({d->mod,d->spec.id}).second)LOG("[mod-actor] %s:%s: wwhd_actor_set_scale refused: %s",d->mod.c_str(),d->spec.id.c_str(),why);return false;}
    st32(a+0x330,f32_as_u32(s.x));st32(a+0x334,f32_as_u32(s.y));st32(a+0x338,f32_as_u32(s.z));transform(a);return true;  // the model and its view bounds (transform)
}
bool set_collision(Cpu*c,const Identity&id,float radius,float height,bool enabled,bool pushable){const uint32_t a=resolve(c,id);if(!a||declaration(a)->spec.world_object()||carry_busy(a)||ld32(a+SceneLease)||!std::isfinite(radius)||radius<=0||radius>1000||!std::isfinite(height)||height<=0||height>2000)return false;if(declaration(a)->spec.carry_enabled&&(pushable||!enabled||radius>100||height>200))return false;if(declaration(a)->spec.combat_enabled||declaration(a)->spec.carry_enabled){if(pushable||radius>200||height>400)return false;if(ld32(a+AcchReady)&&!mod_actor_knockback::update_dimensions(knockback_context(a),radius,height))return false;}number(a+Radius,radius);number(a+Height,height);st32(a+CollisionFlags,(enabled?1:0)|(pushable?2:0));st8(a+Stts+0x14,pushable?100:255);return true;}
bool has_animation(Cpu*c,const Identity&id,const std::string&clip){const uint32_t a=resolve(c,id);if(!a)return false;const auto*d=declaration(a);return std::find(d->clips.begin(),d->clips.end(),clip)!=d->clips.end();}
// may code choose the clip now? Not while frozen, carried, in a scene or in a combat reaction (the runtime plays those)
bool clip_free(uint32_t a){return a&&!mod_actor_body::frozen(a)&&!carry_busy(a)&&!ld32(a+SceneLease)&&(!declaration(a)->spec.combat_enabled||(read_combat(a).phase==uint32_t(combat::Phase::Alive)&&!ld32(a+Quarantined)));}
bool set_animation(Cpu*c,const Identity&id,const std::string&clip,float blend,bool loop){const uint32_t a=resolve(c,id);return clip_free(a)&&animate(c,a,clip,blend,loop);}
bool play_clip(Cpu*c,const Identity&id,const std::string&clip,const ClipPlay&p){
    const uint32_t a=resolve(c,id);if(!clip_free(a)||!clip::valid_speed(p.speed)||!std::isfinite(p.start)||p.start<0)return false;
    const uint32_t morf=ld32(a+Morf);if(!morf)return false;
    const bool same=ld32(a+ClipIndex)<declaration(a)->clips.size()&&declaration(a)->clips[ld32(a+ClipIndex)]==clip&&bool(ld32(a+ClipLoop))==p.loop&&!p.restart;
    if(!animate(c,a,clip,p.blend_frames,p.loop,{p.speed,p.start,p.restart}))return false;
    if(same)set_speed(a,morf,p.speed);  // it goes on where it is, at the new speed
    return true;
}
bool clip_speed(Cpu*c,const Identity&id,float speed){const uint32_t a=resolve(c,id),morf=a?ld32(a+Morf):0;if(!morf||!clip_free(a)||!clip::valid_speed(speed)||ld32(a+ClipIndex)>=declaration(a)->clips.size())return false;set_speed(a,morf,speed);return true;}
bool clip_state(Cpu*c,const Identity&id,ClipState&out){
    const uint32_t a=resolve(c,id),morf=a?ld32(a+Morf):0;if(!morf||ld32(a+ClipIndex)>=declaration(a)->clips.size())return false;
    out={declaration(a)->clips[ld32(a+ClipIndex)],number(morf+0x9C),clip_end(morf),asked_speed(a),ld32(a+ClipLoop)!=0,(ld8(morf+0xA7)&1)!=0,number(morf+0xB0)<1};return true;
}
bool change_look(Cpu*c,const Identity&id,const std::string& material,const std::function<bool(const Decl&,look::Material&)>& change){
    const uint32_t a=resolve(c,id),b=a?rig_block(a):0;if(!b)return false;const auto&d=*declaration(a);
    for(unsigned i=0;i<d.rig.materials.size();++i)if(d.rig.materials[i].name==material){
        auto m=read_look(b,i);if(!change(d,m))return false;write_look(b,i,m);
        bool used=false;for(unsigned k=0;k<d.rig.materials.size()&&!used;++k)used=!read_look(b,k).plain();st32(b+LooksUsed,used);return true;}
    return false;
}
bool material_colour(Cpu*c,const Identity&id,const std::string& material,float red,float green,float blue){return look::valid_colour(red)&&look::valid_colour(green)&&look::valid_colour(blue)&&change_look(c,id,material,[&](const Decl&,look::Material& m){m.colour={red,green,blue};return true;});}
bool material_glow(Cpu*c,const Identity&id,const std::string& material,float glow){return look::valid_glow(glow)&&change_look(c,id,material,[&](const Decl&,look::Material& m){m.glow=glow;return true;});}
bool material_show(Cpu*c,const Identity&id,const std::string& material,bool shown){return change_look(c,id,material,[&](const Decl&,look::Material& m){m.hidden=!shown;return true;});}
bool material_texture(Cpu*c,const Identity&id,const std::string& material,const std::string& texture){
    return change_look(c,id,material,[&](const Decl&d,look::Material& m){if(texture.empty()){m.texture=0;return true;}
        for(unsigned i=0;i<d.rig.textures.size();++i)if(d.rig.textures[i].id==texture){m.texture=i+1;return true;}return false;});
}
bool skinned_declared(){return std::any_of(declarations.begin(),declarations.end(),[](const Decl&d){return d.skinned;});}
void material_refreshed(Cpu*,uint32_t model){
    if(looked.empty())return;const auto found=looked.find(model);if(found==looked.end())return;
    const uint32_t a=found->second;if(!valid_actor(a)||ld32(a+Model)!=model){looked.erase(found);return;}
    material_values(a,model);
}
unsigned bone_index(Cpu*c,const Identity&id,const std::string& name){const uint32_t a=resolve(c,id);if(!a)return 0;const auto& names=declaration(a)->rig.joint_names;const auto it=std::find(names.begin(),names.end(),name);return it==names.end()?0:unsigned(it-names.begin())+1;}
bool set_pose(Cpu*c,const Identity&id,const std::vector<std::pair<unsigned,pose::Bone>>& bones){
    const uint32_t a=resolve(c,id),b=a?rig_block(a):0,morf=b?ld32(a+Morf):0;
    if(!morf){  // nothing would move it: refused, and said once per actor
        static std::set<std::pair<std::string,std::string>> told;
        if(a&&told.insert({id.mod,id.id}).second)LOG("[mod_actor] %s:%s: pose refused: %s",id.mod.c_str(),id.id.c_str(),!declaration(a)->skinned?"its model is not skinned (no bones to pose)":!ld32(a+Morf)?"its model has no animation player":"its bones are not set up");
        return false;
    }
    const size_t count=declaration(a)->rig.joint_names.size();
    for(const auto&[i,bone]:bones)if(i>=count||!pose::valid(bone))return false;
    for(const auto&[i,bone]:bones)write_pose(b,i,bone);
    unsigned posed=0;for(unsigned i=0;i<count;++i)posed+=ld32(b+Poses+i*PoseBytes)!=0;st32(b+Posed,posed);
    if(posed)st32(morf+0xC4,a+PostObject);  // the game calls it after each bone's blend (look-at has it there already)
    return true;
}
bool clear_pose(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id),b=a?rig_block(a):0;if(!b)return false;for(unsigned i=0;i<declaration(a)->rig.joint_names.size();++i)write_pose(b,i,{});st32(b+Posed,0);return true;}
bool bone_matrix(Cpu*c,const Identity&id,unsigned bone,std::array<float,12>& out){
    const uint32_t a=resolve(c,id),model=a?ld32(a+Model):0;if(!model||bone>=declaration(a)->rig.joint_names.size())return false;
    const uint32_t joints=ld32(model+0x2C);if(!story_world_collision::proof::address(joints,0x30)||bone>=ld16(joints+0x2C))return false;
    const uint32_t at=ld32(joints+0x10)+bone*48;if(!story_world_collision::proof::address(at,48))return false;
    for(unsigned k=0;k<12;++k){out[k]=number(at+4*k);if(!std::isfinite(out[k])||std::fabs(out[k])>1e7f)return false;}return true;
}
bool set_pose_notifications(const std::string&mod,const std::string&id,bool enabled){const uint32_t token=declaration_token(mod,id);if(!token||(enabled&&!declarations[token-1].skinned))return false;declarations[token-1].posed=enabled;return true;}
bool clip_passed(Cpu*c,const Identity&id,float frame){
    const uint32_t a=resolve(c,id),morf=a?ld32(a+Morf):0,b=a?rig_block(a):0;if(!morf||!b)return false;
    const uint32_t flags=ld32(b+StepFlags);if(!(flags&StepPlayed))return false;  // it started in this step and hasn't moved yet
    return clip::passed({number(b+StepFrom),number(b+StepTo),clip_end(morf),(flags&StepFirst)!=0,(flags&StepWrapped)!=0,(flags&StepFinished)!=0,ld32(a+ClipLoop)!=0,(flags&StepBackwards)!=0},frame);
}
uint32_t userdata_address(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);return a?a+Userdata:0;}
uint32_t hit_event_address(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);return a?a+HitPacket:0;}
uint32_t behavior_handle(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);return a?ld32(a+BehaviorHandle):0;}
bool set_behavior_handle(Cpu*c,const Identity&id,uint32_t handle){const uint32_t a=resolve(c,id);if(!a)return false;st32(a+BehaviorHandle,handle);return true;}
bool set_hit_notifications(const std::string&mod,const std::string&id,bool enabled){const uint32_t token=declaration_token(mod,id);if(!token)return false;declarations[token-1].hits=enabled||declarations[token-1].spec.combat_enabled;return true;}
bool get_motion(Cpu*c,const Identity&id,MotionState&out){const uint32_t a=resolve(c,id);if(!a)return false;out=read_motion(a+Motion);return true;}
bool apply_motion(uint32_t a,const MotionState&m){
    if(!m.enabled){write_motion(a+Motion,m);return true;}motion::Path path;path.count=m.count;path.loop=m.loop;path.speed=m.speed;for(unsigned i=0;i<16;++i)path.points[i]=motion_point(m.points[i]);if(!motion::valid(path)||m.next>=m.count)return false;write_motion(a+Motion,m);return true;
}
bool set_motion(Cpu*c,const Identity&id,const MotionState&m){const uint32_t a=resolve(c,id);return a&&!declaration(a)->spec.world_object()&&!carry_busy(a)&&!ld32(a+SceneLease)&&apply_motion(a,m);}
bool path_impl(uint32_t a,const std::vector<story_notebook::WorldPoint>&points,float speed,bool loop){if(points.size()<2||points.size()>16)return false;MotionState m;m.count=unsigned(points.size());m.speed=speed;m.loop=loop;m.enabled=true;for(unsigned i=0;i<m.count;++i)m.points[i]=points[i];return apply_motion(a,m);}
bool start_path(Cpu*c,const Identity&id,const std::vector<story_notebook::WorldPoint>&points,float speed,bool loop){const uint32_t a=resolve(c,id);return a&&!mod_actor_body::frozen(a)&&!declaration(a)->spec.world_object()&&!carry_busy(a)&&!ld32(a+SceneLease)&&path_impl(a,points,speed,loop);}
bool freeze(Cpu*c,const Identity&id,float seconds){const uint32_t a=resolve(c,id);return a&&freeze_actor(c,a,seconds);}
bool freeze_as(Cpu*c,const Identity&id,float seconds,const FreezeLook& how){const uint32_t a=resolve(c,id);return a&&seconds>0&&freeze_actor(c,a,seconds,&how);}
bool attack_zones(Cpu*c,const Identity&id,uint32_t mask,uint32_t damage){const uint32_t a=resolve(c,id);const auto*d=a?declaration(a):nullptr;return d&&d->body.active&&mod_actor_body::set_attack(a,d->body,mask,damage);}
uint32_t attack_done(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);return a?mod_actor_body::attack_done(a):0;}
uint32_t frozen_frames(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);return a?mod_actor_body::frozen_frames(a):0;}
bool set_hit_zones(Cpu*c,const Identity&id,uint32_t mask){const uint32_t a=resolve(c,id);const auto*d=a?declaration(a):nullptr;return d&&d->body.active&&mod_actor_body::set_zone_mask(a,d->body,mask);}
bool shared_body(uint32_t actor){if(!valid_actor(actor))return false;const auto*d=declaration(actor);return d&&d->body.active&&d->spec.body.shared&&mod_actor_body::block(actor)!=0;}
bool freeze_shared(Cpu*c,uint32_t actor,float seconds){return shared_body(actor)&&freeze_actor(c,actor,seconds);}
void set_zone_sink(ZoneSink sink){zone_sink=std::move(sink);}
bool reload_path(uint32_t a,uint32_t token){
    if(!a||!token||token>declarations.size()||!valid_actor(a)||declaration(a)!=&declarations[token-1]||carry_busy(a)||ld32(a+SceneLease))return false;
    const auto&spec=declarations[token-1].spec;auto old=read_motion(a+Motion);MotionState m;m.count=unsigned(spec.path.points.size());m.speed=spec.path.speed;m.loop=spec.path.loop;m.bounce=spec.path.back_and_forth;m.pauses=spec.path.pauses;m.enabled=m.count>=2;
    for(unsigned i=0;i<m.count&&i<16;++i)m.points[i]=spec.path.points[i];m.next=m.count?std::min(old.next,m.count-1):0;m.reverse=m.bounce&&old.reverse&&m.next>0;
    write_motion(a+Motion,m);return true;
}
bool stop_path(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);if(!a||carry_busy(a)||ld32(a+SceneLease))return false;auto state=read_motion(a+Motion);state.enabled=false;write_motion(a+Motion,state);if(!declaration(a)->spec.combat_enabled||read_combat(a).phase==uint32_t(combat::Phase::Alive))animate(c,a,"idle",6,true);return true;}
void set_room_scene_check(bool(*check)(Cpu*,int)){room_scene_check=check;}
bool begin_scene(Cpu*c,const Identity&id,uint32_t lease){const uint32_t a=resolve(c,id);if(!a||declaration(a)->spec.world_object()||!lease||carry_busy(a)||ld32(a+SceneLease))return false;write_motion(a+SavedMotion,read_motion(a+Motion));st32(a+SavedClip,ld32(a+ClipIndex));st32(a+SavedLoop,ld32(a+ClipLoop));number(a+SavedFrame,ld32(a+Morf)?number(ld32(a+Morf)+0x9C):0);if(rig_block(a))number(rig_block(a)+SceneSpeed,asked_speed(a));st32(a+SceneLease,lease);if(declaration(a)->spec.combat_enabled){auto state=read_combat(a);combat::cancel_attack(state);write_combat(a,state);st32(a+0x39C,0);}auto stopped=read_motion(a+Motion);stopped.enabled=false;write_motion(a+Motion,stopped);scene_layer_begin(c,a);return true;}
bool end_scene(Cpu*c,const Identity&id,uint32_t lease){const uint32_t a=resolve(c,id);if(!a||!lease||carry_busy(a)||ld32(a+SceneLease)!=lease)return false;write_motion(a+Motion,read_motion(a+SavedMotion));const auto*d=declaration(a);const uint32_t clip=ld32(a+SavedClip);if(clip<d->clips.size()){const float frame=number(a+SavedFrame);if(!std::isfinite(frame)||frame<0||frame>900)return false;st32(a+ClipIndex,0xFFFFFFFFu);if(!animate(c,a,d->clips[clip],0,ld32(a+SavedLoop)!=0,{rig_block(a)?number(rig_block(a)+SceneSpeed):1.f}))return false;if(ld32(a+Morf)){number(ld32(a+Morf)+0x9C,frame);clip_started(a,frame);}}st32(a+SceneLease,0);return true;}
bool scene_path(Cpu*c,const Identity&id,uint32_t lease,const std::vector<story_notebook::WorldPoint>&points,float speed){const uint32_t a=resolve(c,id);return a&&lease&&ld32(a+SceneLease)==lease&&path_impl(a,points,speed,false);}
bool scene_rotation(Cpu*c,const Identity&id,uint32_t lease,story_notebook::WorldPoint degrees){const uint32_t a=resolve(c,id);return a&&lease&&ld32(a+SceneLease)==lease&&rotation_impl(a,degrees);}
bool scene_pose(Cpu*c,const Identity&id,uint32_t lease,story_notebook::WorldPoint position,story_notebook::WorldPoint degrees){const uint32_t a=resolve(c,id);if(!a||!lease||ld32(a+SceneLease)!=lease||!motion::valid(motion_point(position)))return false;point(a+0x314,position);point(a+0x300,position);return rotation_impl(a,degrees);}
uint32_t model_address(Cpu*c,const Identity&id){const uint32_t a=resolve(c,id);return a?ld32(a+Model):0;}
bool scene_animation(Cpu*c,const Identity&id,uint32_t lease,const std::string&clip,float blend,bool loop,bool restart){const uint32_t a=resolve(c,id);Playback how;how.restart=restart;return a&&lease&&ld32(a+SceneLease)==lease&&animate(c,a,clip,blend,loop,how);}
void state_loaded(){morph_from.clear();scene_rooms.clear();story_world_grapple::state_loaded();restored.clear();looked.clear();if(scratch)for(size_t i=0;i<declarations.size();++i){const uint32_t a=ld32(record(i));if(valid_actor(a)){restored.insert({a,ld32(a+4)});st32(a+BehaviorHandle,0);if(declaration(a)->spec.combat_enabled){auto state=read_combat(a);if(combat::abandon_inflight_reward(state))write_combat(a,state);}}}mod_actor_shadow_proof::state_loaded();if(talk_actor)story_mail::unsay();talk_actor=0;text.clear();talk_completed={};custom_talk=false;}
bool talking(uint32_t actor){return actor&&talk_actor==actor;}
bool failed(uint32_t token){return scratch&&token&&token<=128&&ld8(scratch+256+token-1)!=0;}
void retry(uint32_t token){if(scratch&&token&&token<=128)st8(scratch+256+token-1,0);}
}
