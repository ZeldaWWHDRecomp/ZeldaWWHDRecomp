/* SPDX-License-Identifier: MPL-2.0
 * Moor wyrm: how code drives a creature with many clips and changes how it looks (docs/mod-sdk-v3.md "Clips from code"
 * "Detailed models" and "Bones from code").
 * It goes through a round of states again and again. Each state plays one clip with its own blend time and speed, does
 * something at one moment of the clip, and ends when the clip has ended or after a while (a looping one). Its brow gem glows
 * brighter the angrier it is; three hits leave it scarred, and the next three cost it its crest. A second one of the same
 * model sleeps beside it in a paler colour: a look belongs to one actor.
 * After each round it crawls round the hall. Then code has its spine: every bone lies on the way the neck has come, so the
 * body follows through each bend, with a slow roll running down it, while the head and the jaw keep their clip. */
#include "wwhd_guest.h"
#include "wwhd/actor.h"
#include "wwhd/bindings.h"
#include "wwhd/pose.h"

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

typedef struct { u32 state, steps, rounds, last_hit, hurt, hits; f32 glow; u32 crawling, corner; f32 x,z,yaw,hold; } Wyrm;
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
/* ---- the crawl: a body that follows its neck.
 * The places the neck was at are kept, one every TRACK units, and each spine bone is put on that line at its own distance
 * behind the neck, turned along it. That is all: no clip could bend the body along a way that isn't known before. */
#define SPINE 22
#define LINK 50.f        /* between two spine bones (make_wyrm.py STEP) */
#define TRACK 10.f
#define POINTS 128       /* enough for the whole body and some more */
#define BODY_HEIGHT 42.f /* the spine above the floor */
#define CRAWL 9.f        /* units a step */
#define HOME_X 380.f
#define HOME_Z (-150.f)
#define HOME_YAW (WWHD_PI/3)
static const wwhd_vec corners[]={{850,0,250},{300,0,600},{-700,0,500},{-900,0,-200},{-350,0,-850},{500,0,-900},{900,0,-450},{HOME_X,0,HOME_Z}};
#define CORNERS (sizeof corners/sizeof *corners)
static wwhd_vec track[POINTS];      /* [0] the newest; the mod's own memory, kept by full states */
static char bone_name[]="spine00";
static u32 spine[SPINE];            /* the bones' numbers */
static wwhd_bone_pose poses[SPINE];

static void track_start(const Wyrm* w){ /* the way behind it as if it had come straight */
    u32 i;wwhd_vec back={-wwhd_sin(w->yaw)*TRACK,0,-wwhd_cos(w->yaw)*TRACK};
    track[0].x=w->x;track[0].y=BODY_HEIGHT;track[0].z=w->z;
    for(i=1;i<POINTS;++i)track[i]=wwhd_add(track[i-1],back);
}
static void track_add(const Wyrm* w){
    wwhd_vec neck={w->x,BODY_HEIGHT,w->z};u32 i;
    while(wwhd_length(wwhd_sub(neck,track[0]))>=TRACK){ /* exactly TRACK apart: the body keeps its length at any speed */
        wwhd_vec next=wwhd_add(track[0],wwhd_scaled(wwhd_unit(wwhd_sub(neck,track[0])),TRACK));
        for(i=POINTS-1;i;--i)track[i]=track[i-1];
        track[0]=next;
    }
}
/* where the line is, `behind` units back from the neck */
static wwhd_vec on_track(wwhd_vec neck,f32 behind){
    f32 first=wwhd_length(wwhd_sub(neck,track[0]));u32 i;
    if(behind<=first&&first>.01f)return wwhd_add(neck,wwhd_scaled(wwhd_sub(track[0],neck),behind/first));
    behind=(behind-first)/TRACK;i=(u32)behind;if(i>POINTS-2)return track[POINTS-1];
    return wwhd_add(track[i],wwhd_scaled(wwhd_sub(track[i+1],track[i]),behind-(f32)i));
}
static void pose_body(wwhd_actor_handle h,const Wyrm* w,u32 step){
    wwhd_vec neck={w->x,BODY_HEIGHT,w->z},up={0,1,0},ahead=neck,at;f32 s=wwhd_sin(w->yaw),c=wwhd_cos(w->yaw);u32 k;
    for(k=0;k<SPINE;++k){
        wwhd_vec local,way,next;wwhd_quat q,roll;wwhd_vec axis={0,0,1};
        at=on_track(neck,LINK*(f32)k);next=on_track(neck,LINK*(f32)(k+1));
        way=wwhd_unit(wwhd_sub(k?ahead:at,next));ahead=at;   /* along the body, toward the neck */
        /* from the world into the actor's space: its place and its heading taken off */
        local=wwhd_sub(at,neck);at.x=local.x*c-local.z*s;at.z=local.x*s+local.z*c;at.y=BODY_HEIGHT+4.f*wwhd_sin((f32)step*.13f-(f32)k*.6f);
        local=way;way.x=local.x*c-local.z*s;way.z=local.x*s+local.z*c;
        q=wwhd_quat_look(way,up);roll=wwhd_quat_about(axis,.3f*wwhd_sin((f32)step*.1f-(f32)k*.35f)*(f32)k/SPINE);
        poses[k].bone=spine[k];poses[k].flags=WWHD_BONE_REPLACE|WWHD_BONE_ACTOR_SPACE;poses[k].weight=w->hold;poses[k].scale=1;
        wwhd_pose_turn(&poses[k],wwhd_quat_mul(q,roll));wwhd_pose_place(&poses[k],at);
    }
    if(!wwhd_actor_pose(h,poses,SPINE))wwhd_log("wyrm: pose refused");
}
static void crawl_begin(wwhd_actor_handle h,Wyrm* w){
    w->crawling=1;w->corner=0;w->steps=0;w->hold=0;w->x=HOME_X;w->z=HOME_Z;w->yaw=HOME_YAW;track_start(w);
    wwhd_actor_play(h,"crawl",.4f,1.f,0,WWHD_PLAY_LOOP);wwhd_log("wyrm: crawls round the hall");
}
static u32 crawl(wwhd_actor_handle h,Wyrm* w){ /* 0 when it is home again and the clip has the body back */
    wwhd_vec goal=corners[w->corner];f32 dx=goal.x-w->x,dz=goal.z-w->z,turn;u32 home=w->corner==CORNERS-1;
    ++w->steps;
    if(w->crawling==1){
        /* the heading whose sine and cosine point to the goal: turn to the side it is on, a little each step */
        turn=dx*wwhd_cos(w->yaw)-dz*wwhd_sin(w->yaw);
        f32 far_off=wwhd_sqrt(dx*dx+dz*dz),rate=far_off>1.f?turn/far_off*.12f:0;
        if(rate>.045f)rate=.045f;if(rate<-.045f)rate=-.045f;
        if(dx*wwhd_sin(w->yaw)+dz*wwhd_cos(w->yaw)<0)rate=turn<0?-.045f:.045f;
        w->yaw=wwhd_wrap(w->yaw+rate);w->x+=wwhd_sin(w->yaw)*CRAWL;w->z+=wwhd_cos(w->yaw)*CRAWL;track_add(w);
        if(far_off<(home?20.f:160.f)){if(home)w->crawling=2;else ++w->corner;}
        if(w->hold<1.f)w->hold+=.05f;if(w->hold>1.f)w->hold=1.f;      /* code takes the spine over in 20 steps */
    }else{                                                             /* home: the clip gets it back, and it turns to its place */
        w->hold-=.04f;w->yaw=wwhd_wrap(w->yaw+wwhd_wrap(HOME_YAW-w->yaw)*.1f);
        if(w->hold<=0){w->crawling=0;wwhd_actor_pose_clear(h);wwhd_actor_set_position(h,HOME_X,0,HOME_Z);wwhd_actor_set_rotation(h,0,60,0);wwhd_log_int("wyrm: home after steps",(s32)w->steps);return 0;}
    }
    wwhd_actor_set_position(h,w->x,0,w->z);wwhd_actor_set_rotation(h,0,w->yaw*(180.f/WWHD_PI),0);
    pose_body(h,w,w->steps);return 1;
}

static void create(wwhd_actor_handle h,void* data,u32 reason){
    u32 k;Wyrm* w=(Wyrm*)data;
    for(k=0;k<SPINE;++k){bone_name[5]=(char)('0'+k/10);bone_name[6]=(char)('0'+k%10);spine[k]=wwhd_actor_bone(h,bone_name);}
    if(reason==WWHD_ACTOR_NEW){w->crawling=0;w->rounds=0;w->last_hit=0;w->hits=0;w->glow=1;begin(h,w,0);}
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
    if(w->crawling){if(!crawl(h,w))begin(h,w,0);return;}
    if(s->moment>=0&&wwhd_actor_clip_passed(h,s->moment)){wwhd_log(s->what);wwhd_log_float("wyrm: at frame",clip.frame);}
    if(s->loop?w->steps>=s->steps:(clip.flags&WWHD_CLIP_ENDED)!=0){
        u32 next=w->state+1;
        if(next==STATES){wwhd_log_int("wyrm: rounds",(s32)++w->rounds);crawl_begin(h,w);return;}
        begin(h,w,next);
    }
}
static void hit(wwhd_actor_handle h,void* data,const wwhd_actor_hit_v1* event){
    Wyrm* w=(Wyrm*)data;if(!event->zone||event->sequence==w->last_hit)return;
    w->last_hit=event->sequence;if(w->crawling){++w->hits;look(h,w);return;}
    w->hurt=1;++w->hits;look(h,w);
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
