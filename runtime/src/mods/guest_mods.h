// Mod SDK v2 runtime. Guest modules load only at startup, through the mod manager's trust flow.
#pragma once
#include <memory>
namespace story_game_pieces {struct BuiltSet;}
#include <cstdint>
#include <array>
#include <functional>
#include <memory>
#include "guest_identity.h"
#include "mod_json.h"
#include <string>
#include "story_native_refresh_dispatch_guard.h"
#include "story_native_manager_cancel_dispatch_guard.h"
struct Cpu;
namespace input { struct PadState; }
namespace story_record_keys { struct Owner; }
namespace story_native_event_depth {class Tracker;struct Call;}
namespace story_native_outer_return {class OuterReturn;}
namespace story_native_restore_resume {class Boundary;}
namespace guestmods {
// The editor's check of a "game_clips" model against the game's model (guest_mods.cpp; game_clips.py --check):
// 0 fine (result: the tool's JSON), 1 a problem (why), -1 not checked here (why).
int check_game_clips(const std::string& glb, const std::string& archive, const std::string& game_model, std::string& result,
                     std::string& why);
// Internal observer capability only; registration does not install hooks, change
// owners, publish native events or enable any public route. Immutable once set.
// Resolver is pure/noexcept and supplies a persistent Tracker and fresh native
// identity for an actual outer; false means ordinary unobserved delegation.
using NativeEventObserver=bool(*)(const Cpu*,uint32_t,story_native_event_depth::Tracker*&,story_native_event_depth::Call&) noexcept;
bool register_native_event_observer(NativeEventObserver);
// Synchronous post-dispatch private cleanup boundary; no public activation.
using NativeOuterReturnCallback=void(*)(Cpu*,const story_native_outer_return::OuterReturn&) noexcept;
bool register_native_outer_return_callback(NativeOuterReturnCallback);
// Provisional Draining tracker only, from the genuine post-restore boundary
// and actual sealed observer/routes. Never supplies a ready native lease.
std::unique_ptr<story_native_event_depth::Tracker>acquire_native_restore_tracker(
 const story_native_restore_resume::Boundary&,Cpu*);
// Same genuine CameraRun route before delegation or after exactly one completed original.
bool native_camera_run_original_current(const Cpu*,const story_native_event_depth::Tracker&) noexcept;
bool native_camera_run_original_pending(const Cpu*,const story_native_event_depth::Tracker&) noexcept;
// Private WAIT route capability. Install once before guest threads start, after
// all regular guest/port hooks have been registered. `next` runs the prior
// known world-actors replacement (including its staff-candidate filter) or
// the native original exactly once. A route
// may call it itself, or return Delegate to have the runner call it.
inline constexpr uint32_t kNativeWaitRouteCount=21;
enum class NativeWaitDecision { Delegate, Handled };
using NativeWaitNext = std::function<void()>;
using NativeWaitDispatch = NativeWaitDecision (*)(Cpu*,uint32_t,
                                                   const NativeWaitNext&);
struct NativeWaitRouteCoverage {
    uint32_t requested{}, installed{}, world_actors_composed{};
    bool certified{};
    uint32_t notebook_composed{};
    // Host-only identities of the three certified outer route trampolines.
    // Never persist these addresses in guest memory or a snapshot.
    std::array<uint64_t,3> outer_owner{};
};
bool install_native_wait_routes(NativeWaitDispatch);
bool routes_owned();
NativeWaitRouteCoverage native_wait_route_coverage();
bool hooks_built();  // marker registered by the running generated game code, never the setting
// Live features (guest_live.h; Mod SDK, QoL track M0)
// a finger change on the TV picture (layout units): the mod whose claim has it (queued for the next pad read), -1
// none (the port's own rules have it)
int touch_route(uint32_t kind, float x, float y);
// a pinch change (guestlive::kPinch with the spread now / at its start, or kPinchEnd) at (x, y) (layout units: the
// wheel's pointer; ignored while a mod has the finger): the mod that gets it, -1 none (the port's own pinch has it)
int touch_pinch(uint32_t kind, float scale, float x, float y);
bool touch_claimed_at(float x, float y);  // any thread
// the GamePad's finger (VPADRead, before the port's own rules): a finger landing in a mod's GamePad claim goes to that mod
// (queued for pad_filter) and not to the port or the game until it lifts
void gamepad_touch(input::PadState& p, bool repeat);
bool touch_claims();                      // a mod claims some part of the picture now
// the game's controller reads (VPADRead / KPADReadEx, after the port's own filters): the mods' touch callbacks
// for the queued fingers, then their input filters in load order; `repeat`: interpolation's repeated read (nothing)
void pad_filter(Cpu* c, input::PadState& p, bool repeat);
inline constexpr uint32_t kRegionStart=0x7F000000,kRegionSize=0x01000000;
std::vector<ModIdentity> enabled_mods();
// the installed packages with story records or stages (story_record_keys.h: their record keys, from the manifest),
// in load order; portable save states say with it whose progress they hold
std::vector<story_record_keys::Owner> story_record_owners();
void init(); // after dispatch::init, before guest threads start
// Called for each loaded package with world content or quests (the world editor's inspector); set before init.
using PackageObserver=void(*)(const std::string& mod,const std::string& name,const std::string& dir,const mods::json::Value& manifest);
void set_package_observer(PackageObserver observer);
// What a package's start-up couldn't prepare ("Model pond-s1: is not ready: <reason>"): those models' actors are not in the
// game; the game goes on.
std::vector<std::string> world_model_notes(const std::string& mod);
// A code mod has stopped the game's camera for a shot of its own (dCamera_c::Stop; Start gives it back): which mod and
// which call. False: none.
bool code_camera(std::string& mod,std::string& call);
// World editor: prepares an imported model of `mod` (its manifest entry) for the game; `archive` names it.
bool editor_prepare_model(const std::string& mod,const std::string& package_dir,const std::string& data_dir,const mods::json::Value& model,std::string& archive,std::string& why);
// World editor: makes an imported "game_clips" model's copy of the game's archive (game_clips.py) and registers it
// (game_archive_copies.h), so a demo's model actor plays its clips without a restart. Any thread but the game's.
bool editor_prepare_game_clips(const std::string& mod,const std::string& package_dir,const std::string& data_dir,const mods::json::Value& entry,std::string& why);
// The world editor's island building (any thread but the game's: it runs the building converter): the
// set of piece `id` built into `cache_dir` (story_game_pieces::build); throws with a player-facing reason.
std::shared_ptr<const story_game_pieces::BuiltSet> editor_build_piece(const std::string& id,const std::string& cache_dir);
// The world editor: a kit model (a manifest model entry of kind "kit") built from the player's game files, as load_world builds
// it; any thread but the game's. Throws std::runtime_error with the converter's reason.
std::shared_ptr<const story_game_pieces::BuiltSet> editor_build_kit_model(const std::string& mod,const std::string& package_dir,const std::string& data_dir,const mods::json::Value& entry);
void logic_service(Cpu* cpu); // once per game logic pass, never interpolation-only
void light_spots_draw(Cpu* cpu); // at Link's draw: the mods' light spots of the last step (wwhd_light_spot)
void frame(uint64_t step); // original full-step clock
void draw_frame(Cpu* cpu,uint64_t executed_step); // once per actual logic pass
void state_loaded(); // discard host HUD lists and texture handles after a full state load
void service(Cpu* cpu); // at the frame boundary (main thread, other threads idle): story layouts' builds after a load
}
