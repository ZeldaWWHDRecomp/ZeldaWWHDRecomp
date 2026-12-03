/* SPDX-License-Identifier: MPL-2.0
 * Moor wyrm: how code drives a creature with many clips and changes how it looks (docs/mod-sdk-v3.md "Clips from code"
 * and "Detailed models").
 * It goes through a round of states again and again. Each state plays one clip with its own blend time and speed, does
 * something at one moment of the clip, and ends when the clip has ended or after a while (a looping one). Its brow gem glows
 * brighter the angrier it is; three hits leave it scarred, and the next three cost it its crest. A second one of the same
 * model sleeps beside it in a paler colour: a look belongs to one actor. */
#include "wwhd_guest.h"
#include "wwhd/actor.h"
#include "wwhd/bindings.h"

typedef struct {
    const char* clip;
    f32 blend, speed;
    u32 loop, steps;       /* steps: how long a looping clip plays (30 a second); 0: until the clip has ended */
    f32 moment;            /* the frame at which something happens, -1: none */
    const char* what;
    f32 anger;             /* how bright the gem glows */
} State;
static const State round_of_states[]={
    {"rest",  .4f, 1.f, 1, 90, 41.f,"wyrm: blinks",0.6f},
    {"look",  .4f, 1.f, 0, 0, -1.f,0,0.8f},
    {"rear",  .2f, 1.f, 0, 0, -1.f,0,1.5f},
    {"roar",  .1f, 1.f, 0, 0, 22.f,"wyrm: roars",3.f},
    {"hold",  .3f, 1.f, 1, 60, -1.f,0,2.5f},
    {"strike",.1f, 1.f, 0, 0, 20.f,"wyrm: strikes",2.5f},
    {"stuck", .05f,1.f, 1, 60, -1.f,0,1.2f},
    {"shake", .15f,1.5f,0, 0, -1.f,0,1.2f},                 /* half as fast again */
    {"coil",  .3f, 1.f, 0, 0, -1.f,0,0.4f},
    {"doze",  .3f, .5f, 1, 120, -1.f,0,0.15f},               /* slow breath */
    {"coil",  .1f,-2.f, 0, 0, 30.f,"wyrm: wakes up",0.4f},  /* the same clip backwards, twice as fast */
};
#define STATES (sizeof round_of_states/sizeof *round_of_states)

typedef struct { u32 state, steps, rounds, last_hit, hurt, hits; f32 glow; } Wyrm;
static u32 registered;
static wwhd_actor_clip_v1 clip; /* the calls write to the mod's own memory, not to its stack */

static void begin(wwhd_actor_handle h,Wyrm* w,u32 state){
    const State* s=&round_of_states[state];w->state=state;w->steps=0;w->hurt=0;
    if(!wwhd_actor_play(h,s->clip,s->blend,s->speed,0,WWHD_PLAY_RESTART|(s->loop?WWHD_PLAY_LOOP:0)))wwhd_log("wyrm: clip refused");
    wwhd_log(s->clip);
}
static void look(wwhd_actor_handle h,const Wyrm* w){
    wwhd_actor_material_texture(h,"hide",w->hits>=3?"hide-scarred":0);
    wwhd_actor_material_show(h,"crest",w->hits<6);
}
static void create(wwhd_actor_handle h,void* data,u32 reason){
    Wyrm* w=(Wyrm*)data;
    if(reason==WWHD_ACTOR_NEW){w->rounds=0;w->last_hit=0;w->hits=0;w->glow=1;begin(h,w,0);}
    else wwhd_log("wyrm: restored"); /* a loaded state keeps the clip, its frame and the blend, and the look */
}
static void execute(wwhd_actor_handle h,void* data,f32 dt){
    Wyrm* w=(Wyrm*)data;const State* s=&round_of_states[w->state];(void)dt;
    clip.size=sizeof clip;clip.version=1;
    if(!wwhd_actor_clip_get(h,&clip))return;
    ++w->steps;
    /* the gem follows the mood slowly, and goes from blue to a hot white */
    w->glow+=(s->anger-w->glow)*.08f;
    wwhd_actor_material_glow(h,"gem",w->glow);
    wwhd_actor_material_color(h,"gem",w->glow>1.f?w->glow*.6f:.6f,1.f,1.f);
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
    w->last_hit=event->sequence;w->hurt=1;++w->hits;look(h,w);
    wwhd_actor_play(h,"hurt",.05f,1.f,0,WWHD_PLAY_RESTART); /* a hit starts the clip again, also in the middle of it */
    wwhd_log("wyrm: hurt");
}
static const wwhd_actor_behavior_v1 behavior={32,1,sizeof(Wyrm),create,execute,0,0,hit};
static void pale_create(wwhd_actor_handle h,void* data,u32 reason){
    (void)data;(void)reason;
    if(!wwhd_actor_material_color(h,"hide",1.3f,1.2f,1.5f)||!wwhd_actor_material_color(h,"crest",.5f,.6f,1.6f))wwhd_log("wyrm: colour refused");
    wwhd_actor_material_glow(h,"gem",0);
}
static void pale_execute(wwhd_actor_handle h,void* data,f32 dt){(void)h;(void)data;(void)dt;}
static const wwhd_actor_behavior_v1 pale={32,1,0,pale_create,pale_execute,0,0,0};
static u32 registered_pale;
WWHD_HOOK(WWHD_ADDR_daPy_Execute,wyrm_register,(void* link)){
    (void)link;
    if(!registered&&wwhd_actor_register("wyrm",&behavior))registered=1;
    if(!registered_pale&&wwhd_actor_register("pale-wyrm",&pale))registered_pale=1;
}
