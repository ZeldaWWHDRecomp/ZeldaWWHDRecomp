// Camera mods: direct right-stick camera, mouse camera, first person on R3 / mouse wheel.
//
// How the game turns the camera with the right stick (WWHD, measured and read from the code):
// pushing the stick puts the player camera into its manual mode (dCamera_c::nextMode: stick value
// above 0.3 and not pushed up), run by dCamera_c::manualCamera (0250FDC8). Per logic step it
//   1. shapes |stick x| with a bezier curve (024F6F9C) into a target turning speed,
//   2. eases the turning speed this+0x154 towards it with cLib_chaseF (+0.25 per step; 0.1/0.18 when
//      slowing down or reversing): the acceleration ramp,
//   3. turns the target yaw by speed * 0.92 * f25 degrees (f25: camera parameter, 8 here),
//   4. moves the drawn direction (mViewCache.mDirection, this+0x3C: R f32, V s16 +0x40, U s16 +0x42)
//      towards the target with a smoothing factor (U: [sp+0x1C], V: [sp+0x18]; about 0.66).
// Measured on Outset with the stick held fully right: 0.48, 1.13, 1.84, 2.56 ... 7.36 degrees per
// step after 10 steps (220.8 degrees/s at full speed), and an ease-out of 4 steps plus a tail on release.
//
// Direct camera (instruction hooks, tools/recomp/hooks_mods.txt):
//   @02510448 / @025104A0  right after the two cLib_chaseF calls: the speed is set to
//                          stick x * camera speed (linear, no ramp), so the yaw rate is
//                          x * 7.36 degrees/step * speed from the first step to the last
//   @02510EE4              the U smoothing factor (argument of cSAngle * f32) becomes 1
// Mouse camera: the same two places take the mouse movement instead (degrees = points x
//   sensitivity, converted to the speed unit with the live f25), @0251053C replaces the vertical
//   stick rate f28 by the mouse's vertical movement (V += -f28 * [sp+0x14] degrees) and @02510EA0
//   removes the V smoothing. The camera only runs manualCamera while the right stick is pushed, so
//   nextMode (024FA9C8) sees a small stick magnitude (0.45) only during its mode decision, for
//   styles that support manualCamera. The pad itself always gets a proportional mouse rate, so
//   other modes have a fallback without a fixed stick being switched on and off.
//   Boat and BoatBattle free look use this same manualCamera (style 118), including sailing,
//   paddling and salvage. rideCamera (0250D4E8) follows the ship while not looking around; it has
//   no right-stick yaw/pitch or cLib_chaseF sites of its own. Sailing/paddling procedures 0x88/0x89
//   are not item aiming: classifying them as aiming consumed the deltas before these sites ran.
//   In first person and every item aim (dCamera_c::subjectCamera 025071FC ran, or Link aims an item) the
//   mouse turns the view directly, as in a PC shooter (issue #558): one point turns it by the sensitivity's
//   degrees (times First-person sensitivity, 1 by default), the same as the follow camera, in every view (R3 look,
//   bow, hookshot, boomerang, grappling hook, telescope, Picto Box), at every frame rate and in true 60.
//   @02506CEC adds the turn to CalcSubjectAngle's GamePad (gyro) input, scaled by the
//   live style's speed and yaw / pitch ranges and landed on whole game units (camera_mouse::subject_step), so the
//   game's own limits stay; @02508380 / @025083C4 drop the drawn view's ease while the mouse looks around (and
//   the yaw the ease used to hide, which the camera counts twice when Link turned himself). Measured (runs of
//   issue #558): the right stick emulated before saturated at 12.5 points per step (3.6 degrees per step at most),
//   and the view eased in over 5 steps.
//   Boat cannon (Link procedure 0x8E) reads the left stick instead. Captured mouse movement
//   feeds that stick while aiming the cannon; physical/keyboard left-stick input takes priority.
//   Left click: while Link aims an item (bow, boomerang, hookshot, rope; procedures 0x76, 0x7D, 0x80-0x81,
//   0x83-0x84, 0x8A-0x8D, 0x94-0x95) it presses the item's button (daPy_lk_c+0x68D9 mReadyItemBtn: 0 X, 1 Y, 2 R; read
//   from daPy_lk_c::itemTrigger 023EAB40). Otherwise left click does nothing.
// Swipe camera (Android touch controls, Flexible style; camera_swipe.h): a finger on the right half
//   turns the camera through this same path, in degrees from the finger's physical distance, times the
//   boat factor while Link sails (mModeFlg ModeFlg_IN_SHIP). It needs neither the mouse camera option
//   nor a captured mouse. Idea from the GreenNaugahyde Android fork (MPL-2.0), reimplemented.
// Mouse wheel (Controls > Camera, issue #696; mouse_wheel.h has the rules):
//   First person: R3 already toggles the game's first-person look (measured: R3 at rest -> camera
//   distance 250 -> 20 in 7 steps, R3 again -> back). The wheel forward enters first person, backward leaves it, as
//   a one-step R3 press.
//   Zoom: the wheel's notches become manualCamera's own vertical rate f28 at @0251053C (wheel_zoom_rate: 4 steps of
//   the full rate a notch, given at once or eased out by Wheel zoom smoothing, mouse_wheel::Zoom), so the game zooms (centre height, radius, latitude, field of view)
//   within its style's limits, at its speed and with its wall check, in either Right stick up/down choice (Look up
//   and down leaves the wheel's rate in f28 and adds the stick's to the latitude only). nextMode is woken as for the
//   mouse (a stick magnitude in its decision only) while a zoom waits, so it runs from the follow camera too, in the
//   styles with manualCamera (on foot, swimming, sailing's free look); first person, aiming, events and the other
//   camera modes never take it, and what they leave is dropped (mouse_wheel::kDropSteps).
//   Wheel zoom: Distance only (the default; mouse_wheel.h Style): f28 is left alone and the same rate moves only
//   manualCamera's radius target (its work's mDirection.mRadius, dCamera_c+0x3AC) by -(rate x the style's radius step,
//   camera parameter 14), before the game's radius range addition clamps it into the style's limits; the centre
//   height, latitude and field of view keep their values (wheel_zoom_rate).
//
// Invert camera up/down (Controls; issue #167): the camera's own reads of the right stick's Y are
//   negated (instruction hooks right after each call, camera_invert.h lists every reader and why),
//   so first person, aiming and the follow/manual camera invert while the baton does not. The mouse
//   follows: in first person through the sign of its degrees (filter_pad), in the follow camera through the
//   sign of its pitch rate (site_0251053C). The game's own aiming inversion (its options) is for the
//   stick and, as with the gyro, does not apply to the mouse: the mouse looks the same way in every view.
//   With both on the stick is inverted once in first person, by the game (issue #1029; aim_stick_y). The boat cannon is
//   the exception for the mouse: it aims through the left stick, where the game's option applies, so the same rule holds.
//   Manual styles can have descending latitude limits: limited_range_addition then reverses its
//   delta. @02510DEC cancels that reversal for both inputs at the latitude call only, without
//   changing the style's limits or its centre-height, radius and field-of-view input.
// Invert camera left/right (Controls; issue #604): the same for the right stick's X, at the camera's
//   CPad_GET_SUBSTICK_POS_X calls (camera_invert.h kSitesX). The mouse and the swipe follow through the
//   sign of their yaw (first person: filter_pad; follow / manual camera: manual_speed; boat cannon); the
//   camera swing behind Link is pre-signed so that the inverted reads turn it the way it always went.
//
// First-person aiming: Left stick (classic) (issue #666): aim_stick_filter swaps the controllers' sticks in
//   input::read() while Link looks or aims in first person (aim_stick.h has when and why); no hooks of its own.
//
// Logic only runs on logic passes: the sites run inside the camera's execute, and the camera's
// manual and subject modes run at 30 Hz with frame interpolation, so the per-step amounts above hold in all modes; interpolation blends the drawn camera.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "../camera_invert.h"
#include "aim_stick.h"
#if WWHD_DECOMP
#include "../decomp/decomp.h"  // kUnwiredSites
#endif
#include "camera_mouse.h"
#include "camera_swipe.h"
#include "mouse_wheel.h"
#include "steer.h"
#include "play_context.h"
#include "../platform/touch_options.h"
#include "guest_addr.h"
#include "../input_map.h"
#include "input.h"
#if WWHD_ONLINE
#include "coop_pose.h"
#endif
#include "mods.h"
#include "../motion/motion.h"
#include "runtime.h"
#include "../editor/editor_game.h"
#if WWHD_DECOMP
#include "../t60/t60.h"
#endif

extern "C" {
void f_024FA9C8_orig(Cpu* c);  // dCamera_c::nextMode
void f_0250D4E8_orig(Cpu* c);  // dCamera_c::rideCamera
void f_0250FDC8_orig(Cpu* c);  // dCamera_c::manualCamera
void f_025071FC_orig(Cpu* c);  // dCamera_c::subjectCamera
void f_0240EBB0_orig(Cpu* c);  // daPy_Execute
}

namespace test_aids { uint64_t origin_step(); }  // test_aids.cpp: the scenario origin (0 before it)
namespace mods {
// Invert camera left/right in this build (issue #604): the decomp build offers it only once the decompiled camera
// carries the PORT_CAMERA_F points for the X reads (tools/decomp_build/port_sites.py OPTION sites); until then those
// functions run decompiled without them, and the option is off (greyed out, the saved value kept).
bool invert_camera_x_available() {
#if WWHD_DECOMP
    for (const auto& site : camera_invert::kSitesX) {
        if (!camera_invert::inverts(site.use)) continue;
        const uint32_t a = (uint32_t)strtoul(site.site, nullptr, 16);
        for (unsigned k = 0; k < decomp::kNumUnwiredSites; ++k)
            if (decomp::kUnwiredSites[k] == a) return false;
    }
#endif
    return true;
}
// The game's own aiming inversion (Options > First-Person Camera > Reverse Up/Down): the byte at +2 of SaveMgr's options
// (027200D0), read where the game reads it. 0 is off, anything else on, as the game tests it.
static bool game_inverts_aim() {
    constexpr uint32_t kAimInverted = 0x12C0 + 0x30 + 2;  // from the save area (SaveMgr at +0x12C0)
    return ld8(ld32(GD(0x101F84DC)) + kAimInverted) != 0;
}
// the saved setting, where this build can apply it (the mouse, swipe and stick paths all follow this)
bool invert_camera_x_on() {
    static const bool available = invert_camera_x_available();
    return available && input_map::invert_camera_x();
}
namespace {
constexpr uint32_t kCamSpeed = 0x154;   // dCamera_c: eased turning speed (manual camera)
constexpr uint32_t kCamStickX = 0x170;  // dCamera_c: right stick x as the camera sees it (negated)
constexpr uint32_t kCamEventFlags = 0x510, kCamHold = 0x200000;  // dCamera_c::mEventFlags, its hold-still flag
constexpr uint32_t kCurProc = 0x65F0;   // daPy_lk_c::mCurProc
constexpr uint32_t kReadyItemBtn = 0x68D9;  // daPy_lk_c::mReadyItemBtn

std::mutex g_mu;
float g_dx = 0, g_dy = 0;       // mouse movement awaiting the next input step (points)
float g_swipe_dx = 0, g_swipe_dy = 0;    // swipe movement awaiting the next input step (degrees, before the boat factor)
uint64_t g_swipe_step = ~0ull;  // logic step of the last swipe movement
uint64_t g_user_swipe_step = ~0ull, g_user_mouse_step = ~0ull;  // the player's own swipe / mouse (not the swing)
float g_direct_dx = 0, g_direct_dy = 0;  // this step's movement in degrees, reserved for direct camera sites
float g_mouse_rx = 0, g_mouse_ry = 0;    // proportional fallback, stable across repeated pad reads
float g_direct_own_dx = 0, g_direct_own_dy = 0;  // the last snapshot's own movement (without what it kept)
uint64_t g_direct_own_step = ~0ull;              // its step
uint64_t g_cannon_step = ~0ull;
float g_cannon_x = 0, g_cannon_y = 0;
uint64_t g_sample_step = ~0ull;
uint64_t g_move_step = 0;       // logic step of the last mouse movement
float g_wheel = 0;              // wheel movement not yet used
mouse_wheel::Zoom g_zoom;       // Mouse wheel: Zoom, the zoom still to give the camera (issue #696)
uint64_t g_zoom_step = ~0ull;   // the last step manualCamera zoomed by the wheel (traces)
uint32_t g_manual_style = ~0u;  // the style manualCamera runs (its argument r4; Wheel zoom: Distance only's radius step)
bool g_left = false;            // left button held (captured)
uint64_t g_manual_step = ~0ull, g_subject_step = ~0ull;  // last step manualCamera / subjectCamera ran
std::atomic<uint32_t> g_link{0};
std::atomic<uint32_t> g_cam{0};   // dCamera_c of the subject camera (traces)
uint64_t g_r3_from = 0, g_r3_to = 0;  // steps during which R3 is held by the wheel
uint64_t g_r3_ready = 0;              // next step a wheel toggle may start
bool g_synth = false;                 // filter_pad fed the mouse to the right stick this step
uint64_t g_synth_step = ~0ull;
// first person and item aims with the mouse camera (issue #558): this step's mouse movement in degrees (right, down
// after the inversion setting) for CalcSubjectAngle (site_02506CEC), and the last step it turned the view
float g_look_dx = 0, g_look_dy = 0;
double g_look_rest_yaw = 0, g_look_rest_pitch = 0;  // game units carried to the next step (camera_mouse::subject_step)
uint64_t g_look_step = ~0ull, g_look_used_step = ~0ull;
bool g_subject_own_angle = false;  // subjectCamera computes the subject angle itself this step (Link did not)
bool g_in_subject_camera = false;  // inside dCamera_c::subjectCamera (its CalcSubjectAngle call is the camera's, not Link's)
float g_frame_dx = 0, g_frame_dy = 0;  // true 60: the 30 Hz frame's mouse-look degrees not yet given to its steps
uint32_t g_look_used_key = ~0u;        // true 60: the step (wwhd_t60_step_counter) that took its share

bool recent(uint64_t s, uint64_t n) { return s != ~0ull && step() <= s + n; }
// the swing's degrees -> the swipe path's (mouse right = +): the camera's angle grows the other way (measured:
// runs/swing1, a swing of +1.3 degrees per step took the camera from -167 to -150 towards Link's -149)
constexpr float kSwingSign = -1.0f;
bool in_first_person() { return recent(g_subject_step, 2); }
uint32_t link_proc() {
    uint32_t l = g_link.load(std::memory_order_relaxed);
    return l ? ld32(l + kCurProc) : 0xFFFFFFFFu;
}
bool aiming_item(uint32_t p) { return camera_mouse::aiming_item(p); }
bool link_in_ship() {
    uint32_t l = g_link.load(std::memory_order_relaxed);
    return l && (ld32(l + playctx::kLinkModeFlg) & playctx::kModeInShip);
}

// test aid: WWHD_TEST_MOUSE=2-3:5:0,... moves the mouse by (dx, dy) points per logic step from 2 s
// to 3 s of game time, to the mouse gyro source and the mouse camera as a real mouse (full logic steps / 30, from boot; with WWHD_TEST_MOUSE_ORIGIN=1 from the scenario's origin, as
// WWHD_TEST_STICK: two runs whose boots differ by a few steps then get the movement at the same scenario step);
// WWHD_TEST_WHEEL=4.0:1,... scrolls by dy at that time.
struct TimedMouse { double from, to; float dx, dy; };
std::vector<TimedMouse> parse_mouse(const char* var, bool range) {
    std::vector<TimedMouse> v;
    const char* e = getenv(var);
    while (e && *e) {
        double a = 0, b = 0;
        float x = 0, y = 0;
        int n = 0;
        if (range ? sscanf(e, "%lf-%lf:%f:%f%n", &a, &b, &x, &y, &n) != 4 : sscanf(e, "%lf:%f%n", &a, &y, &n) != 2) break;
        v.push_back({a, range ? b : a, x, y});
        e += n;
        if (*e != ',') break;
        e++;
    }
    return v;
}
// WWHD_TEST_MOUSE_HOST=1: the movement comes from a thread of its own instead, as a real mouse's events do (the host's
// event thread, at any point of the frame): (dx, dy) per 1/30 s of wall-clock time, in 1 ms pieces, while the game
// time is in the range. It logs the points it gave per range ("[test] host mouse"), for degrees-per-point measurements.
void host_test_mouse(const std::vector<TimedMouse>& moves) {
    std::thread([moves] {
        double sum_x = 0, sum_y = 0;
        size_t open = ~size_t(0);
        auto t0 = std::chrono::steady_clock::now();
        for (;;) {
            std::this_thread::sleep_until(t0 += std::chrono::milliseconds(1));
            double t = game_time();
            if (getenv("WWHD_TEST_MOUSE_ORIGIN")) {
                const uint64_t o = ::test_aids::origin_step();
                if (!o) continue;
                t -= (double)o / 30.0;
            }
            size_t in = ~size_t(0);
            for (size_t i = 0; i < moves.size(); i++)
                if (t >= moves[i].from && t < moves[i].to) in = i;
            if (in != open && open != ~size_t(0))
                LOG("[test] host mouse: range %zu gave %.2f %.2f points (until step %llu)", open, sum_x, sum_y,
                    (unsigned long long)step());
            if (in != open) sum_x = sum_y = 0, open = in;
            if (in == ~size_t(0)) continue;
            const float dx = moves[in].dx * 30.0f / 1000.0f, dy = moves[in].dy * 30.0f / 1000.0f;
            sum_x += dx, sum_y += dy;
            motion::mouse_motion(dx, dy);
            if (!motion::mouse_drives_gyro()) mouse_add(dx, dy);
        }
    }).detach();
}
void inject_test_mouse() {
    static const std::vector<TimedMouse> moves = parse_mouse("WWHD_TEST_MOUSE", true);
    static const std::vector<TimedMouse> wheels = parse_mouse("WWHD_TEST_WHEEL", false);
    static uint64_t last = ~0ull;
    static const bool host = getenv("WWHD_TEST_MOUSE_HOST") && !moves.empty() && (host_test_mouse(moves), true);
    if (moves.empty() && wheels.empty()) return;
    uint64_t s = step();
    if (s == last) return;
    last = s;
    static const bool from_origin = getenv("WWHD_TEST_MOUSE_ORIGIN") != nullptr;
    double t = game_time();
    if (from_origin) {
        const uint64_t o = ::test_aids::origin_step();  // a logic step, as game_time() counts
        if (!o) return;                                 // before the scenario starts
        t -= (double)o / 30.0;
    }
    // as the hosts do (mouse.mm, mouse_sdl.cpp): the mouse gyro source first, then the mouse camera
    for (auto& m : moves)
        if (!host && t >= m.from && t < m.to) {
            motion::mouse_motion(m.dx, m.dy);
            if (!motion::mouse_drives_gyro()) mouse_add(m.dx, m.dy);
        }
    for (auto& w : wheels)
        if (t >= w.from && t < w.from + 1.0 / 30.0) mouse_wheel(w.dy);
}
// test aid: WWHD_TEST_GOTO=t:x:z:x:z... from game time t (s), steers Link with the left stick through
// the world points (x, z) in turn (closed loop on his heading, stick-direction independent of the
// camera); after the last point the stick is released. Used to walk to doors in measurements.
void test_goto(input::PadState& s) {
    static std::vector<float> pts;
    static double t0 = -1;
    static size_t next = 0;
    static float phi = 0;  // stick direction, radians clockwise from up
    static uint64_t last = ~0ull;
    if (t0 < 0) {
        const char* e = getenv("WWHD_TEST_GOTO");
        if (!e) { t0 = 1e30; return; }
        t0 = atof(e);
        for (const char* p = strchr(e, ':'); p; p = strchr(p + 1, ':')) pts.push_back((float)atof(p + 1));
    }
    uint32_t l = g_link.load(std::memory_order_relaxed);
    if (game_time() < t0 || !l || next + 1 >= pts.size()) return;
    float x = (float)ldf32(l + 0x314), z = (float)ldf32(l + 0x31C);
    float tx = pts[next], tz = pts[next + 1];
    // the last point counts as reached within 40 units or when Link stops moving towards it (a door)
    static float bx = 0, bz = 0;
    static uint64_t bstep = 0;
    bool last_pt = next + 3 >= pts.size();
    if (step() >= bstep + 10) {
        bool stuck = last_pt && bstep && std::hypot(x - bx, z - bz) < 15.0f;
        bx = x, bz = z, bstep = step();
        if (stuck) {
            next = pts.size();
            trace("goto: stopped at the last point (%.0f, %.0f), %.0f units away", tx, tz, std::hypot(tx - x, tz - z));
            return;
        }
    }
    if (std::hypot(tx - x, tz - z) < 40.0f) {
        next += 2;
        trace("goto: reached point %zu (%.0f, %.0f)", next / 2, tx, tz);
        return;
    }
    if (step() != last) {
        last = step();
        float want = std::atan2(tx - x, tz - z);
        float head = (float)(int16_t)ld16(l + 0x322) * 3.14159265f / 32768.0f;
        float err = std::remainder(want - head, 6.2831853f);
        phi -= 0.5f * err;  // stick to the right turns Link clockwise (heading decreases)
    }
    s.lx = std::sin(phi);
    s.ly = std::cos(phi);
}
bool test_mouse() {
    static const bool on = getenv("WWHD_TEST_MOUSE") != nullptr;
    return on;
}
}  // namespace

#if WWHD_ONLINE
bool first_person() { return in_first_person(); }  // (online co-op: Link hides his head)
#endif

void mouse_add(float dx, float dy) {
    if (editor::take_mouse(dx, dy)) return;  // the fly camera looks around with it
    std::lock_guard<std::mutex> lk(g_mu);
    g_dx += dx;
    g_dy += dy;
    g_move_step = g_user_mouse_step = step();
}
void swipe_add(float dx_px, float dy_px, float dpi) {
    const float speed = touch_options::get().swipe_speed;
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_swipe_step == ~0ull || step() > g_swipe_step + 30)  // a new swipe (the touch smoke test looks for this)
        LOG("[input] swipe camera: %.1f degrees per inch", camera_swipe::degrees(camera_swipe::display_dpi(dpi), dpi, speed));
    g_swipe_dx += camera_swipe::degrees(dx_px, dpi, speed);
    g_swipe_dy += camera_swipe::degrees(dy_px, dpi, speed);
    g_swipe_step = g_move_step = g_user_swipe_step = step();
}
void mouse_wheel(float dy) {
    if (editor::take_wheel(dy)) return;  // the fly camera's speed
    std::lock_guard<std::mutex> lk(g_mu);
    g_wheel += dy;
}
void mouse_button(int button, bool down) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (button == 0) g_left = down;
}

// end of input::read(): synthetic right stick for the mouse, R3 pulses for the wheel, left click
void filter_pad(input::PadState& s) {
    inject_test_mouse();
    test_goto(s);
    uint64_t now = step();
    std::lock_guard<std::mutex> lk(g_mu);
    // stale movement (the camera never took it, e.g. during an event) is dropped
    if (g_move_step != ~0ull && now > g_move_step + 8) g_dx = g_dy = 0;
    if (g_swipe_step != ~0ull && now > g_swipe_step + 8) g_swipe_dx = g_swipe_dy = 0;
    // gyro (motion/motion.h): the game turns its first-person (subject) camera with the GamePad's motion,
    // which every item aim uses too
    const bool cannon = camera_mouse::cannon_aim(link_proc(), link_in_ship());
    const bool aim = !cannon && (in_first_person() || aiming_item(link_proc()));
    motion::set_mouse_look(mouse_camera());  // the mouse camera aims itself: the Mouse aiming gyro source waits
    motion::set_aiming(aim);
    if (aim && trace_on()) {  // gyro measurements (docs/gyro.md): Link heading and body pitch, camera U / V while aiming
        static uint64_t traced = ~0ull;
        if (uint32_t l = g_link.load(std::memory_order_relaxed); l && traced != now) {
            traced = now;
            const uint32_t cam = g_cam.load(std::memory_order_relaxed);
            trace("aim: proc %X heading %d body x %d camera U %d V %d", link_proc(), (int16_t)ld16(l + 0x322), (int16_t)ld16(l + 0x3D0),
                  cam ? (int16_t)ld16(cam + 0x42) : 0, cam ? (int16_t)ld16(cam + 0x40) : 0);
        }
    }
    // the mouse as a gyro has the mouse while the game aims: no synthetic right stick then (the game
    // also ignores the gyro while the right stick is pushed)
    if (motion::mouse_drives_gyro()) g_dx = g_dy = 0;
    // the camera swing behind Link (steer.h, P7): degrees through the swipe path, while the player leaves the
    // camera alone (the right stick, the mouse, a swipe of their own)
    {
        static uint64_t swing_step = ~0ull;
        const bool player = std::fabs(s.rx) > 0.2f || std::fabs(s.ry) > 0.2f || recent(g_user_swipe_step, 1) ||
                            (mouse_camera() && recent(g_user_mouse_step, 1));
        if (swing_step != now) {
            swing_step = now;
            const float deg = steer_swing_degrees(player);
            if (deg != 0 && !player) {
                // pre-signed: the inverted reads (Invert camera left/right) turn it back the way it goes
                g_swipe_dx += deg * kSwingSign * camera_invert::mouse_yaw_sign(invert_camera_x_on());
                g_swipe_step = g_move_step = now;
            }
        }
    }
    // mouse camera, swipe camera
    const bool mouse_active = mouse_camera() && (mouse_captured() || test_mouse()) && !motion::mouse_drives_gyro();
    const bool swipe = recent(g_swipe_step, 8);
    if (!mouse_active) g_dx = g_dy = 0;
    // first person and item aims: the mouse turns the view directly, in degrees (site_02506CEC), not through a
    // synthetic right stick. Taken once per logic step, at its first read; movement the game does not take (its
    // first-person transition) is dropped with the next step's. input::read() runs more than once in some steps (the
    // Pro Controller's KPAD read after the GamePad's, code mods' input reads, climbing's B check, the scenes' skip
    // check): movement that arrives after the step's first read stays for the next step, as the follow camera's does
    // (before, those later reads threw it away, so first person turned slower than the follow camera).
    const bool look = mouse_active && aim;
    if (look && g_look_step != now) {
        g_look_step = now;
        const float deg = camera_mouse::look_degrees_per_point(mouse_sensitivity(), mouse_first_person_scale());
        g_look_dx = g_dx * deg * camera_invert::mouse_yaw_sign(invert_camera_x_on());
        g_look_dy = g_dy * deg * camera_invert::mouse_pitch_sign(input_map::invert_camera_y());
        g_dx = g_dy = 0;
        if (trace_on() && (g_look_dx != 0 || g_look_dy != 0)) trace("mouse look degrees right=%.3f down=%.3f", g_look_dx, g_look_dy);
    }
    if (!look) g_look_rest_yaw = g_look_rest_pitch = 0;
    bool active = (mouse_active && !look) || swipe;
    bool stick_free = std::fabs(s.rx) < 0.2f && std::fabs(s.ry) < 0.2f;
    if (cannon && mouse_active) {
        // The cannon consumes left-stick input, not the camera's right stick or gyro. Consume
        // mouse deltas once per logic step even when WASD/a physical stick wins, so they cannot
        // accumulate into a jump when that input is released. Repeated pad reads see one sample.
        if (g_cannon_step != now) {
            g_cannon_step = now;
            const float scale = mouse_sensitivity() / camera_swipe::kNominalSensitivity;
            g_cannon_x = camera_mouse::fallback_stick(g_dx * scale) *
                camera_invert::mouse_yaw_sign(invert_camera_x_on());
            // the game applies its own aiming inversion to this stick (daShip_c::procCannon): inverted once, as in first person
            g_cannon_y = camera_invert::aim_stick_y(camera_mouse::fallback_stick(-g_dy * scale),
                                                    input_map::invert_camera_y(), game_inverts_aim());
            g_dx = g_dy = 0;
            if (trace_on() && (g_cannon_x != 0 || g_cannon_y != 0))
                trace("cannon mouse lx=%.3f ly=%.3f", g_cannon_x, g_cannon_y);
        }
        if (std::fabs(s.lx) < 0.2f && std::fabs(s.ly) < 0.2f) {
            s.lx = g_cannon_x;
            s.ly = g_cannon_y;
        }
        g_synth = false;
        g_direct_dx = g_direct_dy = g_mouse_rx = g_mouse_ry = 0;
        g_sample_step = ~0ull;
    } else if (active && stick_free && recent(g_move_step, 8)) {
        // Snapshot once per logic step. Fallback input and direct hooks share the same movement;
        // a fallback pad read must not consume the deltas before manualCamera gets them.
        if (g_sample_step != now) {
            g_sample_step = now;
            const float sens = mouse_sensitivity();
            const float boat = camera_swipe::step_factor(link_in_ship(), aim, touch_options::get().swipe_boat);
            // degrees for the direct sites; the fallback stick sees mouse points (the swipe as points at
            // the nominal sensitivity, so its stick does not depend on the mouse setting)
            // The step before's own movement that manualCamera did not take yet is kept once: the first step of a
            // movement from rest only wakes manualCamera (nextMode), which turns from the next step on; before, that
            // step's movement was lost (one step of every movement from rest: 1/30 s less turn than first person).
            const bool kept = g_direct_own_step != ~0ull && g_direct_own_step + 1 == now;
            const float keep_x = kept ? std::clamp(g_direct_dx, -std::fabs(g_direct_own_dx), std::fabs(g_direct_own_dx)) : 0.0f;
            const float keep_y = kept ? std::clamp(g_direct_dy, -std::fabs(g_direct_own_dy), std::fabs(g_direct_own_dy)) : 0.0f;
            // (a swipe while the mouse looks around in first person: the mouse's movement is the look's, not this)
            const float mdx = look ? 0.0f : g_dx, mdy = look ? 0.0f : g_dy;
            g_direct_own_dx = mdx * sens + g_swipe_dx * boat;
            g_direct_own_dy = mdy * sens + g_swipe_dy * boat;
            g_direct_own_step = now;
            g_direct_dx = g_direct_own_dx + keep_x;
            g_direct_dy = g_direct_own_dy + keep_y;
            const float px = mdx + g_swipe_dx * boat / camera_swipe::kNominalSensitivity;
            const float py = mdy + g_swipe_dy * boat / camera_swipe::kNominalSensitivity;
            g_mouse_rx = camera_mouse::fallback_stick(px);
            g_mouse_ry = camera_mouse::fallback_stick(-py);
            if (!look) g_dx = g_dy = 0;
            g_swipe_dx = g_swipe_dy = 0;
            if (trace_on()) trace("%s input degrees dx=%.3f dy=%.3f rx=%.3f ry=%.3f aim=%d boat=%.2f",
                                  swipe ? "swipe" : "mouse", g_direct_dx, g_direct_dy, g_mouse_rx, g_mouse_ry, aim, boat);
        }
        s.rx = g_mouse_rx;
        s.ry = g_mouse_ry;
        g_synth = true;
        g_synth_step = now;
    } else {
        g_synth = false;
    }
    if (!cannon || !mouse_active) g_cannon_step = ~0ull;
    // left click while aiming an item: that item's button
    if (mouse_active && g_left && input_map::key_users(input_map::current(), input_map::kMouse1).empty()) {
        uint32_t p = link_proc();
        uint32_t l = g_link.load(std::memory_order_relaxed);
        if (l && aiming_item(p)) {
            static const uint32_t bits[3] = {input::kX, input::kY, input::kR};
            uint8_t b = ld8(l + kReadyItemBtn);
            if (b < 3) s.buttons |= bits[b];
        }
    }
    // Mouse wheel: First person, a one-step R3 press (the game toggles on R3); Zoom, the camera's zoom (issue #696)
    const int wheel_mode = mouse_wheel_mode();
    if (wheel_mode == mouse_wheel::kZoom) {
        if (g_wheel != 0) {
            const bool fp = in_first_person() || aiming_item(link_proc());
            if (!fp) mouse_wheel::add(g_zoom, g_wheel, now);
            if (trace_on()) trace("wheel: zoom %.2f notches%s, pending %.2f steps", g_wheel, fp ? " (first person: none)" : "", g_zoom.pending);
            g_wheel = 0;
        }
        if (in_first_person() || aiming_item(link_proc())) g_zoom.pending = g_zoom.frame_rate = 0;
        mouse_wheel::drop_stale(g_zoom, now);
    } else {
        g_zoom.pending = g_zoom.frame_rate = 0;
        if (wheel_mode == mouse_wheel::kBindings) g_wheel = 0;
    }
    if (wheel_mode == mouse_wheel::kFirstPerson && std::fabs(g_wheel) >= 1.0f) {
        bool want = g_wheel > 0;  // forward: into first person, backward: out
        g_wheel = 0;
        if (now >= g_r3_ready && want != in_first_person()) {
            g_r3_from = now;
            g_r3_to = now + 2;  // held for two logic steps, so the press lands on a logic step
            g_r3_ready = now + 12;
            trace("wheel: R3 press (%s first person)", want ? "into" : "out of");
        }
    }
    if (now >= g_r3_from && now < g_r3_to) s.buttons |= input::kStickR;
    leaf_filter_pad(s);
    lock_on_filter_pad(s);
    editor::filter_pad(s);  // the world editor's fly camera takes the controller (the game gets nothing)
}

// First-person aiming: Left stick (classic) (issue #666, aim_stick.h): the controller sticks swap while Link looks
// or aims in first person. In input::read() before the keyboard is merged in, so only controllers (and the scripted
// test sticks) swap.
void aim_stick_filter(input::PadState& s) {
    static std::atomic<bool> was{false};  // (traces only; input::read runs on more than one thread)
    bool on = false;
    if (aim_left_stick()) {
        static const bool wanted = (play_context_want(true), true);  // (the album, menus, events)
        (void)wanted;
        const uint32_t gi = GD(0x1046F0B0);
        const uint32_t st0 = ld32(gi + GI(playctx::kPlayerStatus0)), st1 = ld32(gi + GI(playctx::kPlayerStatus1));
        on = aim_stick::active(true, in_first_person(), camera_mouse::cannon_aim(link_proc(), link_in_ship()), st0, st1,
                               play_context());
        if (on != was.exchange(on)) trace("aim stick: %s (step %llu, subject camera %llu, proc %X, status %08X %08X)",
                             on ? "left stick aims" : "sticks as the game", (unsigned long long)step(),
                             (unsigned long long)g_subject_step, link_proc(), st0, st1);
    } else {
        was = false;
    }
    if (on) aim_stick::swap(s.lx, s.ly, s.rx, s.ry);
}

// the camera turned by the player lately: the right stick's manual camera ran, or the mouse / a swipe (and the
// swing, which counts as the player's: Link keeps his way while it turns) drove it
bool camera_turned_by_player() { return recent(g_manual_step, 2) || (g_synth && g_synth_step + 1 >= step()); }

}  // namespace mods

using namespace mods;

#if WWHD_DECOMP
float t60_camera_frame_take(int slot, float* pending);  // t60/t60_camera_input.cpp (decomp build only)
#endif

// ---- dCamera_c::manualCamera sites ----
// speed for this step: mouse (degrees -> speed units with this mode's f25) or the stick, linear
static void manual_speed(Cpu* c) {
    uint32_t cam = c->r[31];
    bool mouse;
    float dx = 0;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        mouse = g_synth && g_synth_step + 1 >= step();
        if (mouse) {
#if WWHD_DECOMP
            dx = t60_camera_frame_take(0, &g_direct_dx);  // (true 60: the frame's amount on each step, t60/t60_camera_input.cpp)
#else
            dx = g_direct_dx;
            g_direct_dx = 0;
#endif
        }
    }
    float speed;
    if (mouse) {
        // mouse right = stick right = negative speed (the camera stores stick x negated); dx in degrees
        // (the other way with Invert camera left/right)
        speed = camera_mouse::yaw_speed(dx * camera_invert::mouse_yaw_sign(invert_camera_x_on()), 1.0f,
                                        c->f[25].ps0);
    } else if (direct_camera()) {
        float x = (float)ldf32(cam + kCamStickX);
        speed = std::fmax(-1.0f, std::fmin(1.0f, x)) * camera_speed();
        // the boat's camera turns less per speed unit (its f25): as fast as on foot (steer.h, P7)
        if (direct_boat_speed() && link_in_ship()) speed *= steer::boat_speed_factor(c->f[25].ps0);
    } else {
        return;
    }
    stf32(cam + kCamSpeed, speed);
    if (trace_on() && mouse) trace("mouse rate dx=%.3f f25=%.4f speed=%.6f", dx, c->f[25].ps0, speed);
    static uint64_t n = 0;
    if (trace_on() && (n++ % 30) == 0) trace("manual camera speed %.3f (%s) f25=%.3f ship=%d", speed, mouse ? "mouse" : "stick", c->f[25].ps0, int(link_in_ship()));
}
extern "C" void site_02510448(Cpu* c) { manual_speed(c); }
extern "C" void site_025104A0(Cpu* c) { manual_speed(c); }

// the mouse or the swipe camera fed this step (g_synth is only set while one of them is active)
static bool mouse_step() { return g_synth && g_synth_step + 1 >= step(); }
// Mouse wheel: Zoom: a zoom waits for manualCamera
static bool zoom_waits() {
    std::lock_guard<std::mutex> lk(g_mu);
    return mouse_wheel::wants(g_zoom);
}

// The manual-mode wake-up belongs to the camera's decision, never to the pad: modes without
// direct mouse sites must see the proportional fallback. Let nextMode retain all its native
// restrictions (events, aiming, forced cameras); only replace its manual-start stick test.
extern "C" void hook_024FA9C8(Cpu* c) {
    const uint32_t cam = c->r[3];
    const uint32_t type = ld32(cam + 0x51C);
    bool manual = false;
    if (type < ld32(GD(0x10049348))) {  // dCamera_c::type_num
        const int16_t style = (int16_t)ld16(GD(0x10049350) + type * 0x40 + 0x18 + 12 * 2);
        manual = style >= 0 && ld32(GD(0x1004487C) + style * 0x84 + 4) == 10;  // MANUAL_CAMERA
    }
    const float value = (float)ldf32(cam + 0x178), y = (float)ldf32(cam + 0x174);
    const bool zoom = zoom_waits();
    const bool wake = manual && (mouse_step() || (zoom && value < 0.45f)) && !in_first_person() &&
                      !aiming_item(link_proc());
    if (wake) {
        stf32(cam + 0x178, 0.45f);  // above manual-start threshold, below stick-as-button threshold
        stf32(cam + 0x174, 0.0f);
    }
    const uint32_t cur = c->r[4];
    f_024FA9C8_orig(c);
    if (wake) {
        stf32(cam + 0x178, value);
        stf32(cam + 0x174, y);
    }
    // the camera's mode changes (0 follow, 1 targeting without a target, 2 with one, 4 first person, 12 manual ...)
    if (trace_on() && c->r[3] != cur) trace("camera nextMode %u -> %u", cur, c->r[3]);
    // Mouse wheel: Zoom: the camera holds still after an event (state loads, talks, doors: mEventFlags 0x200000) and
    // runs no engine until the stick, a button or Link moves (dCamera_c::Run 024FE3E8, its hold branch). The mouse
    // releases it through its pad stick; a waiting zoom releases it as the right stick does, once nextMode chose the
    // manual camera
    if (zoom && manual && c->r[3] == 12 && (ld32(cam + kCamEventFlags) & kCamHold)) {
        st32(cam + kCamEventFlags, ld32(cam + kCamEventFlags) & ~kCamHold);
        trace("wheel: the camera's hold released");
    }
    // Mouse wheel: Zoom: the distance on every step while the wheel zooms and 3 s after (wheel run measurements)
    if (trace_on() && g_zoom_step != ~0ull && step() <= g_zoom_step + 90)
        trace("wheel camera: mode %u R=%.1f V=%d", c->r[3], ldf32(cam + 0x3C), (int16_t)ld16(cam + 0x40));
}

// f28: vertical stick rate (+1 = stick up = V decreases by PER degrees per step: the latitude step, [sp+0x14] at the
// hook; the decomp build's point passes it, mods/camera_points.cpp)
static void mouse_pitch_rate(Cpu* c, double per) {
    if (!mouse_step()) return;
    float dy;
    {
        std::lock_guard<std::mutex> lk(g_mu);
#if WWHD_DECOMP
        dy = t60_camera_frame_take(1, &g_direct_dy);  // (true 60: the frame's amount on each step, t60/t60_camera_input.cpp)
#else
        dy = g_direct_dy;
        g_direct_dy = 0;
#endif
    }
    if (!(std::fabs(per) > 0.01)) return;
    // mouse down (dy > 0) looks down: V grows, so f28 < 0 (the other way with Invert camera up/down)
    c->f[28].ps0 = -dy / per * camera_invert::mouse_pitch_sign(input_map::invert_camera_y());
}

// Right stick up/down: Look up and down (Controls > Camera, mods::camera_stick_pitch; issue #661). manualCamera's
// vertical rate f28 (the stick's bezier-shaped y, after Invert camera up/down, or the mouse / swipe rate above) moves
// four things together, each by its style's step: the centre height, the radius, the latitude and the field of view.
// That is the game's zoom: up goes closer and lower, down further and higher. Look up and down keeps only the
// latitude, with the original distance, height and field of view: here the rate is taken out of f28 (the centre
// height, radius and field of view then see the stick at rest, as when it is pushed only sideways), and @02510DEC
// puts it back into the latitude delta, -(rate x latitude step) as the game forms it. The style's latitude limits,
// its crawl / swim / flight adjustments, the blocked-follow rate at a limit, the wall check and every mode change
// (targeting, events, first person, the follow camera taking over) stay the game's. Only manualCamera reads f28, so
// lock-on, first person, aiming, the boat's ride camera and the event cameras keep their own use of the stick.
// Zoom while holding (issue #688, camera_zoom_hold.h): while its button is held (L by default, or ZL) the rate stays
// in f28, so the stick (and the mouse / swipe) zooms as in the original; the tilt so far stays where it is.
struct LookPitch { bool pending = false; double rate = 0, per = 0; };
static LookPitch g_look_pitch;  // the game thread only: from @0251053C to @02510DEC of the same manualCamera run
static void look_pitch_take(Cpu* c, double per) {
    g_look_pitch.pending = false;
    if (!camera_stick_pitch()) return;
    const double rate = c->f[28].ps0;
    if (rate == 0.0) return;  // at rest: the game's own values, untouched
    if (camera_zoom_held()) {  // the game's zoom
        camera_zoom_used();
        static uint64_t n = 0;
        if (trace_on() && (n++ % 10) == 0) trace("zoom hold: rate %.3f zooms (original)", rate);
        return;
    }
    g_look_pitch = {true, rate, per};
    c->f[28].ps0 = 0.0;
}
// @02510DEC, the latitude delta f1 (before the descending-limits fix below)
static void look_pitch_give(Cpu* c) {
    if (!g_look_pitch.pending) return;
    g_look_pitch.pending = false;
    // added to the game's own delta: the mouse wheel's zoom rate (wheel_zoom_rate) stays in f28, -(rate x step)
    c->f[1].ps0 = c->f[1].ps1 = (float)(c->f[1].ps0 - g_look_pitch.rate * g_look_pitch.per);
    static uint64_t n = 0;
    if (trace_on() && (n++ % 10) == 0)
        trace("look pitch: rate %.3f x latitude step %.2f -> %.3f degrees (limits %.1f .. %.1f)", g_look_pitch.rate,
              g_look_pitch.per, c->f[1].ps0, c->f[2].ps0, c->f[3].ps0);
}
// Mouse wheel: Zoom (issue #696, mouse_wheel.h): this step's part of the wheel's zoom.
//   Original: added to f28 after Look up and down took the stick's (and the mouse's) rate, so it always zooms. True 60:
//   each step of a 30 Hz frame gets the frame's rate, as the game's stick (manRangeAdd takes x dt).
//   Distance only: the radius target alone, -(rate x radius step) (camParamVal(style, 14): the style table's row +
//   8 + 14 x 4), f28 untouched. Here, at @0251053C, the target is past the style's start-up copy (m11C == 0) and before
//   the radius's limited_range_addition (024F7DF4: the sum clamped into [minimum, maximum radius], the blocked follow
//   rate when it was), which reads it from the work. True 60: the frame's whole rate on its first step
//   (frame_first_rate), where manRangeAdd makes the frame's range test.
constexpr uint32_t kManualRadius = 0x37C + 0x30;                // dCamera_c::mWork (ManualWorkHD) mDirection.mRadius
constexpr uint32_t kViewFovy = 0x3C + 0x24, kManualHeight = 0x37C + 0x20;  // mViewCache.mFovy, the work's mCenterHeight
static void wheel_zoom_rate(Cpu* c) {
    const float part = mouse_wheel::smooth_part(wheel_zoom_smoothing());  // Wheel zoom smoothing (Off: all at once)
    const bool distance = wheel_zoom_style() == mouse_wheel::kStyleDistance;
    const uint32_t style = g_manual_style;
    float w;
    double pending;
    {
        std::lock_guard<std::mutex> lk(g_mu);
#if WWHD_DECOMP
        if (t60::active() && wwhd_t60_steps > 1)
            w = distance ? mouse_wheel::frame_first_rate(g_zoom, wwhd_t60_frame, t60::first_step(), step(), part)
                         : mouse_wheel::frame_rate(g_zoom, wwhd_t60_frame, step(), part);
        else
#endif
            w = mouse_wheel::rate(g_zoom, step(), part);
        pending = g_zoom.pending;
    }
    if (w == 0) return;
    if (distance) {
        if (style == ~0u) return;  // (no manualCamera run recorded)
        const uint32_t cam = c->r[31];
        const uint32_t params = GD(0x1004487C) + style * 0x84 + 8;  // the style's camParamVal row
        const float step_r = (float)ldf32(params + 14 * 4);
        const float before = (float)ldf32(cam + kManualRadius);
        const float after = mouse_wheel::distance_radius(before, w, step_r);
        stf32(cam + kManualRadius, after);
        g_zoom_step = step();
        if (trace_on())
            trace("wheel zoom (distance): rate %.3f x radius step %.1f: target %.1f -> %.1f (limits %.0f .. %.0f), pending %.2f",
                  w, step_r, before, after, ldf32(params + 11 * 4), ldf32(params + 12 * 4), pending);
        return;
    }
    const double before = c->f[28].ps0;
    c->f[28].ps0 = mouse_wheel::combine(before, w);
    g_zoom_step = step();
    if (trace_on()) trace("wheel zoom: rate %.3f (game %.3f) -> f28 %.3f, pending %.2f", w, before, c->f[28].ps0, pending);
}
namespace mods {
void manual_pitch_rate(Cpu* c, double per) {
    mouse_pitch_rate(c, per);
    look_pitch_take(c, per);
    wheel_zoom_rate(c);
}
}  // namespace mods
extern "C" void site_0251053C(Cpu* c) { mods::manual_pitch_rate(c, ldf32(c->r[1] + 0x14)); }
// V smoothing (cSAngle * f1, f1 = [sp+0x18]) and U smoothing (f1 = [sp+0x1C])
extern "C" void site_02510EA0(Cpu* c) {
    if (mouse_step()) c->f[1].ps0 = 1.0;
}
extern "C" void site_02510EE4(Cpu* c) {
    if (mouse_step() || direct_camera()) c->f[1].ps0 = 1.0;
}

// manualCamera's latitude-only limited_range_addition call. f1 is the pitch delta,
// f2/f3 are the live style endpoints (after crawling/flying/lock-on adjustments).
// The game's helper reverses a descending range; cancel that for camera input.
// Keep the centre-height, radius and FOV calls, first person and aiming unchanged.
extern "C" void site_02510DEC(Cpu* c) {
    look_pitch_give(c);
    c->f[1].ps0 = camera_invert::manual_pitch_delta(c->f[1].ps0, c->f[2].ps0, c->f[3].ps0);
}

// ---- Invert camera up/down: right after the camera's CPad_GET_SUBSTICK_POS_Y calls (f1 = stick y)
static void camera_stick_y(Cpu* c, const char* site, bool game_inverts = false) {
    if (!input_map::invert_camera_y()) return;
    const float y = (float)c->f[1].ps0, seen = camera_invert::aim_stick_y(y, true, game_inverts);
    c->f[1].ps0 = c->f[1].ps1 = seen;  // lfs result: both halves
    static uint64_t n = 0;
    if (y != 0.0f && trace_on() && (n++ % 30) == 0) trace("invert camera: %s stick y %.2f -> %.2f", site, y, seen);
}
// dCamera_c::CalcSubjectAngle's Y (issue #1029). The game's aiming option is read from the save area (game_inverts_aim),
// not told from the site: the decomp build has one point for both branches.
static void subject_stick_y(Cpu* c, const char* site) { camera_stick_y(c, site, game_inverts_aim()); }
extern "C" void site_024F9DA4(Cpu* c) { camera_stick_y(c, "024F9DA4"); }  // dCamera_c::updatePad
extern "C" void site_0250074C(Cpu* c) { camera_stick_y(c, "0250074C"); }  // dCamera_c::initPad
extern "C" void site_02506C68(Cpu* c) { subject_stick_y(c, "02506C68"); }  // dCamera_c::CalcSubjectAngle (first person, aiming)
extern "C" void site_02506C80(Cpu* c) { subject_stick_y(c, "02506C80"); }  // the same, with the game's inverted-aiming option
extern "C" void site_02171B1C(Cpu* c) { camera_stick_y(c, "02171B1C"); }  // new_himo2_move: rope-swing event camera

// ---- Invert camera left/right (issue #604): right after the camera's CPad_GET_SUBSTICK_POS_X calls (f1 = stick x)
static void camera_stick_x(Cpu* c, const char* site) {
    if (!invert_camera_x_on()) return;
    const float x = (float)c->f[1].ps0;
    c->f[1].ps0 = camera_invert::stick_x(x, true, camera_invert::Use::kCamera);
    c->f[1].ps1 = c->f[1].ps0;  // lfs result: both halves
    static uint64_t n = 0;
    if (x != 0.0f && trace_on() && (n++ % 30) == 0) trace("invert camera: %s stick x %.2f -> %.2f", site, x, -x);
}
extern "C" void site_024F9D98(Cpu* c) { camera_stick_x(c, "024F9D98"); }  // dCamera_c::updatePad
extern "C" void site_0250073C(Cpu* c) { camera_stick_x(c, "0250073C"); }  // dCamera_c::initPad
extern "C" void site_02506C5C(Cpu* c) { camera_stick_x(c, "02506C5C"); }  // dCamera_c::CalcSubjectAngle (first person, aiming)
extern "C" void site_02506C74(Cpu* c) { camera_stick_x(c, "02506C74"); }  // the same, with the game's inverted-aiming option
extern "C" void site_02171B28(Cpu* c) { camera_stick_x(c, "02171B28"); }  // new_himo2_move: rope-swing event camera
extern "C" void site_02171DCC(Cpu* c) { camera_stick_x(c, "02171DCC"); }  // the same statement, compiled twice

// ---- First person and item aims with the mouse camera (issue #558; camera_mouse.h subject_step) ----
// dCamera_c::CalcSubjectAngle (this: r27), its GamePad (gyro) branch: x (f22) and y (f0) are the GamePad's turn x 30,
// before y's swim inversion (r31: swimming); f31 is the style's speed, f28 its yaw range, f27 its pitch range (the
// swim one while swimming). The mouse's turn is added there, so the game's own clamps, pitch limits and zoom
// slow-down still apply. The game takes this branch only with the right stick at rest (as the gyro): a pushed stick
// aims instead. It runs twice a step when the camera asks too (Link, then the camera): the movement is used once.
extern "C" void site_02506CEC(Cpu* c) {
    const uint32_t cam = c->r[27];
    const uint32_t style = ld32(cam + 0x384), flags = ld16(GD(0x1004487C) + style * 0x84 + 0x80);
    if (flags & 0x20) return;  // a style that reads the input as an absolute angle (none of the game's subject styles)
    double k = c->f[31].ps0;
    // the telescope / Picto Box zoom slow-down, as the game applies it after this point (k x (1 - slow x zoom))
    const uint32_t pad = ld32(cam + 0x124);
    if ((flags & 0x10) && !(ld32(GD(0x1046F0B0) + GI(pad * 16 + 0x5CD8)) & 0x2000))
        k = (float)(k - (float)(k * ldf32(cam + 0x770)) * ldf32(cam + 0x390));
    float dx, dy;
    camera_mouse::SubjectStep st;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_look_step == ~0ull || step() > g_look_step + 1) {
            g_frame_dx = g_frame_dy = 0;
            return;
        }
        camera_mouse::StepSpeeds kk{k, k};
#if WWHD_DECOMP
        // true 60 (camera_mouse.h frame_part): the frame's movement spread over its steps, once per step
        if (t60::active() && wwhd_t60_steps > 1) {
            if (g_look_used_key == wwhd_t60_step_counter) return;  // its second call in the step (camera after Link)
            g_look_used_key = wwhd_t60_step_counter;
            g_frame_dx += g_look_dx, g_frame_dy += g_look_dy;
            g_look_dx = g_look_dy = 0;
            dx = (float)camera_mouse::frame_part(g_frame_dx, wwhd_t60_stepk, wwhd_t60_steps);
            dy = (float)camera_mouse::frame_part(g_frame_dy, wwhd_t60_stepk, wwhd_t60_steps);
            g_frame_dx -= dx, g_frame_dy -= dy;
            kk = camera_mouse::step_speeds(k, wwhd_t60_dt, g_in_subject_camera);
        } else
#endif
        {
            dx = g_look_dx, dy = g_look_dy;
            g_look_dx = g_look_dy = 0;
        }
        if (dx == 0 && dy == 0 && std::fabs(g_look_rest_yaw) < 0.5 && std::fabs(g_look_rest_pitch) < 0.5) return;
        st = camera_mouse::subject_step(dx, dy, g_look_rest_yaw, g_look_rest_pitch, kk.yaw, c->f[28].ps0, c->f[27].ps0,
                                        ldf32(cam + 0x38C), c->r[31] != 0, kk.pitch);
        g_look_rest_yaw = st.rest_yaw, g_look_rest_pitch = st.rest_pitch;
        g_look_used_step = step();
    }
    c->f[22].ps0 = c->f[22].ps1 = (float)(c->f[22].ps0 + st.x);
    c->f[0].ps0 = c->f[0].ps1 = (float)(c->f[0].ps0 + st.y);
    if (trace_on())
        trace("mouse look right=%.3f down=%.3f style=%u k=%.5f yaw max=%.1f pitch max=%.1f x+=%.6f y+=%.6f rest %.3f %.3f",
              dx, dy, style, k, c->f[28].ps0, c->f[27].ps0, st.x, st.y, st.rest_yaw, st.rest_pitch);
}
// dCamera_c::subjectCamera: the drawn view's ease towards those angles (cSAngle * f1, f1 = camera parameter 20), V
// (02508380) and U (025083C4), outside the lock-on branch. While the mouse looks around the view follows at once.
static bool mouse_looked() {
    std::lock_guard<std::mutex> lk(g_mu);
    return recent(g_look_used_step, 8);
}
extern "C" void site_02508380(Cpu* c) {
    if (mouse_looked()) c->f[1].ps0 = c->f[1].ps1 = camera_mouse::kMouseViewEase;
}
// U: r3 points at the difference to ease (target - view, s16 at sp+0x12), sp+0x08 is the yaw the subject angle added
// to Link's facing (angU). When Link turned himself this step (setBodyAngleToCamera: he called CalcSubjectAngle, the
// camera did not), the target counts that turn twice: the camera's base (Link's new facing) plus angU (new - old).
// The ease hid it (0.45 x 2 = 90 % of a step, then back); at once the view would jump twice as far and back, so the
// view goes to Link's facing. The telescope and Picto Box (procScope: Link follows the camera) are right as they are.
// The decomp build's point (camera_points.cpp wwhd_camera_ease) passes DIFF and ANG, its own locals, to subject_ease_u.
void subject_ease_u(Cpu* c, uint32_t diff, uint32_t ang) {
    if (!mouse_looked()) return;
    c->f[1].ps0 = c->f[1].ps1 = camera_mouse::kMouseViewEase;
    if (g_subject_own_angle) return;
    st16(diff, (uint16_t)((int16_t)ld16(diff) - (int16_t)ld16(ang)));
}
extern "C" void site_025083C4(Cpu* c) { subject_ease_u(c, c->r[1] + 0x12, c->r[1] + 0x08); }

// Logic-step camera measurements, enabled only by WWHD_MODS_TRACE.
static void camera_trace(uint32_t cam, const char* mode, int16_t before) {
    if (!trace_on()) return;
    int16_t after = (int16_t)ld16(cam + 0x42);
    trace("camera mode=%s U=%d dU=%d V=%d R=%.1f manual=%llu dx=%.3f dy=%.3f synth=%d proc=%X type=%u mode=%u style=%u",
          mode, after, (int16_t)(after - before), (int16_t)ld16(cam + 0x40), ldf32(cam + 0x3C),
          (unsigned long long)g_manual_step, g_dx, g_dy, g_synth, link_proc(), ld32(cam + 0x51C), ld32(cam + 0x13C), ld32(cam + 0x514));
}
extern "C" void hook_0250D4E8(Cpu* c) {
    uint32_t cam = c->r[3];
    int16_t before = (int16_t)ld16(cam + 0x42);
    f_0250D4E8_orig(c);
    camera_trace(cam, "ride", before);
}

// which camera mode ran (for the mouse: manual camera vs first person)
extern "C" void hook_0250FDC8(Cpu* c) {
    g_manual_step = step();
    g_manual_style = c->r[4];
    uint32_t cam = c->r[3];
    int16_t before = (int16_t)ld16(cam + 0x42);
    f_0250FDC8_orig(c);
    camera_trace(cam, "manual", before);
    // Mouse wheel: Zoom: the camera after each run while the wheel zooms and 3 s after (wheel run measurements): the
    // drawn radius, latitude, centre height above Link's attention point and field of view, and the radius target
    if (trace_on() && g_zoom_step != ~0ull && step() <= g_zoom_step + 90)
        trace("wheel view: R=%.2f target=%.2f V=%d H=%.3f fov=%.3f eyeY=%.2f", ldf32(cam + 0x3C), ldf32(cam + kManualRadius),
              (int16_t)ld16(cam + 0x40), ldf32(cam + kManualHeight), ldf32(cam + kViewFovy), ldf32(cam + 0x3C + 0x14 + 4));
}
extern "C" void hook_025071FC(Cpu* c) {
    if (g_subject_step == ~0ull || step() > g_subject_step + 2) trace("first person (subject camera) starts");
    g_subject_step = step();
    g_cam.store(c->r[3], std::memory_order_relaxed);
    const uint32_t cam = c->r[3];
    g_subject_own_angle = ld8(cam + 0x381) != 0;  // m37D: CalcSubjectAngle not yet run this step (site_025083C4)
    g_in_subject_camera = true;
    f_025071FC_orig(c);
    g_in_subject_camera = false;
    if (trace_on()) {
        const uint32_t style = ld32(cam + 0x384), row = GD(0x1004487C) + style * 0x84;
        trace("subject: style %u flags %04X pitch max %.1f speed %.4f yaw max %.1f slow %.3f m384 %.5f m388 %.5f m38C %.3f U %d V %d",
              style, ld16(row + 0x80), ldf32(row + 0x54), ldf32(row + 0x5C), ldf32(row + 0x68), ldf32(cam + 0x770),
              ldf32(cam + 0x388), ldf32(cam + 0x38C), ldf32(cam + 0x390), (int16_t)ld16(cam + 0x42), (int16_t)ld16(cam + 0x40));
    }
}

// daPy_Execute: Link (left click mapping, traces)
namespace mods { void link_executed(uint32_t link); }  // turbo.cpp: control traces
extern "C" void hook_0240EBB0(Cpu* c) {
    uint32_t l = c->r[3];
    g_link.store(l, std::memory_order_relaxed);
#if WWHD_ONLINE
    mods::coop::link_executes(l);  // (online co-op: his particles and items, for the other players)
#endif
    f_0240EBB0_orig(c);
#if WWHD_ONLINE
    mods::coop::link_executes(0);
#endif
    link_executed(l);
}
