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
    {   // a 16-step morph between two far poses (a wing swept back -> forward-down, 150 degrees): the game's plain lerp
        // shrinks the held quaternion (the bone folds) until the last step restores the clip's unit rotation; normalised
        // before each step it stays a rotation and moves on evenly
        const Quaternion from=about(1,150),to=about(1,0);
        auto length=[](const Quaternion&q){float n=0;for(float v:q)n+=v*v;return std::sqrt(n);};
        Quaternion plain=from,fixed=from;float smallest=1,smallest_fixed=1,prev=0;
        for(int k=1;k<=16;++k){const float cur=k/16.f,ratio=(cur-prev)/(1-prev);prev=cur;
            plain=game_morph_step(plain,to,ratio);fixed=game_morph_step(fixed,to,ratio);
            if(k<16){smallest=std::min(smallest,length(plain));smallest_fixed=std::min(smallest_fixed,length(fixed));normalize(fixed);}}
        assert(smallest<0.8f);           // the game's own: well below a rotation mid-morph
        assert(smallest_fixed>0.95f);     // normalised before each step: one step's lerp only (at most 5% here)
        assert(std::fabs(length(fixed)-1)<1e-3f&&std::fabs(fixed[3]-to[3])<1e-3f);  // ends on the clip
    }
    std::puts("mod_actor_pose: ok");return 0;
}
