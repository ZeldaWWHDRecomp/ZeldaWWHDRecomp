// The clip step bookkeeping (mod_actor_clip.h): a frame is passed in exactly one step of each run, at any speed.
#include "mods/mod_actor_clip.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
using namespace mod_actor::clip;
namespace {
// the game's frame control (J3DFrameCtrl::update) as the runtime records it, for one play of a clip
struct Player {
    float frame=0,end=0,speed=1;bool loop=false,stopped=false,first=true;
    Step step(){
        Step s;s.from=frame;s.end=end;s.loop=loop;s.backwards=speed<0;s.first=first;first=false;const bool was=stopped;stopped=false;
        frame+=speed;
        if(loop){if(speed>=0)while(frame>=end){frame-=end;s.wrapped=true;}else while(frame<0){frame+=end;s.wrapped=true;}}
        else if(speed>=0&&frame>=end){frame=end-.001f;stopped=true;}
        else if(speed<0&&frame<=0){frame=0;stopped=true;}
        s.to=frame;s.finished=stopped&&!was;return s;
    }
};
unsigned count(Player p,float frame,unsigned steps){unsigned n=0;while(steps--)n+=passed(p.step(),frame);return n;}
}
int main(){
    for(const float speed:{.1f,.37f,.5f,1.f,1.5f,2.f,3.3f,8.f}){
        const unsigned run=unsigned(std::ceil(30/speed))+40;
        for(const float frame:{0.f,.5f,1.f,12.f,29.5f,30.f})assert(count({0,30,speed,false},frame,run)==1);
        for(const float frame:{1.f,12.f,30.f})assert(count({30,30,-speed,false},frame,run)==1);
        // three rounds of a loop: the start frame counts at the start and at each wrap, the last frame is frame 0
        const unsigned rounds=unsigned(std::floor(90/speed+.0001));Player p{0,30,speed,true};unsigned mid=0,zero=0,last=0,wraps=0;
        for(unsigned i=0;i<rounds;++i){const auto s=p.step();mid+=passed(s,12);zero+=passed(s,0);last+=passed(s,30);wraps+=s.wrapped;}
        assert(mid==3&&zero==wraps+1&&last==zero);
    }
    assert(count({30,30,-1,true},12,90)==3);
    // frames before the start frame don't count, the start frame itself does
    assert(count({10,30,1,false},9,60)==0&&count({10,30,1,false},10,60)==1&&count({10,30,1,false},11,60)==1);
    // held: only the start frame, once
    assert(count({5,30,0,false},5,60)==1&&count({5,30,0,false},6,60)==0);
    // a finished clip says its end once, then nothing
    {Player p{0,10,1,false};unsigned n=0;for(int i=0;i<40;++i)n+=passed(p.step(),10);assert(n==1);}
    {Player p{10,10,-1,false};unsigned n=0;for(int i=0;i<40;++i)n+=passed(p.step(),0);assert(n==1);}
    // out of range, not a number, an empty step
    assert(!passed({0,5,30,true},-1)&&!passed({0,5,30,true},31)&&!passed({0,5,30,true},std::nanf(""))&&!passed({5,5,30},5)&&!passed({0,0,0,true},0));
    assert(valid_speed(-8)&&valid_speed(8)&&!valid_speed(8.5f)&&!valid_speed(std::nanf("")));
    std::puts("mod_actor_clip: ok");return 0;
}
