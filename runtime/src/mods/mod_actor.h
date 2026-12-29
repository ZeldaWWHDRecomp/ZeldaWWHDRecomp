#pragma once
#include "story_world_manifest.h"
#include <functional>
#include <cstddef>
#include <array>
#include <vector>
#include <initializer_list>
#include <string>
#include <memory>
#include "story_world_collision_mesh.h"
#include "story_world_placement.h"
#include "mod_actor_look.h"
#include "mod_actor_clip.h"
#include "mod_actor_pose.h"
struct Cpu;
namespace mod_actor {
inline constexpr uint16_t kProfile=0x7FFE,kWorldProfile=0x7FF6;
inline constexpr bool own_profile(uint16_t profile){return profile==kProfile||profile==kWorldProfile;}
inline constexpr uint32_t kScratchBytes=4096;
inline constexpr uint32_t kInstanceBytes=0x1120;
using PlacementProvider=std::function<story_world_placement::Index(const std::string&,int)>;
void configure_world_objects(const std::string& game_directory,PlacementProvider={});
// `geometry`: the collision to check instead of the actor's own (the editor's water tool: a body not made yet).
bool world_object_query(const std::string& mod,const story_notebook::ManifestActor&,bool wireframe,mods::json::Value&,std::string& why,
                        std::shared_ptr<const story_world_collision::mesh::Mesh> geometry=nullptr);
// The ground of the declared static world objects of `stage` (their own collision: island grounds, terraces, piers,
// buildings; not bodies of water) under each of `above`: the highest at or below each point. False: none anywhere.
// The editor removed (true) or restored (false) the actor of `token`: its own collision is no ground for object_grounds.
void set_removed(uint32_t token,bool removed);
bool object_grounds(const std::string& stage,const std::vector<story_notebook::WorldPoint>& above,std::vector<float>& heights,std::vector<bool>& found);
// The height range of a room's own collision (its triangles' lowest and highest point, world space), from the
// player's stage files: the game looks for a body of water only within it. False: unknown for that room.
bool room_height_range(const std::string& stage,int room,float& low,float& high,std::string& why);
bool register_collision(const std::string& mod,const std::string& model,std::shared_ptr<const story_world_collision::mesh::Mesh>);
// whether a model of `mod` has its collision registered (register_collision)
bool has_collision(const std::string& mod,const std::string& model);
// A code mod's actor holds the game's camera (wwhd_actor_camera_frame): its mod and actor id, the camera type index
// (camera::NoType: the room's own) and the forced lock-on. False: none. Game thread.
bool camera_framed(std::string& mod,std::string& actor,uint32_t& type,bool& lock);
// What code can do with a skinned model: its bones, its materials (`slots`: the model's native materials drawn with it, `look`:
// how it looks from the start) and the extra textures of a "detail": "high" one (`offset`: from the first native material), `ramps`: its look::kRamps light ramps.
struct ModelRig {std::vector<std::string> joint_names;std::vector<int> joint_parents;std::vector<bool> joint_look_compatible;
    struct Material {std::string name;std::vector<unsigned> slots;look::Material look;};
    struct Texture {std::string id;int32_t offset=0;};
    std::vector<Material> materials;std::vector<Texture> textures;std::vector<int32_t> ramps;bool high=false;float reach=0;  // reach: how far the skin is from its bones at most
    std::vector<bool> joint_step;  // keyed STEP in a clip (a face's painted states): never crossfaded at a clip change
};
struct Identity {std::string mod,id;uint32_t token=0,process_id=0;};
struct State {
    story_notebook::WorldPoint position,rotation;float collision_radius=0,collision_height=0;
    bool collision_enabled=true,pushable=false,scene_owned=false,frozen=false;std::string animation;float animation_frame=0;
};
struct MotionState {
    std::array<story_notebook::WorldPoint,16> points{};unsigned count=0,next=0;
    float speed=100;bool loop=false,finished=false,enabled=false;
    bool bounce=false,reverse=false,pauses=false,waiting=false;unsigned timer=0;  // back and forth; strolling pauses (mod_actor_motion.h Pauses)
};
enum class BehaviorEvent:uint32_t {CreateNew,CreateRestored,Execute,Draw,TalkBegin,TalkEnd,TalkCancel,Hit,Destroy,Posed};  // Posed: this step's bones are in place
// zone: 0 the body cylinder, 1..8 a body hit zone (mod_actor_body); weapon and flags: mod_actor_body::Weapon / HitFlag
struct Hit {uint32_t sequence=0,attack_type=0,attack_power=0,source_kind=0,source_process_id=0;story_notebook::WorldPoint position,reaction;uint32_t zone=0,weapon=0,flags=0;};
struct CombatState {
    uint32_t health=0,max_health=0,phase=0,flags=0,last_damage_sequence=0,reward_status=0,native_drop_status=0;
    uint32_t invulnerability_frames=0,reaction_frames=0,attack_active_frames=0,attack_cooldown_frames=0;
};
bool combat_snapshot(Cpu*,const Identity&,CombatState&);
bool attack_begin(Cpu*,const Identity&);
bool attack_cancel(Cpu*,const Identity&);
void quarantine_combat(Cpu*,const Identity&);
enum class CombatReward {Committed,AlreadyDone,Failed};
using CombatRewardSink=std::function<CombatReward()>;
// Called only by the actor's existing owned native talk start/resume branch.
// The returned text and completion are latched until its genuine native END.
struct TalkSelection {std::string lines;std::function<void()> completed;};
using TalkProvider=std::function<bool(uint32_t actor,bool resumed,TalkSelection&)>;
bool set_talk_provider(const std::string&mod,const std::string&id,TalkProvider);

bool set_combat_reward(const std::string& mod,const std::string& id,CombatRewardSink);
bool set_carry_break(const std::string& mod,const std::string& id,std::function<bool()>);
using BehaviorSink=std::function<void(Cpu*,uint32_t,BehaviorEvent,const Hit*)>;
void set_behavior_sink(BehaviorSink);
// Why an actor could not be created (its archive did not load, the game heap or the mod budget refused its model): the
// world editor says it, so a placement that is not in the game is never silent. Game thread.
using CreateFailureSink=std::function<void(const std::string& mod,const std::string& id,const std::string& why)>;
void set_create_failure_sink(CreateFailureSink);
uint32_t declaration_token(const std::string& mod,const std::string& id);
bool identify(Cpu*,uint32_t actor,Identity&);
uint32_t resolve(Cpu*,const Identity&);
bool snapshot(Cpu*,const Identity&,State&);
bool set_position(Cpu*,const Identity&,story_notebook::WorldPoint);
bool set_rotation(Cpu*,const Identity&,story_notebook::WorldPoint);
bool set_collision(Cpu*,const Identity&,float radius,float height,bool enabled,bool pushable);
// The model's scale from code, each axis 0.01..25.5 (world_manifest::kMaxActorScale), until it is set again (wwhd_actor_set_scale).
// Refused (and logged once per actor) for an actor whose bodies follow its declared size: a world object (its collision
// mesh is built at that scale), a fighter or a carried prop (their hit and carry bodies), one with grapple points; and
// while a scene or a carry has it. The collision cylinder (radius, height) stays as set: wwhd_actor_set_collision.
// scale_refusal: why `scale` can't be given to an actor declared as `spec` (nullptr: it can).
inline const char* scale_refusal(const story_notebook::ManifestActor& spec,story_notebook::WorldPoint scale){
    for(const float v:{scale.x,scale.y,scale.z})if(!(v>=0.01f&&v<=story_notebook::world_manifest::kMaxActorScale))return "each axis is 0.01 to 25.5";
    if(spec.world_object())return "a world object's collision mesh is built at its declared scale";
    if(spec.combat_enabled)return "a fighter's hit bodies follow its declared size";
    if(spec.carry_enabled)return "a carried prop's body follows its declared size";
    if(!spec.grapple_points.empty())return "its grapple points are placed at its declared scale";
    return nullptr;
}
bool set_scale(Cpu*,const Identity&,story_notebook::WorldPoint);
bool has_animation(Cpu*,const Identity&,const std::string& clip);
bool set_animation(Cpu*,const Identity&,const std::string& clip,float blend_frames=6,bool loop=true);
// Clips from code (mod_actor_clip.h): blend, speed (frames a logic step, negative plays backwards), start frame; the same
// clip again only with `restart`. Refused as set_animation. clip_passed: did the last logic step reach or pass `frame`?
struct ClipPlay {float blend_frames=6,speed=1,start=0;bool loop=true,restart=false;};
struct ClipState {std::string clip;float frame=0,end=0,speed=1;bool loop=false,ended=false,blending=false;};
bool play_clip(Cpu*,const Identity&,const std::string& clip,const ClipPlay&);
bool clip_speed(Cpu*,const Identity&,float speed);
bool clip_state(Cpu*,const Identity&,ClipState&);
bool clip_passed(Cpu*,const Identity&,float frame);
// Bones moved by code (mod_actor_pose.h): what is set stays until changed, also in a scene, a freeze and full states. False (and
// nothing is changed) when one of them is out of range. bone_index: 0 unknown, else index + 1. bone_matrix: the world matrix
// last computed: this step's from the Posed event on, for an actor with a pose or that event, else the last draw's.
unsigned bone_index(Cpu*,const Identity&,const std::string& name);
bool set_pose(Cpu*,const Identity&,const std::vector<std::pair<unsigned,pose::Bone>>&);
bool clear_pose(Cpu*,const Identity&);
bool bone_matrix(Cpu*,const Identity&,unsigned bone,std::array<float,12>&);
bool set_pose_notifications(const std::string& mod,const std::string& id,bool);
// The look of one of the model's materials for this actor (mod_actor_look.h): false for an unknown material or texture or a
// value out of range. An empty texture id gives the material its own back. Allowed at any time but during draw.
bool material_colour(Cpu*,const Identity&,const std::string& material,float red,float green,float blue);
bool material_glow(Cpu*,const Identity&,const std::string& material,float glow);
bool material_texture(Cpu*,const Identity&,const std::string& material,const std::string& texture);
bool material_show(Cpu*,const Identity&,const std::string& material,bool shown);
// The looks are written where the game refreshes a model's material values (native_texture_refresh.h): needed when a
// skinned model is declared. material_refreshed is the observer.
bool skinned_declared();
void material_refreshed(Cpu*,uint32_t model);
// The boss camera (mod_actor_camera.h): this step the camera takes the game's camera type `type` ("" keeps the
// room's) with the actor as its target, and/or the forced lock-on (lock), looking at `local` (a point in the actor's
// space); asked again every step, or it ends. No type and no lock ends it now. False: unknown type, bad point.
bool camera_frame(Cpu*,const Identity&,const std::string& type,story_notebook::WorldPoint local,bool lock);
uint32_t hit_event_address(Cpu*,const Identity&);
uint32_t userdata_address(Cpu*,const Identity&);
uint32_t behavior_handle(Cpu*,const Identity&);
bool set_behavior_handle(Cpu*,const Identity&,uint32_t);
bool set_hit_notifications(const std::string& mod,const std::string& id,bool);
// Boss bodies (mod_actor_body.h): freeze for `seconds` (0 thaws; at most the declared max_seconds), the remaining
// frozen logic frames, which hit zones take hits (bit i = zone i+1). Refused for actors without a body or freeze.
bool freeze(Cpu*,const Identity&,float seconds);
// As freeze, with how it looks this time instead of the manifest's clip: a clip that plays while it is frozen, or an empty one to
// hold the pose it is in; the frost comes in over tint_frames. Ignored (only the time counts) when it is frozen already.
struct FreezeLook {std::string clip;float blend_frames=0;uint32_t tint_frames=0;};
bool freeze_as(Cpu*,const Identity&,float seconds,const FreezeLook&);
// The zones of `mask` hurt Link by `damage` quarter hearts (1..4) until changed (mod_actor_body.h set_attack); what they did in
// the last step (attack_done).
bool attack_zones(Cpu*,const Identity&,uint32_t mask,uint32_t damage);
uint32_t attack_done(Cpu*,const Identity&);
uint32_t frozen_frames(Cpu*,const Identity&);
bool set_hit_zones(Cpu*,const Identity&,uint32_t mask);
// Another mod's view of a "shared" body: its native actor address (from a zone event) only.
bool shared_body(uint32_t actor);
bool freeze_shared(Cpu*,uint32_t actor,float seconds);
// Zone hits of shared bodies, before the owner's on_hit (guest_mods: the zone listeners). Game thread.
using ZoneSink=std::function<void(Cpu*,uint32_t actor,const Hit&)>;
void set_zone_sink(ZoneSink);
bool get_motion(Cpu*,const Identity&,MotionState&);
bool set_motion(Cpu*,const Identity&,const MotionState&);
bool start_path(Cpu*,const Identity&,const std::vector<story_notebook::WorldPoint>&,float speed,bool loop=false);
bool stop_path(Cpu*,const Identity&);
// the editor changed a live actor's declared path only: its walk takes the new route in place (the next
// point kept in range); false when the actor is busy (a scene, carried) or not this declaration's
bool reload_path(uint32_t actor,uint32_t token);
bool begin_scene(Cpu*,const Identity&,uint32_t lease);
bool end_scene(Cpu*,const Identity&,uint32_t lease);
bool scene_path(Cpu*,const Identity&,uint32_t lease,const std::vector<story_notebook::WorldPoint>&,float speed);
bool scene_rotation(Cpu*,const Identity&,uint32_t lease,story_notebook::WorldPoint degrees);
// restart: from the clip's start even when it plays now (a demo's clip at its frame); otherwise a clip already playing
// in the same mode goes on
bool scene_animation(Cpu*,const Identity&,uint32_t lease,const std::string&,float blend_frames=6,bool loop=true,bool restart=false);
// a demo track's pose for this frame (position, rotation in degrees) under the scene lease
bool scene_pose(Cpu*,const Identity&,uint32_t lease,story_notebook::WorldPoint position,story_notebook::WorldPoint degrees);
// the actor's J3D model (its joints carry other demo actors), or 0
uint32_t model_address(Cpu*,const Identity&);
// Startup-private provisional declarations cannot escape through installed services.
size_t checkpoint();
void rollback(size_t) noexcept;
void configure(void(*original)(Cpu*,uint32_t),uint32_t(*call)(Cpu*,uint32_t,std::initializer_list<uint32_t>),uint32_t scratch,uint32_t grapple_storage=0);
// Declaration tokens go into native create parameters; they remain stable across state loads.
uint32_t declare(const std::string& mod,const story_notebook::ManifestActor&,const std::string& archive,int resource_index,std::function<void()> talked,
                 story_notebook::WorldPoint minimum={-50,0,-50},story_notebook::WorldPoint maximum={50,200,50},
                 bool skinned=false,std::vector<std::string> clips={},ModelRig rig={});
// World editor (live reload): the declaration `token` takes a changed spec and model; the actor is
// created again by its owner. Same checks as declare; combat and carry actors are refused (they take
// effect after a restart). False leaves the declaration unchanged; apply=false only checks.
bool redeclare(uint32_t token,const story_notebook::ManifestActor&,const std::string& archive,int resource_index,
               story_notebook::WorldPoint minimum,story_notebook::WorldPoint maximum,bool skinned,std::vector<std::string> clips,ModelRig rig,bool apply=true);
// Internal collision-free distant/coast variants; never exposed as behaviour callbacks.
bool visual_role(uint32_t token,bool distant);
// Game pieces (story_game_pieces.h): a set archive holds one model per piece part (resource slot i+1 is
// models[i]) and the texture animations of animated parts (slot models.size()+1+j is animations[j], loaded
// as <name>.btk); a piece's declaration names its first model's slot, and its second model, the light set
// of each part (settingTevStruct BG types 1..4) and its second model's animation slot (an island's moving
// water) are registered here. Before install or on the game thread.
// light 0: an object's light at the actor's place on the actors' draw lists (a kit model's own-texture part); animated: the
// part (0, 1) the animation slot plays on.
struct PieceDraw {int second_index=-1;int light[2]={1,4};int animation=-1;int animated=1;};
bool register_piece_set(const std::string& archive,std::vector<std::string> models,std::vector<std::string> animations={});
bool set_piece_draw(const std::string& archive,int index,PieceDraw);
bool owns_visual(uint32_t actor,uint32_t token);
// World editor: the profile is installed, so declare() may add actors while the game runs (their
// records are in place for all 128 declarations).
bool live_ready();
// --editor: the profile is installed even when no package declares a model actor, so the first model
// actor or island building placed in the editor appears at once. Call before install(); never without --editor.
void editor_enable();
void heap_sample(Cpu*); // WWHD_MOD_ACTOR_HEAPS=1 only: logs the game heaps' free bytes per stage and room
bool install(const std::function<std::string(uint32_t)>& replaced_by,const std::function<void(uint32_t,void(*)(Cpu*))>& replace);
void state_loaded();
// tests: whether room `room`'s scene is there (the game's room status table and scene search otherwise); nullptr: the game's
void set_room_scene_check(bool(*check)(Cpu*,int));
bool talking(uint32_t actor);
bool failed(uint32_t declaration_token);
void retry(uint32_t declaration_token);
}
