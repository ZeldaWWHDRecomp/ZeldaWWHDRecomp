// Gyro (motion) input for the virtual Wii U GamePad: VPADRead's acc, gyro, angle and dir fields.
//
// Sources (one at a time, Settings > Controls > Gyro; saved as "gyro.*"):
//   off         the GamePad lies still: no gyro aiming (the port's behaviour before gyro support)
//   controller  the motion sensors of a host controller: DualSense, DualShock 4, Switch Pro, Joy-Con,
//               Steam Deck / Steam Controller and others (SDL3 sensors; GameController.framework on the
//               macOS AppKit host). On a Steam Deck under Steam Input the built-in controller is opened
//               next to Steam's virtual pad for its sensors only (deck_gyro.h, issue #566)
//   cemuhook    a Cemuhook (DSU) server over UDP, default 127.0.0.1:26760 (dsu.h): DS4Windows,
//               BetterJoy, SteamDeckGyroDSU, phone apps
//   device      this phone/tablet’s own gyro and accelerometer (SDL3 host, screen rotation applied)
//   mouse       mouse movement turns the GamePad while the game aims (bow, telescope, ...): for Steam
//               Input's "gyro to mouse" and plain mice without the mouse camera (with the mouse camera on,
//               the mouse camera aims with the mouse itself: set_mouse_look)
// The game decides itself when it uses the gyro (its own Options "Gyro" switch, aiming, the right stick
// released); this module only reports how the virtual GamePad moves. The one exception is the mouse
// source, which works with the game's Gyro switch off too (game_gyro_switch). WWHD turns its first-person camera by
// the change of the GamePad's direction from one frame to the next (fusion.h, docs/gyro.md), so the sources
// only say how far the player turned (Aim) and one virtual GamePad (VirtualPad) turns by that.
//
// Pro Controller mode: the game ignores the GamePad's motion when it plays with a Pro Controller; while a
// source is on, game_hooks.cpp lets it read the virtual GamePad's motion there too (drives_gamepad()).
//
// Threads: sources feed from the host's main thread (SDL events, GameController handlers) or the DSU
// thread; vpad() runs on the game thread inside VPADRead. Everything is behind one mutex and short.
//
// Diagnostics: "[gyro]" log lines say when motion from a device stops and resumes, when the active device
// changes and when the right stick keeps the game from using the gyro; WWHD_GYRO_LOG=1 adds the raw samples,
// the bias, the gravity and the aim twice a second.
//
// Test aid: WWHD_TEST_GYRO=from-to:yaw:pitch,... turns the virtual GamePad at yaw / pitch degrees
// per second during game-time seconds (as WWHD_TEST_MOUSE), with any source (also off); no sensitivity.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "fusion.h"

namespace motion {

// kAuto (P6, idea from the GreenNaugahyde Android fork): the controller's gyro while you play with a
// controller, this device's while you play by touch (set_touch_play)
enum Source : int { kOff, kController, kCemuhook, kMouse, kDevice, kAuto, kSourceCount };
const char* source_id(int s);     // "off", "controller", "cemuhook", "mouse", "device"
const char* source_label(int s);
int source_from_id(const std::string& id);  // -1 if unknown

struct Settings {
    int source = kOff;
    Tuning tuning;                 // sensitivity, invert (all sources) and axis mode (controller sources)
    float mouse_degrees = 0.1f;    // mouse source: degrees the controller "turned" per mouse point (then sensitivity)
    std::string dsu_host = "127.0.0.1";
    int dsu_port = 26760;
    int dsu_slot = 0;              // 0..3
    // the recalibrate binding (saved under its first name, "recenter")
    int recenter_pad = 0;          // input_map::Pad that recalibrates (0 = none)
    int recenter_key = -1;         // keyboard key (macOS virtual key code) that recalibrates (-1 = none)
    bool operator==(const Settings&) const = default;
};
// The default sensitivity of a source: 1.0 for the device's own sensors (the phone or tablet is the
// GamePad: the view turns with it one to one, as with a real GamePad), Tuning::kDefaultSensitivity (0.5)
// for the others (a controller in the hands: the view follows it about one to one at 0.5, fusion.h).
float default_sensitivity(int source);
// key=value lines, the form hostui keeps settings in (also used by the tests)
std::string to_ini(const Settings& s);
void from_kv(Settings& s, const std::string& key, const std::string& value);  // unknown keys ignored
// "gyro.format" marks settings saved since the per-source defaults (value kFormat): never migrated
constexpr int kFormat = 2;
const char* const kKeys[] = {"gyro.source", "gyro.axis", "gyro.sensitivityX", "gyro.sensitivityY", "gyro.invertX",
                             "gyro.invertY", "gyro.mouseDegrees", "gyro.dsuHost", "gyro.dsuPort", "gyro.dsuSlot",
                             "gyro.recenterPad", "gyro.recenterKey", "gyro.format"};
std::string value_of(const Settings& s, const std::string& key);
// settings saved by v0.2.5 (the first release with gyro; it had no "gyro.axis"): its default sensitivity
// 1.0 was too high (issue #45), so an untouched 1.0 becomes the new default
void upgrade_from_first_release(Settings& s);
// The saved gyro.* keys (key, value; only those present) as the settings to use: missing sensitivities
// take the source's default, and only settings of the first release are migrated: no "gyro.format",
// no "gyro.axis" and not the device source (which came later). A 1.0 chosen since then stays.
Settings from_saved(const std::vector<std::pair<std::string, std::string>>& saved);

Settings settings();
// applies at once (starts or stops the Cemuhook client, controller sensors follow on the next host update)
void set_settings(const Settings& s);
// WWHD_GYRO=off|controller|cemuhook|mouse|device overrides the saved source at startup
bool env_override();

// ---- sources ----
// a controller's sensor sample (SDL frame: gyro rad/s, accel m/s^2); `device` tells controllers apart,
// `timestamp_ns` is the sensor's time (0: the time it arrived)
void controller_sample(uint64_t device, uint64_t timestamp_ns, const float gyro[3], const float accel[3]);
void controller_gone(uint64_t device);
// Device samples are already in SDL controller axes (screen rotation and flat-table pose applied).
void device_sample(uint64_t timestamp_ns, const float gyro[3], const float accel[3]);
void device_reset();  // discard pending motion/bias on rotation, background or source shutdown
// The iPhone GamePad (remote_pad/): sensors in the phone's natural axes plus device_to_sdl's screen
// rotation. Used under kDevice and kAuto like this device's own sensors, as a device of its own.
void remote_sample(uint64_t timestamp_ns, const float gyro[3], const float accel[3], int quarter_turns);
void remote_reset();  // the phone disconnected or rotated: discard its pending motion and bias
// the SDL host, every update: Steam's menu pauses the controllers, so remote_sample drops the phone's
// samples meanwhile, as the host drops its controllers' sensor events (macOS never sets it); resuming
// discards the phone's bias and pending motion, as a reconnect does
void set_remote_paused(bool paused);
bool wants_device_sensors();
void set_device_sensors_available(bool available);
bool wants_controller_sensors();
// Android: the player plays by touch now (the on-screen controls were touched last), for kAuto
void set_touch_play(bool touch);
bool touch_play();
// the source in use now: kAuto resolved to kController or kDevice (else the source itself)
int effective_source();  // the hosts enable the sensors only for the controller source
void set_gyro_controllers(int n); // hosts: connected controllers that have a gyro and an accelerometer
int gyro_controllers();
// mouse movement in the game window (points, dy > 0 = down), captured or not
void mouse_motion(float dx, float dy);
// the mouse source is active and the game aims now (and the mouse camera does not look around itself,
// set_mouse_look): mouse movement belongs to the gyro (the mouse camera leaves it alone) and the hosts
// capture the pointer while this holds
bool mouse_drives_gyro();
// game_hooks.cpp: the game's Options > Gyro switch as its first-person camera reads it (on: the saved
// switch). The mouse source is a PC choice of its own (issue #525): while it drives the aim the camera
// reads the switch as on, so mouse aiming works whatever the game option says; the saved option is
// never changed. Every other source keeps the game's switch as it is.
bool game_gyro_switch(bool on);
// mods/camera.cpp, once per logic step: the mouse camera is on and turns first person and every aim with the
// mouse itself (issue #558). The mouse source then leaves the mouse alone (mouse_drives_gyro is false, the
// hosts give the movement to the mouse camera); for Steam Input's gyro to mouse without the mouse camera.
void set_mouse_look(bool on);
// mods/camera.cpp: the game's aiming / first-person state, once per logic step
void set_aiming(bool aiming);
bool aiming();

// recalibrate: the gyro bias is learnt anew the next time the controller rests (for a view that drifts).
// The view itself never needs recentering: the game only follows the motion.
void recalibrate();
// hosts, every input update: the bound controller input (values: input_map::kPadCount entries 0..1) or key
void poll_recalibrate(const float* pad_values, const bool* keys);

// ---- VPADRead / KPADRead (game thread) ----
// the motion fields of this read; repeat = the read repeats the previous sample (frame interpolation)
VpadMotion vpad(bool repeat);
// a source (or WWHD_TEST_GYRO) turns the virtual GamePad: the game may use its motion also in Pro
// Controller mode (game_hooks.cpp)
bool drives_gamepad();
// the right stick the game aims with (GamePad or Pro Controller), each read: the game ignores the gyro
// while it is outside its 0.1 dead zone, which status() and the log point out (stick drift)
void right_stick(float x, float y);
// overlay status line: what the source does right now
std::string status();

}  // namespace motion
