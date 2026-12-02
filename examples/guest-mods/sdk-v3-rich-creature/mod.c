/* SPDX-License-Identifier: MPL-2.0
 * Moor wyrm: how code drives a creature with many clips (docs/mod-sdk-v3.md "Clips from code").
 * It goes through a round of states again and again. Each state plays one clip with its own blend time and speed, does
 * something at one moment of the clip, and ends when the clip has ended or after a while (a looping one). */
#include "wwhd_guest.h"
#include "wwhd/actor.h"
#include "wwhd/bindings.h"

typedef struct {
    const char* clip;
    f32 blend, speed;
    u32 loop, steps;       /* steps: how long a looping clip plays (30 a second); 0: until the clip has ended */
    f32 moment;            /* the frame at which something happens, -1: none */
    const char* what;
} State;
static const State round_of_states[]={
    {"rest",  .4f, 1.f, 1, 90, 41.f,"wyrm: blinks"},
    {"look",  .4f, 1.f, 0, 0, -1.f,0},
    {"rear",  .2f, 1.f, 0, 0, -1.f,0},
    {"roar",  .1f, 1.f, 0, 0, 22.f,"wyrm: roars"},
    {"hold",  .3f, 1.f, 1, 60, -1.f,0},
    {"strike",.1f, 1.f, 0, 0, 20.f,"wyrm: strikes"},
    {"stuck", .05f,1.f, 1, 60, -1.f,0},
    {"shake", .15f,1.5f,0, 0, -1.f,0},                 /* half as fast again */
    {"coil",  .3f, 1.f, 0, 0, -1.f,0},
    {"doze",  .3f, .5f, 1, 120, -1.f,0},               /* slow breath */
    {"coil",  .1f,-2.f, 0, 0, 30.f,"wyrm: wakes up"},  /* the same clip backwards, twice as fast */
};
#define STATES (sizeof round_of_states/sizeof *round_of_states)

typedef struct { u32 state, steps, rounds, last_hit, hurt; } Wyrm;
static u32 registered;
static wwhd_actor_clip_v1 clip; /* the calls write to the mod's own memory, not to its stack */

static void begin(wwhd_actor_handle h,Wyrm* w,u32 state){
    const State* s=&round_of_states[state];w->state=state;w->steps=0;w->hurt=0;
    if(!wwhd_actor_play(h,s->clip,s->blend,s->speed,0,WWHD_PLAY_RESTART|(s->loop?WWHD_PLAY_LOOP:0)))wwhd_log("wyrm: clip refused");
    wwhd_log(s->clip);
}
static void create(wwhd_actor_handle h,void* data,u32 reason){
    Wyrm* w=(Wyrm*)data;
    if(reason==WWHD_ACTOR_NEW){w->rounds=0;w->last_hit=0;begin(h,w,0);}
    else wwhd_log("wyrm: restored"); /* a loaded state keeps the clip, its frame and the blend */
}
static void execute(wwhd_actor_handle h,void* data,f32 dt){
    Wyrm* w=(Wyrm*)data;const State* s=&round_of_states[w->state];(void)dt;
    clip.size=sizeof clip;clip.version=1;
    if(!wwhd_actor_clip_get(h,&clip))return;
    ++w->steps;
    if(w->hurt){if(clip.flags&WWHD_CLIP_ENDED)begin(h,w,w->state);return;}
    if(s->moment>=0&&wwhd_actor_clip_passed(h,s->moment)){wwhd_log(s->what);wwhd_log_float("wyrm: at frame",clip.frame);}
    if(s->loop?w->steps>=s->steps:(clip.flags&WWHD_CLIP_ENDED)!=0){
        u32 next=w->state+1;
        if(next==STATES){next=0;wwhd_log_int("wyrm: rounds",(s32)++w->rounds);}
        begin(h,w,next);
    }
}
static void hit(wwhd_actor_handle h,void* data,const wwhd_actor_hit_v1* event){
    Wyrm* w=(Wyrm*)data;if(!event->zone||event->sequence==w->last_hit)return;
    w->last_hit=event->sequence;w->hurt=1;
    wwhd_actor_play(h,"hurt",.05f,1.f,0,WWHD_PLAY_RESTART); /* a hit starts the clip again, also in the middle of it */
    wwhd_log("wyrm: hurt");
}
static const wwhd_actor_behavior_v1 behavior={32,1,sizeof(Wyrm),create,execute,0,0,hit};
WWHD_HOOK(WWHD_ADDR_daPy_Execute,wyrm_register,(void* link)){
    (void)link;
    if(!registered&&wwhd_actor_register("wyrm",&behavior))registered=1;
}
