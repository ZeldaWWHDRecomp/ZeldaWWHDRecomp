// SPDX-License-Identifier: MPL-2.0
// Bones moved by code on top of or instead of the playing clip (docs/mod-sdk-v3.md "Bones from code"): pure mathematics.
// The game blends its clips into one local rotation, translation and scale per bone and then multiplies them down the
// skeleton. Its callback after each bone's blend (where look-at already works) is the place: the bone's local values are
// replaced by these, so the skin, the shadow, the in-between pictures and everything that reads the bones' matrices follow.
// Quaternions are (x, y, z, w) and rotate column vectors; bones are parent first.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
namespace mod_actor::pose {
inline constexpr float kMaxMove=10000,kMaxScale=8,kMinScale=1e-4f;  // a hidden bone (scale 0) keeps a tiny size: its matrix stays regular
using Vector=std::array<float,3>;using Quaternion=std::array<float,4>;
// what of the bone is set; instead of the clip (else on top of it); given in the actor's space (else the bone's own)
enum Flags:uint32_t {Rotate=1,Move=2,Scale=4,Replace=8,ActorSpace=16,AllFlags=31};
struct Bone {uint32_t flags=0;float weight=0;Quaternion rotation{0,0,0,1};Vector translation{};float scale=1;};
struct Local {Quaternion rotation{0,0,0,1};Vector translation{};Vector scale{1,1,1};};
// where a bone is in the actor's space, while the skeleton is gone through
struct Place {Quaternion rotation{0,0,0,1};Vector position{};float scale=1;};
inline Quaternion multiply(const Quaternion&a,const Quaternion&b){return {a[3]*b[0]+a[0]*b[3]+a[1]*b[2]-a[2]*b[1],a[3]*b[1]-a[0]*b[2]+a[1]*b[3]+a[2]*b[0],a[3]*b[2]+a[0]*b[1]-a[1]*b[0]+a[2]*b[3],a[3]*b[3]-a[0]*b[0]-a[1]*b[1]-a[2]*b[2]};}
inline Quaternion inverse(const Quaternion&q){return {-q[0],-q[1],-q[2],q[3]};}  // of a unit quaternion
inline Vector turn(const Quaternion&q,const Vector&v){
    const Vector t{2*(q[1]*v[2]-q[2]*v[1]),2*(q[2]*v[0]-q[0]*v[2]),2*(q[0]*v[1]-q[1]*v[0])};
    return {v[0]+q[3]*t[0]+q[1]*t[2]-q[2]*t[1],v[1]+q[3]*t[1]+q[2]*t[0]-q[0]*t[2],v[2]+q[3]*t[2]+q[0]*t[1]-q[1]*t[0]};
}
inline bool normalize(Quaternion&q){float n=0;for(float v:q)n+=v*v;if(!(n>1e-8f)||!std::isfinite(n))return false;n=1/std::sqrt(n);for(float&v:q)v*=n;return true;}
// The game's clip morph (mDoExt_McaMorf's joint calc): each draw moves the held rotation toward the new clip's by
// ratio = (morph now - morph before) / (1 - morph before) with JMAQuatLerp, a plain lerp that is never normalised.
// Across a morph between poses far apart the held quaternion shrinks, its matrix shrinks the bone (a wing folds in),
// and at the morph's end the clip's unit rotation comes back in one frame: the snap. The port normalises the held
// rotations of a mod model's morph before each draw (mod_actor.cpp normalize_morph).
inline Quaternion game_morph_step(const Quaternion&held,const Quaternion&target,float ratio){
    float dot=0;for(int k=0;k<4;++k)dot+=held[k]*target[k];
    Quaternion out;for(int k=0;k<4;++k)out[k]=dot<0?held[k]-ratio*(held[k]+target[k]):held[k]-ratio*(held[k]-target[k]);
    return out;
}
inline Quaternion between(const Quaternion&a,Quaternion b,float t){
    if(t<=0)return a;if(t>=1)return b;
    float dot=0;for(int k=0;k<4;++k)dot+=a[k]*b[k];if(dot<0){dot=-dot;for(float&v:b)v=-v;}
    float u=1-t,v=t;if(dot<.9995f){const float angle=std::acos(dot),s=std::sin(angle);u=std::sin(u*angle)/s;v=std::sin(v*angle)/s;}
    Quaternion out;for(int k=0;k<4;++k)out[k]=a[k]*u+b[k]*v;normalize(out);return out;
}
inline bool valid(const Bone&b){
    if(b.flags&~uint32_t(AllFlags)||!std::isfinite(b.weight)||b.weight<0||b.weight>1)return false;
    if(!b.flags)return true;
    if(!(b.flags&(Rotate|Move|Scale)))return false;
    if(b.flags&Rotate){Quaternion q=b.rotation;for(float v:q)if(!std::isfinite(v)||std::fabs(v)>1e4f)return false;if(!normalize(q))return false;}
    if(b.flags&Move)for(float v:b.translation)if(!std::isfinite(v)||std::fabs(v)>kMaxMove)return false;
    return !(b.flags&Scale)||(std::isfinite(b.scale)&&b.scale>=0&&b.scale<=kMaxScale);
}
// The bone's local values with what code set; `parent` is its parent's place (the root's: the actor itself).
inline Local apply(const Local& clip,const Bone& b,const Place& parent){
    Local out=clip;if(!b.flags||b.weight<=0)return out;const bool replace=b.flags&Replace,actor=b.flags&ActorSpace;const Quaternion up=inverse(parent.rotation);
    if(b.flags&Rotate){
        Quaternion q=b.rotation;normalize(q);
        if(replace)out.rotation=between(clip.rotation,actor?multiply(up,q):q,b.weight);
        else{q=between({0,0,0,1},q,b.weight);out.rotation=actor?multiply(multiply(up,multiply(q,parent.rotation)),clip.rotation):multiply(clip.rotation,q);}
    }
    if(b.flags&Move){
        Vector t=b.translation;
        if(actor){if(replace)for(int k=0;k<3;++k)t[k]-=parent.position[k];t=turn(up,t);for(float&v:t)v/=std::max(parent.scale,kMinScale);}
        for(int k=0;k<3;++k)out.translation[k]=replace?clip.translation[k]+(t[k]-clip.translation[k])*b.weight:clip.translation[k]+t[k]*b.weight;
    }
    if(b.flags&Scale)for(float&v:out.scale)v=std::max(kMinScale,replace?v+(b.scale-v)*b.weight:v*(1+(b.scale-1)*b.weight));
    return out;
}
// normalized at each bone: rounding would otherwise grow with every bone of a long chain
inline Place child(const Place& parent,const Local& local){
    Place p;p.rotation=multiply(parent.rotation,local.rotation);normalize(p.rotation);const Vector t=turn(parent.rotation,local.translation);
    for(int k=0;k<3;++k)p.position[k]=parent.position[k]+t[k]*parent.scale;p.scale=parent.scale*local.scale[0];return p;
}
}
