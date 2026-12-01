/* SPDX-License-Identifier: MPL-2.0
 * Boss body lab: the SDK v3 body services on two original actors (docs/mod-sdk-v3.md "Boss bodies").
 *   lab-platform  a slab whose "ride" box Link stands on. The code lays it 3.5 m in front of Link (he walks onto
 *                 it), then lifts it 1.5 m and slides it 4 m to the side and back: Link is carried along.
 *   lab-creature  placed 1.3 m in front of Link once he stands on the slab, with two hit zones (head, body). Every
 *                 hit logs zone, weapon and attack type; a boomerang hit on a zone freezes it for 5 s (as the Rime
 *                 Boomerang would); it thaws by itself.
 * A second package (sdk-v3-boss-listener) shows the cross-mod side: zone events of this "shared" body. */
#include "wwhd_guest.h"
#include "wwhd/actor.h"
#include "wwhd/bindings.h"

typedef struct { u32 handle,placed,last_sequence; } Lab;
static wwhd_actor_state_v1 state;
static f32 link_x,link_y,link_z;static s16 link_angle;static u32 link_valid,step;
static f32 base_x,base_y,base_z,face_x,face_z;static u32 base_ready;
static u32 registered_platform,registered_creature;

/* sin of a binary angle (65536 = one turn), Bhaskara I's approximation: enough for placing actors */
static f32 sin_angle(s32 a){
    f32 x=(f32)(a&0xFFFF)/65536.f;int negative=0;if(x>=.5f){x-=.5f;negative=1;}
    f32 p=x*(0.5f-x);f32 s=16.f*p/(1.25f-4.f*p);return negative?-s:s;
}
static void sample_base(void){
    if(base_ready||!link_valid||step<5)return;
    face_x=sin_angle(link_angle);face_z=sin_angle(link_angle+0x4000);base_x=link_x+face_x*350.f;base_y=link_y;base_z=link_z+face_z*350.f;base_ready=1;
    wwhd_log_float("lab: base x",base_x);wwhd_log_float("lab: base y",base_y);wwhd_log_float("lab: base z",base_z);
    wwhd_log_int("lab: Link angle",link_angle);
}
static void platform_create(wwhd_actor_handle handle,void* data,u32 reason){
    Lab* l=(Lab*)data;l->handle=handle;if(reason==WWHD_ACTOR_NEW){l->placed=0;}
    wwhd_actor_set_collision(handle,30,50,0); /* only the ride box: no cylinder pushing Link off its middle */
    wwhd_log(reason==WWHD_ACTOR_RESTORED?"lab: platform restored":"lab: platform new");
}
static void platform_execute(wwhd_actor_handle handle,void* data,f32 dt){
    Lab* l=(Lab*)data;(void)dt;++step;sample_base();if(!base_ready)return;
    /* 0-420 still, 420-510 up 150, 510-660 slide +400 to Link's right, 660-810 back */
    f32 up=0,side=0;u32 t=step;
    if(t>420)up=t>=510?150.f:150.f*(f32)(t-420)/90.f;
    if(t>510&&t<=660)side=400.f*(f32)(t-510)/150.f;else if(t>660&&t<=810)side=400.f-400.f*(f32)(t-660)/150.f;
    f32 rx=face_z,rz=-face_x; /* Link's right */
    wwhd_actor_set_position(handle,base_x+rx*side,base_y+up,base_z+rz*side);
    if(!l->placed){l->placed=1;wwhd_log("lab: platform 3.5 m in front of Link");}
    if(step%30==0&&link_valid){
        state.size=sizeof state;state.version=1;
        if(wwhd_actor_get(handle,&state)){wwhd_log_int("lab: step",(s32)step);wwhd_log_float("lab: platform y",state.position.y);wwhd_log_float("lab: platform side",side);
            wwhd_log_float("lab: Link x",link_x);wwhd_log_float("lab: Link y",link_y);wwhd_log_float("lab: Link z",link_z);}
    }
}
static void creature_create(wwhd_actor_handle handle,void* data,u32 reason){
    Lab* l=(Lab*)data;l->handle=handle;if(reason==WWHD_ACTOR_NEW){l->placed=0;l->last_sequence=0;}
    wwhd_log(reason==WWHD_ACTOR_RESTORED?"lab: creature restored":"lab: creature new");
}
static void creature_execute(wwhd_actor_handle handle,void* data,f32 dt){
    Lab* l=(Lab*)data;(void)dt;if(!base_ready)return;
    if(!l->placed&&step>=90){
        /* 1.3 m in front of Link (on the slab by now), facing him */
        f32 fx=sin_angle(link_angle),fz=sin_angle(link_angle+0x4000),yaw=(f32)(s32)(link_angle)*180.f/32768.f+180.f;
        if(wwhd_actor_set_position(handle,link_x+fx*130.f,link_y,link_z+fz*130.f)&&wwhd_actor_set_rotation(handle,0,yaw,0)){l->placed=1;wwhd_log("lab: creature in front of Link");}
    }else if(!l->placed)wwhd_actor_set_position(handle,base_x,base_y-2000.f,base_z); /* out of the way until then */
    /* while the slab carries Link, a boss camera frames him and the creature (wwhd_actor_camera_frame each step) */
    if(l->placed&&step>=420&&step<900&&!wwhd_actor_camera_frame(handle,"Boss01",0,70.f,0,WWHD_CAMERA_LOCK)&&step==420)wwhd_log("lab: boss camera refused");
    u32 frozen=wwhd_actor_frozen(handle);
    if(frozen&&step%30==0)wwhd_log_int("lab: creature frozen frames left",(s32)frozen);
}
static const char* weapon_name(u32 w){
    switch(w){case WWHD_WEAPON_SWORD:return "sword";case WWHD_WEAPON_BOOMERANG:return "boomerang";case WWHD_WEAPON_ARROW:return "arrow";
    case WWHD_WEAPON_BOMB:return "bomb";case WWHD_WEAPON_HOOKSHOT:return "hookshot";case WWHD_WEAPON_HAMMER:return "hammer";default:return "other";}
}
static void creature_hit(wwhd_actor_handle handle,void* data,const wwhd_actor_hit_v1* hit){
    Lab* l=(Lab*)data;if(hit->size!=64||hit->version!=1||hit->sequence==l->last_sequence)return;l->last_sequence=hit->sequence;
    wwhd_log(weapon_name(hit->weapon));wwhd_log_int("lab: hit zone",(s32)hit->zone);wwhd_log_hex("lab: hit attack type",hit->attack_type);wwhd_log_hex("lab: hit flags",hit->flags);
    if(hit->zone&&hit->weapon==WWHD_WEAPON_BOOMERANG&&!(hit->flags&WWHD_HIT_FROZEN)){
        if(wwhd_actor_freeze(handle,5.f))wwhd_log("lab: boomerang on a zone: creature frozen for 5 s");else wwhd_log("lab: freeze refused");
    }
}
static const wwhd_actor_behavior_v1 platform_behavior={32,1,sizeof(Lab),platform_create,platform_execute,0,0,0};
static const wwhd_actor_behavior_v1 creature_behavior={32,1,sizeof(Lab),creature_create,creature_execute,0,0,creature_hit};
WWHD_HOOK(WWHD_ADDR_daPy_Execute,lab_sample_link,(void* link)){
    const fopAc_ac_c* actor=(const fopAc_ac_c*)link;
    if(actor){link_x=actor->current.pos.x;link_y=actor->current.pos.y;link_z=actor->current.pos.z;link_angle=actor->shape_angle.y;link_valid=1;}
    if(!registered_platform&&wwhd_actor_register("lab-platform",&platform_behavior))registered_platform=1;
    if(!registered_creature&&wwhd_actor_register("lab-creature",&creature_behavior))registered_creature=1;
}
