#include "text_size.h"
#include "../fade_hold.h"
#include "story_scenes.h"
#include "story_mail.h"
#include "story_scene_choice.h"
#include "story_scene_motion.h"
#include "story_native_scene_playback.h"
#include "story_native_scene_run_owner.h"
#include "story_native_scene_checkpoint.h"
#include "story_native_scene_retire.h"
#include "story_particles.h"
#include "mod_actor.h"
#include "story_notebook_game.h"
#include "guest_addr.h"
#include "runtime.h"
#include "guest_pointer.h"
#include "input.h"
#include <atomic>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <utility>

namespace story_scenes {
namespace {
DemoBackend& demo_backend(){static DemoBackend backend;return backend;}
void forget_shot(){if(demo_backend().forget)demo_backend().forget();}  // a camera step or the end: the demo's held last shot goes
void scene_ended(){if(demo_backend().scene_ended)demo_backend().scene_ended();}  // the end (not a chain): hidden actors back
using namespace story_notebook;
const uint32_t kPlay=GC(0x025200D4),kOrder=GC(0x0253EC0C),kCheckStart=GC(0x0253FD1C),kEnd=GC(0x0253EFA8);
const uint32_t kCamera=GC(0x024F8044),kStopCamera=GC(0x02514F2C),kStartCamera=GC(0x02514F38),kSetCamera=GC(0x02514F50),kSetCameraFov=GC(0x02514F88),kResetCamera=GC(0x02515048),kTrim=GC(0x02515280);
const uint32_t kMessageManager=GD(0x101F4B5C),kMessage=GC(0x025F7DB0),kMessageStatus=GC(0x025F795C),kSetMessageStatus=GC(0x025F74D0),kResetMessage=GC(0x025F78C4),kFade=GC(0x025F069C);
constexpr uint32_t kControl=0x51D0,kMode=0x5292,kOrderCount=0x5290,kStage=0x5134,kPos=0x314,kRoom=0x326,kAngleY=0x32A;
const uint32_t kPlayer=GI(0x5B34);
const uint32_t kCalcTrim=GC(0x024FF8A0),kHideHud=GC(0x025916C4),kShowHud=GC(0x0259169C);
const uint32_t kSearchActor=GC(0x025D54C4);
const uint32_t kSetAnm=GC(0x022BED70),kPlayAnm=GC(0x022C2D6C),kPlayTex=GC(0x022C2CC0),kSetMtx=GC(0x022BF3A0),kPosMove=GC(0x025D6870),kGround=GC(0x024F08A8),kCollision=GC(0x022BF480);
const uint32_t kWalkTable=GD(0x101C31BA),kWaitTable=GD(0x101C31B4);
constexpr uint32_t kMarker=0x53434E33,kCarrier=0x2CF3;
uint32_t (*g_call)(Cpu*,uint32_t,std::initializer_list<uint32_t>)=nullptr;
uint32_t g_scratch=0,g_buttons=0;
unsigned g_frame_units=1;
void (*g_original)(Cpu*,uint32_t)=nullptr;
bool g_trim_installed=false,g_choice_installed=false;
bool g_editor_previews=false;  // --editor: installed without a declared scene (enable_editor_previews)
std::atomic<bool> g_active_input{false},g_swallow_plus{false},g_editor_skip{false};
std::atomic<bool>g_native_restore_reserved{false},g_reserved_abort{false},g_reserved_load{false};
uint64_t g_generation=0;
bool g_loaded=false,g_suppress_loaded_room=false,g_cleanup_pending=false,g_cleanup_loaded=false,g_abort_pending=false,g_starting=false;
Cpu* g_cpu=nullptr;
Resolve g_resolve;
Actions g_actions;ResolvePlace g_places;ResolveParticle g_particle_resolve;std::map<std::string,MusicHook> g_music;
StopReason g_restore_reason=StopReason::Aborted;uint32_t g_lease_serial=0;
// A chain: a scene's end ("then") started another scene. The next one takes over this event, the camera holding the
// last shot and the hidden HUD in the next step, so no frame of play shows between them; the camera, HUD and fade from
// before the chain's first scene (the lease's snapshot) come back only when the chain ends (end_chain).
bool g_chain_wanted=false,g_chained=false;
// The way back to play. Near the scene's last shot (the camera's own last centre and eye) the play camera starts from it
// and chases Link itself, a short natural ease, as the game leaves a talk. Far from it (more than kNearShot units from
// Link) or with collision between them (the camera's own line check), the way back goes through black: the camera stays
// stopped on the last shot while the picture fades out, starts under black and settles, and the picture fades in.
constexpr float kNearShot=1500.f;
// The camera's line check sees only collision: props without it (a tent, a mast, an actor such as Nine) stand in the
// way unseen. So a last shot more than kNearTurn degrees round Link from where the play camera goes (behind him, by his
// facing) goes through black too: on its way round the camera would sweep through whatever stands beside him.
constexpr float kNearTurn=45.f;
const uint32_t kCameraLineCheck=GC(0x024FCBE8);constexpr uint32_t kCameraLineFlags=0x7F;  // dCamera_c::lineBGCheck
// Under black the camera starts close behind Link by his facing (where the play camera goes; hidden, so it doesn't
// matter what stands there) and the picture fades in once it has settled (its eye moving less than kStill units a step
// for kStillTicks steps), at the earliest after kMinSettleTicks, at the latest after kMaxSettleTicks. The lengths follow
// the game's own stage change (about 30 steps out, 33 black, 28 in, the HUD last): a fade-out of kFadeOutTicks (the
// camera seeded once the picture is black), a fade-in of kFadeInTicks, and the HUD only once the picture is full.
constexpr unsigned kFadeOutTicks=24,kMinSettleTicks=28,kStillTicks=3,kMaxSettleTicks=60,kFadeInTicks=20;
constexpr float kStill=3.f,kFadeOutRate=1.f/kFadeOutTicks,kFadeInRate=-1.f/kFadeInTicks;
struct Back{unsigned phase=0,ticks=0,still=0;uint32_t camera=0,trim=0,bars=0,scissor=0;bool start=false,hud=false;float last[3]{};} g_back;
motion::Path g_camera_path;motion::Follow g_camera_follow;
struct Entry {std::string mod;ManifestScene scene;};
std::vector<Entry> g_entries;
struct Ease{WorldPoint at{};unsigned elapsed=0;bool valid=false;} g_ease;  // an eased camera target (target_ease)
StageSwitchHook g_stage_switch;ConditionHook g_condition;  // set_stage_switch_hook: mod_stages (the mod stage Link is in)
RequestQueue g_queue;std::set<size_t> g_pending;
std::optional<size_t>g_native_deferred;unsigned g_native_deferred_attempts=0;
void clear_native_deferral(){g_native_deferred.reset();g_native_deferred_attempts=0;}
std::set<size_t> g_fired;
// A room or area scene that failed (StopReason::Failed: a demo the game wouldn't start or play, an actor not ready) is
// armed again for its next trigger, at most kMaxRearms times a room visit, so a broken scene can't loop; a skipped or
// aborted scene, a loaded state or an interruption never re-arms it.
inline constexpr unsigned kMaxRearms=2;
std::map<size_t,unsigned> g_rearms;
void rearm_failed(size_t index){
    if(index>=g_entries.size())return;const auto& s=g_entries[index].scene;
    if(s.trigger!="room"&&s.trigger!="area")return;
    unsigned& count=g_rearms[index];
    if(count>=kMaxRearms){LOG("[scenes] %s:%s failed again: not armed again this room visit (%u tries)",g_entries[index].mod.c_str(),s.id.c_str(),count+1);return;}
    ++count;g_fired.erase(index);
    LOG("[scenes] %s:%s failed: armed again for its next trigger (%u of %u)",g_entries[index].mod.c_str(),s.id.c_str(),count,kMaxRearms);
}
size_t g_current=0;
Player g_player;
story_native_scene_playback::Player g_native_player;
std::string g_room;
std::u16string g_text;
unsigned g_message_phase=0;std::array<std::u16string,2> g_choice_labels;
uint32_t call(uint32_t fn,std::initializer_list<uint32_t> args={}) { Cpu c=*g_cpu;return g_call(&c,fn,args); }
void scalar_call(uint32_t fn,float value) {Cpu c=*g_cpu;c.f[1].ps0=c.f[1].ps1=value;g_call(&c,fn,{});}
uint32_t resolve(const std::string& id) {
    if(id=="link")return ld32(call(kPlay)+kPlayer);
    return g_resolve?g_resolve(g_cpu,g_entries[g_current].mod,id):0;
}
WorldPoint position(uint32_t actor) {return {u32_as_f32(ld32(actor+kPos)),u32_as_f32(ld32(actor+kPos+4)),u32_as_f32(ld32(actor+kPos+8))};}
void point(uint32_t at,const WorldPoint& p){st32(at,f32_as_u32(p.x));st32(at+4,f32_as_u32(p.y));st32(at+8,f32_as_u32(p.z));}
bool same_stage(uint32_t play) {
    return ld32(play+kPlayer)&&std::memcmp(mem::ptr(play+kStage),mem::ptr(g_scratch+16),8)==0;
}
bool same_room(uint32_t play) {
    return same_stage(play)&&ld8(ld32(play+kPlayer)+kRoom)==ld8(g_scratch+24);
}
// A talk that ends at the game's next event check hands over to the scene its words started (its "then" or a talk
// trigger): the scene's compulsory order goes in now, so that check ends the talk and starts the scene's event in the
// same frame (dEvt_control_c::check: endProc, then checkStart; the game's CHANGE orders go from a talk to its demo
// the same way), and the scene takes the event over in the next step: no frame of play view between them.
constexpr uint8_t kTalkMode=1;constexpr uint16_t kEventEnds=8;  // dEvtMode_TALK_e; mEventFlag 8 (dComIfGp_event_reset)
uint32_t g_handover=0;  // the play whose event check gets the scene's order
bool handover_started(uint32_t play){
    return play&&g_handover==play&&ld8(play+kMode)==3&&ld16(play+kControl+0xD8)==0xFFFF&&ld32(play+kControl+0xC4)==0xFFFFFFFF&&ld32(play+kControl+0xC8)==0xFFFFFFFF;
}
bool owns(uint32_t play) {
    return play&&play==ld32(g_scratch+4)&&ld8(play+kMode)==3&&ld16(play+kControl+0xD8)==0xFFFF&&(ld32(play+kControl+0xC4)==0xFFFFFFFF||(demo_backend().look_pt1&&ld32(play+kControl+0xC4)==demo_backend().look_pt1()))&&ld32(play+kControl+0xC8)==0xFFFFFFFF;
}

constexpr uint32_t ChoiceScratch=256,ActorLeases=768,ActorLeaseStride=12,MusicMask=200,LeaseID=224,SceneIndex=168;
bool scene_lease(Cpu* cpu){if(!cpu||!g_scratch||ld32(g_scratch)!=kMarker)return false;Cpu copy=*cpu;return owns(g_call(&copy,kPlay,{}));}
mod_actor::Identity identity(uint32_t actor){mod_actor::Identity value;if(!actor||!mod_actor::identify(g_cpu,actor,value)||value.mod!=g_entries[g_current].mod)return {};return value;}
// where a camera aims at or follows an actor: a bone of its model when one is named (the bone's world matrix, its
// translation, as the game's cameras aim at a joint), else the actor's position
WorldPoint aim(uint32_t actor,const std::string& joint){
    if(!joint.empty()){const auto value=identity(actor);
        if(value.token){const unsigned bone=mod_actor::bone_index(g_cpu,value,joint);std::array<float,12> m{};
            if(bone&&mod_actor::bone_matrix(g_cpu,value,bone-1,m))return {m[3],m[7],m[11]};}
        static std::string told;if(told!=joint){told=joint;LOG("[scenes] bone %s not found on the actor: its position instead",joint.c_str());}}
    return position(actor);
}
bool lease_actor(const mod_actor::Identity& value,uint32_t actor){
    if(!value.token||!ld32(g_scratch+LeaseID))return false;
    for(unsigned i=0;i<16;++i){const uint32_t slot=g_scratch+ActorLeases+i*ActorLeaseStride;
        if(ld32(slot)==actor&&ld32(slot+4)==value.process_id&&ld32(slot+8)==value.token)return true;
        if(!ld32(slot)){if(!mod_actor::begin_scene(g_cpu,value,ld32(g_scratch+LeaseID)))return false;st32(slot,actor);st32(slot+4,value.process_id);st32(slot+8,value.token);return true;}}
    return false;
}
void release_actors(){g_ease={};
    const uint32_t index=ld32(g_scratch+SceneIndex);if(index>=g_entries.size())return;
    for(unsigned i=0;i<16;++i){const uint32_t slot=g_scratch+ActorLeases+i*ActorLeaseStride,actor=ld32(slot);if(!actor)continue;
        mod_actor::Identity value;if(mod_actor::identify(g_cpu,actor,value)&&value.mod==g_entries[index].mod&&value.process_id==ld32(slot+4)&&value.token==ld32(slot+8))mod_actor::end_scene(g_cpu,value,ld32(g_scratch+LeaseID));st32(slot,0);}
}
std::set<std::string> g_demo_music_started;  // the cues a demo step of the scene started or stopped (restored at its end)
size_t g_demo_music_next=0;  // the running demo step's next music cue
bool music_preflight(const Entry& entry){for(const auto& step:entry.scene.steps)if(((step.kind==SceneStep::Kind::Music&&!step.bgm)||(step.kind==SceneStep::Kind::Demo&&step.demo&&!step.demo->music.empty()))&&!g_music.count(entry.mod)){LOG("[scenes] %s:%s requires an owned music hook",entry.mod.c_str(),entry.scene.id.c_str());return false;}return true;}
bool dispatch_music(const MusicHook& hook,const std::string& cue,MusicPhase phase,unsigned fade,StopReason reason){try{return hook(g_cpu,cue,phase,fade,reason);}catch(...){LOG("[scenes] owned music hook raised an exception");return false;}}
const uint32_t kBgmStart=GC(0x025E18EC),kBgmStop=GC(0x025E1904),kZelBasic=GD(0x101FFC78);  // mDoAud_bgmStart(u32 id), mDoAud_bgmStop(u32 frames)
uint32_t g_game_bgm=0;  // the game track a scene's music step started and no step has stopped
bool restore_music(){
    const uint32_t index=ld32(g_scratch+SceneIndex);if(index>=g_entries.size())return false;const auto& entry=g_entries[index];const auto found=g_music.find(entry.mod);bool success=true;
    std::set<std::string> restored;
    for(size_t i=0;i<entry.scene.steps.size();++i){const uint32_t at=g_scratch+MusicMask+uint32_t(i/32)*4;const uint32_t bit=1u<<(i%32);if(!(ld32(at)&bit))continue;st32(at,ld32(at)&~bit);
        const auto& step=entry.scene.steps[i];
        if(step.kind==SceneStep::Kind::Demo&&step.demo&&found!=g_music.end())  // a demo's music: the cues it started or stopped
            for(const auto& m:step.demo->music)if(g_demo_music_started.count(m.cue)&&restored.insert(m.cue).second&&!dispatch_music(found->second,m.cue,MusicPhase::Restore,m.fade_frames,g_restore_reason)){success=false;LOG("[scenes] music hook restore failed for %s:%s",entry.mod.c_str(),m.cue.c_str());}
        if(step.kind==SceneStep::Kind::Music&&step.bgm){  // a game track the scene started: it plays on past the scene's end, as the game's event music does; stopped when the scene ends early (skipped, aborted)
            if(step.music_action=="start"&&g_game_bgm==step.bgm&&g_restore_reason!=StopReason::Finished){call(kBgmStop,{step.fade_frames?step.fade_frames:30});}g_game_bgm=0;continue;}
        if(step.kind==SceneStep::Kind::Music&&restored.insert(step.cue).second&&found!=g_music.end()){if(!dispatch_music(found->second,step.cue,MusicPhase::Restore,step.fade_frames,g_restore_reason)){success=false;LOG("[scenes] music hook restore failed for %s:%s",entry.mod.c_str(),step.cue.c_str());}}}g_demo_music_started.clear();return success;
}
bool distinct(motion::Point a,motion::Point b){double x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z>1e-6;}
motion::Point motion_point(WorldPoint p){return {p.x,p.y,p.z};}
// the scene's camera at g_scratch+80 (target) and +92 (eye): dCamera_c::Set, or with a field of view (fovy > 0) the
// game's Set(center, eye, fovY, bank) that its demo cameras use (bank 0)
void set_camera(float fovy){
    if(fovy>0){Cpu c=*g_cpu;c.f[1].ps0=c.f[1].ps1=fovy;g_call(&c,kSetCameraFov,{ld32(g_scratch+8),g_scratch+80,g_scratch+92,0});}
    else call(kSetCamera,{ld32(g_scratch+8),g_scratch+80,g_scratch+92});
}
bool submit_camera(const motion::Camera& view,float fovy=0){forget_shot();if(!motion::valid(view.eye)||!motion::valid(view.target)||!distinct(view.eye,view.target))return false;point(g_scratch+80,{float(view.target.x),float(view.target.y),float(view.target.z)});point(g_scratch+92,{float(view.eye.x),float(view.eye.y),float(view.eye.z)});set_camera(fovy);return true;}
bool preflight(const Entry& entry){
    if(!music_preflight(entry))return false;
    for(const auto& step:entry.scene.steps){
        if(step.kind==SceneStep::Kind::Choice&&!g_choice_installed)return false;
        if(step.kind==SceneStep::Kind::Animation||step.kind==SceneStep::Kind::Walk){const uint32_t actor=resolve(step.actor);const auto value=identity(actor);if(!value.token)return false;
            if(step.kind==SceneStep::Kind::Animation&&!mod_actor::has_animation(g_cpu,value,step.clip))return false;
            if(step.kind==SceneStep::Kind::Walk&&!step.quest_place.empty()){if(!g_places)return false;const auto target=g_places(g_cpu,entry.mod,step.quest_place);if(!target)return false;const auto from=position(actor);const double dx=target->x-from.x,dz=target->z-from.z;if(!std::isfinite(dx)||!std::isfinite(dz)||dx*dx+dz*dz>10000.*10000.)return false;}}
    }return true;
}

void finish_move() {
    const uint32_t actor=ld32(g_scratch+108);
    if(!actor)return;
    st32(g_scratch+140,0);
    if(!call(kSearchActor,{ld32(g_scratch+112),g_scratch+140})||ld32(g_scratch+140)!=actor){st32(g_scratch+108,0);return;}
    st32(actor+0x370,ld32(g_scratch+116));
    std::memcpy(mem::ptr(actor+0x33C),mem::ptr(g_scratch+124),12);
    const uint32_t table=ld32(g_scratch+120);
    call(kSetAnm,{actor,table?table:kWaitTable,1});
    call(kPlayAnm,{actor});call(kSetMtx,{actor});st32(g_scratch+108,0);
}
void resident_visual(uint32_t actor) {
    call(kPlayTex,{actor});call(kPlayAnm,{actor});
    const uint32_t dat=ld32(actor+0x8A0);
    Cpu c=*g_cpu;c.f[1].ps0=c.f[1].ps1=u32_as_f32(ld32(actor+0x8C0));c.f[2].ps0=c.f[2].ps1=u32_as_f32(ld32(dat+0x40));
    g_call(&c,kCollision,{actor,actor+0x690,actor+kPos});
    call(kSetMtx,{actor});
}
WorldPoint mix(WorldPoint a,WorldPoint b,float t) {return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};}
// Snapshot lives in guest scratch as well as the ownership marker, so loading a full state
// captured mid-scene can release its lease even after the host player has already finished.
// The curtain: a black picture that outlives a scene and a stage change. A demo's fade_out closes it (the picture fades
// to black while the demo's actors play on, a stage the demo's code changes to comes in behind it); it opens with a
// demo's fade_in (after its hold), or, without one to come, as soon as it has been black for kCurtainMinBlack steps
// and the new stage's light has settled (kCurtainSettle steps after its first frame), over the game's own fade-in
// length: about the game's own black at a stage change (65 frames at 60 fps, the load included; the load has no play
// steps, so the steps counted here are fewer). A demo's fade_in waits for the same. While it is closed the full-screen fade (l_graphics
// GD 101F4808: +8 rate, +0xC speed, +0x14 colour, +0x1F on) is held at black every step, over the game's own stage
// fades; a scene that ends under it leaves the HUD hidden and the picture black (the curtain gives them back).
constexpr uint32_t kNoDemoFrame=0xFFFFFFFFu;
constexpr unsigned kCurtainMinBlack=30,kCurtainSettle=12,kCurtainOpen=demo_scene::kFadeInFrames,kCurtainMax=600;
// Link on the new stage for kCurtainLink steps: what his first steps start (a quest step from his execute once his room
// is known, a scene's trigger) is queued by then and waited for; the stage is never shown without him. His actor comes
// before his first steps count (the sky island's reunion: actor at +8, the quest step at +22 steps from the new stage)
constexpr unsigned kCurtainLink=18;
const uint32_t kGraphics=GD(0x101F4808);
struct Curtain{unsigned phase=0,ticks=0,close=0,open=0,since=0,black=0,link=0;uint32_t color=0;bool changed=false,hud=true,freeze=false;char stage[8]{};} g_curtain;  // color: 0xRRGGBB00 (demo_scene::fade_color)
struct DemoFades{bool in=false,out=false;} g_demo_fades;  // the running demo step's fades done
// A demo's shakes (demo_scene.h Shake): the game's camera shake and rumble (dVibration_c in the play's game info), a
// jolt (StartShock) or a quake (StartQuake) the scene stops at its end frame, when the demo ends and in restore.
const uint32_t kShock=GC(0x025CB374),kQuake=GC(0x025CB408),kStopQuake=GC(0x025CB610);
constexpr uint32_t kVibration=0x599C,ShakeAxis=240;  // ShakeAxis: the shake's direction (up), 12 bytes of scratch
struct DemoShakes{size_t next=0;bool quaking=false;uint32_t until=0;} g_demo_shakes;
// The camera's shake offsets (dCamera_c, its shakeCamera fills them every step) go on the view only where the play
// camera draws outside an event: a demo's own camera (its tracks) leaves them out, and so does the play camera in the
// scene's event (dCamera_c's event flag), so during a demo with shakes the scene adds them to the view (the camera process, dCamera_c - 0x248: fovy 0xD4, eye 0xDC, centre 0xE8, bank 0x100) after the step's
// execute and before the draw, as the play camera would. They fade out by themselves after a shake.
constexpr uint32_t kBodyToView=0x248,kCenterShake=0x56C,kEyeShake=0x578,kFovyShake=0x584,kBankShake=0x588;
void shake_view(){
    const uint32_t body=call(kCamera);if(!body)return;const uint32_t view=body-kBodyToView;
    for(uint32_t i=0;i<12;i+=4){
        st32(view+0xDC+i,f32_as_u32(u32_as_f32(ld32(view+0xDC+i))+u32_as_f32(ld32(body+kEyeShake+i))));
        st32(view+0xE8+i,f32_as_u32(u32_as_f32(ld32(view+0xE8+i))+u32_as_f32(ld32(body+kCenterShake+i))));
    }
    st32(view+0xD4,f32_as_u32(u32_as_f32(ld32(view+0xD4))+u32_as_f32(ld32(body+kFovyShake))));
    st16(view+0x100,uint16_t(ld16(view+0x100)+ld16(body+kBankShake)));
}
void stop_quake(){if(!g_demo_shakes.quaking)return;g_demo_shakes.quaking=false;call(kStopQuake,{call(kPlay)+kVibration,0xFFFFFFFFu});}
void shake(const demo_scene::Shake& s){
    const uint32_t vibration=call(kPlay)+kVibration,axis=g_scratch+ShakeAxis;point(axis,{0,1,0});
    const uint32_t flags=s.rumble?0xFFFFFFDFu:0xFFFFFFDEu;  // the game's own -0x21 (camera and rumble); bit 0 is the rumble
    if(!s.frames){call(kShock,{vibration,s.strength,flags,axis});return;}
    stop_quake();call(kQuake,{vibration,s.strength,flags,axis});g_demo_shakes.quaking=true;g_demo_shakes.until=s.frame+s.frames;
}
// the curtain's colour on the game's fade (its alpha byte stays the game's); black unless a demo's fade gave one
void curtain_paint(){st32(kGraphics+0x14,(ld32(kGraphics+0x14)&0xFFu)|g_curtain.color);}
void curtain_black(){st32(kGraphics+8,f32_as_u32(1.f));st32(kGraphics+0xC,f32_as_u32(0.f));curtain_paint();st8(kGraphics+0x1F,1);}
// A coloured curtain held each drawn frame, before the game's fade (fade_hold.h), also through the loading when no
// play step runs. The stage change dims the picture with the display's own fader (HD: l_display's fader, black unless
// dScnPlyAPI_setWipeColor gives it another colour), out to full and in again over the new stage, under which the
// curtain's colour went grey, black, grey (a cloud pass: white, grey, black, grey, the new stage). The fader takes the
// curtain's colour, and the game's fade stays on, full while closed, in that colour. WWHD_FADE_TRACE=1 logs both.
const uint32_t kDisplay=GD(0x101F86B4);  // l_display (mDoGph_DisplayHD*): its fader at +0x440, the fader's colour at +8
void curtain_frame(){
    static const bool trace=std::getenv("WWHD_FADE_TRACE")!=nullptr;
    if(trace){static uint32_t n=0;if(g_curtain.phase||n%60==0){LOG("[fade] frame %u curtain %u ticks %u rate %.3f speed %.3f color %08X fade %u fader %08X",n,g_curtain.phase,g_curtain.ticks,u32_as_f32(ld32(kGraphics+8)),u32_as_f32(ld32(kGraphics+0xC)),ld32(kGraphics+0x14),ld8(kGraphics+0x1F),ld32(kDisplay)?ld32(ld32(ld32(kDisplay)+0x440)+8):0u);}++n;}
    if(!g_curtain.phase||!g_curtain.color)return;
    // the display's own fader (the stage change's dim to black and back; dScnPlyAPI_setWipeColor sets its colour): ours
    if(const uint32_t display=ld32(kDisplay);display>=0x10000000u&&display<0x50000000u)
        if(const uint32_t fader=ld32(display+0x440);fader>=0x10000000u&&fader<0x50000000u)st32(fader+8,(ld32(fader+8)&0xFFu)|g_curtain.color);
    if(g_curtain.phase==1&&!g_curtain.freeze&&g_curtain.ticks>=g_curtain.close){st32(kGraphics+8,f32_as_u32(1.f));st32(kGraphics+0xC,f32_as_u32(0.f));}
    st8(kGraphics+0x1F,1);curtain_paint();
}
void curtain_close(uint32_t play,unsigned frames,bool hud,uint32_t color=0){
    if(g_curtain.phase==1)return;
    // opening when a demo with fade_in starts: the picture stays at the level it reached (no dip back, no blink) until
    // that demo opens it from there; the stage and the black so far stay
    if(g_curtain.phase==2&&!frames){g_curtain.phase=1;g_curtain.freeze=true;g_curtain.ticks=0;g_curtain.close=0;g_curtain.black=kCurtainMinBlack;
        st32(kGraphics+0xC,f32_as_u32(0.f));LOG("[scenes] curtain held where it is for the next demo's fade_in");return;}
    g_curtain=Curtain{};g_curtain.phase=1;g_curtain.close=frames;g_curtain.hud=hud;g_curtain.color=color;
    if(play)std::memcpy(g_curtain.stage,mem::ptr(play+kStage),8);
    if(frames){scalar_call(kFade,1.f/float(frames));curtain_paint();}else curtain_black();
    LOG("[scenes] curtain closes over %u frames",frames);
}
void curtain_open(unsigned frames,std::optional<uint32_t> color={}){
    if(g_curtain.phase!=1)return;
    if(color)g_curtain.color=*color;
    g_curtain.phase=2;g_curtain.ticks=0;g_curtain.open=std::max(1u,frames);
    // from a held level: on from there (the game's fade-in would start again from black)
    if(g_curtain.freeze){g_curtain.freeze=false;st32(kGraphics+0xC,f32_as_u32(-1.f/float(g_curtain.open)));st8(kGraphics+0x1F,1);}
    else scalar_call(kFade,-1.f/float(g_curtain.open));
    curtain_paint();
    LOG("[scenes] curtain opens over %u frames",g_curtain.open);
}
// black long enough (a curtain a fade_out closed: kCurtainMinBlack steps) and the new stage's light settled
bool curtain_ready(){return (!g_curtain.close||g_curtain.black>=kCurtainMinBlack)&&(!g_curtain.changed||(g_curtain.since>=kCurtainSettle&&g_curtain.link>=kCurtainLink));}
// the active scene still has a demo that opens the curtain (its fade_in), at or after the current step
bool curtain_awaited(){
    if(!g_player.active()||g_current>=g_entries.size())return false;
    const auto& steps=g_entries[g_current].scene.steps;
    for(size_t i=g_player.step();i<steps.size();++i)if(steps[i].kind==SceneStep::Kind::Demo&&steps[i].demo&&steps[i].demo->fade_in)return true;
    return false;
}
void curtain_step(uint32_t play){
    if(!g_curtain.phase)return;
    ++g_curtain.ticks;
    if(!g_curtain.changed&&std::memcmp(g_curtain.stage,mem::ptr(play+kStage),8)!=0){g_curtain.changed=true;g_curtain.since=0;LOG("[scenes] curtain: the stage changed behind it");}
    if(g_curtain.changed){++g_curtain.since;g_curtain.link=ld32(play+kPlayer)?g_curtain.link+1:0;}
    curtain_paint();  // its colour over the game's own stage fades too
    if(g_curtain.phase==1){
        if(g_curtain.freeze)st32(kGraphics+0xC,f32_as_u32(0.f));  // held at its level
        else if(g_curtain.ticks>=g_curtain.close){curtain_black();++g_curtain.black;}
        const bool held=g_curtain.close?curtain_ready():g_curtain.ticks>=kCurtainMinBlack;
        // waiting: for a scene about to start, or for the stage change the game is making (next stage set: play+0x5140,
        // enabled at +12; the old stage stays up a while)
        const bool waiting=(!g_player.active()&&(g_queue.size()||!g_pending.empty()))||ld8(play+0x5140+12);
        if((held&&!waiting&&!curtain_awaited())||g_curtain.ticks>=kCurtainMax)curtain_open(kCurtainOpen);
    } else if(g_curtain.phase==2&&g_curtain.ticks>=g_curtain.open){
        g_curtain.phase=0;
        if(!g_player.active())call(g_curtain.hud?kShowHud:kHideHud);
        LOG("[scenes] curtain open");
    }
}
void restore(bool loaded,bool immediate=false) {
    immediate=immediate||loaded;
    g_active_input.store(false,std::memory_order_relaxed);
    story_mail::unsay();
    if(!g_cpu||!g_call||!g_scratch||ld32(g_scratch)!=kMarker){g_cleanup_pending=false;return;}
    const uint32_t play=call(kPlay),camera=call(kCamera);
    const bool ours=owns(play);
    const bool chain=g_chain_wanted&&!loaded&&g_restore_reason==StopReason::Finished&&ours&&!ld8(play+0x5140+12);
    g_chain_wanted=false;g_chained=false;
    if(!g_cleanup_pending){
        const uint32_t guest_index=ld32(g_scratch+SceneIndex);
        const Entry* guest=guest_index<g_entries.size()?&g_entries[guest_index]:nullptr;
        const Entry* host=g_current<g_entries.size()?&g_entries[g_current]:nullptr;
        LOG("[scenes] cleanup guest_owner=%s guest_scene=%s guest_index=%u lease=%u host_owner=%s host_scene=%s reason=%u native_owned=%u",
            guest?guest->mod.c_str():"invalid",guest?guest->scene.id.c_str():"invalid",guest_index,ld32(g_scratch+LeaseID),
            host?host->mod.c_str():"invalid",host?host->scene.id.c_str():"invalid",unsigned(g_restore_reason),unsigned(ours));
    }
    if(g_cpu&&demo_backend().release)demo_backend().release(g_cpu,loaded?"state load":g_restore_reason==StopReason::Skipped?"skipped":"scene ended");
    finish_move();release_actors();restore_music();stop_quake();story_scene_choice::close(g_cpu);story_mail::choice_carrier(0);g_camera_follow.reset();
    if(ours) {
        const uint32_t manager=ld32(kMessageManager);
        if(manager&&ld8(g_scratch+12)) {
            // setStatus is only a play-state byte write. Native window states must observe
            // FINISH (16), animate through their close states and report CLOSED (18)
            // before DELETE (19). An immediate 16 -> 19 leaves the native window wedged.
            const uint32_t status=call(kMessageStatus,{manager});
            if(status==18){call(kSetMessageStatus,{manager,19});st8(g_scratch+12,0);LOG("[scenes] native message close complete");}
            else if(status==0||status==19)st8(g_scratch+12,0);
            else if(immediate) {
                // FINISH may require another confirm in the HD window state machine.
                // An aborted scene cannot wait for that input: reset the native message
                // core while this lease still owns the event/message, then restore control.
                LOG("[scenes] aborted message: native message core reset (status %u)",status);
                call(kResetMessage,{manager});st8(g_scratch+12,0);
            } else {
                if(!ld8(g_scratch+13)) {
                    call(kSetMessageStatus,{manager,16});st8(g_scratch+13,1);st32(g_scratch+160,0);
                    LOG("[scenes] waiting for native message close (status %u)",status);
                } else st32(g_scratch+160,ld32(g_scratch+160)+1);
                if(ld32(g_scratch+160)<180) {
                    g_cleanup_pending=true;g_cleanup_loaded=g_cleanup_loaded||loaded;
                    g_active_input.store(true,std::memory_order_relaxed);return;
                }
                // Corrupt/interrupted message states must not retain control indefinitely.
                // Native core reset clears processor, screen/render, sequence and resources.
                LOG("[scenes] message close deadline: native message core reset");
                call(kResetMessage,{manager});st8(g_scratch+12,0);
            }
        }
        if(chain){  // the next scene takes over: the event, the camera on its last shot and the HUD stay as they are
            g_chained=true;g_cleanup_pending=false;g_active_input.store(false,std::memory_order_relaxed);
            LOG("[scenes] chained: the next scene takes over the event, the camera and the HUD");
            return;
        }
        // The player's camera comes back after every end (finished, skipped or interrupted) while it is the one the
        // scene took (the view from before the scene is not put back: Link may stand elsewhere now, and the camera would
        // travel from there through walls). Near the last shot it starts from it and chases Link itself; far from it, or
        // with a wall between, the way back goes through black (g_back, tick()).
        forget_shot();scene_ended();
        bool through_black=false;
        if(mem::in_mem2(camera)&&camera==ld32(g_scratch+8)&&same_stage(play)) {
            if(const uint32_t link=ld32(play+kPlayer)) {
                const WorldPoint at=position(link);
                const float ex=u32_as_f32(ld32(camera+0x1C)),ey=u32_as_f32(ld32(camera+0x20)),ez=u32_as_f32(ld32(camera+0x24));
                const float dx=ex-at.x,dy=ey-(at.y+120),dz=ez-at.z;
                through_black=!(dx*dx+dy*dy+dz*dz<=kNearShot*kNearShot);
                if(!through_black){  // how far round Link the last shot looks from, against behind him
                    const float a=float(int16_t(ld16(link+kAngleY)))*3.14159265f/32768.f,bx=-std::sin(a),bz=-std::cos(a),h=std::sqrt(dx*dx+dz*dz);
                    through_black=h>1.f&&(dx*bx+dz*bz)/h<std::cos(kNearTurn*3.14159265f/180.f);
                }
                if(!through_black){point(g_scratch+80,{at.x,at.y+120,at.z});point(g_scratch+92,{ex,ey,ez});through_black=call(kCameraLineCheck,{camera,g_scratch+80,g_scratch+92,kCameraLineFlags})!=0;}
            }
            // Camera writes are limited to verified view fields; native reset refreshes caches.
            // the cinema bars stay through the fade-out: on the way through black they go once the picture is black
            // (back_bars; the trim hook keeps their height until then)
            if(!through_black){call(kTrim,{camera,ld32(g_scratch+60)});st32(camera+0x5FC,ld32(g_scratch+148));st32(camera+0x604,ld32(g_scratch+152));}
            if(g_curtain.phase==1&&!loaded)through_black=false;  // under the curtain the camera cuts unseen
            if(through_black) {
                g_back.phase=1;g_back.ticks=0;g_back.camera=camera;g_back.trim=ld32(g_scratch+60);g_back.bars=ld32(g_scratch+148);g_back.scissor=ld32(g_scratch+152);g_back.start=ld8(g_scratch+64)!=0;g_back.hud=ld8(g_scratch+156)!=0;
                LOG("[scenes] the way back to play is long: through black");
            } else {
                call(kResetCamera,{camera});
                if(ld8(g_scratch+64))call(kStartCamera,{camera});
            }
        }
        if(g_curtain.phase==1&&!loaded){g_curtain.hud=ld8(g_scratch+156)!=0;call(kHideHud);}  // the curtain gives them back
        else if(through_black){call(kHideHud);scalar_call(kFade,kFadeOutRate);}
        else {
            call(ld8(g_scratch+156)?kShowHud:kHideHud);
            // restore visibility even if interrupted after fade-out; not when the scene's end sends Link to another stage
            // (a stage action): the game's own stage change fades in there, and a picture of the old place between the
            // scene's fade-out and the change would flash up (dComIfGp next stage: play+0x5140, enabled at +12)
            if(!(play&&ld8(play+0x5140+12)))scalar_call(kFade,-1.0f);
        }
        call(kEnd,{play+kControl});
    }
    st32(g_scratch,0);g_active_input.store(false,std::memory_order_relaxed);
    g_cleanup_pending=false;loaded=loaded||g_cleanup_loaded;g_cleanup_loaded=false;
    if(loaded)LOG("[scenes] state load: scene lease %s",ours?"released":"absent; loaded game event untouched");
}
// The way back through black, a logic step at a time: the fade-out for kFadeOutTicks (the camera stopped on the last
// shot), then the camera reset and started under black until it has settled behind Link, then the fade-in, and the HUD
// once the picture is full.
// Another camera (a stage change) or a new scene ends it at once.
// Ends the way back early (a new scene, another camera): the picture in at once, and the camera (if still the stopped
// one of the fade-out) and the HUD as they were before the scene, so a new scene's snapshot doesn't take them as stopped
// and hidden.
// The cinema bars and the camera's trim as before the scene (on the way through black, once the picture is black).
void back_bars(uint32_t camera){call(kTrim,{camera,g_back.trim});st32(camera+0x5FC,g_back.bars);st32(camera+0x604,g_back.scissor);}
void back_cancel(){
    if(g_back.phase==1&&call(kCamera)==g_back.camera){back_bars(g_back.camera);call(kResetCamera,{g_back.camera});if(g_back.start)call(kStartCamera,{g_back.camera});}
    g_back.phase=0;scalar_call(kFade,-1.0f);if(g_back.hud)call(kShowHud);
}
void back_step(){
    if(!g_back.phase)return;
    const uint32_t camera=call(kCamera);
    if(!mem::in_mem2(camera)||camera!=g_back.camera){back_cancel();return;}
    ++g_back.ticks;
    if(g_back.phase==1&&g_back.ticks>=kFadeOutTicks){
        const uint32_t play=call(kPlay),link=play?ld32(play+kPlayer):0;
        if(link){  // start close behind Link by his facing
            const WorldPoint at=position(link);const float a=float(int16_t(ld16(link+kAngleY)))*3.14159265f/32768.f,sn=std::sin(a),cs=std::cos(a);
            point(camera+0x10,{at.x,at.y+120,at.z});point(camera+0x1C,{at.x-sn*600,at.y+250,at.z-cs*600});
        }
        back_bars(camera);call(kResetCamera,{camera});if(g_back.start)call(kStartCamera,{camera});
        g_back.phase=2;g_back.ticks=0;g_back.still=0;
        for(int k=0;k<3;++k)g_back.last[k]=u32_as_f32(ld32(camera+0x1C+4*k));
    } else if(g_back.phase==2) {
        float e[3];for(int k=0;k<3;++k)e[k]=u32_as_f32(ld32(camera+0x1C+4*k));
        const float dx=e[0]-g_back.last[0],dy=e[1]-g_back.last[1],dz=e[2]-g_back.last[2];
        g_back.still=dx*dx+dy*dy+dz*dz<kStill*kStill?g_back.still+1:0;
        for(int k=0;k<3;++k)g_back.last[k]=e[k];
        if((g_back.ticks>=kMinSettleTicks&&g_back.still>=kStillTicks)||g_back.ticks>=kMaxSettleTicks){
            scalar_call(kFade,kFadeInRate);g_back.phase=3;
            LOG("[scenes] back to play: the picture fades in (the camera settled after %u steps)",g_back.ticks);
            g_back.ticks=0;
        }
    } else if(g_back.phase==3&&g_back.ticks>=kFadeInTicks) {  // the picture is full: the HUD comes back
        call(g_back.hud?kShowHud:kHideHud);g_back.phase=0;
    }
}
// The chain ends without a next scene taking over (it was refused, the event was taken, a state was loaded): the
// whole restore with the chain's first snapshot.
void end_chain(){if(!g_chained)return;g_chained=false;LOG("[scenes] chain ends: control back");restore(false,true);}
class NativeDriver final:public Driver {
public:
    bool acquire() override {
        if(!g_cpu||!g_call||!g_scratch||!g_trim_installed||!preflight(g_entries[g_current]))return false;
        if(g_back.phase)back_cancel();  // a new scene during the way back through black
        if(g_chained){  // the event and the snapshot from before the chain stay; a new lease for this scene
            if(ld32(g_scratch)!=kMarker||!owns(call(kPlay)))return false;
            g_chained=false;
            std::memset(mem::ptr(g_scratch+168),0,kScratchBytes-168);st32(g_scratch+SceneIndex,uint32_t(g_current));if(!++g_lease_serial)++g_lease_serial;st32(g_scratch+LeaseID,g_lease_serial);
            st32(g_scratch+108,0);st8(g_scratch+12,0);st8(g_scratch+13,0);st32(g_scratch+160,0);
            g_active_input.store(true,std::memory_order_relaxed);
            LOG("[scenes] %s:%s started (chained: the previous scene's event and camera)",g_entries[g_current].mod.c_str(),g_entries[g_current].scene.id.c_str());
            return true;
        }
        const uint32_t play=call(kPlay),camera=call(kCamera);
        const bool handed=handover_started(play);g_handover=0;
        if(handed&&(!mem::in_mem2(camera)||!ld32(play+kPlayer))){st16(play+kControl+0xE8,ld16(play+kControl+0xE8)|kEventEnds);return false;}  // the game ends the event it started for us
        if(!handed&&(!play||!mem::in_mem2(camera)||!ld32(play+kPlayer)||ld8(play+kMode)||ld8(play+kOrderCount)))return false;
        forget_shot();scene_ended();  // a new event: no last shot or hidden actor from an earlier one
        // Native compulsory admission with no event resource/partners: no stage flags, no
        // event-list pointer replacement and no saved game event bits are involved.
        if(!handed){
            std::array<uint8_t,0xF4> previous;
            std::memcpy(previous.data(),mem::ptr(play+kControl),previous.size());
            if(!call(kOrder,{play+kControl,3,1,0,0,0,0,0xFFFFFFFFu,0xFF}))return false;
            if(!call(kCheckStart,{play+kControl})||ld8(play+kMode)!=3) {
                std::memcpy(mem::ptr(play+kControl),previous.data(),previous.size());
                return false;
            }
        }
        std::memset(mem::ptr(g_scratch+168),0,kScratchBytes-168);st32(g_scratch+SceneIndex,uint32_t(g_current));if(!++g_lease_serial)++g_lease_serial;st32(g_scratch+LeaseID,g_lease_serial);
        st32(g_scratch+108,0);st32(g_scratch,kMarker);st32(g_scratch+4,play);st32(g_scratch+8,camera);st8(g_scratch+12,0);st8(g_scratch+13,0);st32(g_scratch+160,0);
        std::memcpy(mem::ptr(g_scratch+32),mem::ptr(camera+0x10),24);
        std::memcpy(mem::ptr(g_scratch+16),mem::ptr(play+kStage),8);st8(g_scratch+24,ld8(ld32(play+kPlayer)+kRoom));
        st32(g_scratch+60,ld32(camera+0x600));st8(g_scratch+64,ld8(camera+4));
        st32(g_scratch+148,ld32(camera+0x5FC));st32(g_scratch+152,ld32(camera+0x604));st8(g_scratch+156,g_curtain.phase?uint8_t(g_curtain.hud):ld8(play+GI(0x5C22)));
        call(kStopCamera,{camera});call(kTrim,{camera,2});call(kHideHud);
        g_active_input.store(true,std::memory_order_relaxed);
        LOG("[scenes] %s:%s started (native compulsory event%s / direct camera-message fallback)",g_entries[g_current].mod.c_str(),g_entries[g_current].scene.id.c_str(),handed?", handed over from the talk in the same event check":"");
        return true;
    }
    bool enter(size_t index) override {
        const SceneStep& step=g_entries[g_current].scene.steps[index];
        LOG("[scenes] step %zu kind %u",index,unsigned(step.kind));
        if(step.kind==SceneStep::Kind::CameraPath){
            std::vector<motion::Key> keys;for(const auto& key:step.camera_keys)keys.push_back({{motion_point(key.eye),motion_point(key.target)},key.frames});
            return g_camera_path.set(std::move(keys),step.easing=="smoothstep"?motion::Easing::Smoothstep:motion::Easing::Linear);
        }else if(step.kind==SceneStep::Kind::CameraFollow){
            const uint32_t actor=resolve(step.actor);if(!actor)return false;st32(g_scratch+176,actor);st32(g_scratch+180,ld32(actor+4));
            return g_camera_follow.start((uint64_t(ld32(actor+4))<<32)|actor,motion_point(aim(actor,step.target_joint)),motion_point(step.eye_offset),motion_point(step.target_offset),step.half_life);
        }else if(step.kind==SceneStep::Kind::Animation){
            const uint32_t actor=resolve(step.actor);const auto value=identity(actor);return lease_actor(value,actor)&&mod_actor::scene_animation(g_cpu,value,ld32(g_scratch+LeaseID),step.clip,step.blend_seconds*30,step.loop);
        }else if(step.kind==SceneStep::Kind::Walk){
            const uint32_t actor=resolve(step.actor);const auto value=identity(actor);if(!lease_actor(value,actor))return false;
            auto points=step.walk_points;if(!step.quest_place.empty()){if(!g_places)return false;const auto target=g_places(g_cpu,g_entries[g_current].mod,step.quest_place);if(!target)return false;const auto from=position(actor);WorldPoint destination=*target;destination.y=from.y;const double dx=destination.x-from.x,dz=destination.z-from.z;if(!std::isfinite(dx)||!std::isfinite(dz)||dx*dx+dz*dz>10000.*10000.)return false;points={from,destination};}
            st32(g_scratch+176,actor);st32(g_scratch+180,value.process_id);return mod_actor::scene_path(g_cpu,value,ld32(g_scratch+LeaseID),points,step.speed);
        }else if(step.kind==SceneStep::Kind::Choice){
            g_text.clear();std::string why;if(!story_mail::can_say()||!text_size::append(step.text,true,g_text,why)||step.choices.size()!=2)return false;
            for(unsigned n=0;n<2;++n){g_choice_labels[n].clear();if(!story_mail::append_utf16(step.choices[n].text,false,g_choice_labels[n]))return false;}
            story_mail::say(kCarrier,&g_text);g_message_phase=0;st8(g_scratch+12,1);st8(g_scratch+13,0);return true;
        }else if(step.kind==SceneStep::Kind::Music&&step.bgm){
            // the game's own track, as its events do: BGM_START starts it, BGMSTOP fades it over its Timer frames
            const uint32_t at=g_scratch+MusicMask+uint32_t(index/32)*4;st32(at,ld32(at)|(1u<<(index%32)));
            if(step.music_action=="start"){call(kBgmStart,{step.bgm});g_game_bgm=step.bgm;}else{call(kBgmStop,{step.fade_frames});g_game_bgm=0;}
            const uint32_t zel=ld32(kZelBasic);  // JAIZelBasic: its mMainBgmNum is the track the game now plays
            LOG("[scenes] %s:%s music: game track %s %s (the game's main music now 0x%08X)",g_entries[g_current].mod.c_str(),g_entries[g_current].scene.id.c_str(),step.bgm_name.c_str(),step.music_action.c_str(),zel?ld32(zel+0x88):0u);
            return true;
        }else if(step.kind==SceneStep::Kind::Music){
            const auto found=g_music.find(g_entries[g_current].mod);if(found==g_music.end())return false;
            const uint32_t at=g_scratch+MusicMask+uint32_t(index/32)*4;st32(at,ld32(at)|(1u<<(index%32)));
            return dispatch_music(found->second,step.cue,step.music_action=="start"?MusicPhase::Start:MusicPhase::Stop,step.fade_frames,StopReason::Finished);
        }else if(step.kind==SceneStep::Kind::Demo){
            // the game's demo system plays the tracks; this scene's compulsory event stays ours
            // a demo with fade_in starts black (the curtain, if a demo before it has not closed it already)
            g_demo_fades={};g_demo_music_next=0;stop_quake();g_demo_shakes={};
            if(step.demo&&step.demo->fade_in&&g_curtain.phase!=1)curtain_close(call(kPlay),0,g_curtain.phase?g_curtain.hud:ld8(g_scratch+156)!=0,step.demo->fade_in->color.value_or(g_curtain.phase?g_curtain.color:0u));
            std::string why;
            const std::string mod=g_entries[g_current].mod;
            if(!step.demo||!demo_backend().start||!demo_backend().start(g_cpu,*step.demo,true,[mod](const std::string& id)->uint32_t{return g_resolve&&g_cpu?g_resolve(g_cpu,mod,id):0;},why)){LOG("[scenes] %s:%s demo refused: %s",g_entries[g_current].mod.c_str(),g_entries[g_current].scene.id.c_str(),why.c_str());return false;}
            return true;
        }else if(step.kind==SceneStep::Kind::Branch){
            // as the game's event lists branch on a flag or a switch: no box, the scene goes on at "on" or "off"
            bool on=false;std::string why;
            if(!g_condition||!g_condition(g_entries[g_current].mod,step.branch_flag,step.switch_name,step.switch_no,on,why))
                LOG("[scenes] %s:%s branch: %s, so off",g_entries[g_current].mod.c_str(),g_entries[g_current].scene.id.c_str(),g_condition?why.c_str():"no conditions in this session");
            if(step.choices.size()!=2)return false;
            st32(g_scratch+184,uint32_t(step.choices[on?0:1].next_step));
            LOG("[scenes] %s:%s branch %s %s: %s",g_entries[g_current].mod.c_str(),g_entries[g_current].scene.id.c_str(),step.branch_flag.empty()?"switch":"flag",
                step.branch_flag.empty()?(step.switch_name.empty()?std::to_string(step.switch_no).c_str():step.switch_name.c_str()):step.branch_flag.c_str(),on?"on":"off");
            return true;
        }else if(step.kind==SceneStep::Kind::Switch){
            // a switch of the mod stage Link is in; the actors that watch it react as in play (a gate orders its own
            // event, which the game plays once this scene has ended)
            std::string why;
            if(!g_stage_switch||!g_stage_switch(g_entries[g_current].mod,step.switch_name,step.switch_no,step.switch_on,why))
                LOG("[scenes] %s:%s switch step not done: %s",g_entries[g_current].mod.c_str(),g_entries[g_current].scene.id.c_str(),g_stage_switch?why.c_str():"no mod stages in this session");
            return true;
        }else if(step.kind==SceneStep::Kind::Particle){
            if(!g_cpu||!owns(call(kPlay))||!same_room(call(kPlay)))return false;
            WorldPoint where=step.position;
            if(step.actor=="link"){
                const uint32_t actor=resolve(step.actor);
                if((actor&3)||actor<mem::kMem2Start||uint64_t(actor)+kPos+12>mem::kMem2End||
                   !ld32(actor+4)||ld32(actor+4)==0xFFFFFFFFu||ld8(actor+kRoom)!=ld8(g_scratch+24)||
                   ld16(actor+0xE)!=0x00A8)return false;
                where=position(actor);
            }else if(!step.actor.empty()&&(!g_particle_resolve||
                    !g_particle_resolve(g_cpu,g_entries[g_current].mod,step.actor,ld8(g_scratch+24),where)))return false;
            return story_particles::burst_named(g_cpu,step.particle,
                {{where.x,where.y,where.z},int32_t(ld8(g_scratch+24))},
                {step.particle_scale,step.particle_alpha});
        }else if(step.kind==SceneStep::Kind::Move) {
            const uint32_t actor=resolve(step.actor);const auto value=identity(actor);
            if(value.token){const WorldPoint from=position(actor);const double dx=step.position.x-from.x,dy=step.position.y-from.y,dz=step.position.z-from.z;const float speed=float(std::sqrt(dx*dx+dy*dy+dz*dz)*60/std::max(1u,step.frames));if(!lease_actor(value,actor))return false;st32(g_scratch+176,actor);st32(g_scratch+180,value.process_id);return mod_actor::scene_path(g_cpu,value,ld32(g_scratch+LeaseID),{from,step.position},speed);}
            if(!actor||ld16(actor+8)!=0x175||!ld32(actor+0x8A0))return false;
            const WorldPoint from=position(actor);const float dx=step.position.x-from.x,dz=step.position.z-from.z;
            if(!step.frames||std::sqrt(dx*dx+dz*dz)/float(step.frames)>50.0f)return false;
            st32(g_scratch+108,actor);st32(g_scratch+112,ld32(actor+4));st32(g_scratch+116,ld32(actor+0x370));st32(g_scratch+120,ld32(actor+0x89C));
            std::memcpy(mem::ptr(g_scratch+124),mem::ptr(actor+0x33C),12);
            call(kSetAnm,{actor,kWalkTable,1});
        } else if(step.kind==SceneStep::Kind::Say) {
            g_text.clear();std::string why;if(!story_mail::can_say()||!text_size::append(step.text,true,g_text,why))return false;
            text_voice::apply_text(step.voice,g_text);  // its voice (text_voice.h): a tag in front, or the box's opening sound
            story_mail::say(kCarrier,&g_text);story_mail::say_opening(text_voice::opening(step.voice));g_message_phase=0;st8(g_scratch+12,1);st8(g_scratch+13,0);st32(g_scratch+160,0);
        } else if(step.kind==SceneStep::Kind::Sound) {
            const auto& ui=story_notebook::game_ui();if(!ui.sound)return false;ui.sound(g_cpu,step.sound.c_str());
        } else if(step.kind==SceneStep::Kind::Fade) scalar_call(kFade,(step.fade_in?-1.0f:1.0f)*float(g_frame_units)/float(step.frames));
        else if(step.kind==SceneStep::Kind::Face) {
            const uint32_t actor=resolve(step.actor);if(!actor)return false;const auto value=identity(actor);if(!value.token&&ld16(actor+8)!=0x175)return false;
            WorldPoint target=step.position;
            if(!step.target_actor.empty()){const uint32_t other=resolve(step.target_actor);if(!other)return false;target=position(other);}
            const WorldPoint from=position(actor);
            const uint16_t angle=uint16_t(int32_t(std::atan2(target.x-from.x,target.z-from.z)*(32768.0/3.14159265358979323846)));
            if(value.token){mod_actor::State state;if(!mod_actor::snapshot(g_cpu,value,state))return false;state.rotation.y=float(angle)*(360.f/65536.f);if(!lease_actor(value,actor)||!mod_actor::scene_rotation(g_cpu,value,ld32(g_scratch+LeaseID),state.rotation))return false;}
            else {st16(actor+0x322,angle);st16(actor+0x32A,angle);call(kSetMtx,{actor});}
        }
        return true;
    }
    StepResult update(size_t index,unsigned elapsed) override {
        const StepResult r=update_step(index,elapsed);
        // once per step: its box is up and the scene waits for the player (no deadline runs meanwhile)
        static size_t told=~size_t(0);static uint64_t told_scene=0;
        if(r==StepResult::Waiting&&(told!=index||told_scene!=g_lease_serial)){told=index;told_scene=g_lease_serial;LOG("[scenes] step %zu waits for the player's box",index);}
        return r;
    }
    StepResult update_step(size_t index,unsigned elapsed) {
        const SceneStep& step=g_entries[g_current].scene.steps[index];
        if(step.kind==SceneStep::Kind::CameraPath){motion::Camera view;if(!g_camera_path.sample(elapsed,view)||!submit_camera(view,step.fovy))return StepResult::Failed;
        }else if(step.kind==SceneStep::Kind::CameraFollow){const uint32_t actor=resolve(step.actor);if(!actor||actor!=ld32(g_scratch+176)||ld32(actor+4)!=ld32(g_scratch+180))return StepResult::Failed;motion::Camera view;if(!g_camera_follow.update((uint64_t(ld32(actor+4))<<32)|actor,motion_point(aim(actor,step.target_joint)),1./60,view)||!submit_camera(view,step.fovy))return StepResult::Failed;
        }else if(step.kind==SceneStep::Kind::Demo){
            // its fades on the demo's own frames: fade_in opens the curtain after its hold, fade_out closes it
            if(const uint32_t frame=demo_backend().frame?demo_backend().frame():kNoDemoFrame;frame!=kNoDemoFrame&&step.demo){
                const auto& d=*step.demo;
                if(d.fade_in&&!g_demo_fades.in&&frame>=d.fade_in->hold&&(g_curtain.phase!=1||curtain_ready())){g_demo_fades.in=true;curtain_open(d.fade_in->frames,d.fade_in->color);}
                if(d.fade_out&&!g_demo_fades.out&&frame>=d.fade_out->frame){g_demo_fades.out=true;curtain_close(call(kPlay),d.fade_out->frames,ld8(g_scratch+156)!=0,d.fade_out->color);}
                // its music cues, through the package's music hook (as music steps; restored at the scene's end)
                for(;g_demo_music_next<d.music.size()&&frame>=d.music[g_demo_music_next].frame;++g_demo_music_next){
                    const auto& m=d.music[g_demo_music_next];const auto found=g_music.find(g_entries[g_current].mod);if(found==g_music.end())break;
                    const uint32_t at=g_scratch+MusicMask+uint32_t(index/32)*4;st32(at,ld32(at)|(1u<<(index%32)));
                    g_demo_music_started.insert(m.cue);  // restored once, as a music step's cue (started or stopped)
                    if(!dispatch_music(found->second,m.cue,m.start?MusicPhase::Start:MusicPhase::Stop,m.fade_frames,StopReason::Finished))LOG("[scenes] demo music %s %s: the music hook refused it",m.start?"start":"stop",m.cue.c_str());
                    else LOG("[scenes] demo music %s %s at demo frame %u",m.start?"start":"stop",m.cue.c_str(),frame);
                }
                if(g_demo_shakes.quaking&&frame>=g_demo_shakes.until)stop_quake();
                for(;g_demo_shakes.next<d.shakes.size()&&frame>=d.shakes[g_demo_shakes.next].frame;++g_demo_shakes.next)shake(d.shakes[g_demo_shakes.next]);
                if(!d.shakes.empty())shake_view();
            }
            std::string why;const int poll=demo_backend().poll?demo_backend().poll(g_cpu,why):0;
            if(poll!=1)stop_quake();
            if(poll==2)return StepResult::Complete;
            if(poll==3){LOG("[scenes] demo failed: %s",why.c_str());return StepResult::Failed;}
            if(poll==0)return StepResult::Failed;
            if(poll==4)return StepResult::Waiting;  // a demo message waits for the press (the demo stands still too)
            return StepResult::Running;
        }else if(step.kind==SceneStep::Kind::Choice){
            if(!g_message_phase){const uint32_t manager=ld32(kMessageManager);if(!manager)return StepResult::Failed;const uint32_t status=call(kMessageStatus,{manager});if(status!=0&&status!=15)return StepResult::Running;story_mail::choice_carrier(kCarrier);if(!story_scene_choice::begin(g_cpu,g_choice_labels,step.default_choice)){story_mail::choice_carrier(0);return StepResult::Failed;}g_message_phase=1;return StepResult::Running;}
            unsigned selected=0;const auto result=story_scene_choice::poll(g_cpu,selected);if(result==story_scene_choice::Result::Failed){story_mail::choice_carrier(0);return StepResult::Failed;}
            if(result==story_scene_choice::Result::Complete){story_mail::choice_carrier(0);if(selected>=step.choices.size())return StepResult::Failed;st32(g_scratch+184,uint32_t(step.choices[selected].next_step));story_mail::unsay();st8(g_scratch+12,0);return StepResult::Complete;}return StepResult::Waiting;  // the choice is open
        }else if(step.kind==SceneStep::Kind::Walk||(step.kind==SceneStep::Kind::Move&&identity(resolve(step.actor)).token)){
            const uint32_t actor=resolve(step.actor);const auto value=identity(actor);if(!value.token||actor!=ld32(g_scratch+176)||value.process_id!=ld32(g_scratch+180))return StepResult::Failed;mod_actor::MotionState state;if(!mod_actor::get_motion(g_cpu,value,state))return StepResult::Failed;return state.finished?StepResult::Complete:StepResult::Running;
        }else if(step.kind==SceneStep::Kind::Move) {
            const uint32_t actor=resolve(step.actor);
            if(!actor||actor!=ld32(g_scratch+108)||ld32(actor+4)!=ld32(g_scratch+112))return StepResult::Failed;
            const WorldPoint from=position(actor);const float dx=step.position.x-from.x,dz=step.position.z-from.z;
            const float remaining=std::sqrt(dx*dx+dz*dz);
            if(remaining<=1.0f&&std::fabs(step.position.y-from.y)<=30.0f){finish_move();return StepResult::Complete;}
            const unsigned frames_left=step.frames>elapsed?step.frames-elapsed+1:1;
            const float speed=std::min(50.0f,remaining/float(frames_left));
            const uint16_t angle=uint16_t(int32_t(std::atan2(dx,dz)*(32768.0/3.14159265358979323846)));
            st16(actor+0x322,angle);st16(actor+0x32A,angle);st32(actor+0x370,f32_as_u32(speed));
            std::memcpy(mem::ptr(actor+0x300),mem::ptr(actor+kPos),12);
            call(kPosMove,{actor,actor+0x654});call(kGround,{actor+0x450,call(kPlay)+0x12A0});
            const WorldPoint to=position(actor);const WorldPoint delta{to.x-from.x,to.y-from.y,to.z-from.z};
            for(uint32_t off:{0x37Cu,0x390u}){WorldPoint p{u32_as_f32(ld32(actor+off)),u32_as_f32(ld32(actor+off+4)),u32_as_f32(ld32(actor+off+8))};point(actor+off,{p.x+delta.x,p.y+delta.y,p.z+delta.z});}
            resident_visual(actor);
            const float rx=step.position.x-to.x,rz=step.position.z-to.z;
            if(rx*rx+rz*rz<=1.0f&&std::fabs(step.position.y-to.y)<=30.0f){finish_move();return StepResult::Complete;}
            return StepResult::Running;
        } else if(step.kind==SceneStep::Kind::Camera) {
            WorldPoint eye=step.eye,target=step.target;
            if(step.pan){const float t=float(elapsed)/float(step.frames);eye=mix(eye,step.eye_to,t);target=mix(target,step.target_to,t);}
            if(!step.target_actor.empty()){uint32_t actor=resolve(step.target_actor);if(!actor)return StepResult::Failed;target=aim(actor,step.target_joint);
                if(step.target_ease>0){
                    // the game's cLib_addCalc: each game step (2 timeline frames) the target moves this fraction of the way
                    // to the actor, from where the scene's camera last looked (or the actor, at the scene's first shot)
                    if(elapsed==0||elapsed<g_ease.elapsed||!g_ease.valid){g_ease.at=g_ease.valid?g_ease.at:target;g_ease.elapsed=elapsed;g_ease.valid=true;}
                    const double steps=double(elapsed-g_ease.elapsed)/2.0,keep=std::pow(1.0-double(step.target_ease),steps);
                    g_ease.at={float(target.x+(g_ease.at.x-target.x)*keep),float(target.y+(g_ease.at.y-target.y)*keep),float(target.z+(g_ease.at.z-target.z)*keep)};
                    g_ease.elapsed=elapsed;target=g_ease.at;
                }
            }
            if(step.target_actor.empty()||step.target_ease<=0)g_ease={target,elapsed,true};  // where the camera looks now: an eased shot starts there
            forget_shot();point(g_scratch+80,target);point(g_scratch+92,eye);set_camera(step.fovy);
        } else if(step.kind==SceneStep::Kind::Say) {
            const uint32_t manager=ld32(kMessageManager);if(!manager)return StepResult::Failed;
            if(g_message_phase==0){if(call(kMessage,{manager,kCarrier,0})!=0xFFFFFFFFu)g_message_phase=1;return StepResult::Running;}
            const uint32_t status=call(kMessageStatus,{manager});
            if(g_message_phase==1&&status==14){call(kSetMessageStatus,{manager,16});g_message_phase=2;}
            else if(g_message_phase==2&&(status==18)){call(kSetMessageStatus,{manager,19});story_mail::unsay();st8(g_scratch+12,0);return StepResult::Complete;}
            return g_message_phase==2?StepResult::Waiting:StepResult::Running;  // shown: the player reads it
        }
        return elapsed>=std::max(1u,step.frames)?StepResult::Complete:StepResult::Running;
    }
    size_t successor(size_t index) override {const auto& step=g_entries[g_current].scene.steps[index];if(step.kind==SceneStep::Kind::Choice||step.kind==SceneStep::Kind::Branch)return ld32(g_scratch+184);return step.successors.empty()?index+1:step.successors.front();}
    bool finish() override {
        g_restore_reason=StopReason::Finished;if(!restore_music())return false;
        const auto& end=g_entries[g_current].scene.steps[g_player.step()];
        const size_t queued=g_queue.size();
        const bool ok=end.then.empty()||(g_actions&&g_actions(g_entries[g_current].mod,end.then));
        g_chain_wanted=ok&&g_queue.size()>queued;  // its actions queued the next scene
        return ok;
    }
    void release(StopReason reason) override {g_restore_reason=reason;restore(reason==StopReason::StateLoaded,reason!=StopReason::Finished);LOG("[scenes] ended (%u)",unsigned(reason));if(reason==StopReason::Failed)rearm_failed(g_current);}
} g_driver;
}
void set_game_calls(uint32_t (*fn)(Cpu*,uint32_t,std::initializer_list<uint32_t>)){g_call=fn;}
void register_demo_backend(const DemoBackend& backend){demo_backend()=backend;}
uint32_t demo_arena_bytes(){return demo_backend().configure?demo_backend().arena_bytes:0;}
void configure_demo(uint32_t arena,uint32_t (*call)(Cpu*,uint32_t,std::initializer_list<uint32_t>),void (*original)(Cpu*,uint32_t)){if(demo_backend().configure)demo_backend().configure(arena,call,original);}
void demo_tick(Cpu* c){if(demo_backend().configured&&demo_backend().configured())demo_backend().tick(c);}
bool has_demo_steps(){return std::any_of(g_entries.begin(),g_entries.end(),[](const Entry& e){return std::any_of(e.scene.steps.begin(),e.scene.steps.end(),[](const SceneStep& s){return s.kind==SceneStep::Kind::Demo;});});}
bool any_demo_step(const std::function<bool(const demo_scene::Demo&)>& test){for(const auto& e:g_entries)for(const auto& st:e.scene.steps)if(st.kind==SceneStep::Kind::Demo&&st.demo&&test(*st.demo))return true;return false;}
void set_scratch_memory(uint32_t guest){g_scratch=guest;}
bool scratch_memory(){return g_scratch!=0;}
void enable_editor_previews(){if(!g_cpu&&!g_player.active()&&!g_native_player.active())g_editor_previews=true;}
bool editor_previews(){return g_editor_previews;}
void set_callbacks(Resolve resolve_fn,Actions actions_fn){g_resolve=std::move(resolve_fn);g_actions=std::move(actions_fn);}
void set_place_resolver(ResolvePlace resolver){g_places=std::move(resolver);}
void set_particle_resolver(ResolveParticle resolver){g_particle_resolve=std::move(resolver);}
bool register_music_hook(const std::string& owner,MusicHook hook){if(g_native_restore_reserved.load(std::memory_order_acquire)||owner.empty()||!hook||g_player.active()||g_native_player.active()||g_cleanup_pending||g_music.count(owner))return false;g_music.emplace(owner,std::move(hook));return true;}
bool validate(const std::vector<ManifestScene>& scenes,std::string& why) {
    for(const auto& scene:scenes){
        if(scene.steps.empty()||scene.steps.size()>kMaxSceneSteps||scene.steps.back().kind!=SceneStep::Kind::End)return why="scene "+scene.id+": invalid step list",false;
        std::vector<Timing> timing;const bool graph=std::any_of(scene.steps.begin(),scene.steps.end(),[](const auto& step){return !step.successors.empty();});
        for(size_t i=0;i<scene.steps.size();++i){const auto& step=scene.steps[i];
            if(unsigned(step.kind)>unsigned(SceneStep::Kind::Branch))return why="unsupported scene step",false;
            if(step.kind==SceneStep::Kind::Demo&&!step.demo)return why="scene "+scene.id+": demo step without tracks",false;
            if(step.kind!=SceneStep::Kind::Choice&&step.kind!=SceneStep::Kind::Branch&&step.successors.size()>1)return why="only choices and branches have two successors",false;
            if(!graph&&step.kind==SceneStep::Kind::End&&i+1!=scene.steps.size())return why="scene "+scene.id+": end must be last",false;
            const bool placed=step.kind==SceneStep::Kind::Move||step.kind==SceneStep::Kind::Face||step.kind==SceneStep::Kind::Animation||step.kind==SceneStep::Kind::Walk;
            if(placed&&(step.actor.empty()||step.actor=="link"))return why="scene "+scene.id+": move/face requires a placed resident or mod actor",false;
            const bool timed=step.kind==SceneStep::Kind::Camera||step.kind==SceneStep::Kind::Say||step.kind==SceneStep::Kind::Move||step.kind==SceneStep::Kind::Wait||step.kind==SceneStep::Kind::Fade||step.kind==SceneStep::Kind::CameraPath||step.kind==SceneStep::Kind::CameraFollow||step.kind==SceneStep::Kind::Walk||step.kind==SceneStep::Kind::Choice;
            if(timed&&!step.frames)return why="scene "+scene.id+": timed step requires a duration",false;
            if(step.kind==SceneStep::Kind::CameraPath){std::vector<motion::Key> keys;
                for(const auto& key:step.camera_keys){const auto eye=motion_point(key.eye),target=motion_point(key.target);if(!distinct(eye,target))return why="scene camera eye and target coincide",false;keys.push_back({{eye,target},key.frames});}
                motion::Path path;if(!path.set(keys,step.easing=="smoothstep"?motion::Easing::Smoothstep:motion::Easing::Linear)||path.duration()!=step.frames||(step.easing!="linear"&&step.easing!="smoothstep"))return why="invalid scene camera path",false;
                for(size_t n=1;n<keys.size();++n){const auto& a=keys[n-1].camera;const auto& b=keys[n].camera;const motion::Point d{a.eye.x-a.target.x,a.eye.y-a.target.y,a.eye.z-a.target.z},v{b.eye.x-b.target.x-d.x,b.eye.y-b.target.y-d.y,b.eye.z-b.target.z-d.z};const double square=v.x*v.x+v.y*v.y+v.z*v.z;const double t=square>0?std::clamp(-(d.x*v.x+d.y*v.y+d.z*v.z)/square,0.,1.):0.;if(!distinct({d.x+v.x*t,d.y+v.y*t,d.z+v.z*t},{}))return why="scene camera path crosses its target",false;}
            }else if(step.kind==SceneStep::Kind::CameraFollow){if(step.actor.empty()||!motion::valid(motion_point(step.eye_offset))||!motion::valid(motion_point(step.target_offset))||!distinct(motion_point(step.eye_offset),motion_point(step.target_offset))||!std::isfinite(step.half_life)||step.half_life<0||step.half_life>10)return why="invalid scene follow camera",false;
            }else if(step.kind==SceneStep::Kind::Choice){
                if(step.choices.size()!=2||step.default_choice>1||step.successors.size()!=2||step.choices[0].next_step==step.choices[1].next_step)return why="scene choice requires two forward branches",false;
                for(const auto& option:step.choices){std::u16string text;if(!story_mail::append_utf16(option.text,false,text)||text.empty()||text.size()>32||std::find(step.successors.begin(),step.successors.end(),option.next_step)==step.successors.end())return why="invalid scene choice label or branch",false;}
            }else if(step.kind==SceneStep::Kind::Animation){if(step.clip.empty()||!std::isfinite(step.blend_seconds)||step.blend_seconds<0||step.blend_seconds>10)return why="invalid scene animation",false;
            }else if(step.kind==SceneStep::Kind::Walk){if(!std::isfinite(step.speed)||step.speed<=0||step.speed>1500||step.loop||(!step.quest_place.empty()&&!step.walk_points.empty())||(step.quest_place.empty()&&(step.walk_points.size()<2||step.walk_points.size()>16)))return why="invalid scene walk",false;for(const auto& p:step.walk_points)if(!motion::valid(motion_point(p)))return why="invalid scene walk point",false;
            }else if(step.kind==SceneStep::Kind::Music){if((step.cue.empty()&&!step.bgm)||(step.music_action!="start"&&step.music_action!="stop")||step.fade_frames>600)return why="invalid scene music hook",false;}
            else if(step.kind==SceneStep::Kind::Particle){
                if((step.particle!="auction-sparkle"&&step.particle!="beacon-sparkle")||(step.actor.empty()!=step.particle_has_position)||
                   (step.particle_has_position&&!motion::valid(motion_point(step.position)))||
                   !std::isfinite(step.particle_scale)||step.particle_scale<0.1f||step.particle_scale>4||step.particle_alpha>255)
                    return why="invalid curated scene particle",false;
            }
            timing.push_back({step.kind==SceneStep::Kind::End?0:std::max(1u,step.frames),step.kind==SceneStep::Kind::End,step.successors});
        }
        if(!valid_graph(timing))return why="scene "+scene.id+": invalid branch graph or five minute limit",false;
    }return true;
}
bool declare(const std::string& mod,const std::vector<ManifestScene>& scenes,std::string& why) {
    if(g_native_restore_reserved.load(std::memory_order_acquire)||g_player.active()||g_native_player.active()||g_cleanup_pending||g_cpu)return why="scene declarations are immutable during execution",false;
    if(!validate(scenes,why))return false;
    for(const auto& scene:scenes)
        for(const auto& old:g_entries)if(old.mod==mod&&old.scene.id==scene.id)return why="scene "+scene.id+": already registered",false;
    for(const auto& scene:scenes)g_entries.push_back({mod,scene});
    return true;
}
bool declared_scene(const std::string& mod,const std::string& id,ManifestScene& out){out={};for(const auto&e:g_entries)if(e.mod==mod&&e.scene.id==id){out=e.scene;return true;}return false;}
std::vector<NativeSceneId> native_scene_ids(){std::vector<NativeSceneId> out;for(const auto&e:g_entries)if(e.scene.native)out.emplace_back(e.mod,e.scene.id);return out;}
size_t checkpoint(){return g_entries.size();}
bool rollback(size_t count) noexcept{if(g_native_restore_reserved.load(std::memory_order_acquire)||g_cpu||g_player.active()||g_native_player.active()||g_cleanup_pending||count>g_entries.size())return false;g_entries.resize(count);return true;}
bool request(const std::string& mod,const std::string& id){
    if(g_native_restore_reserved.load(std::memory_order_acquire))return false;
    for(size_t i=0;i<g_entries.size();++i)if(g_entries[i].mod==mod&&g_entries[i].scene.id==id){
        const std::optional<size_t> active=(g_player.active()||g_native_player.active()||g_cleanup_pending||g_starting)?std::optional<size_t>(g_current):std::nullopt;
        if(!g_queue.push(i,active))return false;g_pending.insert(i);return true;
    }return false;
}
void set_stage_switch_hook(StageSwitchHook hook){g_stage_switch=std::move(hook);}
void set_condition_hook(ConditionHook hook){g_condition=std::move(hook);}
bool playing(const std::string& mod,const std::string& id){
    const bool running=g_player.active()||g_native_player.active()||g_cleanup_pending||g_starting;
    for(size_t i=0;i<g_entries.size();++i){
        if(g_entries[i].mod!=mod||(!id.empty()&&g_entries[i].scene.id!=id))continue;
        if(g_pending.count(i)||(running&&g_current==i))return true;
    }
    return false;
}
void trigger(const std::string& kind,const std::string& mod,const std::string& id,unsigned step){
    for(const auto& e:g_entries){const auto& s=e.scene;
        if(e.mod!=mod||s.trigger!=kind)continue;
        if((kind=="talk"&&s.actor==id)||(kind=="salvage"&&s.chart==id)||(kind=="quest_step"&&s.quest==id&&s.quest_step==step))request(e.mod,s.id);
    }
}
void install(void (*original_fn)(Cpu*,uint32_t),const std::function<std::string(uint32_t)>& replaced_by,const std::function<void(uint32_t,void(*)(Cpu*))>& replace) {
    if((g_entries.empty()&&!g_editor_previews)||!original_fn||!g_scratch)return;
    g_original=original_fn;
    if((has_demo_steps()||g_editor_previews)&&demo_backend().configured&&demo_backend().configured())demo_backend().install(replaced_by,replace);
    const bool needs_choice=g_editor_previews||std::any_of(g_entries.begin(),g_entries.end(),[](const Entry& entry){return std::any_of(entry.scene.steps.begin(),entry.scene.steps.end(),[](const SceneStep& step){return step.kind==SceneStep::Kind::Choice;});});
    if(needs_choice&&!g_choice_installed){story_scene_choice::configure(original_fn,g_call,g_scratch+ChoiceScratch,scene_lease);g_choice_installed=story_scene_choice::install(replaced_by,replace);}
    fade_hold::before_calc=curtain_frame;
    if(g_trim_installed)return;
    const auto other=replaced_by(kCalcTrim);
    if(!other.empty()){LOG("[scenes] %s owns camera trim; scenes disabled this session",other.c_str());return;}
    g_original=original_fn;
    replace(kCalcTrim,[](Cpu* c) {
        const uint32_t camera=c->r[3];
        if((g_player.active()||g_cleanup_pending)&&g_scratch&&ld32(g_scratch)==kMarker&&camera==ld32(g_scratch+8)&&owns(ld32(g_scratch+4))) {
            // HD's normal trim intentionally shrinks during native events. For this lease,
            // use the game's own cinema-scope height and native camera scissor/projection.
            const float old=u32_as_f32(ld32(camera+0x5FC)),target=u32_as_f32(ld32(camera+0x73C+0x6C));
            if(std::isfinite(target)&&target>=0&&target<=180)st32(camera+0x5FC,f32_as_u32(old+(target-old)*0.25f));
            // the frame after the game removed a finished demo and before its release: the demo's last shot, not the
            // play camera the demo had started (that one frame showed between a demo and the next scene)
            if(demo_backend().hold)demo_backend().hold(camera);
            return;
        }
        if(g_back.phase==1&&camera==g_back.camera) {  // fading out on the last shot: the cinema bars stay as they were
            const float old=u32_as_f32(ld32(camera+0x5FC)),target=u32_as_f32(ld32(camera+0x73C+0x6C));
            if(std::isfinite(target)&&target>=0&&target<=180)st32(camera+0x5FC,f32_as_u32(old+(target-old)*0.25f));
            return;
        }
        g_original(c,kCalcTrim);
    });
    g_trim_installed=true;
}
void tick(Cpu* cpu,bool skip,unsigned frames){
    if(!cpu||g_cpu||!g_call||!g_scratch||g_entries.empty()||g_native_restore_reserved.load(std::memory_order_acquire))return;
    if(g_editor_skip.exchange(false,std::memory_order_acq_rel))skip=true;  // the world editor's Skip
    if(g_reserved_load.exchange(false,std::memory_order_acq_rel))state_loaded();
    if(g_reserved_abort.exchange(false,std::memory_order_acq_rel))abort();
    g_cpu=cpu;g_frame_units=std::min(2u,std::max(1u,frames));
    if(g_native_player.active()){
        const uint32_t buttons=input::read().buttons;const bool skip_edge=(buttons&input::kPlus)&&!(g_buttons&input::kPlus);g_buttons=buttons;
        if(!(buttons&input::kPlus))g_swallow_plus.store(false,std::memory_order_relaxed);
        if(g_abort_pending){g_abort_pending=false;g_native_player.request_stop(StopReason::Aborted);}
        if(g_loaded){g_queue.clear();g_pending.clear();}
        if(skip||skip_edge){if(skip_edge)g_swallow_plus.store(true,std::memory_order_relaxed);g_native_player.request_stop(StopReason::Skipped);}
        const auto result=g_native_player.tick(cpu,g_generation);
        if(g_native_player.consume_load_reconciliation(g_generation))g_loaded=false;
        const auto reason=g_native_player.stop_reason();
        if(reason&&(*reason==StopReason::StateLoaded||*reason==StopReason::Interrupted)){g_queue.clear();g_pending.clear();}
        g_active_input.store(g_native_player.active(),std::memory_order_relaxed);
        if(result!=story_native_scene_playback::TickResult::Active){LOG("[scenes] native alternative ended (%u)",unsigned(result));if(reason&&*reason==StopReason::Failed)rearm_failed(g_current);}
        g_cpu=nullptr;return;
    }
    if(g_abort_pending){g_abort_pending=false;g_restore_reason=StopReason::Aborted;if(g_player.active())g_player.stop(StopReason::Aborted);else restore(false,true);g_cpu=nullptr;return;}
    if(g_loaded){if(g_player.active())g_player.tick(g_generation);else restore(true);g_loaded=false;g_queue.clear();g_pending.clear();if(g_cleanup_pending){g_cpu=nullptr;return;}}
    else if(g_cleanup_pending){restore(g_cleanup_loaded);g_cpu=nullptr;return;}
    const uint32_t play=call(kPlay);if(!play){g_cpu=nullptr;return;}
    curtain_step(play);
    const uint32_t buttons=input::read().buttons;
    const bool skip_edge=(buttons&input::kPlus)&&!(g_buttons&input::kPlus);
    g_buttons=buttons;
    if(!(buttons&input::kPlus))g_swallow_plus.store(false,std::memory_order_relaxed);
    if(g_player.active()){
        // A room change within the stage (a demo or a step that takes Link through a door or over a room's edge) goes
        // on; another stage, a lost event or another camera breaks the scene off.
        const bool interrupted=!owns(play)||!same_stage(play)||call(kCamera)!=ld32(g_scratch+8);
        // Requests belong to this uninterrupted native event/room generation.
        // A reload may retain the same textual room key, so discard immediately
        // rather than allowing a stale later owner to start in the new generation.
        if(interrupted){
            const uint32_t link=ld32(play+kPlayer);
            LOG("[scenes] interrupted: owns %d (play %d mode %u control d8 %04X c4 %08X c8 %08X) room %d (link room %d/%d) camera %d",int(owns(play)),int(play==ld32(g_scratch+4)),ld8(play+kMode),ld16(play+kControl+0xD8),ld32(play+kControl+0xC4),ld32(play+kControl+0xC8),
                int(same_room(play)),link?int(int8_t(ld8(link+kRoom))):-1,int(int8_t(ld8(g_scratch+24))),int(call(kCamera)==ld32(g_scratch+8)));
            g_queue.clear();g_pending.clear();
        }
        if(skip_edge)g_swallow_plus.store(true,std::memory_order_relaxed);
        for(unsigned i=0;i<g_frame_units&&g_player.active();++i)g_player.tick(g_generation,interrupted,skip||skip_edge);
        g_cpu=nullptr;return;
    }
    back_step();
    const uint32_t link=ld32(play+kPlayer);
    if(link){
        const std::string stage(reinterpret_cast<const char*>(mem::ptr(play+kStage)),strnlen(reinterpret_cast<const char*>(mem::ptr(play+kStage)),8));
        const unsigned room=ld8(link+kRoom);const std::string room_key=stage+":"+std::to_string(room);
        if(room_key!=g_room){
            clear_native_deferral();
            g_room=room_key;g_fired.clear();g_rearms.clear();
            g_queue.discard([&](size_t i){const auto& s=g_entries[i].scene;const bool remove=(s.trigger=="room"||s.trigger=="area")&&(s.stage!=stage||s.room!=room);if(remove)g_pending.erase(i);return remove;});
        }
        if(g_suppress_loaded_room) {
            for(size_t i=0;i<g_entries.size();++i){const auto& s=g_entries[i].scene;if((s.trigger=="room"||s.trigger=="area")&&s.stage==stage&&s.room==room)g_fired.insert(i);}
            g_suppress_loaded_room=false;
        }
        for(size_t i=0;i<g_entries.size();++i){const auto& s=g_entries[i].scene;
            // an area scene with "again" plays again once Link has left its area (not while it is queued or playing)
            if(s.again&&s.trigger=="area"&&g_fired.count(i)&&!g_pending.count(i)&&s.stage==stage&&s.room==room){const WorldPoint p=position(link);
                const float dx=p.x-s.position.x,dy=p.y-s.position.y,dz=p.z-s.position.z;if(area_rearmed(dx*dx+dy*dy+dz*dz,s.radius))g_fired.erase(i);}
            if(g_fired.count(i)||s.stage!=stage||s.room!=room)continue;
            bool match=s.trigger=="room";
            if(s.trigger=="area"){const WorldPoint p=position(link);const float dx=p.x-s.position.x,dy=p.y-s.position.y,dz=p.z-s.position.z;match=dx*dx+dy*dy+dz*dz<=s.radius*s.radius;}
            if(match){const bool queued=g_pending.count(i)!=0;if(queued||request(g_entries[i].mod,s.id))g_fired.insert(i);}
        }
    }
    if(!g_queue.size())clear_native_deferral();
    if(g_native_deferred&&(skip||skip_edge)&&g_queue.front()==g_native_deferred){
        if(skip_edge)g_swallow_plus.store(true,std::memory_order_relaxed);
        g_pending.erase(*g_queue.pop());clear_native_deferral();g_cpu=nullptr;return;
    }
    const bool chained=g_chained&&ld32(g_scratch)==kMarker&&owns(play);
    if(g_chained&&(!chained||!g_queue.size()))end_chain();
    const bool handed=handover_started(play);
    if(g_handover&&!handed)g_handover=0;  // the check did not start it (another order went first): the scene waits as before
    if(handed&&!g_queue.size()){st16(play+kControl+0xE8,ld16(play+kControl+0xE8)|kEventEnds);g_handover=0;}  // its scene went meanwhile (aborted): the game ends the event
    else if(g_queue.size()&&!chained&&!handed&&!g_handover&&ld8(play+kMode)==kTalkMode&&(ld16(play+kControl+0xE8)&kEventEnds)&&!ld8(play+kOrderCount)&&!g_native_deferred&&
        story_native_scene_coverage::inspect(g_entries[*g_queue.front()].scene).selection!=story_native_scene_coverage::Selection::NativeAlternative&&preflight(g_entries[*g_queue.front()])&&
        call(kOrder,{play+kControl,3,1,0,0,0,0,0xFFFFFFFFu,0xFF})){
        g_handover=play;
        LOG("[scenes] %s:%s ordered as the talk ends: the game starts it in the same event check",g_entries[*g_queue.front()].mod.c_str(),g_entries[*g_queue.front()].scene.id.c_str());
    }
    if(g_queue.size()&&(chained||handed||(!ld8(play+kMode)&&!ld8(play+kOrderCount)))){
        g_current=*g_queue.front();
        if(g_native_deferred&&*g_native_deferred!=g_current)clear_native_deferral();
        g_starting=true;
        struct Starting{~Starting(){g_starting=false;}}starting;
        // a chained scene plays on the event its predecessor holds (the native route would order its own)
        auto native=chained?story_native_scene_playback::StartResult::WholeFallback:g_native_player.start(cpu,g_entries[g_current].mod,g_entries[g_current].scene,g_generation,
            [](const std::string&mod,const std::vector<StoryAction>&rewards){return rewards.empty()||(g_actions&&g_actions(mod,rewards));});
        if(native==story_native_scene_playback::StartResult::Deferred){
            if(g_abort_pending||g_loaded){clear_native_deferral();g_abort_pending=false;g_cpu=nullptr;return;}
            if(skip||skip_edge){if(skip_edge)g_swallow_plus.store(true,std::memory_order_relaxed);g_queue.pop();g_pending.erase(g_current);clear_native_deferral();g_cpu=nullptr;return;}
            g_native_deferred=g_current;
            if(++g_native_deferred_attempts<story_native_scene_playback::kNativeDeferredAttempts){g_cpu=nullptr;return;}
            LOG("[scenes] %s:%s native pre-entry deferred %u attempts; whole fallback",g_entries[g_current].mod.c_str(),g_entries[g_current].scene.id.c_str(),g_native_deferred_attempts);
            native=story_native_scene_playback::StartResult::WholeFallback;
        }
        // Deferred attempts keep the actual FIFO front and duplicate guard.
        // Only a definitive decision consumes it; denied ownership never replays.
        g_queue.pop();g_pending.erase(g_current);clear_native_deferral();
        if(native!=story_native_scene_playback::StartResult::WholeFallback){
            if(g_abort_pending){g_abort_pending=false;g_native_player.request_stop(StopReason::Aborted);}
            if(skip||skip_edge){if(skip_edge)g_swallow_plus.store(true,std::memory_order_relaxed);g_native_player.request_stop(StopReason::Skipped);}
            g_active_input.store(true,std::memory_order_relaxed);g_cpu=nullptr;return;
        }
        if(g_abort_pending){g_abort_pending=false;g_cpu=nullptr;return;}
        std::vector<Timing> timing;
        for(const auto& s:g_entries[g_current].scene.steps)timing.push_back({s.kind==SceneStep::Kind::End?0:std::max(1u,s.frames),s.kind==SceneStep::Kind::End,s.successors});
        g_player.start(std::move(timing),g_driver,g_generation,false);
        if(g_chained)end_chain();  // the chained scene did not take over (its preflight refused it): control back
        if(g_abort_pending){g_abort_pending=false;g_player.stop(StopReason::Aborted);}
    }g_cpu=nullptr;
}
void mute(input::PadState& pad) {
    if(g_active_input.load(std::memory_order_relaxed)){pad.buttons&=~input::kPlus;if(!story_scene_choice::active())pad.lx=pad.ly=pad.rx=pad.ry=0;}
    else if(g_swallow_plus.load(std::memory_order_relaxed))pad.buttons&=~input::kPlus;
}
void state_loaded(){g_back.phase=0;g_handover=0;forget_shot();scene_ended();g_curtain.phase=0;if(g_native_restore_reserved.load(std::memory_order_acquire)){g_reserved_load.store(true,std::memory_order_release);return;}clear_native_deferral();g_native_player.state_loaded(g_generation+1);g_abort_pending=false;story_scene_choice::state_loaded();g_camera_follow.reset();g_restore_reason=StopReason::StateLoaded;++g_generation;g_loaded=true;g_suppress_loaded_room=true;g_queue.clear();g_pending.clear();g_fired.clear();g_room.clear();}
void abort(){if(g_native_restore_reserved.load(std::memory_order_acquire)){g_reserved_abort.store(true,std::memory_order_release);return;}clear_native_deferral();g_queue.clear();g_pending.clear();if(g_starting){g_abort_pending=true;return;}if(g_native_player.active()){g_native_player.request_stop(StopReason::Aborted);return;}if(g_cpu)g_player.stop();else g_abort_pending=true;}
bool active(){return g_native_player.active()||g_player.active()||g_cleanup_pending;}
bool native_owner(const story_native_scene_playback::Activation&a)noexcept{return g_native_player.owns(a);}
bool fallback_active()noexcept{return g_player.active()||g_cleanup_pending;}
class NativeCheckpointIssuer {
public:
 static std::optional<story_native_scene_checkpoint::Checkpoint>capture(
  const story_native_scene_playback::Activation&a,const std::shared_ptr<story_native_scene_playback::RunOwnerCell>&cell)noexcept{try{
  auto&p=g_native_player;
  if(g_native_restore_reserved.load(std::memory_order_acquire)||g_cpu||g_starting||g_loaded||g_cleanup_pending||g_player.active()||!cell||g_current>=g_entries.size()||
     p.busy_||p.blocked_||p.reason_||p.load_generation_||!p.run_||p.run_->owner_!=cell||p.run_->activation_.get()!=&a||p.generation_!=g_generation)return {};
  auto life=cell->checkpoint_life(a,p.generation_);if(!life)return {};
  const auto&entry=g_entries[g_current];
  story_native_scene_checkpoint::Checkpoint checkpoint(p.run_->activation_,cell,std::move(life),entry.mod,entry.scene,g_current,p.generation_);
  if(!checkpoint.definition_current())return {};return checkpoint;
 }catch(...){return {};}}
 static std::optional<story_native_scene_checkpoint::PreparedRetire>prepare_retire(
  story_native_scene_checkpoint::CurrentRunRevocation&&revoked)noexcept{
  if(revoked.thread_!=std::this_thread::get_id()||revoked.consumed_)return {};
  revoked.consumed_=true;
  if(!revoked.context_||!revoked.life_||!revoked.current_owner_||!revoked.load_epoch_)return {};
  if(g_native_restore_reserved.exchange(true,std::memory_order_acq_rel))return {};
  bool transferred=false;struct Release{bool&transferred;~Release(){if(!transferred)g_native_restore_reserved.store(false,std::memory_order_release);}}release{transferred};
  try{
   auto&player=g_native_player;
   if(g_cpu||g_starting||!g_loaded||g_player.active()||g_cleanup_pending||player.busy_)return {};
   if(player.active()&&(!player.run_||!player.run_->owner_||player.run_->owner_!=revoked.current_cell_))return {};
   if(revoked.current_cell_&&(!player.run_||player.run_->owner_!=revoked.current_cell_))return {};
   auto empty=std::make_unique<story_native_scene_playback::Player>();
   story_native_scene_checkpoint::PreparedRetire prepared(player,std::move(empty),g_active_input,g_native_restore_reserved);
   transferred=true;return prepared;
  }catch(...){return {};}
 }
 static std::optional<story_native_scene_checkpoint::PreparedRestore>prepare(
  const story_native_scene_checkpoint::Checkpoint&checkpoint,story_native_scene_checkpoint::CurrentRunRevocation&&revoked)noexcept{
  if(revoked.consumed_)return {};revoked.consumed_=true;
  if(revoked.thread_!=std::this_thread::get_id()||!revoked.load_epoch_)return {};
  const bool actual_owner=revoked.context_&&revoked.life_;
  const bool actual_none=!revoked.context_&&!revoked.life_&&!revoked.current_cell_&&revoked.current_owner_;
  if(!actual_owner&&!actual_none)return {};
  if(g_native_restore_reserved.exchange(true,std::memory_order_acq_rel))return {};
  bool transferred=false;struct Release{bool&transferred;~Release(){if(!transferred)g_native_restore_reserved.store(false,std::memory_order_release);}}release{transferred};
  try{
   auto&player=g_native_player;
   if(g_cpu||g_starting||!g_loaded||g_player.active()||g_cleanup_pending||player.busy_||
      !checkpoint.definition_current()||checkpoint.scene_index()>=g_entries.size())return {};
   const auto&entry=g_entries[checkpoint.scene_index()];
   if(entry.mod!=checkpoint.mod()||entry.scene!=checkpoint.definition())return {};
   if(player.active()&&(!player.run_||!player.run_->owner_||player.run_->owner_!=revoked.current_cell_))return {};
   const auto&cell=checkpoint.cell();const auto&activation=checkpoint.activation();
   const auto prior=cell->frontend_binding(*activation);if(!prior||g_generation<=*prior)return {};
   std::unique_ptr<story_native_scene_playback::Player>replacement;
   if(!player.run_||player.run_->owner_!=cell){
    replacement=std::make_unique<story_native_scene_playback::Player>();
    replacement->run_=std::unique_ptr<story_native_scene_playback::Run>(new story_native_scene_playback::Run(activation,[cell](Cpu*c){return cell->poll(c);},[cell](StopReason reason){cell->queue_stop(reason);},cell));
    replacement->mod_=checkpoint.mod();replacement->coverage_=story_native_scene_coverage::inspect(checkpoint.definition());
    if(replacement->coverage_.selection!=story_native_scene_coverage::Selection::NativeAlternative)return {};
    replacement->generation_=*prior;replacement->load_generation_=g_generation;replacement->reason_=StopReason::StateLoaded;
    if(player.load_generation_&&*player.load_generation_==g_generation)replacement->post_load_stop_=player.post_load_stop_;
    if(g_abort_pending)replacement->post_load_stop_=StopReason::Aborted;
    replacement->finish_=[](const std::string&mod,const std::vector<StoryAction>&rewards){return rewards.empty()||(g_actions&&g_actions(mod,rewards));};
   }else if(player.generation_!=*prior)return {};
   cell->record_load(*activation,*prior,g_generation);
   story_native_scene_checkpoint::PreparedRestore prepared(player,std::move(replacement),g_current,checkpoint.scene_index(),g_active_input,g_native_restore_reserved);
   transferred=true;return prepared;
  }catch(...){return {};}
 }
};
std::optional<story_native_scene_checkpoint::Checkpoint>capture_native_checkpoint(
 const story_native_scene_playback::Activation&a,const std::shared_ptr<story_native_scene_playback::RunOwnerCell>&cell)noexcept{
 return NativeCheckpointIssuer::capture(a,cell);
}
std::optional<story_native_scene_checkpoint::PreparedRestore>prepare_native_restore(
 const story_native_scene_checkpoint::Checkpoint&checkpoint,story_native_scene_checkpoint::CurrentRunRevocation&&revoked)noexcept{
 return NativeCheckpointIssuer::prepare(checkpoint,std::move(revoked));
}
std::optional<story_native_scene_checkpoint::PreparedRetire>prepare_native_retire(
 story_native_scene_checkpoint::CurrentRunRevocation&&revoked)noexcept{
 return NativeCheckpointIssuer::prepare_retire(std::move(revoked));
}
size_t current_step(){return g_native_player.active()?0:g_player.step();}
bool editor_preview(const std::string& mod,const ManifestScene& scene,bool declared,std::string& why){
    if(!g_scratch||!g_call||(g_entries.empty()&&!g_editor_previews))return why="scene previews are off in this game session: it started without the game's code-mod support (the log at start-up says why)",false;
    if(!g_trim_installed)return why="scenes are off in this game session: another mod owns the scene camera (the log at start-up says which)",false;
    if(g_native_restore_reserved.load(std::memory_order_acquire)||g_cpu||g_player.active()||g_native_player.active()||g_cleanup_pending||g_starting)return why="a scene is running",false;
    const bool choice=std::any_of(scene.steps.begin(),scene.steps.end(),[](const SceneStep& s){return s.kind==SceneStep::Kind::Choice;});
    if(choice&&!g_choice_installed)return why="choices play after a restart (the game started without a scene that has one)",false;
    if(declared){for(const auto& e:g_entries)if(e.mod==mod&&e.scene.id==scene.id)return request(mod,scene.id)||(why="the scene can't be queued now",false);return why="the game has no scene "+scene.id+" of "+mod,false;}
    std::vector<ManifestScene> one{scene};one[0].id="editor-preview";one[0].trigger.clear();one[0].native.reset();
    if(!validate(one,why))return false;
    for(size_t i=0;i<g_entries.size();++i)if(g_entries[i].mod==mod&&g_entries[i].scene.id=="editor-preview"){
        if(g_pending.count(i))return why="the previous preview still waits to start",false;
        g_entries[i].scene=one[0];return request(mod,"editor-preview")||(why="the scene can't be queued now",false);
    }
    g_entries.push_back({mod,one[0]});
    return request(mod,"editor-preview")||(why="the scene can't be queued now",false);
}
void editor_skip(){g_editor_skip.store(true,std::memory_order_release);}
bool editor_state(const std::string& mod,const std::string& id,bool& waiting,bool& playing,bool& native,size_t& step){
    waiting=playing=native=false;step=0;
    for(size_t i=0;i<g_entries.size();++i)if(g_entries[i].mod==mod&&g_entries[i].scene.id==id){
        waiting=g_pending.count(i)!=0||(g_starting&&g_current==i);
        playing=(g_player.active()||g_native_player.active()||g_cleanup_pending)&&g_current==i;
        native=playing&&g_native_player.active();step=playing?current_step():0;return true;
    }
    return false;
}
} // namespace story_scenes
