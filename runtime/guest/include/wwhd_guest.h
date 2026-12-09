/* Wind Waker HD recomp: guest mod SDK (Mod SDK v2, prototype). See docs/mod-sdk-v2.md.
 *
 * Guest mods are C compiled for the console CPU (32-bit big-endian PowerPC, the game's ABI) with a
 * freely available clang:
 *
 *   clang --target=powerpc-unknown-eabi -mcpu=750 -O2 -G0 -ffreestanding -fno-builtin -nostdlib
 *         -fno-jump-tables -ffunction-sections -fdata-sections -I<sdk>/include -c mod.c -o mod.o
 *   ld.lld -m elf32ppc -r mod.o [more.o ...] -o mod.elf          (one relocatable ELF per mod)
 *
 * The player's installation translates mod.elf to C and compiles it with its local compiler
 * (tools/guestmod/build_guest_mod.py). Nothing from the game is part of this header: declare the game
 * functions and data you use by address (WWHD_GAME_FUNC / WWHD_GAME_DATA), e.g. from the public
 * GameCube decompilation (zeldaret/tww, CC0) plus the HD addresses.
 */
#pragma once

/* Old SDKs embedded data pointers without relocations and cannot safely run on EU. */
static const unsigned int wwhd_address_format __attribute__((used, section(".wwhd_addresses"))) = 1;
/* Old SDKs compiled the play object's member offsets as USA numbers, which the Japanese build moved. */
static const unsigned int wwhd_game_info_format __attribute__((used, section(".wwhd_game_info"))) = 1;

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed char s8;
typedef signed short s16;
typedef signed int s32;
typedef float f32;
typedef double f64;

#define WWHD_GUEST_API_VERSION 1

/* ---- hooks: one descriptor per hook in section .wwhd_hooks (read by the translator) ---- */
typedef struct { u32 kind, target; void* func; u32 flags; } wwhd_hook_desc;
#define WWHD_KIND_REPLACE 1
#define WWHD_KIND_ENTRY 2
#define WWHD_KIND_RETURN 3
#define WWHD__CAT2(a, b) a##b
#define WWHD__CAT(a, b) WWHD__CAT2(a, b)
#define WWHD__DESC(kind, addr, fn)                                                                   \
    __attribute__((section(".wwhd_hooks"), used)) static const wwhd_hook_desc WWHD__CAT(wwhd__h_, fn) = \
        {kind, addr, (void*)&fn, 0}

/* Replace the game function at `addr` completely (one mod per function):
 *   WWHD_REPLACE(0x0200ED84, void, my_addcalc2, (f32* v, f32 target, f32 scale, f32 max_step)) { ... } */
#define WWHD_REPLACE(addr, ret, name, params) \
    static ret name params;                   \
    WWHD__DESC(WWHD_KIND_REPLACE, addr, name); \
    __attribute__((noinline, used)) static ret name params

/* Run before the function (gets its arguments) or after it (gets the original arguments again).
 * Observer register changes are discarded, including scratch registers and condition bits;
 * all of the game's return registers are kept. Write through pointers for memory effects. */
#define WWHD_HOOK(addr, name, params) \
    static void name params;          \
    WWHD__DESC(WWHD_KIND_ENTRY, addr, name); \
    __attribute__((noinline, used)) static void name params
#define WWHD_HOOK_RETURN(addr, name, params) \
    static void name params;                 \
    WWHD__DESC(WWHD_KIND_RETURN, addr, name); \
    __attribute__((noinline, used)) static void name params

/* ---- the game ---- */
#define WWHD__STR2(x) #x
#define WWHD__STR(x) WWHD__STR2(x)
/* call a game function (goes through the game's dispatch, so other mods' hooks apply) */
#define WWHD_GAME_FUNC(addr, ret, name, params) ret name params __asm__("__wwhd_game_" WWHD__STR(addr))
/* call the game's own code of a function, below every mod's hook/replacement */
#define WWHD_GAME_ORIGINAL(addr, ret, name, params) ret name params __asm__("__wwhd_orig_" WWHD__STR(addr))
/* a game variable at a fixed address (MEM2 data of the USA game) */
#define WWHD_GAME_DATA(addr, type) (*({ \
    extern u8 WWHD__CAT(wwhd_game_data_, addr)[] __asm__("__wwhd_gdata_" WWHD__STR(addr)); \
    (type volatile*)WWHD__CAT(wwhd_game_data_, addr); }))

/* The offset of a member of the play object (wwhd_play_get(), g_dComIfG_gameInfo) at USA offset `off`. Builds
 * that moved members (the Japanese one) get theirs: the translator resolves it when the mod is installed. Declare
 * the member once at file scope (the SDK's WWHD_PLAY_*_OFFSET members are declared):
 *   WWHD_GAME_INFO_MEMBER(0x5B2C);  ...  wwhd_play_get() + WWHD_GAME_INFO_OFFSET(0x5B2C)
 * Write the offset in hex with 0x (the symbol keeps its text; the translator refuses other spellings).
 * The value is fixed when the mod is linked, not when it is compiled: it can initialize a variable, but is no
 * integer constant expression (no case labels, array sizes or static asserts). */
#define WWHD_GAME_INFO_MEMBER(off) extern u8 WWHD__CAT(wwhd_game_info_, off)[] __asm__("__wwhd_ginfo_" WWHD__STR(off))
#define WWHD_GAME_INFO_OFFSET(off) ((u32)WWHD__CAT(wwhd_game_info_, off))

/* ---- host services (resolved by name on install; missing ones are an install error) ---- */
void wwhd_log(const char* message);
void wwhd_log_int(const char* label, int value);
void wwhd_log_hex(const char* label, u32 value);
void wwhd_log_float(const char* label, double value);
/* integer option `id` of this mod, or `fallback` */
int wwhd_config_int(const char* id, int fallback);
/* Other typed manager options. Values are those of the start, except options the manifest marks "live": true,
 * which follow changes made in Settings or the item menu's page while the game runs. Strings include enum options.
 * config_string copies at most capacity-1 bytes, terminates them and returns bytes copied;
 * a missing/wrong-type option returns zero without modifying the buffer. */
int wwhd_config_bool(const char* id, int fallback);
double wwhd_config_float(const char* id, double fallback);
u32 wwhd_config_string(const char* id, char* buffer, u32 capacity);
/* Live options: the option's revision, 1 at start and one more per change of a "live" option; 0 for an option
 * the mod doesn't have. Compare with the last revision seen (each logic step is fine) and read the value again. */
unsigned long long wwhd_config_changed(const char* id);
/* Per-mod heap: 16-byte aligned, default 256 KiB (manifest guest.heap_size changes it).
 * malloc returns null on exhaustion; free accepts null. Heap/data are part of full states. */
void* wwhd_malloc(u32 size);
void wwhd_free(void* pointer);
/* Current input, in VPAD button bits and normalized sticks/touch coordinates. */
typedef struct {
    u32 buttons;
    f32 lx, ly, rx, ry;
    u32 touch;
    f32 tx, ty;
} wwhd_input_state;
void wwhd_input_read(wwhd_input_state* state);
/* Input filter: `filter` gets the controller state of each of the game's controller reads (full logic steps)
 * after the port's own rules (touch controls, talks by touch) and before the game sees it, and may change its
 * buttons and sticks (touch fields are read only). Mods' filters run in load order. One per mod; 0 removes it.
 * The callback must be this mod's own function. Returns 1 when registered. */
typedef void (*wwhd_input_filter_fn)(wwhd_input_state* state);
int wwhd_input_filter_register(wwhd_input_filter_fn filter);
/* After the native ready-item trigger query, preserve the port's accepted
 * quick-use intent. Returns only a local predicate; no pad/equipment writes.
 * Pass the current Link actor and the unmodified native query result. */
u32 wwhd_item_ready_trigger(u32 actor, u32 native_trigger);
/* Immediately before the native ready hookshot (2F), rope (25), or boomerang
 * (2D) action call, preserve the port's quick-use dispatch bookkeeping. Call
 * only after the original eligibility checks. Other item IDs are ignored. */
void wwhd_item_action_dispatch(u32 actor, u32 item);
/* Source-level sailing composition: call wind only on the normal-sail branch,
 * before reading its transition flag. Scale the completed native wind target
 * before obstacle/acceleration callbacks. Keep a local original/written pair
 * and restore only an unchanged scaled target before jump checks. */
void wwhd_ship_normal_sail_wind(u32 actor);
f32 wwhd_ship_sail_target(f32 stock);
/* Touches on the TV picture (the device's touch screen, or the mouse on the desktop): the mod claims rectangles
 * in layout units (1280 x 720 around the picture's centre, +y up; a wider picture extends x) with
 * wwhd_touch_claim; a finger landing in one goes to `callback` (down, moves, up or cancel) and to nothing else
 * (no on-screen stick, no talk by touch) until it lifts. The newest claim wins where claims overlap. Events
 * arrive on the next controller read, before the input filters. Up to 8 rectangles per mod (slots 0..7); a
 * rectangle with x1 <= x0 or y1 <= y0 removes the slot's claim. Register first (0 removes the callback and the
 * claims). Returns 1 when done. */
#define WWHD_TOUCH_DOWN 0
#define WWHD_TOUCH_MOVE 1
#define WWHD_TOUCH_UP 2
#define WWHD_TOUCH_CANCEL 3
/* Pinches (newer hosts): a second finger next to the mod's finger (Android), or the mouse wheel over a claim (desktop).
 * WWHD_TOUCH_PINCH: x = the spread now / at the pinch's start (> 1: fingers apart, wheel away from the player), y = 0;
 * WWHD_TOUCH_PINCH_END: the pinch is over. A pinch goes to the mod that has the finger, else to the claim under it. */
#define WWHD_TOUCH_PINCH 4
#define WWHD_TOUCH_PINCH_END 5
typedef struct {
    u32 kind;  /* WWHD_TOUCH_* */
    f32 x, y;  /* layout units (WWHD_TOUCH_PINCH: the spread, 0) */
} wwhd_touch_event;
typedef void (*wwhd_touch_fn)(const wwhd_touch_event* event);
int wwhd_touch_register(wwhd_touch_fn callback);
int wwhd_touch_claim(u32 slot, f32 x0, f32 y0, f32 x1, f32 y1);
/* Touches on the GamePad picture (mod manager 1.12.0): wwhd_touch_claim(WWHD_TOUCH_GAMEPAD | slot, ...) claims a
 * rectangle in the GamePad's touch coordinates (854 x 480 from the top left, +y down), wherever the GamePad shows
 * (its window, a phone, One screen mode), with the same rules: a finger landing in one goes to `callback` and to
 * nothing else (not the game, not the port's GamePad pages, not the input filters) until it lifts. Its events have
 * WWHD_TOUCH_GAMEPAD in `kind` (WWHD_TOUCH_GAMEPAD | WWHD_TOUCH_DOWN, ...). Slots 0..7, apart from the TV picture's.
 * Older hosts return 0 for such a claim: fall back then. */
#define WWHD_TOUCH_GAMEPAD 0x100
/* Where the drawn camera shows a point of the world (x, y, z of the current room): out[0], out[1] in the same layout
 * units as touches, with the picture's shape and field of view as drawn. Returns 1, or 0 when the point is behind the
 * camera or no camera is drawn (out unchanged). Read it on the logic step you use it (the camera moves). */
int wwhd_screen_point(const f32* world, f32* out);
/* The microphone (newer hosts), for singing and the like. Only a mod with a bool option marked "permission":
 * "microphone" in its manifest may open it, and only while that option is on: the first open asks the system for
 * permission (Android's runtime permission, macOS's prompt); declined, the port turns the option off again with a
 * notice. Close it when the option goes off (the port closes it then anyway). The sound is analysed for its pitch
 * and dropped: mods get only the pitch, never samples. wwhd_mic_pitch writes out[0] the pitch in Hz (0: none),
 * out[1] the loudness (RMS, 0..1), out[2] the clarity (0..1) of the newest analysed window (~21 ms) and returns how
 * many windows were analysed so far (a new value: a new window; 0 while not listening). */
#define WWHD_MIC_CLOSED 0
#define WWHD_MIC_ASKING 1      /* waiting for the player's answer or the device */
#define WWHD_MIC_OPEN 2
#define WWHD_MIC_DENIED 3      /* the player declined (the option is being turned off) */
#define WWHD_MIC_UNAVAILABLE 4 /* no microphone, or this mod may not open it now */
int wwhd_mic_open(void);
int wwhd_mic_close(void);
int wwhd_mic_state(void);
unsigned long long wwhd_mic_pitch(f32* out);
/* Flat filenames in this mod's Data/<id> folder; no paths or symlinks. At most 1 MiB per call.
 * read returns bytes read (zero at EOF), write replaces the file; -1 indicates failure. */
s32 wwhd_file_read(const char* filename, void* buffer, u32 size);
s32 wwhd_file_write(const char* filename, const void* buffer, u32 size);
/* Read-only files of this mod's own installed package: "assets/<flat name>" (no folders, "..", absolute paths or
 * symlinks), of the readable asset types (.rmc), read from `offset` in parts of at most 1 MiB per call, as the game
 * streams its music from disc. Returns bytes read, 0 at the end (or an offset past it), -1 on failure. */
s32 wwhd_asset_read(const char* path, u32 offset, void* buffer, u32 size);
/* Seconds in the current logic step (including true-60 scaling), and full-step count. */
double wwhd_logic_dt(void);
unsigned long long wwhd_logic_step(void);

/* Mod actors: register an actor ID declared by this mod. Keep the registration
 * table in this mod's static data or wwhd_malloc memory. Callbacks must be exact
 * functions from this module. Handles are owner-scoped and never reused.
 * Full restore calls create again with RESTORED, a fresh handle and preserved
 * userdata; replace stored handles there. Room/progress recreation uses NEW.
 * Execute runs once per actor game step. Draw must not advance behavior; actor
 * mutation services reject calls from draw or while a scene owns the actor.
 * A failing callback quarantines this actor registration until restart. */
typedef u32 wwhd_actor_handle;
enum { WWHD_ACTOR_NEW=0, WWHD_ACTOR_RESTORED=1 };
enum { WWHD_ACTOR_TALK_BEGIN=0, WWHD_ACTOR_TALK_END=1, WWHD_ACTOR_TALK_CANCEL=2 };
enum { WWHD_ACTOR_SOURCE_LINK=1, WWHD_ACTOR_SOURCE_MOD=2, WWHD_ACTOR_SOURCE_OTHER=3 };
enum { WWHD_ACTOR_COLLISION_ENABLED=1, WWHD_ACTOR_PUSHABLE=2, WWHD_ACTOR_SCENE_OWNED=4, WWHD_ACTOR_FROZEN=8 };
enum { WWHD_WEAPON_OTHER=0, WWHD_WEAPON_SWORD=1, WWHD_WEAPON_BOOMERANG=2, WWHD_WEAPON_ARROW=3, WWHD_WEAPON_BOMB=4,
       WWHD_WEAPON_HOOKSHOT=5, WWHD_WEAPON_HAMMER=6, WWHD_WEAPON_GRAPPLE=7, WWHD_WEAPON_FIRE=8, WWHD_WEAPON_WIND=9 };
enum { WWHD_HIT_FROZEN=1, /* the actor was frozen when hit */ WWHD_HIT_ICE=2, /* ice bit 0x80000 (ice arrow, frost throw) */
       WWHD_HIT_FIRE=4, WWHD_HIT_LIGHT=8, WWHD_HIT_LINK=16 /* Link or one of his items */ };
typedef struct { f32 x,y,z; } wwhd_actor_vec3;
typedef struct {
    u32 size,version,sequence,attack_type,attack_power,source_kind;
    wwhd_actor_handle source_handle;
    wwhd_actor_vec3 position,reaction;
    u32 zone;   /* 0 = the body cylinder, 1..8 = a "body" hit zone (formerly reserved, zero on older hosts) */
    u32 weapon; /* WWHD_WEAPON_* from the attack type bits */
    u32 flags;  /* WWHD_HIT_* */
} wwhd_actor_hit_v1; /* 64 bytes; informational native hit, no combat damage API. */
typedef struct {
    u32 size,version,userdata_size;
    void (*create)(wwhd_actor_handle,void* userdata,u32 reason);
    void (*execute)(wwhd_actor_handle,void* userdata,f32 dt_seconds);
    void (*draw)(wwhd_actor_handle,void* userdata);
    void (*talk)(wwhd_actor_handle,void* userdata,u32 phase);
    void (*on_hit)(wwhd_actor_handle,void* userdata,const wwhd_actor_hit_v1* hit);
} wwhd_actor_behavior_v1; /* size=32, version=1, userdata_size=0..256. */
typedef struct {
    u32 size,version;
    wwhd_actor_vec3 position,rotation; /* rotation in degrees */
    f32 collision_radius,collision_height;
    u32 flags;
    char animation[36];
} wwhd_actor_state_v1; /* size=80, version=1 */
// Low-level native ACTR profile registration, startup only. Call from a
// GameMain (028EA120) entry hook before any native process allocation. The
// runtime copies the profile, five callbacks and name; the module stays loaded.
// profile points to the 0x30-byte native actor profile, whose method table has
// five caller-owned functions (create, delete, execute, isDelete, draw).
// Native base method pointers may be zero (filled by the runtime).
// IDs 01E4..7FCF only, no remapping/unregister; names 1..8 ASCII alnum/_ bytes.
// Returns ID, or -1 invalid, -2 collision, -3 closed, -4 unavailable, -5 full.
typedef struct {
    u32 size,version; // sizeof(...), 1
    const void* profile;
    char name[8];
    s32 argument; // -1..127
    u32 gba_name; // 0..255
} wwhd_native_actor_profile_v1;
s32 wwhd_native_actor_profile_register(const wwhd_native_actor_profile_v1*);
u32 wwhd_actor_register(const char* actor_id,const wwhd_actor_behavior_v1* behavior);
wwhd_actor_handle wwhd_actor_find(const char* actor_id); /* zero until create dispatch */
u32 wwhd_actor_get(wwhd_actor_handle,wwhd_actor_state_v1* state);
void* wwhd_actor_userdata(wwhd_actor_handle); /* valid only while the handle is live */
u32 wwhd_actor_set_position(wwhd_actor_handle,f32 x,f32 y,f32 z);
u32 wwhd_actor_set_rotation(wwhd_actor_handle,f32 x,f32 y,f32 z);
/* The model's scale from code, each axis 0.01..25.5, until it is set again (each step if it changes: a beam stretched to a
 * moving spot). 0 for an actor whose bodies follow its declared size (a world object, a fighter, a carried prop, one with
 * grapple points; the log says why) and while a scene or a carry has it. Its collision cylinder stays as set
 * (wwhd_actor_set_collision). docs/mod-sdk-v3.md "Scale from code". */
u32 wwhd_actor_set_scale(wwhd_actor_handle,f32 x,f32 y,f32 z);
u32 wwhd_actor_set_collision(wwhd_actor_handle,f32 radius,f32 height,u32 flags);
/* A lamp's lit spot, as the Forsaken Fortress's searchlights light the ground (the game's own directed light: the ground,
 * walls and Link inside the beam are lit, with their shading). The beam goes from the lens (x, y, z) to the spot on the
 * ground; `radius` (20..5000 units) is the lit disc's radius there; `rgb` 0xRRGGBB. Call it each step for each lamp: a
 * spot shows until the mod's next step. Up to 8 a step. 0 when refused (the log says why once).
 * docs/mod-sdk-v3.md "Light spots". */
u32 wwhd_light_spot(f32 lens_x,f32 lens_y,f32 lens_z,f32 spot_x,f32 spot_y,f32 spot_z,f32 radius,u32 rgb);
/* The same with a strength (0.1..4, 1 as wwhd_light_spot): how bright the pool is; the game's light takes its colour in
 * floats, so 2 lights twice as much. One call a lamp instead of two for a brighter pool. */
u32 wwhd_light_spot_strength(f32 lens_x,f32 lens_y,f32 lens_z,f32 spot_x,f32 spot_y,f32 spot_z,f32 radius,f32 strength,u32 rgb);
/* A data searchlight's state now (one of this mod's actors with a "searchlight", docs/mod-sdk-v3.md "Searchlights of
 * your own"): where its spot is, what it does (0 dark: out of its hours, stopped by its stops_on, or an event or demo runs;
 * 1 sweeping; 2 found: Link in its spot, or its catch runs) and its light 0..1 (it fades in and out over 13 steps, as the
 * fortress's lamps do). flags bit 0: the camera's eye is inside its beam (the beam is put away). Read-only, any time.
 * Set size and version; 0 for an actor without a searchlight or one not lit yet. */
typedef struct {
    u32 size,version;
    wwhd_actor_vec3 spot;
    u32 mode;
    f32 light;
    u32 flags;
} wwhd_searchlight_v1; /* size=32, version=1 */
u32 wwhd_searchlight_state(wwhd_actor_handle,wwhd_searchlight_v1* state);
/* A lamp's catch, as the Forsaken Fortress's searchlight catches Link (d_a_obj_search modeFind): the lamp (one of
 * this mod's actors) orders the fortress's catch event (Search_Light_Find; _With_Barrel with Link in a barrel, _Wall
 * with his back to a wall) with its camera; Link turns to face the lens; when the event ends the alarm SE 0x834 stops
 * (start it yourself when the light finds him) and Link goes to `stage` ("stage:<id>" of this mod's own stages, or a
 * game stage name) room / point. The stage needs the catch events: "search_events": true on a mod stage (or a caught
 * searchlight in it). Returns 0 (and logs why) when a catch or event already runs, Link isn't in the world, the lamp
 * isn't this mod's, or the stage has no catch events; 1 when the catch starts. */
u32 wwhd_search_find(wwhd_actor_handle lamp,f32 lens_x,f32 lens_y,f32 lens_z,const char* stage,u32 room,u32 point);
u32 wwhd_actor_set_animation(wwhd_actor_handle,const char* clip,f32 blend_seconds,u32 loop);
/* Clips from code (docs/mod-sdk-v3.md "Clips from code"). Frames count from 0, 30 to a second at speed 1, as authored.
 * wwhd_actor_play starts a clip at start_frame, blending from the pose shown now over blend_seconds (0..2); speed 0 holds,
 * below 0 plays backwards (from the end unless start_frame is above 0), -8..8. The clip that plays already goes on where it
 * is, at the new speed; WWHD_PLAY_RESTART starts it again. Refused (0) as wwhd_actor_set_animation is. The clip moves on
 * after execute: clip_get and clip_passed describe the last whole step. clip_passed is 1 in exactly one step each time the
 * clip reaches or passes `frame` (a loop's last frame is its frame 0); frames before start_frame don't count. */
#define WWHD_PLAY_LOOP 1u
#define WWHD_PLAY_RESTART 2u
u32 wwhd_actor_play(wwhd_actor_handle,const char* clip,f32 blend_seconds,f32 speed,f32 start_frame,u32 flags);
u32 wwhd_actor_play_speed(wwhd_actor_handle,f32 speed);
#define WWHD_CLIP_LOOP 1u
#define WWHD_CLIP_ENDED 2u    /* played once and standing on its last frame (backwards: its first) */
#define WWHD_CLIP_BLENDING 4u
typedef struct {
    u32 size,version; /* 64, 1 */
    f32 frame,last_frame,speed;
    u32 flags;
    char clip[40];
} wwhd_actor_clip_v1;
u32 wwhd_actor_clip_get(wwhd_actor_handle,wwhd_actor_clip_v1* state);
u32 wwhd_actor_clip_passed(wwhd_actor_handle,f32 frame);
/* Bones from code (docs/mod-sdk-v3.md "Bones from code"), for an actor of a skinned model. wwhd_actor_bone gives a bone's
 * number by its name (0: no such bone). wwhd_actor_pose sets up to 64 of them at once: each stays until it is set again
 * (flags 0 gives it back to the clip) or wwhd_actor_pose_clear, also in a scene, a freeze and a full state. Return 0 and change
 * nothing when a value is out of range. The poses must lie in the mod's own memory (static or wwhd_malloc), not on its stack.
 * Lengths are game units; wwhd/pose.h has the mathematics. */
#define WWHD_BONE_ROTATE 1u       /* rotation counts: a quaternion x, y, z, w */
#define WWHD_BONE_MOVE 2u         /* translation counts (within 10000) */
#define WWHD_BONE_SCALE 4u        /* scale counts (0..8); children are scaled with it, 0 hides them all */
#define WWHD_BONE_REPLACE 8u      /* instead of the clip's values; without it on top of them */
#define WWHD_BONE_ACTOR_SPACE 16u /* in the actor's own space (+z ahead, +y up); without it in the bone's own (a move: its parent's) */
typedef struct {
    u32 bone,flags;
    f32 weight;           /* 0 (only the clip) to 1 */
    f32 rotation[4];
    f32 translation[3];
    f32 scale;
} wwhd_bone_pose; /* 44 bytes */
u32 wwhd_actor_bone(wwhd_actor_handle,const char* name);
u32 wwhd_actor_pose(wwhd_actor_handle,const wwhd_bone_pose* poses,u32 count);
u32 wwhd_actor_pose_clear(wwhd_actor_handle);
/* A bone's place in the world: 3 rows of 4 (the last column is its position). In a `posed` callback it is this step's, with the
 * clip, the pose and the actor's place of this step; in execute it is the last step's. */
u32 wwhd_actor_bone_matrix(wwhd_actor_handle,u32 bone,f32 matrix[12]);
/* A behaviour with one more callback: `posed` is called every step after execute and after the bones are in place, before the
 * hit zones and the ride body are put on them: for what rides on a bone (a lamp, a switch, another actor). Don't move the actor
 * itself there. Register it with wwhd_actor_register(id,(const wwhd_actor_behavior_v1*)&behavior). */
typedef struct {
    wwhd_actor_behavior_v1 base; /* size=36, version=2 */
    void (*posed)(wwhd_actor_handle,void* userdata);
} wwhd_actor_behavior_v2;
/* Materials from code (docs/mod-sdk-v3.md "Detailed models"), for this actor of a skinned model only; `material` as it is
 * named in the GLB. Cheap enough for every step. They stay until changed, also in a scene, a freeze and a full state.
 * Return 0 for an unknown name, a value out of range or during draw.
 * color multiplies the texture (0..4 each, 1 as painted). glow: 0 lit by the room, 1 the texture's own colours whatever the
 * light, up to 4 brighter. texture: one of the model's manifest "textures" by its id; 0 gives the material its own back.
 * show 0 hides everything drawn with the material, and its shadow. */
u32 wwhd_actor_material_color(wwhd_actor_handle,const char* material,f32 red,f32 green,f32 blue);
u32 wwhd_actor_material_glow(wwhd_actor_handle,const char* material,f32 glow);
u32 wwhd_actor_material_texture(wwhd_actor_handle,const char* material,const char* texture_id);
u32 wwhd_actor_material_show(wwhd_actor_handle,const char* material,u32 shown);
/* Boss camera: this step the camera takes the game's camera type `camera_type` (its boss types "Boss01", "Boss02",
 * "Boss03", "WindBoss", "Amoss", ... follow from further away; NULL or "" keeps the room's) with this actor as its
 * target, and with WWHD_CAMERA_LOCK the game's forced lock-on keeps Link and the actor in view; the camera looks at
 * (x, y, z) in the actor's own space (game units; +z ahead, +y up; within 5000). Call it on every execute step to
 * keep it (a step without a call ends it); NULL type without WWHD_CAMERA_LOCK ends it now. Link's own lock-on (Z)
 * still wins while he holds it. Not during draw or a scene; 0 for an unknown type. */
#define WWHD_CAMERA_LOCK 1u
u32 wwhd_actor_camera_frame(wwhd_actor_handle,const char* camera_type,f32 x,f32 y,f32 z,u32 flags);
/* Points/state buffers must lie in this mod's region or its live actor userdata.
 * Paths use game units, 2..16 points, speed>0..1500, loop=0/1. Native collision
 * and ground checks can refuse movement. A quest place uses current-room X/Z. */
u32 wwhd_actor_walk(wwhd_actor_handle,const wwhd_actor_vec3* points,u32 count,f32 speed,u32 loop);
u32 wwhd_actor_walk_quest(wwhd_actor_handle,const char* quest_id,f32 speed);
u32 wwhd_actor_stop(wwhd_actor_handle);
/* Boss bodies (manifest "body", docs/mod-sdk-v3.md "Boss bodies"). Freeze stops the actor's runtime path,
 * look-at and animation (a declared freeze clip plays instead), tints it and makes a "when": "frozen" ride mesh
 * solid. seconds 0 thaws; otherwise 0 < seconds <= the declared max_seconds (default 60); a freeze never shortens
 * a longer running one. While frozen, walk and
 * set_animation are refused; set_position/set_rotation still work (the director moves a frozen body).
 * Mutations deny draw and scene-owned actors. Hit zones: bit i of mask = zone i+1 (all on at creation). */
u32 wwhd_actor_freeze(wwhd_actor_handle,f32 seconds);
/* As wwhd_actor_freeze, with this time's look instead of the manifest's "clip": a clip that plays in a loop while it is frozen,
 * or 0 to hold the pose it is in (its clip goes on from there at the thaw); the blend into the clip (0..2 s) and how long the frost
 * tint takes to come in (0..5 s). When it is frozen already only the time counts. */
u32 wwhd_actor_freeze_as(wwhd_actor_handle,f32 seconds,const char* clip,f32 blend_seconds,f32 tint_seconds);
/* Hit zones that hurt Link: from now on the zones of `mask` (bit i = zone i+1) are attack shapes too, damage 1..4 quarter hearts,
 * until it is called again; mask 0 ends it. They follow their bones, and don't attack while the actor is frozen or in a scene.
 * wwhd_actor_attack_result: what they did in the last step, the touched zones' bits and WWHD_ATTACK_BLOCKED when Link's shield
 * stopped it. Link is safe for a moment after a hit, as always. */
#define WWHD_ATTACK_BLOCKED 0x100u
u32 wwhd_actor_attack_zones(wwhd_actor_handle,u32 mask,u32 damage);
u32 wwhd_actor_attack_result(wwhd_actor_handle);
u32 wwhd_actor_frozen(wwhd_actor_handle); /* remaining frozen 30 Hz logic frames, 0 = not frozen */
u32 wwhd_actor_hit_zones(wwhd_actor_handle,u32 mask);
/* Zone events of other mods' bodies declared "shared": true (e.g. an item mod reacting to its throw). The event
 * lives only during the call. actor is the native actor address, valid only for wwhd_actor_freeze_shared during the
 * call or the same logic step. One listener per mod; 0 removes it. */
typedef struct {
    u32 size,version; /* 48, 1 */
    u32 actor,zone,weapon,attack_type,flags,sequence;
    wwhd_actor_vec3 position;
    u32 reserved;
} wwhd_actor_zone_event_v1;
u32 wwhd_actor_zone_listen(void (*listener)(const wwhd_actor_zone_event_v1* event));
u32 wwhd_actor_freeze_shared(u32 actor,f32 seconds);
/* One-shot native particles from the curated named list. The actor call takes
 * the current position of a live owned handle; the place call takes explicit
 * world XYZ in Link's current room. Neither follows the actor after emission.
 * Return 1 only when the native bank accepts the emitter. Both refuse Draw. */
u32 wwhd_actor_particle(wwhd_actor_handle,const char* effect,f32 scale,u32 alpha);
u32 wwhd_particle_at(const char* effect,f32 x,f32 y,f32 z,f32 scale,u32 alpha);
/* Shows one of this mod's manifest "actor_textures" (by its id) on one live native
 * actor the mod spawned, for that instance only. Admitted: Obj_Magmarock (0x2A)
 * whose parameter word has (params & 0x00FFFF00) == 0x00F10E00 or 0x00F10F00; the
 * texture replaces its declared sampler ("sampler": "_a0", the base colour, by
 * default; "_a1" the rock's second texture, the lava glow its material adds) in
 * all 12 materials, one texture
 * per sampler, called once per texture. Call it in the actor's
 * create, after the game's create returned 4 (cPhs_COMPLEATE) and before its first
 * execute/draw. The port re-binds it on every draw while the instance lives; after
 * a full-state load an instance restored from the state draws the game's texture.
 * Returns WWHD_ACTOR_TEXTURE_BOUND (1) or a refusal below; nothing is changed then.
 * Textures for the moving pieces and gates of mod stages (a target other than
 * Obj_Magmarock) are bound by the port itself; this call answers UNKNOWN for them. */
enum { WWHD_ACTOR_TEXTURE_BOUND=1, WWHD_ACTOR_TEXTURE_NOT_ADMITTED=0,
       WWHD_ACTOR_TEXTURE_UNKNOWN=-1, WWHD_ACTOR_TEXTURE_OUTSIDE_WINDOW=-2,
       WWHD_ACTOR_TEXTURE_LAYOUT=-3, WWHD_ACTOR_TEXTURE_UNAVAILABLE=-4,
       WWHD_ACTOR_TEXTURE_BUSY=-5 };
s32 wwhd_actor_texture_bind(u32 actor,const char* texture_id);
/* Combat is opt-in immutable manifest configuration. These additions preserve v1
 * behavior/hit/state layouts. on_hit remains informational; execute may poll. */
enum { WWHD_COMBAT_ALIVE=0, WWHD_COMBAT_FLINCH=1, WWHD_COMBAT_STUNNED=2,
       WWHD_COMBAT_DYING=3, WWHD_COMBAT_DEFEATED=4 };
enum { WWHD_COMBAT_FLAG_ALIVE=1, WWHD_COMBAT_FLAG_ATTACKING=2,
       WWHD_COMBAT_FLAG_SCENE_OWNED=4, WWHD_COMBAT_FLAG_QUARANTINED=8 };
enum { WWHD_COMBAT_REWARD_NONE=0, WWHD_COMBAT_REWARD_PENDING=1,
       WWHD_COMBAT_REWARD_CLAIMING=2, WWHD_COMBAT_REWARD_COMMITTED=3,
       WWHD_COMBAT_REWARD_FAILED=4 };
enum { WWHD_COMBAT_DROP_UNISSUED=0, WWHD_COMBAT_DROP_ISSUING=1,
       WWHD_COMBAT_DROP_QUEUED=2, WWHD_COMBAT_DROP_FAILED=3,
       WWHD_COMBAT_DROP_ADMITTED=4 };
typedef struct {
    u32 size,version,health,max_health,phase,flags,last_damage_sequence;
    u32 reward_status,native_drop_status;
    u32 invulnerability_frames,reaction_frames,attack_active_frames,attack_cooldown_frames;
    u32 reserved[3];
} wwhd_actor_combat_state_v1; /* 64 bytes. Initialize size=64, version=1. */
/* Output must be owned static/package memory or live owned actor userdata.
 * Failed queries leave the output unchanged. Queries are permitted in draw.
 * Frame counts round up and use native 30 Hz logic frames, never display frames. */
u32 wwhd_actor_combat_get(wwhd_actor_handle,wwhd_actor_combat_state_v1* state);
/* Begin uses the declared attack, fails while unavailable/leased/cooling down.
 * Cancel disables an attack without refunding its cooldown. Both deny draw.
 * Native queued heart status describes issuance, never successful pickup. */
u32 wwhd_actor_attack_begin(wwhd_actor_handle);
u32 wwhd_actor_attack_cancel(wwhd_actor_handle);


/* A scene music cue invokes this mod's real hook. A music step fails preflight
 * without one. RESTORE is sent once per distinct cue whose START or STOP callback
 * was invoked when the scene releases its lease, including failure/abort/load.
 * The callback owns playback through audio services
 * or authored game bindings; return nonzero only after handling the event. */
enum { WWHD_SCENE_MUSIC_START=0, WWHD_SCENE_MUSIC_STOP=1, WWHD_SCENE_MUSIC_RESTORE=2 };
u32 wwhd_scene_music_register(u32 (*callback)(const char* cue,u32 phase,u32 fade_frames,u32 stop_reason));
/* Plays one of this mod's data scenes (manifest "scenes", by id) from code, as the game's actors order an event
 * (fopAcM_orderOtherEvent): it waits for a talk, an event or another scene to end, then plays. 1 when it is queued;
 * 0 for an unknown id, a full queue or while a state loads. wwhd_scene_playing: 1 while one of this mod's scenes plays
 * or waits (id NULL: any of them; else that one). */
u32 wwhd_scene_play(const char* scene_id);
u32 wwhd_scene_playing(const char* scene_id);
void* memcpy(void* dst, const void* src, unsigned long n);
void* memmove(void* dst, const void* src, unsigned long n);
void* memset(void* dst, int v, unsigned long n);

/* Read-only port settings v1. Stable types; unknown keys and wrong types return 0.
 * Successful reads return bytes including the string terminator; short buffers
 * are unchanged. A null buffer with capacity 0 queries the required byte count.
 * Buffers and key strings must belong to this mod's code/data/heap region. */
#define WWHD_SETTING_API_VERSION 1
enum { WWHD_SETTING_STRING=1, WWHD_SETTING_BOOL=2, WWHD_SETTING_U32=3, WWHD_SETTING_F64=4 };
u32 wwhd_setting_get(const char* key,u32 type,void* buffer,u32 capacity);
/* Per-key observed revision, initially 1; 0 means absent. Compare for inequality. */
unsigned long long wwhd_setting_changed(const char* key);

/* HUD v2. Register from a game hook; callback receives a recording-list handle once
 * per logic step. Its immutable output is held for every presentation until the next
 * step. TV=0 (1280x720), DRC=1 (854x480), both=2 (TV coordinates scaled to each screen).
 * Element/text/path buffers must be static or allocated in this mod's heap. */
#define WWHD_HUD_API_VERSION 3
enum { WWHD_HUD_TV=0,WWHD_HUD_DRC=1,WWHD_HUD_BOTH=2 };
enum { WWHD_HUD_RECT=0,WWHD_HUD_TEXT=1,WWHD_HUD_IMAGE=2,WWHD_HUD_RECT_OUTLINE=3,
       WWHD_HUD_CIRCLE=4,WWHD_HUD_CIRCLE_OUTLINE=5,WWHD_HUD_LINE=6,WWHD_HUD_CLIP_PUSH=7,WWHD_HUD_CLIP_POP=8 };
enum { WWHD_HUD_CENTER=0,WWHD_HUD_TOP_LEFT=1,WWHD_HUD_TOP=2,WWHD_HUD_TOP_RIGHT=3,
       WWHD_HUD_LEFT=4,WWHD_HUD_RIGHT=5,WWHD_HUD_BOTTOM_LEFT=6,WWHD_HUD_BOTTOM=7,WWHD_HUD_BOTTOM_RIGHT=8 };
enum { WWHD_HUD_ALPHA=0,WWHD_HUD_ADDITIVE=1 };
enum { WWHD_HUD_PACKAGE=0,WWHD_HUD_DATA=1,WWHD_HUD_GAME=2 };
typedef struct {
    u32 kind,anchor,blend;
    f32 x,y,w,h,size,thickness,rotation;
    f32 u0,v0,u1,v1;
    u32 rgba,image;
    const char* text;
    u32 text_bytes;
} wwhd_hud_element;
/* x/y is the top-left except circles (center). w/h is extent, or signed line delta.
 * size is circle radius / text height. Rotation is radians about image center.
 * UVs are normalized subrect coordinates. rgba is RRGGBBAA. Set thickness>0.
 * v3: an image with u1 < u0 (or v1 < v0) is drawn mirrored on that axis (u0 = 1, u1 = 0: flipped left to
 * right), as the game mirrors half art. All four stay within 0..1. Older hosts drop the whole list for such an
 * element: draw mirrored only when wwhd_hud_mirrored_images() is nonzero. */
static inline u32 wwhd_hud_mirrored_images(void) {
    static u32 version;
    return wwhd_setting_get("hud.mirrored-images.version", WWHD_SETTING_U32, &version, 4) == 4 ? version : 0;
}
/* Text in the game's own fonts: set a text element's `image` to one of these (0: the port's font). The letters are read from the
 * running game, in its language. A text whose font lacks a character (or isn't loaded yet) is drawn in the port's font as a
 * whole, and so are lines past 16 different ones in one list or 256 bytes. Older ports ignore the field and draw every text in their own font:
 * wwhd_hud_game_font() is nonzero where the fonts work. */
enum { WWHD_HUD_FONT_PORT=0,WWHD_HUD_FONT_MESSAGE=0x464F4E01,WWHD_HUD_FONT_MENU=0x464F4E02 };
static inline u32 wwhd_hud_game_font(void) {
    static u32 version;
    return wwhd_setting_get("hud.game-font.version", WWHD_SETTING_U32, &version, 4) == 4 ? version : 0;
}
/* The width of one line of text (UTF-8, static or in this mod's heap) at a text size, in the units of the element; 0 when it
 * would be drawn in the port's font (a missing character, the font not loaded yet, an older port). From a game hook or the HUD
 * callback. */
static inline f32 wwhd_hud_text_width(u32 font,const char* text,u32 bytes,f32 size) {
    static struct { u32 size,version,font; const char* text; u32 bytes; f32 text_size,width; } q;
    q.size=sizeof q; q.version=1; q.font=font; q.text=text; q.bytes=bytes; q.text_size=size; q.width=0;
    return wwhd_setting_get("hud.text-width.v1", 9, &q, sizeof q) == sizeof q ? q.width : 0;
}
u32 wwhd_hud_register(void (*callback)(u32 list),u32 screen);
u32 wwhd_hud_emit(u32 list,const wwhd_hud_element* element);
/* v2: record CLIP_PUSH/CLIP_POP only through this service. PUSH uses x/y/w/h
 * and anchor, intersecting the screen and parent clip. Max depth 16; every push
 * must be popped in the same callback. Invalid nesting drops the whole list.
 * The element ABI remains 72 bytes. Importing this service makes an older host
 * refuse the module at load, rather than silently drawing without clipping. */
u32 wwhd_hud_clip(u32 list,const wwhd_hud_element* element);
/* PNG path relative to this package's assets/ or textures/, or this mod's Data folder.
 * WWHD_HUD_GAME: a texture of the game's own layout art, read from the player's installed 2D pack of
 * the running language: "<Layout>/<texture>" (e.g. "Map_00/MapShip_00^t"), optionally "#<material>" to
 * colour it with that material's black/white colours as the game does, and "@2".."@4" at the end to get it
 * enlarged that many times (Lanczos-3, sharpened; for small art drawn large). Older hosts return zero.
 * Returns an owned handle, zero on failure. Reuse handles between logic steps. */
u32 wwhd_hud_texture(u32 source,const char* path);
u32 wwhd_hud_release(u32 image);
/* Changes after full state load; old handles are invalid. Reload PNGs on a change. */
unsigned long long wwhd_hud_epoch(void);

#define WWHD_AUDIO_API_VERSION 1
#define WWHD_AUDIO_INVALID (-1)
#define WWHD_AUDIO_BUSY (-2)
#define WWHD_AUDIO_QUOTA (-3)
#define WWHD_AUDIO_CAPACITY 8192u
#define WWHD_AUDIO_MAX_SUBMIT 2048u
/* PCM stream v1: 48000 Hz, signed 16-bit guest-endian mono/stereo.
 * Handles are owned by the calling mod. Errors: -1 invalid/stale, -2 busy,
 * -3 quota. Submit accepts up to 2048 frames and returns accepted frames;
 * available reports free frames (capacity8192). Four streams/mod,32 total.
 * Epoch changes invalidate every handle; queues are not in save states.
 * No-audio mode drains on the AX producer clock. Output gain/mute is shared.
 */
s32 wwhd_audio_open(u32 rate,u32 channels);
s32 wwhd_audio_submit(u32 handle,const short* samples,u32 frames,u32 channels);
s32 wwhd_audio_available(u32 handle);
s32 wwhd_audio_close(u32 handle);
unsigned long long wwhd_audio_epoch(void);

/* Letters v1: a letter from the mod, delivered by the Rito postbox like the game's own mail.
 * letter_id: 1..32 of a-z 0-9 - _ . (unique within the mod). sender: up to 48 bytes, one line.
 * text: up to 1200 bytes of UTF-8 plain text, '\n' for line breaks, no other control codes.
 * The first call in a session keeps the text; the save file records whether the letter was
 * delivered and read, so calling again (every logic step is fine) never sends it twice.
 * Returns the letter's state in the current save file, or a negative error. */
#define WWHD_MAIL_API_VERSION 1
#define WWHD_MAIL_NONE 0     /* never sent to this save file */
#define WWHD_MAIL_WAITING 1  /* waiting in the postbox (handed out once Link has the Delivery Bag) */
#define WWHD_MAIL_READ 2     /* handed out and read */
#define WWHD_MAIL_INVALID (-1)
#define WWHD_MAIL_NO_ROOM (-2)  /* no save loaded, or its story record is full (19 entries) */
s32 wwhd_mail_send(const char* letter_id, const char* sender, const char* text);
s32 wwhd_mail_state(const char* letter_id);

/* Link's appearance v1: the colours of Link's hair, skin, eyes, tunic and its details in the save file played
 * (kept in that file's save when the game saves). A look is a record of 3..27 bytes:
 *   [1][slots: u16 big-endian, bit per slot][R G B for each slot set, in slot order]
 * slots: 0 hair, 1 skin, 2 eyes, 3 tunic and hat (also the island shirt), 4 undershirt, 5 trousers, 6 boots,
 * 7 belt buckle; a slot not set has the game's own colour, {1, 0, 0} is Link as the game has him.
 * get: copies the record into `out` (size at least WWHD_APPEARANCE_MAX) and returns its length.
 * set: takes a record; 0 done. open: asks for the port's colour page (Link in a close camera, the player
 * chooses each area's colour from presets with a live preview); it opens once Link can stand still (after a
 * talk has ended) and returns 0 when asked. All: WWHD_APPEARANCE_INVALID (-1) for a bad record or buffer,
 * WWHD_APPEARANCE_NOT_NOW (-2) with no save file played (or the page already open). */
#define WWHD_APPEARANCE_API_VERSION 1
#define WWHD_APPEARANCE_MAX 27
#define WWHD_APPEARANCE_INVALID (-1)
#define WWHD_APPEARANCE_NOT_NOW (-2)
#define WWHD_APPEARANCE_HAIR 0
#define WWHD_APPEARANCE_SKIN 1
#define WWHD_APPEARANCE_EYES 2
#define WWHD_APPEARANCE_TUNIC 3
#define WWHD_APPEARANCE_UNDERSHIRT 4
#define WWHD_APPEARANCE_TROUSERS 5
#define WWHD_APPEARANCE_BOOTS 6
#define WWHD_APPEARANCE_BUCKLE 7
s32 wwhd_appearance_get(u8* out, u32 size);
s32 wwhd_appearance_set(const u8* record, u32 size);
s32 wwhd_appearance_open(void);

/* Charts and markers v1: a chart from the mod with marked places, treated like the game's treasure
 * charts. The save file records whether Link owns the chart (give) and whether it is finished
 * (finish). The markers are session state: the mod places them (mark adds or moves). While the chart
 * is only owned, the sea chart shows nothing for it (like an owned treasure chart); once it is
 * finished, the game's red circle (the mark of a salvaged treasure) marks each marker's spot.
 * chart_id, marker_id: 1..32 of a-z 0-9 - _ . (chart IDs unique within the mod, marker IDs within the
 * chart). x, z: Great Sea world units (one square = 100000, square D4's center = 0, 0; x east, z
 * south). label: one line of UTF-8, up to 64 bytes, or NULL;
 * it names the marker for lists (a notebook, a minimap); the sea chart shows the circle only.
 * Results: the chart's state in the current save file, or a negative error. */
#define WWHD_CHART_API_VERSION 1
#define WWHD_CHART_NONE 0     /* not given to this save file */
#define WWHD_CHART_OWNED 1    /* Link has it: nothing on the sea chart yet */
#define WWHD_CHART_DONE 2     /* finished: the red circle marks its markers' spots */
#define WWHD_CHART_INVALID (-1)
#define WWHD_CHART_NO_ROOM (-2)  /* no save loaded or its record is full; or too many markers */
#define WWHD_CHART_ICON_STORY 0  /* the only icon for now */
#define WWHD_CHART_COLUMN_X(letter) ((f32)((letter) - 'D') * 100000.0f) /* column 'A'..'G' */
#define WWHD_CHART_ROW_Z(row) ((f32)((row) - 4) * 100000.0f)            /* row 1..7 */
s32 wwhd_chart_give(const char* chart_id);
s32 wwhd_chart_finish(const char* chart_id);
s32 wwhd_chart_state(const char* chart_id);
s32 wwhd_chart_mark(const char* chart_id, const char* marker_id, f32 x, f32 z, u32 icon, const char* label);
s32 wwhd_chart_unmark(const char* chart_id, const char* marker_id); /* NULL marker_id: all of the chart */

/* The story notebook v1: the port's quest journal. Link gets it with the Story Notebook package's letter
 * (wwhd_mail_send); it is kept in the Delivery Bag, and selecting it opens its page: one row per
 * quest with its next step, where, and status, and one quest the player may show on the sea chart.
 * Register the quest in every session (wwhd_quest_define, then the texts of its current step); the
 * save file records only the step reached, whether it is done and which quest is shown on the chart.
 * quest_id: 1..32 of a-z 0-9 - _ . (unique within the mod). Texts are UTF-8, one line unless noted;
 * NULL is empty. title: 1..48 bytes. reward: up to 96. condition: up to 96, NULL when the quest can
 * be started now (else the notebook says "Not yet available: <condition>"). next: up to 120 bytes,
 * one sentence. where: up to 48, the island or place. known: up to 600 bytes, '\n' allowed.
 * Results: the quest's state in the current save file, or a negative error. */
#define WWHD_QUEST_API_VERSION 1
#define WWHD_QUEST_NEW 0       /* not started in this save file (new, or not yet available) */
                               /* 1..254: the step reached ("in progress") */
#define WWHD_QUEST_DONE 255
#define WWHD_QUEST_INVALID (-1)
#define WWHD_QUEST_NO_ROOM (-2)   /* no save loaded or its story record is full; or too many quests */
s32 wwhd_quest_define(const char* quest_id, const char* title, const char* reward, const char* condition);
s32 wwhd_quest_step(const char* quest_id, u32 step, const char* next, const char* where); /* step 0: texts only */
s32 wwhd_quest_place(const char* quest_id, f32 x, f32 z);  /* the next step's place (wwhd_chart_* coordinates) */
s32 wwhd_quest_no_place(const char* quest_id);             /* the next step has no place on the chart */
s32 wwhd_quest_known(const char* quest_id, const char* known);
s32 wwhd_quest_portrait(const char* quest_id, const char* png_path); /* assets/ or textures/, up to 256 x 256 */
s32 wwhd_quest_done(const char* quest_id);
s32 wwhd_quest_state(const char* quest_id);
/* The quest's 8 flags (n 1..8), saved with the story progress: set_flag returns the new value (0/1),
 * flag the current one; WWHD_QUEST_INVALID / WWHD_QUEST_NO_ROOM as above. */
s32 wwhd_quest_set_flag(const char* quest_id, u32 n, s32 on);
s32 wwhd_quest_flag(const char* quest_id, u32 n);
/* A letter Link carries for the quest (shown in the Delivery Bag, never in the game's inventory):
 * carried 1 gives it, 0 takes it away. */
s32 wwhd_quest_carry(const char* quest_id, s32 carried);
/* Talking to a game resident: at `step`, while this quest is at that step and Link carries its
 * letter, talking to `resident` shows `lines` (UTF-8, up to three lines, 240 bytes) instead of the
 * resident's own line, takes the letter, gives `reward` (a rupee item 0x01..0x06, 0 none, through the
 * game's get-item scene) and the quest is done. When several quests want the resident, the one shown on the
 * chart talks first, else the one started first. `resident` is a
 * name from the NPC catalogue (docs/mod-sdk-v2.md), e.g. "windfall-um1"; an unknown name is
 * refused (WWHD_QUEST_INVALID). */
s32 wwhd_quest_talk(const char* quest_id, u32 step, const char* resident, const char* lines, u32 reward);

/* Mod items v1: items the mod declares in its manifest ("items": id, name, description, icon, stack,
 * use), kept in the Delivery Bag (its extra pages, or one of the game's places the player picks). The
 * save file's story block records how many Link has; nothing is written to the game's items, so a save
 * without the mod is a normal one. item_id: an id of the manifest's "items". A give shows the item's
 * caption with the game's small get jingle. Results: the count now (0..254), or a negative error. */
#define WWHD_ITEM_API_VERSION 1
#define WWHD_ITEM_INVALID (-1)     /* not an item of the manifest, or a count of 0 or over 254 */
#define WWHD_ITEM_NO_ROOM (-2)     /* no save loaded or its story block is full */
#define WWHD_ITEM_NOT_ENOUGH (-3)  /* take: Link has fewer */
s32 wwhd_item_give(const char* item_id, u32 count);  /* up to the item's "stack" */
s32 wwhd_item_take(const char* item_id, u32 count);
s32 wwhd_item_count(const char* item_id);
/* An item with "use": {"action": "event"}: how often the player used it (X, Y or R, or the bag) since
 * the last call (the count is read and cleared; at most 255). */
s32 wwhd_item_used(const char* item_id);
/* Item modes v1: an item of the manifest with "mode_of": {"item": "boomerang"} is a mode of the game's Boomerang, as
 * the Hero's Bow has its arrow types. Owning it (wwhd_item_give, a chest, a quest) unlocks the mode; it is never in
 * the bag. While Link aims the Boomerang, ZR ("Switch") switches its own mode and the unlocked ones in turn, and the
 * item's icon shows the mode's. Returns 1 while that mode is on, 0 while it is not (or is locked), negative for an
 * id that is no mode of this mod. The mod does what the mode does. */
s32 wwhd_item_mode_is(const char* item_id);

/* A pane of the game's own layout art (see WWHD_HUD_GAME): centre and size in the layout's root
 * coordinates (+y up; parents' translation and scale applied, rotation not), its own Z rotation in
 * degrees, alpha, and for a picture pane its first texture's name (without ".bflim").
 * Returns 1 when found; 0 for a missing pane or an older host. Read it once, it doesn't change. */
typedef struct {
    u32 version, flags; /* flags: 1 visible (with its parents), 2 picture pane */
    f32 x, y, w, h, rotation;
    u32 alpha;
    char texture[32];
} wwhd_game_pane;
#ifdef __cplusplus
static_assert(sizeof(wwhd_game_pane) == 64, "wwhd_game_pane layout");
#else
_Static_assert(sizeof(wwhd_game_pane) == 64, "wwhd_game_pane layout");
#endif
/* Structured query type 6: key "layout-pane:<Layout>/<pane>" (at most 63 bytes). The key
 * "layout-texture:<Layout>/<texture>" instead checks that a texture exists without loading it:
 * flags 4, w/h its size. */
static inline u32 wwhd_game_pane_get(const char* key, wwhd_game_pane* pane) {
    return wwhd_setting_get(key, 6, pane, sizeof(*pane)) == sizeof(*pane);
}
/* The game's own text of a layout (v3): key "layout-message:<Layout>/<label>" (at most 63 bytes), a label of the
 * layout's message file, e.g. "layout-message:DungeonMapUp_00/T_FloorU_00_2F", in the language the game runs in.
 * UTF-8 with its NUL; the game's control codes (colours, icons) left out, line breaks kept as '\n'. Returns the
 * bytes written with the NUL, or 0 (missing label, a text of 4 KiB or more, a buffer too small: then it is unchanged;
 * older hosts). A null buffer with capacity 0 gives the size. The text doesn't change while the game runs: read
 * it once and keep it. wwhd_game_messages() is nonzero on hosts with this query. */
static inline u32 wwhd_game_message_get(const char* key, char* buffer, u32 capacity) {
    return wwhd_setting_get(key, WWHD_SETTING_STRING, buffer, capacity);
}
static inline u32 wwhd_game_messages(void) {
    static u32 version;
    return wwhd_setting_get("layout-message.version", WWHD_SETTING_U32, &version, 4) == 4 ? version : 0;
}

/* Optional current-room map from a mod stage. Returns 1 with a 808-byte output,
 * 0 for no map or an older host. Call in a HUD callback. cached_revision is zero
 * after an epoch change or release. A changed revision creates an owned HUD image;
 * release the old one. Otherwise image is zero and the caller keeps its image.
 * Markers are already compass/chest filtered. No game-owned pointers are exposed. */
typedef struct {
    u32 version, image, revision;
    s32 floor;
    f32 bounds[4];
    u32 marker_count, reserved;
    struct { f32 x, z; u32 kind; } markers[64]; /* 1 chest, 2 boss door */
} wwhd_dungeon_room;
/* Optional native map/HUD bridge v1. Default helpers return -1 on old hosts,
 * including with older installers. Query the unsigned capability first. */
#define WWHD_MAP_HUD_API_VERSION 1
#define WWHD_MAP_HUD_UNSUPPORTED (-1)
#define WWHD_MAP_HUD_INVALID (-2)
#define WWHD_MAP_HUD_BUSY (-3)
#define WWHD_MAP_HUD_PHASE (-4)
typedef struct {u32 size,version;f32 x,y,w,h;} wwhd_boat_compasses_rect;
/* Default helpers use the existing optional query transport, including with
 * older installers. DIRECT_IMPORTS is for bindings using translator >=0.3. */
#ifdef WWHD_MAP_HUD_DIRECT_IMPORTS
s32 wwhd_hud_boat_compasses(u32 replace);
s32 wwhd_hud_boat_compasses_rect(wwhd_boat_compasses_rect* out);
s32 wwhd_map_chart_selected(void);
s32 wwhd_map_chart_select(u32 native_chart_index);
s32 wwhd_map_chart_cancel(void);

#else
static inline s32 wwhd_map_hud_request(u32 action,u32 argument,wwhd_boat_compasses_rect* rect) {
    static struct {u32 size,version,action,argument;s32 result;f32 x,y,w,h;} request;
    request.size=36;request.version=1;request.action=action;request.argument=argument;
    if(wwhd_setting_get("native-map-hud.v1",7,&request,36)!=36)return WWHD_MAP_HUD_UNSUPPORTED;
    if(rect&&request.result==1){rect->x=request.x;rect->y=request.y;rect->w=request.w;rect->h=request.h;}
    return request.result;
}
static inline s32 wwhd_hud_boat_compasses(u32 replace){return wwhd_map_hud_request(1,replace,0);}
static inline s32 wwhd_hud_boat_compasses_rect(wwhd_boat_compasses_rect* out){
    if(!out||out->size!=24||out->version!=1)return WWHD_MAP_HUD_INVALID;
    return wwhd_map_hud_request(2,0,out);
}
static inline s32 wwhd_map_chart_selected(void){return wwhd_map_hud_request(3,0,0);}
static inline s32 wwhd_map_chart_select(u32 index){return wwhd_map_hud_request(4,index,0);}
static inline s32 wwhd_map_chart_cancel(void){return wwhd_map_hud_request(5,0,0);}
#endif

#ifdef __cplusplus
static_assert(sizeof(wwhd_dungeon_room) == 808, "wwhd_dungeon_room layout");
#else
_Static_assert(sizeof(wwhd_dungeon_room) == 808, "wwhd_dungeon_room layout");
#endif
/* Enemy variants for guest mods v1 (docs/mod-stages.md "Enemy variants for guest mods"): which actor of a mod stage's
 * manifest a game actor is, so a mod that changes an enemy finds its own variant ("rime" ChuChu, "astromancer"
 * Wizzrobe, "star_gyre" Peahat) where the parameter word has no free byte. Pass the actor's address (the `this` of its
 * create or execute hook). Returns 1 (found: the fields are filled), 0 (not an actor of a mod stage's manifest, or Link
 * isn't in one), -1 (an older host). Names are NUL-terminated; switches 0xFF none. Game thread (hooks). */
typedef struct {
    u32 size, version;          /* 224, 1 */
    u32 actor;                  /* in: the actor's address */
    s32 result;                 /* out: 1 found */
    s32 room;                   /* its room */
    u32 appears_on_switch;      /* its "appears_on_switch" (a Star Gyre's, a Wizzrobe's) */
    u32 wakes_on_switch;        /* an Armos's "wakes_on_switch" */
    f32 leash_m;                /* a Star Gyre's "leash_m" (0 none) */
    char kind[24], variant[24]; /* "chuchu", "rime" (the kind's default when the manifest names none) */
    char id[36], stage[36];     /* the manifest's actor id, its stage's id */
    char mod[72];               /* the package that declares the stage */
} wwhd_stage_actor_tag_v1;
static inline s32 wwhd_stage_actor_tag(u32 actor, wwhd_stage_actor_tag_v1* out) {
    out->size = sizeof(*out); out->version = 1; out->actor = actor; out->result = 0;
    if (wwhd_setting_get("mod-stage.actor-tag.v1", 8, out, sizeof(*out)) != sizeof(*out)) return -1;
    return out->result;
}
#ifdef __cplusplus
static_assert(sizeof(wwhd_stage_actor_tag_v1) == 224, "wwhd_stage_actor_tag_v1 layout");
#else
_Static_assert(sizeof(wwhd_stage_actor_tag_v1) == 224, "wwhd_stage_actor_tag_v1 layout");
#endif
/* Structured query type 5 on the existing optional settings/query transport.
 * Hosts predating this key/type return zero without touching the output. */
static inline u32 wwhd_dungeon_room_get(wwhd_dungeon_room* room, u32 cached_revision) {
    room->revision = cached_revision;
    return wwhd_setting_get("mod-stage.current-room-map", 5, room, sizeof(*room)) == sizeof(*room);
}
