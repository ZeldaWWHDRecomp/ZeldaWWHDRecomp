// The boss camera for a mod actor: pure bookkeeping, no game memory.
// A code mod asks for it on every game step (wwhd_actor_camera_frame from its execute callback). The runtime then
// does what the game's bosses do each step: dCamera_c::SetTypeForce(type, actor) puts the camera in one of the
// game's camera types (their boss types "Boss01", "WindBoss", ... follow from further away) with the actor as its
// target, and optionally dCamera_c::ForceLockOn(actor) gives the lock-on style that keeps Link and the actor in view.
// The actor's attention point moves to a point of the model (a head, a weak spot) given in the actor's own space.
// A step without a request ends it, as does an explicit stop or the actor's destruction.
#pragma once
#include <cmath>
#include <cstdint>
namespace mod_actor::camera {
struct Point {float x=0,y=0,z=0;};
// dCamera_c (camera process + 0x248): mLockOnActorId, mpLockonActor, mForceLockTimer, the forced type and its target
// (SetTypeForce's m524/m528, HD 0x528/0x52C, read and cleared by nextType every step), and dCamSetup_c's
// mForceLockOffDist (mCamSetup at 0x73C, field 0x78); the game's distance is 1800 units (rodata 0x1004481C)
inline constexpr uint32_t LockId=0x130,LockActor=0x134,LockTimer=0x138,ForcedType=0x528,ForcedTarget=0x52C,LockOffDistance=0x73C+0x78;
// the game's camera types (dCamera_c::types at 0x10049350, type_num at 0x10049348; 0x40 each, the name in the first 24 bytes; GD() at the use in mod_actor.cpp)
inline constexpr uint32_t TypeStride=0x40,TypeNameBytes=24,NoType=0xFF;
inline constexpr float kFrameDistance=4000;   // while framed: the actor may be up to 40 m from Link
inline constexpr float kLocalLimit=5000;      // a focus point within 50 m of the actor's origin
inline bool valid_local(Point p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::fabs(p.x)<=kLocalLimit&&std::fabs(p.y)<=kLocalLimit&&std::fabs(p.z)<=kLocalLimit;}
// an actor-space point in the world: turned by the actor's heading (shape_angle.y, 0x10000 = a full turn, +z ahead
// at 0) and moved to its position, as the game's mDoMtx YrotM + transS place the model
inline Point world(Point position,int16_t yaw,Point local){
    const double a=double(yaw)*3.14159265358979323846/32768.0,s=std::sin(a),c=std::cos(a);
    return {float(position.x+c*local.x+s*local.z),float(position.y+local.y),float(position.z-s*local.x+c*local.z)};
}
struct Frame {uint32_t actor=0,process=0;Point local{};uint32_t type=NoType;bool lock=false,active=false,requested=false;};
// the code mod's request for this step; a new actor takes the camera over
// type: a camera type index, or NoType for the room's own; lock: the forced lock-on too. At least one of them.
inline bool request(Frame& f,uint32_t actor,uint32_t process,Point local,uint32_t type,bool lock){
    if(!actor||!valid_local(local)||(type==NoType&&!lock)||(type!=NoType&&type>=NoType))return false;
    f.actor=actor;f.process=process;f.local=local;f.type=type;f.lock=lock;f.active=true;f.requested=true;return true;
}
enum class Step {None,Apply,Release};
// at the end of the actor's execute: framed this step (Apply), or no request came (Release, once)
inline Step step(Frame& f,uint32_t actor,uint32_t process){
    if(!f.active||f.actor!=actor||f.process!=process)return Step::None;
    if(f.requested){f.requested=false;return Step::Apply;}
    f=Frame{};return Step::Release;
}
// an explicit stop or the actor's destruction
inline Step stop(Frame& f,uint32_t actor,uint32_t process){
    if(!f.active||f.actor!=actor||f.process!=process)return Step::None;
    f=Frame{};return Step::Release;
}
}  // namespace mod_actor::camera
