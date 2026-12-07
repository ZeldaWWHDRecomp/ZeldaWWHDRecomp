// Bones moved by code (mod_actor_pose.h): on top of and instead of the clip, in the bone's and in the actor's space.
#include "mods/mod_actor_pose.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace mod_actor::pose;
namespace {
Quaternion about(int axis,float degrees){Quaternion q{0,0,0,std::cos(degrees*3.14159265f/360)};q[size_t(axis)]=std::sin(degrees*3.14159265f/360);return q;}
bool same(const Quaternion&a,const Quaternion&b){float d=0;for(int k=0;k<4;++k)d+=a[size_t(k)]*b[size_t(k)];return std::fabs(std::fabs(d)-1)<1e-5f;}
bool same(const Vector&a,const Vector&b,float e=1e-3f){for(int k=0;k<3;++k)if(std::fabs(a[size_t(k)]-b[size_t(k)])>e)return false;return true;}
Bone rotate(Quaternion q,uint32_t flags,float weight=1){return {Rotate|flags,weight,q,{},1};}
}
int main(){
    assert(same(turn(about(1,90),{0,0,1}),{1,0,0})&&same(turn(about(0,90),{0,1,0}),{0,0,1}));  // +Z turned left about Y is +X
    const Place parent=child({about(1,90),{100,0,0},2},{about(0,30),{0,10,5},{1,1,1}});
    assert(same(parent.position,{110,20,0}));
    const Local clip{about(2,20),{0,0,-50},{1,1,1}};
    // nothing set, no weight: the clip itself, bit for bit
    for(const Bone& b:{Bone{},rotate(about(0,50),0,0)}){const auto l=apply(clip,b,parent);assert(l.rotation==clip.rotation&&l.translation==clip.translation&&l.scale==clip.scale);}
    // the bone's own space
    assert(same(apply(clip,rotate(about(0,50),0),parent).rotation,multiply(clip.rotation,about(0,50))));
    assert(same(apply(clip,rotate(about(0,50),Replace),parent).rotation,about(0,50)));
    assert(same(apply(clip,rotate(about(2,60),Replace,.5f),parent).rotation,about(2,40)));
    assert(same(apply(clip,rotate(about(2,40),0,.25f),parent).rotation,about(2,30)));
    // the actor's space: the place a bone ends up at is the one asked for, whatever its parent does
    const auto wanted=about(1,-35);auto l=apply(clip,rotate(wanted,Replace|ActorSpace),parent);assert(same(child(parent,l).rotation,wanted));
    const Bone put{Rotate|Move|Replace|ActorSpace,1,wanted,{12,34,-56},1};l=apply(clip,put,parent);assert(same(child(parent,l).rotation,wanted)&&same(child(parent,l).position,{12,34,-56}));
    const auto before=child(parent,clip);l=apply(clip,{Rotate|Move|ActorSpace,1,about(1,90),{0,7,0},1},parent);const auto after=child(parent,l);
    assert(same(after.rotation,multiply(about(1,90),before.rotation))&&same(after.position,{before.position[0],before.position[1]+7,before.position[2]}));
    assert(same(apply(clip,{Move,1,{0,0,0,1},{1,2,3},1},parent).translation,{1,2,-47})&&same(apply(clip,{Move|Replace,.5f,{0,0,0,1},{10,0,50},1},parent).translation,{5,0,0}));
    // scale: on top, instead, hidden
    assert(apply(clip,{Scale,1,{0,0,0,1},{},2},parent).scale[1]==2&&apply(clip,{Scale|Replace,.5f,{0,0,0,1},{},3},parent).scale[0]==2&&apply(clip,{Scale,1,{0,0,0,1},{},0},parent).scale[2]==kMinScale);
    // a chain put on a circle in the actor's space stays on it, bone for bone, and its links keep their length
    Place at;for(int i=0;i<40;++i){const float a=float(i)*.1f;const Vector p{500*std::sin(a),30,500*std::cos(a)};l=apply({{0,0,0,1},{0,0,-50},{1,1,1}},{Rotate|Move|Replace|ActorSpace,1,about(1,a*57.29578f),p,1},at);at=child(at,l);assert(same(at.position,p,.05f));if(i)assert(std::fabs(std::hypot(l.translation[0],l.translation[2])-2*500*std::sin(.05f))<.05f);}
    // what is refused
    assert(valid({})&&valid(put)&&valid(rotate({0,0,0,2},0)));
    for(const Bone& b:{Bone{Replace,1},Bone{64|Rotate,1},rotate({0,0,0,0},0),rotate({NAN,0,0,1},0),rotate(about(0,1),0,1.5f),rotate(about(0,1),0,-1),Bone{Move,1,{0,0,0,1},{20000,0,0},1},Bone{Scale,1,{0,0,0,1},{},9},Bone{Scale,1,{0,0,0,1},{},-1}})assert(!valid(b));
    {   // a 16-step morph into a clip that moves fast (a wing's down-stroke, 6 degrees a frame) from a pose far away: the
        // game's chase trails the moving clip and hands over in one big step at the end (Nine's snap); the crossfade from the
        // held pose ends on the clip with a step no bigger than the clip's own
        auto angle=[](const Quaternion&a,const Quaternion&b){float d=0,na=0,nb=0;for(int k=0;k<4;++k){d+=a[k]*b[k];na+=a[k]*a[k];nb+=b[k]*b[k];}
            return 2*std::acos(std::min(1.f,std::fabs(d)/std::sqrt(na*nb)))*180/3.14159265f;};
        const Quaternion from=about(2,40);auto clip=[](int f){return about(2,-6.f*f);};
        Quaternion chase=from,shown_chase=from,shown_cross=from;float prev=0,last_chase=0,last_cross=0,most_chase=0,most_cross=0;
        for(int k=1;k<=18;++k){const float cur=std::min(1.f,k/16.f);
            Quaternion now_chase,now_cross;
            if(cur<1){chase=game_morph_step(chase,clip(k),(cur-prev)/(1-prev));now_chase=chase;now_cross=game_morph_step(from,clip(k),cur);}
            else now_chase=now_cross=clip(k);  // past the morph: the clip's own pose
            if(k==16){last_chase=angle(shown_chase,now_chase);last_cross=angle(shown_cross,now_cross);}
            else if(k<16){most_chase=std::max(most_chase,angle(shown_chase,now_chase));most_cross=std::max(most_cross,angle(shown_cross,now_cross));}
            shown_chase=now_chase;shown_cross=now_cross;prev=cur;}
        assert(last_chase>most_chase*1.25f&&last_chase>last_cross*1.5f);  // the game's hand-over: its biggest step, half again the crossfade's
        assert(last_cross<=most_cross*1.05f);  // the crossfade: its last step no bigger than its others
    }
    std::puts("mod_actor_pose: ok");return 0;
}
