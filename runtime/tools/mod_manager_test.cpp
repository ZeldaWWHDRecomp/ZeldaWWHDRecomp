// Standalone host-side tests; no game files, player settings or guest code needed.
#include "mods/achievements_host.h"
#include "mods/manager.h"
#include "mods/mods.h"
#include "mods/mouse_wheel.h"
#include "mods/climb.h"
#include "overlay/hostui.h"
#include <cassert>
#include <cstdlib>
#include <cmath>
#include <map>
#include <string>

namespace {
bool state[7]{};
float speed = 1, sensitivity = .15f, first_person_scale = 1.f;
std::map<std::string,std::string> preferences;
int reads = 0, writes = 0;
void env(const char* key, const char* value) {
#ifdef _WIN32
    _putenv_s(key, value ? value : "");
#else
    if (value) setenv(key,value,1); else unsetenv(key);
#endif
}
}
namespace mods {
static int target_letterbox = 0;
int targeting_letterbox_mode() { return target_letterbox; }
void set_targeting_letterbox_mode(int value) { if (value >= 0 && value <= 2) target_letterbox = value; }
bool letterbox_while_targeting() { return target_letterbox == 0; }
void set_letterbox_while_targeting(bool on) { target_letterbox = on ? 0 : 1; }
static bool ff_on = false, ff_mute = true;
static unsigned ff_rate = 2;
static uint32_t ff_button = 0x40;
bool skip_on = false;
bool cutscene_skip() { return skip_on; } void set_cutscene_skip(bool on) { skip_on = on; }
bool fast_forward() { return ff_on; } void set_fast_forward(bool on) { ff_on = on; }
unsigned fast_forward_rate() { return ff_rate; }
void set_fast_forward_rate(unsigned r) { if (r >= 2 && r <= 4) ff_rate = r; }
uint32_t fast_forward_button() { return ff_button; }
void set_fast_forward_button(uint32_t b) { if (valid_fast_forward_button(b)) ff_button = b; }
bool fast_forward_mute() { return ff_mute; } void set_fast_forward_mute(bool on) { ff_mute = on; }

static bool lock_on_enabled = false, lock_on_cycle = true;
static float lock_on_multiplier = 1.f;
bool extended_lock_on() { return lock_on_enabled; }
void set_extended_lock_on(bool on) { lock_on_enabled = on; }
float lock_on_range() { return lock_on_multiplier; }
void set_lock_on_range(float f) { if (std::isfinite(f) && f >= 1 && f <= 3) lock_on_multiplier = f; }
bool lock_on_cycling() { return lock_on_cycle; }
void set_lock_on_cycling(bool on) { lock_on_cycle = on; }

static bool move_on = false;
static float move_land = 1.5f, move_swim = 1.25f, move_seconds = 5.f, move_cooldown = 3.f;
static int move_mode = (int)MoveMode::kHold;
static int move_anim = (int)MoveAnim::kNative;
static uint32_t move_button = 0x40000;
bool move_speed() { return move_on; } void set_move_speed(bool on) { move_on = on; }
float move_speed_land_factor() { return move_land; } void set_move_speed_land_factor(float f) { if (f >= 1 && f <= 4) move_land = f; }
float move_speed_swim_factor() { return move_swim; } void set_move_speed_swim_factor(float f) { if (f >= 1 && f <= 4) move_swim = f; }
float move_speed_stamina_seconds() { return move_seconds; } void set_move_speed_stamina_seconds(float s) { if (s >= 0 && s <= 60) move_seconds = s; }
float move_speed_cooldown_seconds() { return move_cooldown; } void set_move_speed_cooldown_seconds(float s) { if (s >= 0 && s <= 60) move_cooldown = s; }
MoveMode move_speed_mode() { return (MoveMode)move_mode; } void set_move_speed_mode(MoveMode m) { move_mode = (int)m; }
MoveAnim move_speed_anim() { return (MoveAnim)move_anim; } void set_move_speed_anim(MoveAnim a) { move_anim = (int)a; }
uint32_t move_speed_button() { return move_button; } void set_move_speed_button(uint32_t b) { if (b && !(b & (b - 1))) move_button = b; }
static bool move_bar = true;
bool move_speed_bar() { return move_bar; } void set_move_speed_bar(bool on) { move_bar = on; }

static bool camera_items = false;
bool camera_directed_items() { return camera_items; } void set_camera_directed_items(bool b) { camera_items=b; }
bool direct_camera() { return state[0]; } void set_direct_camera(bool b) { state[0]=b; }
bool mouse_camera() { return state[1]; } void set_mouse_camera(bool b) { state[1]=b; }
// the Mouse wheel choice as mods.cpp keeps it (mouse_wheel.h); state[2] mirrors First person
static int wheel_mode = mouse_wheel::kDefault;
int mouse_wheel_mode() { return wheel_mode; } void set_mouse_wheel_mode(int m) { wheel_mode = m; state[2] = m == mouse_wheel::kFirstPerson; }
bool mouse_wheel_owned() { return mouse_wheel::owns_wheel(wheel_mode); }
bool first_person_wheel() { return wheel_mode == mouse_wheel::kFirstPerson; }
void set_first_person_wheel(bool b) { set_mouse_wheel_mode(mouse_wheel::from_switch(wheel_mode, b)); }
bool climb_enabled() { return state[3]; } void set_climb_enabled(bool b) { state[3]=b; }
bool quick_doors() { return state[4]; } void set_quick_doors(bool b) { state[4]=b; }
static int door_mode_v = 0; static bool doors_by_a = false;
DoorMode door_mode() { return DoorMode(door_mode_v); } void set_door_mode(DoorMode m) { door_mode_v = int(m); }
bool walk_doors_by_a() { return doors_by_a; } void set_walk_doors_by_a(bool b) { doors_by_a = b; }
bool fast_scenes() { return state[5]; } void set_fast_scenes(bool b) { state[5]=b; }
static bool instant = false, no_pauses = false;
bool instant_text() { return instant; } void set_instant_text(bool b) { instant=b; }
bool no_text_pauses() { return no_pauses; } void set_no_text_pauses(bool b) { no_pauses=b; }
static bool fix_bugs = true;
bool fix_game_bugs() { return fix_bugs; } void set_fix_game_bugs(bool b) { fix_bugs=b; }
bool quick_use() { return state[6]; } void set_quick_use(bool b) { state[6]=b; }
static float quick_speed = 1.f;
float quick_use_speed() { return quick_speed; }
void set_quick_use_speed(float f) { if (f == 1.f || f == 1.25f || f == 1.5f) quick_speed = f; }
void set_camera_speed(float f) { speed=f; }
void set_mouse_sensitivity(float f) { sensitivity=f; }
float mouse_first_person_scale() { return first_person_scale; }
void set_mouse_first_person_scale(float f) { first_person_scale=f; }
}
// the built-in Achievements (mods/achievements.cpp)
namespace achievements {
static bool ach_on = false;
static Settings ach_settings;
bool enabled() { return ach_on; } void set_enabled(bool b) { ach_on = b; }
Settings settings() { return ach_settings; } void set_settings(const Settings& s) { ach_settings = s; }
}
// the built-in Game progress (mods/game_progress.cpp)
namespace game_progress {
static bool gp_on = false, gp_screen = false;
bool enabled() { return gp_on; } void set_enabled(bool b) { gp_on = b; }
bool on_screen() { return gp_screen; } void set_on_screen(bool b) { gp_screen = b; }
}
namespace hostui {
bool get(const char* k, std::string& value) {
    ++reads; auto it=preferences.find(k);
    if(it==preferences.end()) return false;
    value=it->second;return true;
}
void set(const char* k, const std::string& value) { ++writes;preferences[k]=value; }
}
static std::map<std::string,double> remembered;
static bool builtin_change_permitted = true;
namespace mods::packages {
bool builtin_change_allowed(const std::string&,bool,std::string& error) {
    if (builtin_change_permitted) return true;
    error = "Restart before changing a save-profile dependency"; return false;
}
void remember_builtin(const std::string&,bool) {}
void remember_option(const std::string& id,double value) { remembered[id]=value; }
void remember_option(const std::string&,const std::string&) {}
}
int main() {
    using namespace mods::manager;
    env("WWHD_NO_HOST_INPUT",nullptr);
    for(const auto& entry:entries()) env(entry.startup_env,nullptr);
    env("WWHD_MOD_CAMERA_SPEED",nullptr);env("WWHD_MOD_MOUSE_SENS",nullptr);
    env("WWHD_MOD_MOVE_FACTOR",nullptr);env("WWHD_MOD_MOVE_SWIM",nullptr);env("WWHD_MOD_MOVE_STAMINA",nullptr);
    assert(entries().size()==28);  // with cutscene-skip, camera-directed-items (#203), quick-use (#196), leaf-rise, instant-text, no-text-pauses, game-progress, achievements, classic-wind-waker and fix-game-bugs
    // Fix original game bugs (#336): on by default, saved like the others, the start-up switch wins
    assert(find("fix-game-bugs") && std::string(find("fix-game-bugs")->category)=="Game" && find("fix-game-bugs")->default_enabled);
    assert(mods::fix_game_bugs());
    load_saved(); assert(mods::fix_game_bugs());
    assert(set_enabled("fix-game-bugs",false) && !mods::fix_game_bugs() && preferences["mod.fix-game-bugs.enabled"]=="0");
    mods::set_fix_game_bugs(true);  // (a new start: the switch starts on and reads the settings)
    load_saved(); assert(!mods::fix_game_bugs());
    assert(set_enabled("fix-game-bugs",true) && mods::fix_game_bugs() && preferences["mod.fix-game-bugs.enabled"]=="1");
    preferences.erase("mod.fix-game-bugs.enabled");
    // Classic Wind Waker (Speedrun, #405; the real switch of mods/speedrun.cpp): off by default, saved, back after a
    // restart, the start-up switch wins
    assert(find("classic-wind-waker") && std::string(find("classic-wind-waker")->category)=="Speedrun");
    assert(!find("classic-wind-waker")->default_enabled && !mods::classic_wind_waker());
    load_saved(); assert(!mods::classic_wind_waker());
    assert(set_enabled("classic-wind-waker",true) && mods::classic_wind_waker() && preferences["mod.classic-wind-waker.enabled"]=="1");
    mods::set_classic_wind_waker(false);  // (a new start: the switch starts off and reads the settings)
    load_saved(); assert(mods::classic_wind_waker());
    mods::set_classic_wind_waker(false); env("WWHD_MOD_CLASSIC_TACT","0");
    load_saved(); assert(!mods::classic_wind_waker());
    env("WWHD_MOD_CLASSIC_TACT",nullptr);
    load_saved(); assert(mods::classic_wind_waker());
    assert(set_enabled("classic-wind-waker",false) && !mods::classic_wind_waker() && preferences["mod.classic-wind-waker.enabled"]=="0");
    load_saved(); assert(!mods::classic_wind_waker());
    // the round-trip test aid switches it as the Settings window does (saved)
    env("WWHD_TEST_BUILTIN_SET","classic-wind-waker=1"); load_saved();
    assert(mods::classic_wind_waker() && preferences["mod.classic-wind-waker.enabled"]=="1");
    env("WWHD_TEST_BUILTIN_SET","classic-wind-waker=0"); load_saved();
    assert(!mods::classic_wind_waker() && preferences["mod.classic-wind-waker.enabled"]=="0");
    env("WWHD_TEST_BUILTIN_SET","classic-wind-waker=on"); load_saved(); assert(!mods::classic_wind_waker());  // (ignored)
    env("WWHD_TEST_BUILTIN_SET",nullptr);
    preferences.erase("mod.classic-wind-waker.enabled");
    assert(find("leaf-rise") && !find("leaf-rise")->default_enabled);
    assert(find("instant-text") && !find("instant-text")->default_enabled && find("no-text-pauses"));
    assert(find("camera-directed-items") && find("quick-use"));
    // Game progress: off by default, its switch and its on-screen option saved like the others'
    env("WWHD_MOD_PROGRESS_ON_SCREEN",nullptr);
    assert(find("game-progress") && std::string(find("game-progress")->category)=="Game" && !find("game-progress")->default_enabled);
    assert(!game_progress::enabled() && !game_progress::on_screen());
    preferences["mod.game-progress.on-screen"]="1"; preferences["mod.game-progress.enabled"]="1";
    load_saved(); assert(game_progress::on_screen() && game_progress::enabled());
    assert(set_enabled("game-progress",false) && !game_progress::enabled() && preferences["mod.game-progress.enabled"]=="0");
    preferences.erase("mod.game-progress.on-screen"); preferences.erase("mod.game-progress.enabled"); game_progress::set_on_screen(false);
    // Achievements: off by default; its options read from the settings (the pop-up's volume within 0..1)
    assert(find("achievements") && std::string(find("achievements")->category)=="Game" && !find("achievements")->default_enabled);
    preferences["mod.achievements.volume"]="0.25"; preferences["mod.achievements.with-cheats"]="1"; preferences["mod.achievements.link"]="0";
    load_saved();
    assert(achievements::settings().volume==0.25f && achievements::settings().with_cheats && !achievements::settings().link && achievements::settings().popup);
    preferences["mod.achievements.volume"]="7"; load_saved(); assert(achievements::settings().volume==0.25f);  // (out of range: kept)
    for (const char* k : {"mod.achievements.volume","mod.achievements.with-cheats","mod.achievements.link"}) preferences.erase(k);
    achievements::set_settings({});
    for(const auto& option:traversal_options()) env(option.startup_env,nullptr);
    env("WWHD_MOD_LOCK_ON_RANGE",nullptr);env("WWHD_MOD_LOCK_ON_CYCLING",nullptr);
    assert(find("target-letterbox") && find("target-letterbox")->default_enabled);
    assert(find("story-system") && find("story-system")->default_enabled && find("story-system")->restart_required);  // on, as it starts
    assert(mods::letterbox_while_targeting());
    preferences["mod.target-letterbox.enabled"] = "0";
    load_saved(); assert(!mods::letterbox_while_targeting());
    assert(set_enabled("target-letterbox", true));
    assert(preferences["mod.target-letterbox.enabled"] == "1");
    env("WWHD_TARGET_LETTERBOX", "0");
    mods::set_letterbox_while_targeting(false);
    load_saved(); assert(!mods::letterbox_while_targeting());
    env("WWHD_TARGET_LETTERBOX", nullptr);
    load_saved(); assert(mods::letterbox_while_targeting());
    // Old false means enemy-only; the new choice survives preference reloads.
    preferences["mod.target-letterbox.enabled"] = "0";
    preferences["mod.target-letterbox.mode"] = "2";
    load_saved(); assert(mods::targeting_letterbox_mode() == 2);
    preferences["mod.target-letterbox.enabled"] = "1";
    load_saved(); assert(mods::targeting_letterbox_mode() == 0);
    env("WWHD_TARGET_LETTERBOX_MODE", "2");
    mods::set_targeting_letterbox_mode(2);
    load_saved(); assert(mods::targeting_letterbox_mode() == 2);
    env("WWHD_TARGET_LETTERBOX_MODE", nullptr);
    preferences.erase("mod.target-letterbox.mode");
    load_saved(); assert(mods::targeting_letterbox_mode() == 0);
    assert(find("lock-on") && std::string(find("lock-on")->name)=="Extended enemy lock-on");
    assert(std::string(find("lock-on")->category)=="Gameplay");
    assert(!mods::extended_lock_on() && mods::lock_on_range()==1.f && mods::lock_on_cycling());
    assert(find("camera-directed-items") && !mods::camera_directed_items());
    preferences["mod.camera-directed-items.enabled"]="1";
    load_saved(); assert(mods::camera_directed_items());
    mods::set_camera_directed_items(false); env("WWHD_MOD_CAMERA_DIRECTED_ITEMS","0");
    load_saved(); assert(!mods::camera_directed_items());
    env("WWHD_MOD_CAMERA_DIRECTED_ITEMS",nullptr);
    preferences.erase("mod.camera-directed-items.enabled");
    assert(set_enabled("camera-directed-items",true)); assert(mods::camera_directed_items());
    disable_all(); assert(!mods::camera_directed_items() && !mods::classic_wind_waker());
    load_saved(); for(bool on:state) assert(!on); // stock defaults stay off
    assert(!mods::ladder_speed() && !mods::sidle_speed() && !mods::sail_speed() && !mods::auto_wind());
    // Quick doors' mode (Faster by default, Walk through) and walk-through doors opening with A (off by default)
    env("WWHD_MOD_DOOR_MODE",nullptr);env("WWHD_MOD_WALK_DOORS_A",nullptr);
    assert(mods::door_mode()==mods::kDoorFaster && !mods::walk_doors_by_a());
    preferences["mod.quick-doors.mode"]="walk";preferences["mod.quick-doors.by-a"]="1";
    load_saved();assert(mods::door_mode()==mods::kDoorWalk && mods::walk_doors_by_a());
    preferences["mod.quick-doors.mode"]="sideways";preferences["mod.quick-doors.by-a"]="yes";
    load_saved();assert(mods::door_mode()==mods::kDoorWalk && mods::walk_doors_by_a());  // invalid values: unchanged
    preferences["mod.quick-doors.mode"]="faster";preferences["mod.quick-doors.by-a"]="0";
    env("WWHD_MOD_DOOR_MODE","walk");env("WWHD_MOD_WALK_DOORS_A","1");
    load_saved();assert(mods::door_mode()==mods::kDoorWalk && mods::walk_doors_by_a());  // the start-up switches win
    env("WWHD_MOD_DOOR_MODE",nullptr);env("WWHD_MOD_WALK_DOORS_A",nullptr);
    load_saved();assert(mods::door_mode()==mods::kDoorFaster && !mods::walk_doors_by_a());
    preferences.erase("mod.quick-doors.mode");preferences.erase("mod.quick-doors.by-a");
    env("WWHD_MOD_QUICK_USE_SPEED",nullptr);
    assert(mods::quick_use_speed()==1.f);
    load_saved();assert(mods::quick_use_speed()==1.f);
    for (const char* value : {"1", "1.25", "1.5", "1.500000"}) {
        preferences["mod.quick-use.speed"]=value;load_saved();
        assert(mods::quick_use_speed()==std::strtof(value,nullptr));
    }
    for (const char* value : {"", "invalid", "nan", "inf", "0", "2", "1.2", "1.25000001", "1.5junk"}) {
        preferences["mod.quick-use.speed"]=value;load_saved();assert(mods::quick_use_speed()==1.5f);
    }
    preferences["mod.quick-use.speed"]="1.25";
    for (const char* override : {"1", "1.25", "1.5", "invalid"}) {
        env("WWHD_MOD_QUICK_USE_SPEED",override);load_saved();assert(mods::quick_use_speed()==1.5f);
    }
    env("WWHD_MOD_QUICK_USE_SPEED",nullptr);load_saved();assert(mods::quick_use_speed()==1.25f);
    const auto* quick=find("quick-use");assert(quick);
    assert(std::string(quick->name)=="Quick-use locked items");
    assert(std::string(quick->startup_env)=="WWHD_MOD_QUICK_USE");
    preferences["mod.quick-use.enabled"]="invalid";load_saved();assert(!mods::quick_use());
    preferences["mod.quick-use.enabled"]="1";load_saved();assert(mods::quick_use());
    mods::set_quick_use(false);env("WWHD_MOD_QUICK_USE","0");load_saved();assert(!mods::quick_use());
    preferences["mod.quick-use.enabled"]="0";mods::set_quick_use(true);
    env("WWHD_MOD_QUICK_USE","1");load_saved();assert(mods::quick_use());
    env("WWHD_MOD_QUICK_USE",nullptr);load_saved();assert(!mods::quick_use());
    assert(set_enabled("quick-use",true)&&mods::quick_use());
    assert(preferences["mod.quick-use.enabled"]=="1");
    preferences["mod.wall-climb.enabled"]="1";
    preferences["mod.quick-doors.enabled"]="invalid";
    preferences["mod.direct-camera.speed"]="1.5";
    preferences["mod.mouse-camera.sensitivity"]="nan";
    load_saved();assert(state[3]);assert(!state[4]);assert(speed==1.5f);assert(sensitivity==.15f);
    // the mouse sensitivity reaches 1 degree per point (was 0.30); First-person sensitivity 0.25x..4x; the env wins
    preferences["mod.mouse-camera.sensitivity"]="0.8";preferences["mod.mouse-camera.first-person"]="2.5";
    load_saved();assert(sensitivity==.8f&&first_person_scale==2.5f);
    preferences["mod.mouse-camera.sensitivity"]="1.2";preferences["mod.mouse-camera.first-person"]="5";
    load_saved();assert(sensitivity==.8f&&first_person_scale==2.5f);  // out of range: kept
    preferences["mod.mouse-camera.sensitivity"]="0.05";preferences["mod.mouse-camera.first-person"]="0.2";
    load_saved();assert(sensitivity==.8f&&first_person_scale==2.5f);
    preferences["mod.mouse-camera.first-person"]="0.25";env("WWHD_MOD_MOUSE_FP","1");
    load_saved();assert(first_person_scale==2.5f);  // WWHD_MOD_MOUSE_FP overrides the saved choice
    env("WWHD_MOD_MOUSE_FP",nullptr);load_saved();assert(first_person_scale==.25f);
    preferences.erase("mod.mouse-camera.first-person");sensitivity=.15f;first_person_scale=1.f;
    preferences["mod.mouse-camera.sensitivity"]="nan";
    // Explicit zero and nonzero overrides both prevent loading saved state.
    state[3]=false;env("WWHD_CLIMB","0");load_saved();assert(!state[3]);
    preferences["mod.direct-camera.enabled"]="0";
    state[0]=true;env("WWHD_MOD_DIRECT_CAMERA","1");load_saved();assert(state[0]);
    assert(set_enabled("quick-doors",true));assert(state[4]);
    assert(preferences["mod.quick-doors.enabled"]=="1");
    int prior=writes;assert(!set_enabled("unknown",true));assert(writes==prior);
    assert(set_enabled("move-speed",true));assert(mods::move_speed());
    disable_all();for(bool on:state) assert(!on);assert(!mods::move_speed());
    for(const auto& entry:entries()) assert(preferences[std::string("mod.")+entry.id+".enabled"]=="0");
    preferences["mod.fast-forward.rate"] = "3";
    preferences["mod.fast-forward.button"] = "32";
    preferences["mod.fast-forward.mute"] = "0";
    load_saved();
    assert(mods::fast_forward_rate() == 3 && mods::fast_forward_button() == 32 && !mods::fast_forward_mute());
    env("WWHD_MOD_FF_RATE", "4");
    preferences["mod.fast-forward.rate"] = "2";
    load_saved(); assert(mods::fast_forward_rate() == 3); // environment owns startup rate
    env("WWHD_MOD_FF_RATE", nullptr);
    preferences["mod.fast-forward.button"] = "32768"; // A cannot answer prompts as boost
    preferences["mod.fast-forward.rate"] = "nan";
    load_saved(); assert(mods::fast_forward_rate() == 3 && mods::fast_forward_button() == 32);
    assert(set_enabled("fast-forward", true) && mods::fast_forward());
    disable_all(); assert(!mods::fast_forward());
    // The run/swim options round-trip, and a pre-split setting's single factor feeds both states.
    preferences["mod.move-speed.land"] = "2.5";
    preferences["mod.move-speed.swim"] = "1";
    preferences["mod.move-speed.stamina"] = "8";
    preferences["mod.move-speed.cooldown"] = "5";
    preferences["mod.move-speed.mode"] = "1";
    preferences["mod.move-speed.anim"] = "dash";
    preferences["mod.move-speed.button"] = "65536";
    preferences["mod.move-speed.bar"] = "0";
    load_saved();
    assert(!mods::move_speed_bar());
    preferences["mod.move-speed.bar"] = "maybe";  // not a saved checkbox value: keeps the setting
    mods::set_move_speed_bar(true); load_saved(); assert(mods::move_speed_bar());
    preferences["mod.move-speed.bar"] = "1";
    preferences["mod.move-speed.button"] = "2147483648";  // "Roll, then hold A"
    load_saved(); assert(mods::move_speed_button() == mods::kMoveButtonRollA);
    preferences["mod.move-speed.button"] = "65536";
    load_saved();
    assert(mods::move_speed_land_factor() == 2.5f && mods::move_speed_swim_factor() == 1.f);
    assert(mods::move_speed_stamina_seconds() == 8.f && mods::move_speed_mode() == mods::MoveMode::kToggle);
    assert(mods::move_speed_cooldown_seconds() == 5.f);
    assert(mods::move_speed_anim() == mods::MoveAnim::kDash);
    assert(mods::move_speed_button() == 65536);
    preferences.erase("mod.move-speed.land");
    preferences.erase("mod.move-speed.swim");
    preferences["mod.move-speed.factor"] = "3";
    load_saved();
    assert(mods::move_speed_land_factor() == 3.f && mods::move_speed_swim_factor() == 3.f);
    // The traversal mods (#95, #96): switches and their factors round-trip; out-of-range values are ignored.
    for(const char* id:{"ladder-speed","sidle-speed","sail-speed","auto-wind"}) assert(set_enabled(id,true));
    assert(mods::ladder_speed() && mods::sidle_speed() && mods::sail_speed() && mods::auto_wind());
    disable_all(); assert(!mods::ladder_speed() && !mods::sidle_speed() && !mods::sail_speed() && !mods::auto_wind());
    assert(mods::ladder_speed_factor()==1.5f && mods::sidle_speed_factor()==1.5f);  // defaults once switched on
    assert(mods::sail_speed_normal_factor()==1.5f && mods::sail_speed_swift_factor()==1.5f);
    preferences["mod.ladder-speed.factor"]="2";
    preferences["mod.sidle-speed.factor"]="9";      // out of range: ignored
    preferences["mod.sail-speed.normal"]="1.25";
    preferences["mod.sail-speed.swift"]="nan";
    load_saved();
    assert(mods::ladder_speed_factor()==2.f && mods::sidle_speed_factor()==1.5f);
    assert(mods::sail_speed_normal_factor()==1.25f && mods::sail_speed_swift_factor()==1.5f);
    set_traversal_option("ladder-speed.factor",2.5f);
    assert(mods::ladder_speed_factor()==2.5f && remembered["ladder-speed.factor"]==2.5);
    assert(std::stof(preferences["mod.ladder-speed.factor"])==2.5f);
    set_traversal_option("sail-speed.swift",2.5f);
    assert(mods::sail_speed_swift_factor()==2.5f && remembered["sail-speed.swift"]==2.5);
    assert(std::stof(preferences["mod.sail-speed.swift"])==2.5f);
    set_traversal_option("sidle-speed.factor",7.f);  // clamped by the setter, saved as applied
    assert(mods::sidle_speed_factor()==3.f && remembered["sidle-speed.factor"]==3.0);
    env("WWHD_MOD_LADDER_FACTOR","1");preferences["mod.ladder-speed.factor"]="3";
    load_saved(); assert(mods::ladder_speed_factor()==2.5f);  // the environment owns startup values
    env("WWHD_MOD_LADDER_FACTOR",nullptr);
    // Jump anywhere: off by default; its options round-trip; invalid buttons are ignored.
    assert(!mods::jump_anywhere() && !mods::double_jump() && !mods::no_auto_jump() && mods::jump_button()==0x20);
    assert(set_enabled("jump-anywhere",true) && mods::jump_anywhere() && preferences["mod.jump-anywhere.enabled"]=="1");
    preferences["mod.jump-anywhere.double"]="1";preferences["mod.jump-anywhere.no-auto"]="1";
    preferences["mod.jump-anywhere.button"]="64";
    load_saved();assert(mods::double_jump() && mods::no_auto_jump() && mods::jump_button()==0x40);
    preferences["mod.jump-anywhere.button"]="1";  // A: not allowed
    preferences["mod.jump-anywhere.double"]="x";
    load_saved();assert(mods::jump_button()==0x40 && mods::double_jump());
    env("WWHD_MOD_JUMP_NO_AUTO","0");preferences["mod.jump-anywhere.no-auto"]="0";
    load_saved();assert(mods::no_auto_jump());  // the environment owns startup values
    env("WWHD_MOD_JUMP_NO_AUTO",nullptr);
    mods::set_double_jump(false);mods::set_no_auto_jump(false);mods::set_jump_button(0x20);
    disable_all();assert(!mods::jump_anywhere());
    preferences.erase("mod.jump-anywhere.double");preferences.erase("mod.jump-anywhere.no-auto");preferences.erase("mod.jump-anywhere.button");
    preferences["mod.lock-on.enabled"]="1";
    preferences["mod.lock-on.range"]="2.5";
    preferences["mod.lock-on.cycling"]="0";
    load_saved();
    assert(mods::extended_lock_on() && mods::lock_on_range()==2.5f && !mods::lock_on_cycling());
    for (const char* invalid : {"nan", "inf", "-inf", "0.9", "3.1", "2junk", ""}) {
        preferences["mod.lock-on.range"]=invalid;load_saved();assert(mods::lock_on_range()==2.5f);
    }
    preferences["mod.lock-on.range"]="3";preferences["mod.lock-on.cycling"]="invalid";
    load_saved();assert(mods::lock_on_range()==3.f && !mods::lock_on_cycling());
    preferences["mod.lock-on.range"]="1";preferences["mod.lock-on.cycling"]="1";
    mods::set_extended_lock_on(false);
    env("WWHD_MOD_LOCK_ON","0");env("WWHD_MOD_LOCK_ON_RANGE","2");env("WWHD_MOD_LOCK_ON_CYCLING","0");
    load_saved();assert(!mods::extended_lock_on() && mods::lock_on_range()==3.f && !mods::lock_on_cycling());
    env("WWHD_MOD_LOCK_ON",nullptr);env("WWHD_MOD_LOCK_ON_RANGE",nullptr);env("WWHD_MOD_LOCK_ON_CYCLING",nullptr);
    load_saved();assert(mods::extended_lock_on() && mods::lock_on_range()==1.f && mods::lock_on_cycling());
    assert(set_enabled("lock-on",false));assert(preferences["mod.lock-on.enabled"]=="0");
    assert(set_enabled("lock-on",true));disable_all();assert(!mods::extended_lock_on());
    assert(mods::lock_on_range()==1.f && mods::lock_on_cycling());
    // Mouse wheel (#696): Bindings by default; the old First-person shortcut switch migrates (on: First person, off:
    // Bindings) until the choice is saved; the choice keeps the switch's key in step; the start-up switches win
    {
        env("WWHD_MOUSE_WHEEL",nullptr);env("WWHD_MOD_FIRST_PERSON",nullptr);
        preferences.erase("mod.mouse-wheel");preferences.erase("mod.first-person.enabled");
        mods::set_mouse_wheel_mode(mouse_wheel::kDefault);
        load_saved();assert(mods::mouse_wheel_mode()==mouse_wheel::kBindings&&!find("first-person")->enabled());
        preferences["mod.first-person.enabled"]="1";load_saved();
        assert(mods::mouse_wheel_mode()==mouse_wheel::kFirstPerson&&find("first-person")->enabled());
        preferences["mod.first-person.enabled"]="0";load_saved();assert(mods::mouse_wheel_mode()==mouse_wheel::kBindings);
        assert(set_mouse_wheel(mouse_wheel::kZoom)&&mods::mouse_wheel_mode()==mouse_wheel::kZoom);
        assert(preferences["mod.mouse-wheel"]=="1"&&preferences["mod.first-person.enabled"]=="0"&&!find("first-person")->enabled());
        load_saved();assert(mods::mouse_wheel_mode()==mouse_wheel::kZoom);            // saved: Zoom stays
        assert(set_enabled("first-person",false)&&mods::mouse_wheel_mode()==mouse_wheel::kZoom);  // off leaves Zoom
        assert(set_enabled("first-person",true)&&mods::mouse_wheel_mode()==mouse_wheel::kFirstPerson);
        assert(preferences["mod.mouse-wheel"]=="0");                                 // the switch saves the choice too
        load_saved();assert(mods::mouse_wheel_mode()==mouse_wheel::kFirstPerson);
        assert(set_enabled("first-person",false)&&mods::mouse_wheel_mode()==mouse_wheel::kBindings&&preferences["mod.mouse-wheel"]=="2");
        assert(set_mouse_wheel(7)&&mods::mouse_wheel_mode()==mouse_wheel::kBindings);  // (clamped)
        preferences["mod.mouse-wheel"]="9";load_saved();assert(mods::mouse_wheel_mode()==mouse_wheel::kBindings);  // invalid: kept
        preferences["mod.mouse-wheel"]="1";
        env("WWHD_MOUSE_WHEEL","0");mods::set_mouse_wheel_mode(0);load_saved();assert(mods::mouse_wheel_mode()==0);  // env wins
        const int w=writes;assert(set_mouse_wheel(mouse_wheel::kZoom)&&preferences["mod.mouse-wheel"]=="1");  // (not saved)
        assert(writes==w+1);  // only the switch's key; the choice is not saved while WWHD_MOUSE_WHEEL is set
        env("WWHD_MOUSE_WHEEL",nullptr);
        env("WWHD_MOD_FIRST_PERSON","1");mods::set_mouse_wheel_mode(0);load_saved();assert(mods::mouse_wheel_mode()==0);
        env("WWHD_MOD_FIRST_PERSON",nullptr);
        builtin_change_permitted=false;mods::set_mouse_wheel_mode(mouse_wheel::kBindings);
        assert(!set_mouse_wheel(mouse_wheel::kFirstPerson)&&mods::mouse_wheel_mode()==mouse_wheel::kBindings);  // a locked switch
        assert(set_mouse_wheel(mouse_wheel::kZoom)&&mods::mouse_wheel_mode()==mouse_wheel::kZoom);  // the switch stays off: allowed
        builtin_change_permitted=true;
        mods::set_mouse_wheel_mode(mouse_wheel::kDefault);preferences.erase("mod.mouse-wheel");preferences.erase("mod.first-person.enabled");
        assert(mouse_wheel::parse("zoom")==1&&mouse_wheel::parse("bindings")==2&&mouse_wheel::parse("first-person")==0&&
               mouse_wheel::parse("x")==-1&&mouse_wheel::parse(nullptr)==-1);
    }
    // Test isolation protects player settings even when toggles are exercised.
    env("WWHD_NO_HOST_INPUT","1");prior=reads;load_saved();assert(reads==prior);
    prior=writes;assert(set_enabled("quick-doors",true));assert(state[4]);assert(writes==prior);
    assert(set_enabled("quick-use",true)&&mods::quick_use());assert(writes==prior);
    // A frozen profile dependency is refused before live settings or preferences change.
    env("WWHD_NO_HOST_INPUT", nullptr);
    const bool before_guard = find("direct-camera")->enabled();
    const int writes_before_guard = writes;
    builtin_change_permitted = false;
    assert(!set_enabled("direct-camera", !before_guard));
    assert(find("direct-camera")->enabled() == before_guard);
    assert(writes == writes_before_guard);

}
