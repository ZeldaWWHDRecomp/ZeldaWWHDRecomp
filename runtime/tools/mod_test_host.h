#pragma once
// Standalone host-side tests; no game files, player settings or guest code needed.
#include "mods/achievements_host.h"
#include "mods/manager.h"
#include "mods/mods.h"
#include "mods/mouse_wheel.h"
#include "mods/climb.h"
#include "overlay/hostui.h"
#include "platform/process.h"
#include "mods/catalogue_client.h"
#include "mods/catalogue_setup.h"
#include <cassert>
#include <cstdlib>
#include <cmath>
#include <map>
#include <string>

namespace {
bool state[7]{};
float speed = 1, sensitivity = .15f;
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
bool skip_on = true;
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
float camera_speed() { return speed; }
void set_camera_speed(float f) { speed=f; }
float mouse_sensitivity() { return sensitivity; }
void set_mouse_sensitivity(float f) { sensitivity=f; }
static float first_person_scale = 1.f;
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
