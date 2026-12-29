#include "mods/mod_actor_camera.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
using namespace mod_actor::camera;
static bool same(float a,float b){return std::fabs(a-b)<0.01f;}
int main(){
    // actor space -> world: heading 0 keeps +z ahead; a quarter turn (0x4000) sends +z to +x, as the model is drawn
    Point p=world({100,50,-200},0,{0,400,300});assert(same(p.x,100)&&same(p.y,450)&&same(p.z,100));
    p=world({0,0,0},0x4000,{0,0,300});assert(same(p.x,300)&&same(p.z,0));
    p=world({0,0,0},0x4000,{100,0,0});assert(same(p.x,0)&&same(p.z,-100));
    p=world({0,0,0},int16_t(-0x8000),{0,0,300});assert(same(p.x,0)&&same(p.z,-300));
    // a request lasts one step: Apply on the step it was asked for, Release once on the first step without one
    Frame f;assert(step(f,0x100,7)==Step::None);
    assert(request(f,0x100,7,{0,300,200},21,false)&&f.active&&f.type==21&&!f.lock);
    assert(step(f,0x200,9)==Step::None);              // another actor's step changes nothing
    assert(step(f,0x100,8)==Step::None);              // the same address, another process (a new actor there)
    assert(step(f,0x100,7)==Step::Apply&&f.active&&!f.requested);
    assert(step(f,0x100,7)==Step::Release&&!f.active);
    assert(step(f,0x100,7)==Step::None);
    // an explicit stop, and a stop for an actor that isn't framed
    assert(request(f,0x100,7,{},NoType,true)&&stop(f,0x200,9)==Step::None&&stop(f,0x100,7)==Step::Release&&!f.active);
    // a new actor takes the camera over
    assert(request(f,0x100,7,{},4,true)&&request(f,0x300,11,{1,2,3},NoType,true)&&f.actor==0x300&&f.type==NoType&&f.lock&&step(f,0x300,11)==Step::Apply&&same(f.local.z,3));
    // refused: no actor, a point that is not finite or too far from the actor
    Frame g;const float nan=std::numeric_limits<float>::quiet_NaN();
    assert(!request(g,0,1,{},4,true)&&!request(g,0x100,1,{nan,0,0},4,true)&&!request(g,0x100,1,{0,kLocalLimit+1,0},4,true)&&!g.active);
    assert(!request(g,0x100,1,{},NoType,false)&&!request(g,0x100,1,{},0x100,false)&&!g.active);   // nothing asked, a bad type
    assert(request(g,0x100,1,{-kLocalLimit,kLocalLimit,0},62,false));
    std::puts("mod actor framing camera passed");return 0;
}
