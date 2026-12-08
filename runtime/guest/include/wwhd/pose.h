/* SPDX-License-Identifier: MPL-2.0
 * Small mathematics for bones moved by code (wwhd_actor_pose): vectors, quaternions (x, y, z, w) and turning one direction to
 * another. Plain C, nothing to link; angles in radians. */
#ifndef WWHD_POSE_H
#define WWHD_POSE_H
#include "../wwhd_guest.h"

#define WWHD_PI 3.14159265f
typedef struct { f32 x,y,z; } wwhd_vec;
typedef struct { f32 x,y,z,w; } wwhd_quat;

static inline f32 wwhd_wrap(f32 a){while(a>WWHD_PI)a-=2*WWHD_PI;while(a<-WWHD_PI)a+=2*WWHD_PI;return a;}
static inline f32 wwhd_sin(f32 a){ /* error below 0.00001 */
    a=wwhd_wrap(a);if(a>WWHD_PI/2)a=WWHD_PI-a;if(a<-WWHD_PI/2)a=-WWHD_PI-a;
    f32 s=a*a;return a*(1.f-s*(1/6.f-s*(1/120.f-s*(1/5040.f-s/362880.f))));
}
static inline f32 wwhd_cos(f32 a){return wwhd_sin(a+WWHD_PI/2);}
static inline f32 wwhd_sqrt(f32 v){
    union{f32 f;u32 u;}g;int i;if(!(v>0))return 0;g.f=v;g.u=0x1FBD1DF5u+(g.u>>1);for(i=0;i<3;++i)g.f=.5f*(g.f+v/g.f);return g.f;
}
static inline wwhd_vec wwhd_add(wwhd_vec a,wwhd_vec b){wwhd_vec r={a.x+b.x,a.y+b.y,a.z+b.z};return r;}
static inline wwhd_vec wwhd_sub(wwhd_vec a,wwhd_vec b){wwhd_vec r={a.x-b.x,a.y-b.y,a.z-b.z};return r;}
static inline wwhd_vec wwhd_scaled(wwhd_vec a,f32 s){wwhd_vec r={a.x*s,a.y*s,a.z*s};return r;}
static inline f32 wwhd_dot(wwhd_vec a,wwhd_vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static inline wwhd_vec wwhd_cross(wwhd_vec a,wwhd_vec b){wwhd_vec r={a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};return r;}
static inline f32 wwhd_length(wwhd_vec a){return wwhd_sqrt(wwhd_dot(a,a));}
static inline wwhd_vec wwhd_unit(wwhd_vec a){f32 n=wwhd_length(a);wwhd_vec z={0,0,1};return n>1e-4f?wwhd_scaled(a,1/n):z;}

/* a turn of `angle` about a unit axis */
static inline wwhd_quat wwhd_quat_about(wwhd_vec axis,f32 angle){f32 s=wwhd_sin(angle/2);wwhd_quat q={axis.x*s,axis.y*s,axis.z*s,wwhd_cos(angle/2)};return q;}
/* first b, then a */
static inline wwhd_quat wwhd_quat_mul(wwhd_quat a,wwhd_quat b){
    wwhd_quat r={a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};return r;
}
/* +z to the unit vector `ahead`, +y as near to `up` as that allows: the direction of a spine bone, a head, an eye */
static inline wwhd_quat wwhd_quat_look(wwhd_vec ahead,wwhd_vec up){
    wwhd_vec x=wwhd_unit(wwhd_cross(up,ahead)),y=wwhd_cross(ahead,x),z=ahead;f32 trace=x.x+y.y+z.z,s;wwhd_quat q;
    if(trace>0){s=2*wwhd_sqrt(trace+1);q.w=s/4;q.x=(y.z-z.y)/s;q.y=(z.x-x.z)/s;q.z=(x.y-y.x)/s;}
    else if(x.x>y.y&&x.x>z.z){s=2*wwhd_sqrt(1+x.x-y.y-z.z);q.w=(y.z-z.y)/s;q.x=s/4;q.y=(y.x+x.y)/s;q.z=(z.x+x.z)/s;}
    else if(y.y>z.z){s=2*wwhd_sqrt(1+y.y-x.x-z.z);q.w=(z.x-x.z)/s;q.x=(y.x+x.y)/s;q.y=s/4;q.z=(z.y+y.z)/s;}
    else{s=2*wwhd_sqrt(1+z.z-x.x-y.y);q.w=(x.y-y.x)/s;q.x=(z.x+x.z)/s;q.y=(z.y+y.z)/s;q.z=s/4;}
    return q;
}
static inline void wwhd_pose_turn(wwhd_bone_pose* p,wwhd_quat q){p->rotation[0]=q.x;p->rotation[1]=q.y;p->rotation[2]=q.z;p->rotation[3]=q.w;p->flags|=WWHD_BONE_ROTATE;}
static inline void wwhd_pose_place(wwhd_bone_pose* p,wwhd_vec v){p->translation[0]=v.x;p->translation[1]=v.y;p->translation[2]=v.z;p->flags|=WWHD_BONE_MOVE;}
#endif
