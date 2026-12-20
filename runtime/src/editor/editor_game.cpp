// World editor: the game's side (editor_game.h).
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>
#include "strike_reach.h"
#include "editor_game.h"
#include "marks.h"
#include "ray_ground.h"


#include "../gfx/renderer.h"
#include "../hle/save_root.h"
#include "../input.h"
#include "../mods/game_archive_copies.h"
#include "../mods/guest_mods.h"
#include "../mods/code_mods.h"
#include "../mods/mod_actor.h"
#include "../mods/actor_model_cache.h"
#include "../mods/packages.h"
#include "../mods/story_actors.h"
#include "../mods/mod_searchlight.h"
#include "../mods/story_game_pieces.h"
#include "../mods/story_kit_models.h"
#include "../mods/story_npc_catalogue.h"
#include "../mods/story_demo.h"
#include "../mods/story_items.h"
#include "../mods/story_bag.h"
#include "../mods/item_icons.h"
#include "../mods/story_mail.h"
#include "../mods/story_mail_book.h"
#include "../mods/story_manifest.h"
#include "../mods/story_notebook.h"
#include "../mods/story_notebook_list.h"
#include "../mods/story_reload.h"
#include "../mods/story_room_paths.h"
#include "../mods/story_chart.h"
#include "../mods/story_treasure.h"
#include "../mods/story_scenes.h"
#include "../mods/story_store.h"
#include "../build_info.h"
#include "../screenshot.h"
#include "../mods/guest_png.h"
#include "../platform/host.h"
#include "../platform/process.h"
#include "../gx2/gx2.h"
#include "mcp_game.h"
#include "bg_game.h"
#include <random>
#include <cwchar>
#ifndef _WIN32
#include <sys/resource.h>
#endif
#include <span>
#include "../overlay/text_entry.h"
#include "../overlay/hostui.h"
#include "../overlay/overlay.h"
#include "../runtime.h"
#include "../guest_pointer.h"
#include "../savestate.h"
#include "guest_addr.h"
#include "../mods/mod_stages.h"
#include "stage_files.h"
#include "../test_input.h"

namespace editor {
namespace {
namespace fs = std::filesystem;
constexpr double kPi = 3.14159265358979323846;

// ---------------------------------------------------------------- enabled
std::atomic<int> g_enabled{-1};  // -1: not read yet
bool env_on() {
    for (const char* name : {"WWHD_EDITOR_MODE", "WWHD_EDITOR"})
        if (const char* e = std::getenv(name); e && *e == '1') return true;
    return false;
}

// ---------------------------------------------------------------- the story records, for any thread
// read_state, the quest graph, the status bar and the Flags panel read story records from any thread (the UI
// every frame): the game thread keeps a copy of the loaded Quest Log's story area, refreshed a few times a
// second and right after the editor writes records (records_tick).
std::mutex g_records_mu;
std::vector<uint8_t> g_records_copy;  // under g_records_mu; empty: no story progress seen
void records_tick(bool now = false);   // game thread

// ---------------------------------------------------------------- status and game-thread jobs
std::mutex g_status_mu;
std::string g_status;
// island buildings being prepared for a mod (prepare_piece): "preparing", "ready", "failed: ..."
std::mutex g_piece_mutex;
// models whose collision prepare_model is preparing ({mod, model}): Host::collision_preparing
std::mutex g_collision_mutex;
std::set<std::pair<std::string, std::string>> g_collision_preparing;
std::map<std::pair<std::string, std::string>, std::string> g_piece_states;
// "a villager of the island (Grandma)": the character's name when the NPC catalogue knows the code
void name_layout_conflicts(const story_notebook::ManifestActor& actor, Value& result) {
    for (auto& c : result["conflicts"].array) {
        const std::string id = c.get("id").string();
        const auto first = id.find(':'), second = id.find(':', first + 1);
        if (first == std::string::npos || second == std::string::npos) continue;
        const std::string code = id.substr(first + 1, second - first - 1);
        auto same = [](std::string a, std::string b) {
            for (char& ch : a) ch = char(std::tolower((unsigned char)ch));
            for (char& ch : b) ch = char(std::tolower((unsigned char)ch));
            return a == b;
        };
        std::string name;
        for (const auto& e : story_notebook::npc_catalogue().entries)
            for (const auto& a : e.actors)
                if (name.empty() && same(a.code, code) && a.stage == actor.stage && (a.room < 0 || a.room == int(actor.room))) name = e.display();
        if (name.empty())
            for (const auto& e : story_game_objects::catalogue().entries)
                if (name.empty() && same(e.native_name, code)) name = e.label;
        if (name.empty()) continue;
        c["message"] = c.get("message").string() + " (" + name + ")";
        c["name"] = name;
    }
}
uint64_t g_test_load_serial=0;
Value g_test_load_result; // protected by g_status_mu; read_state/MCP may poll it
void set_status(const std::string& s) {
    LOG("[editor] %s", s.c_str());
    std::lock_guard<std::mutex> lk(g_status_mu);
    g_status = s;
}
std::mutex g_jobs_mu;
std::vector<std::function<void(Cpu*)>> g_jobs;
void post(std::function<void(Cpu*)> job) {
    std::lock_guard<std::mutex> lk(g_jobs_mu);
    g_jobs.push_back(std::move(job));
}
// The game thread's Cpu while it runs the editor's services (a script's commands run there too).
thread_local Cpu* t_game = nullptr;
// Runs `f` on the game thread and waits for it (at most `ms`): directly when this is the game thread.
bool on_game(const std::function<void(Cpu*)>& f, std::string& why, int ms = 1500) {
    if (t_game) {
        f(t_game);
        return true;
    }
    struct Wait {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
    };
    auto w = std::make_shared<Wait>();
    post([w, f](Cpu* c) {
        f(c);
        std::lock_guard<std::mutex> lk(w->mu);
        w->done = true;
        w->cv.notify_all();
    });
    std::unique_lock<std::mutex> lk(w->mu);
    if (!w->cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return w->done; })) return why = "the game did not answer (paused or loading)", false;
    return true;
}

// ---------------------------------------------------------------- game addresses (as story_scenes.cpp uses them)
const uint32_t kPlayFn = GC(0x025200D4), kCameraFn = GC(0x024F8044), kStopCamera = GC(0x02514F2C), kStartCamera = GC(0x02514F38),
               kSetCamera = GC(0x02514F50), kSetCameraFovy = GC(0x02514F88), kResetCamera = GC(0x02515048), kOrder = GC(0x0253EC0C), kCheckStart = GC(0x0253FD1C),
               kEnd = GC(0x0253EFA8), kHideHud = GC(0x025916C4), kShowHud = GC(0x0259169C);
const uint32_t kSearchName = GC(0x025C109C);      // dStage_searchName: the object name table entry of a stage actor name
const uint32_t kSeStartSystem = GC(0x025E1988);   // mDoAud_seStartSystem(id): a sound effect without a place
constexpr uint32_t kControl = 0x51D0, kMode = 0x5292, kOrderCount = 0x5290, kStage = 0x5134;
const uint32_t kPlayer = GI(0x5B34), kHudShown = GI(0x5C22);  // moved in the Japanese build (guest_addr.h GI)
constexpr uint32_t kCenter = 0x10, kEye = 0x1C, kActive = 0x4;  // dCamera_c (d_camera.h)
constexpr uint32_t kPos = 0x314, kRoom = 0x326, kAngleY = 0x32A;  // fopAc_ac_c

uint32_t call(Cpu* c, uint32_t fn, std::initializer_list<uint32_t> args = {}) {
    Cpu k = *c;
    return guest_call(&k, fn, args);
}
double call_f1(Cpu* c, uint32_t fn, std::initializer_list<uint32_t> args) {
    Cpu k = *c;
    guest_call(&k, fn, args);
    return k.f[1].ps0;
}
std::string stage_of(uint32_t play) {
    char s[9] = {};
    std::memcpy(s, mem::ptr(play + kStage), 8);
    return s;
}

// ---------------------------------------------------------------- fly camera
bool request_play(bool from_camera, bool restore, std::string& why);  // Play (below)
struct FlyInput {
    float lx = 0, ly = 0, rx = 0, ry = 0;
    uint32_t buttons = 0;
    float mdx = 0, mdy = 0, wheel = 0;
};
std::mutex g_fly_mu;
FlyInput g_in;                 // under g_fly_mu
std::atomic<int> g_fly_want{0};  // 1 on, 2 off, 3 off with Link at the camera
std::atomic<bool> g_flying{false};
FlyView g_view;                // under g_fly_mu

struct Fly {
    bool active = false;
    uint32_t play = 0, camera = 0, scratch = 0;
    std::string stage;
    uint8_t saved[24] = {};
    bool camera_was_active = false, hud = false;
    double eye[3] = {}, yaw = 0, pitch = 0;  // yaw 0: +z (the game's angle 0), pitch up positive
    float speed = 1000;                     // units per second
    uint32_t held = ~0u;                    // controller buttons held at the last step
} g_fly;
// view_mark: the fly camera's field of view in degrees (dCamera_c::Set(center, eye, fovy, bank), 02514F88); 0 keeps the
// camera's own (dCamera_c::Set(center, eye)). Ends with the fly camera.
std::atomic<float> g_fly_fovy{0};
// A view the fly camera takes when it starts next (Stop, a resumed editor view) and a point to look at.
struct ResumeView {
    bool set = false;
    double eye[3] = {}, yaw = 0, pitch = 0;
    float speed = 1000;
};
ResumeView g_resume;                       // game thread
ResumeView g_after_play;  // game thread: focus asked in Play (editor MCP gap 7): the view once the editor's view is back
std::mutex g_focus_mu;
bool g_focus_set = false;                  // under g_focus_mu
struct Walk {
    bool active = false;
    WorldPoint to{};
    float within = 60;
    uint64_t until = 0;
    std::string status, why;
    float best = 1e30f;
    unsigned since_best = 0;
};
std::mutex g_walk_mu;
Walk g_walk;
// defeat_enemies (MCP play-testing): the game's own light-arrow death for each enemy in Link's room. A light arrow's
// attack collider (d_a_arrow: AtType 0x100000, power 0xFF, spl 0xB), owned by Link, is set at each enemy every logic step
// until it hits; every normal enemy has its own light-arrow branch (d_a_bk, d_a_mo2, d_a_cc, ...: enemyice's shrink
// timer), and the shared enemy_ice then runs the game's light death: the shrink effect and sounds, the item ball, the
// enemy's death switch, fopAcM_onActor, the delete (so a room's enemies-dead shutter and door see the room clear).
// Collider: dCcD_Stts + dCcD_Cyl + its source, built as mod actors build theirs (mod_actor.cpp), one per enemy slot,
// in guest memory reserved at the start (the collision lists keep pointers to them for the frame).
namespace strike {
constexpr uint32_t kSlots = 32, kSlotBytes = 0x200, kStts = 0, kCyl = 0x40, kSrc = 0x170, kCenter = 0x1C0;
constexpr uint32_t kAtLightArrow = 0x100000;
// the actor's lock-on point's height (fopAc_ac_c attention_info +0x388: its position +0x08, y +0x0C); the cylinder's
// height (cM3dGCyl {center, r +0xC, h +0x10})
constexpr uint32_t kLockOnY = 0x388 + 0x08 + 4, kCylHeight = 0x10;
constexpr unsigned kSteps = 450;  // 15 s of logic steps
uint32_t g_memory = 0;
struct Target {
    uint32_t actor = 0, pid = 0;
    uint16_t profile = 0;
    bool built = false, hit = false, gone = false;
};
struct State {
    bool active = false;
    std::vector<Target> targets;
    unsigned steps = 0;
    std::string status, why;
};
std::mutex g_mu;
State g_state;
bool alive(const Target& t) { return t.actor >= 0x10000000 && t.actor < 0x50000000 && ld32(t.actor + 4) == t.pid && ld16(t.actor + 0xE) == t.profile; }
void build(Cpu* c, uint32_t slot, uint32_t link) {
    const uint32_t stts = slot + kStts, cyl = slot + kCyl, src = slot + kSrc;
    std::memset(mem::ptr(slot), 0, kSlotBytes);
    call(c, GC(0x0200BD2C), {stts});
    call(c, GC(0x02515DA0), {stts + 0x1C});
    st32(stts + 0x18, GD(0x1004AE88));
    st32(stts + 0x1C, GD(0x1004AEC0));
    call(c, GC(0x02515F14), {stts, 255, 0, link});  // dCcD_Stts::Init: Link owns the hit
    call(c, GC(0x02515FB8), {cyl});
    st32(cyl + 0x114, GD(0x100015A8));
    st32(cyl + 0x110, GD(0x1001251C));
    call(c, GC(0x02018590), {cyl + 0x118});
    st32(cyl + 0x3C, GD(0x1004B108));
    st32(cyl + 0x114, GD(0x1004B160));
    st32(cyl + 0x12C, GD(0x1004B150));
    // the source as d_a_arrow's light arrow: type, power 0xFF (no extra damage where a branch falls through), its sprm
    // vs enemies only (no light-arrow switches, no pots), arrow sound, hit mark, spl 0xB (no guard); r 140, h 280
    st32(src + 4, kAtLightArrow);
    st8(src + 8, 0xFF);
    st32(src + 0xC, 3);
    st8(src + 0x1C, 7);
    st8(src + 0x1D, 0xD);
    st8(src + 0x1E, 0xB);
    st32(src + 0x3C, f32_as_u32(140.f));
    st32(src + 0x40, f32_as_u32(280.f));
    call(c, GC(0x02516518), {cyl, src});  // dCcD_Cyl::Set
    st32(cyl + 0x44, stts);
    st32(cyl + 0x00, 3), st32(cyl + 0x10, kAtLightArrow), st8(cyl + 0x14, 0xFF), st8(cyl + 0x6C, 7), st8(cyl + 0x6E, 0xD), st8(cyl + 0x6F, 0xB);
}
void tick(Cpu* c) {
    std::lock_guard l(g_mu);
    if (!g_state.active || !g_memory) return;
    const uint32_t play = call(c, kPlayFn), link = play ? ld32(play + kPlayer) : 0;
    if (!play || !link) return;
    unsigned left = 0, hit = 0;
    for (size_t i = 0; i < g_state.targets.size() && i < kSlots; ++i) {
        Target& t = g_state.targets[i];
        if (t.gone) continue;
        // gone: deleted, or its light death done (enemy_ice sets health -0x80, fopAc_ac_c::health s8 at +0x3A1), also when
        // another enemy's cylinder was the one that took it (the hit is the collision manager's, not ours to count)
        if (!alive(t) || int8_t(ld8(t.actor + 0x3A1)) == -128) { t.hit = t.hit || int8_t(ld8(t.actor + 0x3A1)) == -128; t.gone = true; continue; }
        ++left;
        if (t.hit) continue;  // its light death runs (about 3 s)
        const uint32_t slot = g_memory + uint32_t(i) * kSlotBytes, cyl = slot + kCyl, stts = slot + kStts;
        if (!t.built) build(c, slot, link), t.built = true;
        else if (call(c, GC(0x025160DC), {cyl}) & 0xFF) {  // ChkAtHit: last step's hit
            const uint32_t by = call(c, GC(0x02515BBC), {cyl + 0x50});  // GetAtHitAc
            call(c, GC(0x02516094), {cyl});                         // ClrAtHit
            if (by == t.actor) { t.hit = true; continue; }
        }
        // centred a little behind the enemy (a shield or guard sphere in front is not touched), its feet below, and as tall
        // as reaches the point a player's arrow flies to: its lock-on point (attention_info.position; d_a_am's is 330 up, by
        // its eye, the only part its light arrow takes), at least the arrow's own 280
        const double a = double(int16_t(ld16(t.actor + 0x32A))) * 3.14159265358979323846 / 32768.0;
        const float x = u32_as_f32(ld32(t.actor + 0x314)) - float(std::sin(a) * 60), y = u32_as_f32(ld32(t.actor + 0x318)) - 50,
                    z = u32_as_f32(ld32(t.actor + 0x31C)) - float(std::cos(a) * 60);
        st32(slot + kCenter, f32_as_u32(x)), st32(slot + kCenter + 4, f32_as_u32(y)), st32(slot + kCenter + 8, f32_as_u32(z));
        st32(cyl + 0x118 + kCylHeight, f32_as_u32(strike_reach::strike_height(u32_as_f32(ld32(t.actor + kLockOnY)) - y)));
        call(c, GC(0x020182E0), {cyl + 0x118, slot + kCenter});  // SetC
        call(c, GC(0x02515E50), {stts + 0x1C});                   // the status moves with it
        call(c, GC(0x0200E240), {play + 0x26A4, cyl});            // into the collision manager for this step
    }
    for (const auto& t : g_state.targets) hit += t.hit;
    if (!left) {
        g_state.active = false, g_state.status = "done";
        LOG("[editor] defeat_enemies: all %zu defeated (%u took the light arrow's hit)", g_state.targets.size(), hit);
    } else if (++g_state.steps >= kSteps) {
        g_state.active = false, g_state.status = "stopped";
        g_state.why = std::to_string(left) + " enemy(ies) never took the hit (out of reach: burrowed, under water, invulnerable, a boss)";
        LOG("[editor] defeat_enemies: stopped, %u left", left);
        for (const auto& t : g_state.targets)
            if (!t.gone) LOG("[editor] defeat_enemies: left: actor %08X profile %04X hit %d health %d group %u", t.actor, t.profile, int(t.hit), int(int8_t(ld8(t.actor + 0x3A1))), unsigned(ld8(t.actor + 0x2DA)));
    }
}
}  // namespace strike
void reserve_strike_memory() {
    if (!strike::g_memory) strike::g_memory = mem::runtime_alloc(strike::kSlots * strike::kSlotBytes, 32);
}
double g_focus[3] = {};
double g_focus_back = 700, g_focus_yaw = 0;  // how far back the camera goes; the direction it looks (radians)
bool g_focus_turn = false;                  // false: it keeps its own direction
int g_retry = 0;                           // logic steps a wanted fly start keeps trying (after a load)
ResumeView current_view() {
    ResumeView v;
    v.set = true;
    for (int i = 0; i < 3; i++) v.eye[i] = g_fly.eye[i];
    v.yaw = g_fly.yaw, v.pitch = g_fly.pitch, v.speed = g_fly.speed;
    return v;
}

void publish_view(Cpu* c) {
    FlyView v;
    v.on = g_fly.active;
    if (g_fly.active) {
        for (int i = 0; i < 3; i++) v.eye[i] = float(g_fly.eye[i]);
        const double cp = std::cos(g_fly.pitch);
        const double f[3] = {std::sin(g_fly.yaw) * cp, std::sin(g_fly.pitch), std::cos(g_fly.yaw) * cp};
        for (int i = 0; i < 3; i++) v.target[i] = float(g_fly.eye[i] + f[i] * 500);
        v.speed = g_fly.speed;
        v.stage = g_fly.stage;
        const uint32_t link = ld32(g_fly.play + kPlayer);
        v.room = link ? int8_t(ld8(link + kRoom)) : -1;
    }
    (void)c;
    std::lock_guard<std::mutex> lk(g_fly_mu);
    g_view = v;
}

void fly_submit(Cpu* c) {
    const double cp = std::cos(g_fly.pitch);
    const double f[3] = {std::sin(g_fly.yaw) * cp, std::sin(g_fly.pitch), std::cos(g_fly.yaw) * cp};
    for (int i = 0; i < 3; i++) {
        stf32(g_fly.scratch + 4 * i, g_fly.eye[i] + f[i] * 500);  // center
        stf32(g_fly.scratch + 12 + 4 * i, g_fly.eye[i]);         // eye
    }
    if (const float fovy = g_fly_fovy.load(); fovy > 0) {
        Cpu k = *c;
        k.f[1].ps0 = fovy;
        guest_call(&k, kSetCameraFovy, {g_fly.camera, g_fly.scratch, g_fly.scratch + 12, 0});  // bank 0
    } else
        call(c, kSetCamera, {g_fly.camera, g_fly.scratch, g_fly.scratch + 12});
}

bool fly_start(Cpu* c, std::string& why) {
    if (!(why = ss::control_problem()).empty()) return false;
    if (story_scenes::active()) return why = "a mod scene is running", false;
    const uint32_t play = call(c, kPlayFn), camera = call(c, kCameraFn);
    if (!play || !mem::in_mem2(camera) || !ld32(play + kPlayer)) return why = "Link is not in the scene", false;
    if (ld8(play + kMode) || ld8(play + kOrderCount)) return why = "an event is running", false;
    // a compulsory event without an event script, as a mod scene starts it (story_scenes.cpp): Link
    // stands still, no stage or save flags are involved
    uint8_t previous[0xF4];
    std::memcpy(previous, mem::ptr(play + kControl), sizeof previous);
    if (!call(c, kOrder, {play + kControl, 3, 1, 0, 0, 0, 0, 0xFFFFFFFFu, 0xFF})) return why = "the game refused the event", false;
    if (!call(c, kCheckStart, {play + kControl}) || ld8(play + kMode) != 3) {
        std::memcpy(mem::ptr(play + kControl), previous, sizeof previous);
        return why = "the game refused the event", false;
    }
    if (!g_fly.scratch) g_fly.scratch = mem::host_alloc(32, 16);
    g_fly.active = true;
    g_fly.play = play;
    g_fly.camera = camera;
    g_fly.stage = stage_of(play);
    std::memcpy(g_fly.saved, mem::ptr(camera + kCenter), 24);
    g_fly.camera_was_active = ld8(camera + kActive) != 0;
    g_fly.hud = ld8(play + kHudShown) != 0;
    g_fly.held = ~0u;
    double center[3];
    for (int i = 0; i < 3; i++) {
        center[i] = ldf32(camera + kCenter + 4 * i);
        g_fly.eye[i] = ldf32(camera + kEye + 4 * i);
    }
    const double d[3] = {center[0] - g_fly.eye[0], center[1] - g_fly.eye[1], center[2] - g_fly.eye[2]};
    g_fly.yaw = std::atan2(d[0], d[2]);
    g_fly.pitch = std::atan2(d[1], std::hypot(d[0], d[2]));
    call(c, kStopCamera, {camera});
    call(c, kHideHud);
    {
        std::lock_guard<std::mutex> lk(g_fly_mu);
        g_in = FlyInput{};
    }
    if (g_resume.set) {
        for (int i = 0; i < 3; i++) g_fly.eye[i] = g_resume.eye[i];
        g_fly.yaw = g_resume.yaw, g_fly.pitch = g_resume.pitch, g_fly.speed = g_resume.speed;
        g_resume.set = false;
    }
    if (g_after_play.set) {  // a focus asked in Play wins over the view Play started from
        for (int i = 0; i < 3; i++) g_fly.eye[i] = g_after_play.eye[i];
        g_fly.yaw = g_after_play.yaw, g_fly.pitch = g_after_play.pitch;
        g_after_play.set = false;
    }
    g_flying = true;
    fly_submit(c);
    LOG("[editor] fly camera on at %.1f %.1f %.1f (yaw %.1f, pitch %.1f degrees)", g_fly.eye[0], g_fly.eye[1], g_fly.eye[2],
        g_fly.yaw * 180 / kPi, g_fly.pitch * 180 / kPi);
    return true;
}

// `still_ours`: the event and camera are the ones the fly camera took (not after a stage change or a load)
void fly_stop(Cpu* c, bool place_link, bool still_ours) {
    if (!g_fly.active) return;
    if (still_ours) {
        const uint32_t link = ld32(g_fly.play + kPlayer);
        if (place_link && link) {
            // Link to the camera's place, facing its way (as WWHD_LINK_WARP moves him: the HD retained
            // copies of his position and heading, 0240D130, are moved too); he falls to the ground
            const float x = float(g_fly.eye[0]), y = float(g_fly.eye[1]), z = float(g_fly.eye[2]);
            const uint16_t angle = uint16_t(int32_t(std::lround(g_fly.yaw * 32768 / kPi)));
            for (uint32_t off : {0x2ECu, 0x300u, 0x314u}) {
                stf32(link + off, x);
                stf32(link + off + 4, y);
                stf32(link + off + 8, z);
            }
            st16(link + 0x322, angle);
            st16(link + kAngleY, angle);
            stf32(GD(0x1046CD48), x);
            stf32(GD(0x1046CD4C), y);
            stf32(GD(0x1046CD50), z);
            st16(GD(0x1046CD12), angle);
            st16(GD(0x1046CD0A), angle);
            LOG("[editor] fly camera: Link placed at %.1f %.1f %.1f", x, y, z);
        } else
            std::memcpy(mem::ptr(g_fly.camera + kCenter), g_fly.saved, 24);
        call(c, kResetCamera, {g_fly.camera});
        if (g_fly.camera_was_active) call(c, kStartCamera, {g_fly.camera});
        call(c, g_fly.hud ? kShowHud : kHideHud);
        call(c, kEnd, {g_fly.play + kControl});
    }
    g_fly.active = false;
    g_flying = false;
    g_fly_fovy = 0;
    LOG("[editor] fly camera off%s", still_ours ? "" : " (the stage changed or a state was loaded)");
}

void fly_tick(Cpu* c, double dt) {
    const int want = g_fly_want.exchange(0);
    std::string why;
    if (want == 1 && !g_fly.active) {
        if (fly_start(c, why)) {
            g_retry = 0;
            set_status("Fly camera on");
        } else if (g_retry > 0) {
            --g_retry;  // after a state load or a stage change: Link is under control again soon
            g_fly_want = 1;
        } else
            set_status("Fly camera: " + why);
    }
    if (!g_fly.active) return publish_view(c);
    const uint32_t play = call(c, kPlayFn);
    const bool ours = play == g_fly.play && call(c, kCameraFn) == g_fly.camera && stage_of(play) == g_fly.stage && ld8(play + kMode) == 3;
    if (!ours || want >= 2) {
        fly_stop(c, want == 3, ours);
        set_status(want == 3 ? "Fly camera off: Link is at the camera's place" : "Fly camera off");
        return publish_view(c);
    }
    FlyInput in;
    {
        std::lock_guard<std::mutex> lk(g_fly_mu);
        in = g_in;
        g_in.mdx = g_in.mdy = g_in.wheel = 0;
    }
    // B (J): back to Link; A (K, Space): Link to the camera's place. On a press, not a held button.
    const uint32_t pressed = in.buttons & ~g_fly.held;  // buttons held when the camera started do nothing until released
    g_fly.held = in.buttons;
    if (pressed & (input::kA | input::kB)) {
        const bool place = (pressed & input::kA) != 0;
        if (launch_mode()) return publish_view(c);  // the editor's view stays: Play is Tab / the View button
        fly_stop(c, place, true);
        set_status(place ? "Fly camera off: Link is at the camera's place" : "Fly camera off");
        return publish_view(c);
    }
    {
        std::lock_guard<std::mutex> lk(g_focus_mu);
        if (g_focus_set) {  // look at the point from a short way back, slightly above
            g_focus_set = false;
            const double back = g_focus_back, up = g_focus_back / 2;
            if (g_focus_turn) g_fly.yaw = g_focus_yaw;
            g_fly.eye[0] = g_focus[0] - std::sin(g_fly.yaw) * back;
            g_fly.eye[1] = g_focus[1] + up;
            g_fly.eye[2] = g_focus[2] - std::cos(g_fly.yaw) * back;
            const double d[3] = {g_focus[0] - g_fly.eye[0], g_focus[1] + 60 - g_fly.eye[1], g_focus[2] - g_fly.eye[2]};
            g_fly.yaw = std::atan2(d[0], d[2]);
            g_fly.pitch = std::atan2(d[1], std::hypot(d[0], d[2]));
        }
    }
    const double look = 2.4;  // radians per second at full stick
    g_fly.yaw -= (double(in.rx) * look * dt + double(in.mdx) * 0.0035);
    g_fly.pitch += (double(in.ry) * look * dt - double(in.mdy) * 0.0035);
    g_fly.pitch = std::clamp(g_fly.pitch, -1.5, 1.5);
    if (in.wheel != 0) g_fly.speed = std::clamp(g_fly.speed * std::pow(1.25f, in.wheel), 50.0f, 40000.0f);
    double speed = g_fly.speed;
    if (in.buttons & input::kZL) speed *= 4;   // Shift / left trigger: faster
    if (in.buttons & input::kZR) speed *= 0.25;  // C / right trigger: slower
    const double cp = std::cos(g_fly.pitch);
    const double fwd[3] = {std::sin(g_fly.yaw) * cp, std::sin(g_fly.pitch), std::cos(g_fly.yaw) * cp};
    const double right[3] = {-std::cos(g_fly.yaw), 0, std::sin(g_fly.yaw)};
    const double up = ((in.buttons & input::kR) ? 1.0 : 0.0) - ((in.buttons & input::kL) ? 1.0 : 0.0);  // E / Q
    for (int i = 0; i < 3; i++) {
        const double v = fwd[i] * in.ly + right[i] * in.lx + (i == 1 ? up : 0);
        g_fly.eye[i] = std::clamp(g_fly.eye[i] + v * speed * dt, -400000.0, 400000.0);
    }
    fly_submit(c);
    publish_view(c);
    // test aid: WWHD_EDITOR_TRACE=1 logs the camera every logic step (frame-mode checks)
    static const bool trace = [] { const char* e = std::getenv("WWHD_EDITOR_TRACE"); return e && *e == '1'; }();
    if (trace)
        LOG("[editor] fly step dt %.4f frame %llu eye %.2f %.2f %.2f yaw %.4f pitch %.4f", dt, (unsigned long long)render::frame_count(),
            g_fly.eye[0], g_fly.eye[1], g_fly.eye[2], g_fly.yaw, g_fly.pitch);
}

// ---------------------------------------------------------------- jobs that need Link under control
// Warps, room reloads, test mode and test states need Link free: while the fly camera holds him, it
// stops first and comes back at the same view afterwards (the editor's view in the launch mode).
std::vector<std::function<void(Cpu*)>> g_free_jobs;  // game thread
std::atomic<bool> g_manual_off{false};                 // fly_camera off in the launch mode: no automatic view
void when_free(std::function<void(Cpu*)> job) {
    post([job = std::move(job)](Cpu*) mutable {
        g_free_jobs.push_back(std::move(job));
        if (g_fly.active) {
            g_resume = current_view();
            g_fly_want = 2;
        }
    });
}
void run_free_jobs(Cpu* c) {
    if (g_free_jobs.empty() || g_fly.active || !ss::control_problem().empty() || story_scenes::active()) return;
    auto jobs = std::move(g_free_jobs);
    g_free_jobs.clear();
    for (auto& job : jobs) job(c);
}

// ---------------------------------------------------------------- the game's collision
uint32_t g_gnd = 0;  // a dBgS_ObjGndChk in guest memory, for the editor's ground checks
const uint32_t kGndCtor = GC(0x0237AABC), kGroundCross = GC(0x02008974);
constexpr uint32_t kBgs = 0x12A0;  // dComIfG_Bgsp() in the play
// the ground height below `p` (the game's own check, as mod actors use it); false: none
bool game_ground_below(Cpu* c, double x, double y, double z, float& h) {
    const uint32_t play = call(c, kPlayFn);
    if (!play || !ld32(play + kPlayer)) return false;
    if (!g_gnd) {
        g_gnd = mem::host_alloc(0x80, 16);
        std::memset(mem::ptr(g_gnd), 0, 0x80);
        call(c, kGndCtor, {g_gnd});
    }
    stf32(g_gnd + 0x24, float(x));
    stf32(g_gnd + 0x28, float(y));
    stf32(g_gnd + 0x2C, float(z));
    st32(g_gnd + 8, 0xFFFFFFFFu);
    const double r = call_f1(c, kGroundCross, {play + kBgs, g_gnd});
    if (!std::isfinite(r) || r < -1e8) return false;
    h = float(r);
    return true;
}
// the ground below each of `above`: the game's own check, and the mod world objects' own collision (an island ground,
// a terrace, a pier: what the game finds once they stand in the loaded room, also before then or while it is being
// rebuilt); the higher of the two where both have one
void grounds_below(Cpu* c, const std::vector<WorldPoint>& above, std::vector<float>& heights, std::vector<bool>& found) {
    heights.assign(above.size(), 0);
    found.assign(above.size(), false);
    for (size_t i = 0; i < above.size(); i++) {
        float h = 0;
        if (game_ground_below(c, above[i].x, above[i].y, above[i].z, h)) heights[i] = h, found[i] = true;
    }
    const auto here = ss::link_place();
    if (!here.valid) return;
    std::vector<float> own;
    std::vector<bool> has;
    if (!mod_actor::object_grounds(here.stage, above, own, has)) return;
    for (size_t i = 0; i < above.size(); i++)
        if (has[i] && (!found[i] || own[i] > heights[i])) heights[i] = own[i], found[i] = true;
}
bool ground_below(Cpu* c, double x, double y, double z, float& h) {
    std::vector<float> heights;
    std::vector<bool> found;
    grounds_below(c, {WorldPoint{float(x), float(y), float(z)}}, heights, found);
    if (!found[0]) return false;
    h = heights[0];
    return true;
}
// the first ground a ray meets (ray_ground.h: steps along it, looks up the ground below each step's top)
bool ray_hit(Cpu* c, const WorldPoint& from, const WorldPoint& d, float range, WorldPoint& hit) {
    return ray_ground(from, d, range, [c](double x, double y, double z, float& h) { return ground_below(c, x, y, z, h); }, hit);
}

// ---------------------------------------------------------------- dialogue preview (the game's message box)
const uint32_t kMessageManager = GD(0x101F4B5C), kMessage = GC(0x025F7DB0), kMessageStatus = GC(0x025F795C),
               kSetMessageStatus = GC(0x025F74D0), kResetMessage = GC(0x025F78C4);
constexpr uint32_t kCarrier = 0x2CF3;
struct Preview {
    int phase = 0;  // 0 none, 1 opening, 2 shown, 3 closing
    std::u16string text;
    bool close = false;
    int frames = 0, closing = 0;
} g_preview;  // game thread
// ends the shown text: the way a mod scene closes its message (FINISH, then CLOSED), or, when that does
// not come (an aborted preview), the message core's own reset
void preview_end(Cpu* c, bool immediate) {
    const uint32_t manager = ld32(kMessageManager);
    if (manager && g_preview.phase >= 2) {
        const uint32_t status = call(c, kMessageStatus, {manager});
        if (status == 18) call(c, kSetMessageStatus, {manager, 19});
        else if (status != 0 && status != 19) {
            if (!immediate && g_preview.closing == 0) {
                call(c, kSetMessageStatus, {manager, 16});
                g_preview.closing = 1;
                g_preview.phase = 3;
                return;
            }
            if (!immediate && ++g_preview.closing < 60) return;
            call(c, kResetMessage, {manager});
        }
    }
    story_mail::unsay();
    g_preview = {};
}
void preview_tick(Cpu* c) {
    if (!g_preview.phase) return;
    const uint32_t manager = ld32(kMessageManager);
    if (!manager || !g_fly.active) return preview_end(c, true);  // the box belongs to the editor's view
    ++g_preview.frames;
    if (g_preview.phase == 1) {
        if (call(c, kMessage, {manager, kCarrier, 0}) != 0xFFFFFFFFu) g_preview.phase = 2;
        else if (g_preview.frames > 60) {
            story_mail::unsay();
            g_preview = {};
            set_status("Preview: the game did not open its message box");
        }
        return;
    }
    if (g_preview.close || g_preview.frames > 9000) preview_end(c, false);  // five minutes at most
}

// ---------------------------------------------------------------- Play
std::atomic<bool> g_playing{false};
std::atomic<int> g_play_after{0};  // > 0: start at a step asked for Play once the editor's view is back (logic steps counted)
struct PlayState {
    bool restore = true, turned_test = false, snapshot = false;
    ResumeView view;
    std::vector<uint8_t> story;  // the story area at Play
} g_play;                        // game thread
std::string play_state_file() { return (fs::path(ss::states_dir()) / "editor-test" / "play.wwstate").string(); }

// ---------------------------------------------------------------- scene preview
// preview_scene: the fly camera stops (Link free), test mode's start and the world as it is are kept (one
// state request at a time), the scene is requested, plays, and when it ends (or is skipped or stopped)
// the world goes back to how it was and the editor's view returns.
std::atomic<bool> g_previewing{false};
struct ScenePreview {
    int phase = 0;  // 1 getting ready, 2 requested, 3 playing, 4 done
    std::string mod;
    story_notebook::ManifestScene scene;
    bool declared = false, restore = true, snapshot = false, stop = false, skip = false, native = false;
    int frames = 0;
    ResumeView view;
    std::vector<uint8_t> story;
} g_scene;  // game thread
std::mutex g_scene_mu;
Value g_scene_state;  // under g_scene_mu: scene_state for any thread
std::string preview_file() { return (fs::path(ss::states_dir()) / "editor-test" / "preview.wwstate").string(); }
void publish_scene(const std::string& phase, size_t step) {
    Value v;
    v["playing"] = g_previewing.load();
    if (g_previewing) {
        v["phase"] = phase;
        v["scene"] = g_scene.scene.id == "editor-preview" ? std::string("editor-preview") : g_scene.scene.id;
        v["mod"] = g_scene.mod;
        if (step) v["step"] = int(step);
        v["native"] = g_scene.native;
        // the step's kind, and where the scene waits for the player (answer_scene): a line, a choice and its options
        if (step && step <= g_scene.scene.steps.size()) {
            using K = story_notebook::SceneStep::Kind;
            const auto& st = g_scene.scene.steps[step - 1];
            static const char* names[] = {"camera", "say", "move", "face", "wait", "sound", "fade", "end", "camera_path", "camera_follow",
                                          "animation", "walk", "choice", "music", "particle", "demo"};
            const size_t k = size_t(st.kind);
            v["step_kind"] = k < sizeof names / sizeof *names ? names[k] : "other";
            if (st.kind == K::Say) v["waiting"] = "a line: answer_scene goes on";
            if (st.kind == K::Choice) {
                v["waiting"] = "a choice: answer_scene with option";
                v["options"].type = Value::Array;
                for (const auto& o : st.choices) v["options"].array.push_back(Value(o.text));
            }
            if (st.kind == K::Demo) v["waiting"] = "a demo: its messages wait for answer_scene";
        }
    }
    std::lock_guard<std::mutex> lk(g_scene_mu);
    g_scene_state = v;
}
void scene_preview_end(const std::string& status);


// ---------------------------------------------------------------- test mode
std::atomic<bool> g_test{false};
std::vector<uint8_t> g_story_before;  // game thread
fs::path editor_dir() { return fs::path(ss::states_dir()) / "editor-test"; }
// the environment of this process and the one it starts (Restart and return)
void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

std::string safe(const std::string& id) {
    std::string s;
    for (char ch : id) s += (std::isalnum((unsigned char)ch) || ch == '-' || ch == '_') ? ch : '_';
    return s;
}

// ---------------------------------------------------------------- test mode on
// the test save: a copy of the save folder as it is now; in-game saves write there
bool test_save(std::string& why) {
    std::error_code ec;
    const fs::path save = editor_dir() / "save";
    fs::remove_all(save, ec);
    fs::create_directories(save, ec);
    fs::copy(config::save_dir, save, fs::copy_options::recursive, ec);
    if (ec) return why = "cannot copy the save folder for the test save: " + ec.message(), false;
    g_test = true;
    ::mod_stages::live::set_watch(true);  // live rooms: a mod stage's changed files are swapped in where Link is
    return true;
}
// game thread, Link free: the story area and the place to come back to (`then` when the state is written)
void test_start(std::function<void(bool ok)> then) {
    if (uint8_t* block = story_store::memory_block()) g_story_before.assign(block, block + story_store::kMemoryBytes);
    else g_story_before.clear();
    hle_fs::set_save_root((editor_dir() / "save").string());
    ss::request_save_portable_file((editor_dir() / "start.wwstate").string(), [then](bool ok, const std::string& why) {
        set_status(ok ? "Test mode on: in-game saves go to the test save" : "Test mode on (no return state: " + why + ")");
        if (then) then(ok);
    });
}

// ---------------------------------------------------------------- the story tables while the game runs
// apply_story (any thread) keeps the latest manifest of each mod whose quests, letters, charts or items
// changed; the game thread takes it at a calm moment (story_tick): the mod's tables again
// (story_notebook::redeclare), its items' texts (story_items::define), never a record of the save file.
struct StoryChange {
    std::string name, dir;
    Value started, manifest;
};
std::mutex g_story_mu;
std::map<std::string, StoryChange> g_story_pending;  // under g_story_mu
std::map<std::string, Value> g_story_applied;        // game thread: the manifest whose tables the game has now
std::string g_story_wait;                            // game thread: why the pending change waits (said once)

std::string joined(const std::vector<std::string>& list) {
    std::string s;
    for (const auto& x : list) s += (s.empty() ? "" : ", ") + x;
    return s;
}
// What the running game can take of a mod's items live (story_reload::LiveIcons): the item icons' spare
// frames of the editor launch mode (item_icons.h)
story_reload::LiveIcons live_icons(const std::string& mod) {
    story_reload::LiveIcons l;
    if (!story_items::installed_hooks() || !item_icons::live_icons()) return l;
    l.placed = [mod](const std::string& id) { return item_icons::has_frame(story_items::item_key(mod, id)); };
    l.spare = item_icons::free_spares();
    return l;
}
// The items of story_later, each "<id> (<why>)"
std::vector<std::string> items_later(const std::string& mod, const Value& started, const Value& manifest) {
    std::vector<std::string> out;
    if (!story_items::installed_hooks()) {
        // no item hooks this session: every item that changed waits
        for (const auto& i : manifest.get("items").array) {
            bool same = false;
            for (const auto& j : started.get("items").array) same |= i == j;
            if (!same) out.push_back(i.get("id").string() + " (the game had no mod items at start-up)");
        }
        return out;
    }
    return story_reload::restart_items(started, manifest, live_icons(mod));
}
// What of a story change waits for a restart (the note of apply_story)
std::vector<std::string> story_later(const std::string& mod, const Value& started, const Value& manifest) {
    std::vector<std::string> later;
    const bool items_changed = !(started.get("items") == manifest.get("items"));
    if (items_changed && !story_items::installed_hooks()) later.push_back("the items (the game had no mod items at start-up)");
    else
        for (const auto& i : items_later(mod, started, manifest)) later.push_back("item " + i);
    for (const auto& id : story_reload::gone(
             [&] {
                 std::vector<std::string> ids;
                 for (const auto& c : started.get("charts").array) ids.push_back(c.get("id").string());
                 return ids;
             }(),
             [&] {
                 std::vector<std::string> ids;
                 for (const auto& c : manifest.get("charts").array) ids.push_back(c.get("id").string());
                 return ids;
             }()))
        later.push_back("chart " + id + " (removed)");
    if (!manifest.get("charts").array.empty() && !story_treasure::installed() && !(started.get("charts") == manifest.get("charts")))
        later.push_back("salvaging the treasure of a chart (the game had no chart at start-up)");
    bool sail = false;
    for (const auto& q : manifest.get("quests").array)
        for (const auto& st : q.get("steps").array) sail |= st.get("sail_line").type != Value::Null;
    if (sail && !story_notebook::sail_installed()) later.push_back("the King of Red Lions' sail lines (no quest had one at start-up)");
    return later;
}
// game thread: no story talk, letter, scene, menu or stage change running
bool story_calm(std::string& why) {
    if (!story_notebook::story_idle(why)) return false;
    if (story_scenes::active() || g_previewing) return why = "a scene is playing", false;
    if (g_flying) return true;  // the editor view: the fly camera holds Link, nothing else runs
    const std::string problem = ss::control_problem();
    if (problem.empty() || problem == "no game in progress") return true;
    return why = problem, false;
}
void story_tick() {
    {
        std::lock_guard<std::mutex> lk(g_story_mu);
        if (g_story_pending.empty()) return;
    }
    std::string why;
    if (!story_calm(why)) {
        if (why != g_story_wait) set_status("The story change waits for a calm moment (" + why + ")");
        g_story_wait = why;
        return;
    }
    g_story_wait.clear();
    std::map<std::string, StoryChange> pending;
    {
        std::lock_guard<std::mutex> lk(g_story_mu);
        pending.swap(g_story_pending);
    }
    for (auto& [mod, ch] : pending) {
        story_notebook::Redeclared r;
        if (!story_notebook::redeclare(mod, ch.name, ch.manifest, r, why)) {
            set_status("The story of " + mod + " is not changed in the game: " + why + " (it is in the package)");
            continue;
        }
        // the items that change at once: their name, description, stack and use
        unsigned items = 0;
        if (story_items::installed_hooks()) {
            std::vector<story_notebook::ManifestItem> list;
            std::string w;
            if (story_notebook::parse_items(ch.manifest, list, w)) {
                const auto live = story_reload::live_items(ch.started, ch.manifest, live_icons(mod));
                for (const auto& item : list) {
                    if (std::find(live.begin(), live.end(), item.id) == live.end()) continue;
                    const std::optional<story_items::Item> before = story_items::find(mod, item.id);
                    if (!story_items::define(mod, ch.dir, item, w)) {
                        set_status("Item " + item.id + " is not changed in the game: " + w);
                        continue;
                    }
                    items++;
                    // a new item or a new icon (#270): its icon frame (a spare one for a new item) is drawn again
                    const std::optional<story_items::Item> now = story_items::find(mod, item.id);
                    if (now && item_icons::live_icons() && (!before || before->icon_hash != now->icon_hash || !item_icons::has_frame(now->key))) {
                        if (item_icons::live_icon(now->key, now->icon_path) < 0) LOG("[editor] item %s: no icon frame left this session", item.id.c_str());
                        story_bag::forget_icon(now->key);
                    }
                }
            }
        }
        // the loaded Quest Log keeps its step numbers: say where one now names another step
        const auto applied = g_story_applied.find(mod);
        const Value& before = applied != g_story_applied.end() ? applied->second : ch.started;
        std::vector<std::string> moved;
        if (story_store::ready()) {
            story_mail::Book b = story_store::book();
            for (const auto& m : story_reload::step_moves(before, ch.manifest))
                if (b.usable() && story_notebook::saved_step(b, story_notebook::quest_key(mod, m.quest)) == m.saved)
                    moved.push_back("quest " + m.quest + " is at step " + std::to_string(m.saved) +
                                    (m.now ? ", which is step " + std::to_string(m.now) + " now" : ", which was removed"));
        }
        g_story_applied[mod] = ch.manifest;
        std::string s = "Story of " + mod + " updated in the game: " + std::to_string(r.quests) + " quest(s), " + std::to_string(r.talks) +
                        " quest talk(s), " + std::to_string(r.letters) + " letter(s), " + std::to_string(r.charts) + " chart(s), " +
                        std::to_string(items) + " item(s)";
        if (!moved.empty()) s += ". The loaded Quest Log keeps its steps: " + joined(moved);
        if (!r.charts_kept.empty()) s += ". Until a restart the game keeps chart(s) " + joined(r.charts_kept);
        set_status(s);
    }
    records_tick(true);
}

// ---------------------------------------------------------------- the host
void reapply_mod(const std::string& mod, const std::string& model = {});  // below: the live actors again (a model became ready; `model`: built again)
std::string refused_pieces(const std::string& mod, const std::string& piece);  // below: placements of a building that can't stand there
// the game's villagers the NPC catalogue knows (list_villagers): read from the actor list on the game
// thread (villagers_tick), for the host on any thread
std::mutex g_villagers_mu;
std::vector<story_notebook::LiveVillager> g_villagers;
// a model the editor asked for counts as "being prepared" until its result is in the game, registered or failed
struct Held {
    std::string mod, model;
    Held(std::string m, std::string id) : mod(std::move(m)), model(std::move(id)) { actor_model_cache::hold(mod, model); }
    ~Held() { actor_model_cache::release(mod, model); }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;
};
// ---- marks (marks.h): what the game shows now, and the one the Mark shortcut took before its note box
// ---- a mark's world (marks.h "world"): time of day, weather, the stage's switches and the save's event bits, as the
// game keeps them (the light record of story_demo_light.cpp; dSv_info_c from zeldaret/tww d_save.h: the stage in play's
// dSv_memory_c +0x778, dSv_danBit_c +0x79C, the zones' dSv_zone_c[32] +0x7A8 .. +0x1128; dSv_event_c +0x624 of the save,
// the temporary dSv_event_c +0x1158)
const uint32_t kSaveInfo = GD(0x101F84DC), kEnvLightData = GD(0x10475A68), kRainSetFn = GC(0x0257E7C0);
struct WorldField { uint32_t off; uint32_t size; bool env; };
const WorldField kWorldLight[] = {{0x44, 4, false}, {0x48, 2, false},  // save: time (degrees, hour * 15), date
                                  {0x1020, 4, true}, {0x108A, 2, true}, {0xA40, 4, true}, {0x106C, 4, true}, {0x108C, 4, true},
                                  {0x1092, 1, true}, {0xFC8, 4, true}, {0xFCC, 4, true}, {0xAB4, 4, true}, {0x103C, 4, true},
                                  {0xFC0, 4, true}, {0xFC4, 4, true}, {0x1068, 4, true}, {0x1093, 3, true}};
constexpr uint32_t kSwitches = 0x20 + 0x778, kSwitchBytes = 0x1128 - 0x778, kEvents = 0x20 + 0x624, kTmpEvents = 0x20 + 0x1158, kEventBytes = 0x100;
Value world_now() {
    Value w;
    const uint32_t save = ld32(kSaveInfo);
    if (!save) return w;
    std::string light;
    for (const auto& f : kWorldLight) light += marks::hex(mem::ptr((f.env ? kEnvLightData : save) + f.off), f.size);
    w["hour"] = std::round(double(u32_as_f32(ld32(save + 0x44))) / 15.0 * 100) / 100;
    w["date"] = int(ld16(save + 0x48));
    w["rain"] = int(ld32(kEnvLightData + 0xA40));
    w["light"] = light;
    w["stage_no"] = int(int8_t(ld8(save + kSwitches + 0x24)));  // dSv_danBit_c::mStageNo
    w["switches"] = marks::hex(mem::ptr(save + kSwitches), kSwitchBytes);
    w["events"] = marks::hex(mem::ptr(save + kEvents), kEventBytes);
    w["tmp_events"] = marks::hex(mem::ptr(save + kTmpEvents), kEventBytes);
    return w;
}
// game thread: the world `w` (world_now's) again. Switches only on the same stage number (another stage's would be
// another stage's bits); `note` says what was left out.
bool world_apply(Cpu* c, const Value& w, std::string& note, std::string& why) {
    const uint32_t save = ld32(kSaveInfo);
    if (!save) return why = "no game in progress", false;
    std::vector<uint8_t> light, sw, ev, tmp;
    if (!marks::unhex(w.get("light").string(), light) || !marks::unhex(w.get("switches").string(), sw) || !marks::unhex(w.get("events").string(), ev) ||
        !marks::unhex(w.get("tmp_events").string(), tmp))
        return why = "the mark has no world state (made before marks kept it)", false;
    size_t want = 0;
    for (const auto& f : kWorldLight) want += f.size;
    if (light.size() != want || sw.size() != kSwitchBytes || ev.size() != kEventBytes || tmp.size() != kEventBytes) return why = "the mark's world state has the wrong size", false;
    const uint32_t rain = uint32_t(w.get("rain").number);
    if (ld32(kEnvLightData + 0xA40) != rain) {  // the game's own rain change first (its drops), then the exact bytes
        Cpu k = *c;
        guest_call(&k, kRainSetFn, {rain});
    }
    size_t at = 0;
    for (const auto& f : kWorldLight) {
        std::memcpy(mem::ptr((f.env ? kEnvLightData : save) + f.off), &light[at], f.size);
        at += f.size;
    }
    std::memcpy(mem::ptr(save + kEvents), ev.data(), kEventBytes);
    std::memcpy(mem::ptr(save + kTmpEvents), tmp.data(), kEventBytes);
    if (int(int8_t(ld8(save + kSwitches + 0x24))) == int(w.get("stage_no").number)) std::memcpy(mem::ptr(save + kSwitches), sw.data(), kSwitchBytes);
    else note = "switches left as they are (the mark is of another stage number)";
    return true;
}

Value mark_point(const float* p) {
    Value v;
    v["x"] = double(p[0]), v["y"] = double(p[1]), v["z"] = double(p[2]);
    return v;
}
Value mark_snapshot_now() {
    Value s;
    const auto lp = ss::link_place();
    const FlyView fv = fly_view();
    s["stage"] = lp.valid ? lp.stage : fv.on ? fv.stage : std::string();
    s["room"] = lp.valid ? lp.room : -1;
    if (lp.valid) {
        const float pos[3] = {lp.pos[0], lp.pos[1], lp.pos[2]};
        s["link"]["position"] = mark_point(pos);
        s["link"]["angle"] = lp.angle;
    }
    const CameraView c = camera_view();
    if (c.valid) {
        s["camera"]["eye"] = mark_point(c.eye);
        s["camera"]["target"] = mark_point(c.center);
        s["camera"]["fovy"] = std::round(double(c.fovy) * 1000) / 1000;
    }
    if (Value w = world_now(); w.type == Value::Object) s["world"] = w;
    s["build"] = std::string(build::version()) + " (" + build::commit() + (*build::variant() ? std::string(", ") + build::variant() : std::string()) + ")";
    Value& enabled = s["mods"];
    enabled.type = Value::Array;
    for (const auto& v : mods::packages::list())
        if (v.enabled) {
            Value m;
            m["id"] = v.id, m["version"] = v.version;
            enabled.array.push_back(m);
        }
    return s;
}
// the TV picture as PNG (up to 1280 wide), waiting for the next frame; "" (and why) if none came
bool mark_picture_once(std::string& png, std::string& why, int seconds);
// the picture, a second try when no frame came (a hidden background game below the player's priority can be slow)
bool mark_picture(std::string& png, std::string& why) {
    if (mark_picture_once(png, why, 5)) return true;
    LOG("[editor] picture: %s; trying again", why.c_str());
    why.clear();
    return mark_picture_once(png, why, 15);
}
bool mark_picture_once(std::string& png, std::string& why, int seconds) {
    struct Wait {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        std::string png, why;
    };
    auto w = std::make_shared<Wait>();
    if (!screenshot::capture(false, 1280, [w](const std::string& data, uint32_t, uint32_t, const std::string& reason) {
            std::lock_guard<std::mutex> lk(w->mu);
            w->png = data, w->why = reason, w->done = true;
            w->cv.notify_all();
        }))
        return why = "another picture is being taken", false;
    std::unique_lock<std::mutex> lk(w->mu);
    if (!w->cv.wait_for(lk, std::chrono::seconds(seconds), [&] { return w->done; })) {
        lk.unlock();
        screenshot::cancel_capture();
        return why = "no frame was shown in time", false;
    }
    png = w->png;
    return !png.empty() || (why = w->why.empty() ? "no picture" : w->why, false);
}
// ---- check_marks (marks.h): each mark's picture again at its view, in its world; then the player's state as it was
marks::Image decode_picture(const std::string& png) {
    marks::Image img;
    if (png.empty()) return img;
    try {
        auto px = guestmods::hud::decode_room_png(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(png.data()), png.size()));
        img.w = px.width, img.h = px.height, img.rgba = std::move(px.rgba);
    } catch (const std::exception&) {
    }
    return img;
}
marks::Image read_picture(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return decode_picture(data);
}
bool write_picture(const std::filesystem::path& path, const marks::Image& img) {
    std::vector<uint8_t> png;
    if (!img.w || !screenshot::encode_png_rgba(img.w, img.h, img.rgba.data(), png)) return false;
    std::ofstream out(path, std::ios::binary);
    return bool(out.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size())));
}
// the editor's camera for a check: the fly camera (started for the check when it is off, Link held in its event; HUD
// hidden), at the mark's view; back as it was afterwards
struct CheckView {
    bool started = false;
    double eye[3] = {}, yaw = 0, pitch = 0;
    float fovy = 0;
};
bool check_view_begin(CheckView& v, std::string& why) {
    bool ok = false;
    std::string fail;
    if (!on_game([&](Cpu* c) {
            if (g_fly.active) {
                for (int i = 0; i < 3; i++) v.eye[i] = g_fly.eye[i];
                v.yaw = g_fly.yaw, v.pitch = g_fly.pitch, v.fovy = g_fly_fovy.load();
                ok = true;
            } else if (fly_start(c, fail)) {
                v.started = true;
                ok = true;
            }
        }, why, 5000))
        return false;
    return ok || (why = "the camera can't be taken now: " + fail, false);
}
bool check_view_set(const Value& cam, std::string& why) {
    auto pt = [](const Value& v, double* out) {
        for (int i = 0; i < 3; i++) {
            const Value& n = v.get(i == 0 ? "x" : i == 1 ? "y" : "z");
            if (n.type != Value::Number) return false;
            out[i] = n.number;
        }
        return true;
    };
    double eye[3], target[3];
    if (!pt(cam.get("eye"), eye) || !pt(cam.get("target"), target)) return why = "the mark has no camera view", false;
    const float fovy = float(cam.get("fovy").number);
    return on_game([&](Cpu* c) {
        if (!g_fly.active) return;
        const double d[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
        for (int i = 0; i < 3; i++) g_fly.eye[i] = eye[i];
        g_fly.yaw = std::atan2(d[0], d[2]);
        g_fly.pitch = std::atan2(d[1], std::hypot(d[0], d[2]));
        g_fly_fovy = fovy > 1 && fovy < 170 ? fovy : 0;
        fly_submit(c);
    }, why, 5000);
}
void check_view_end(const CheckView& v) {
    std::string why;
    on_game([&](Cpu* c) {
        if (!g_fly.active) return;
        if (v.started) {
            fly_stop(c, false, true);
            return;
        }
        for (int i = 0; i < 3; i++) g_fly.eye[i] = v.eye[i];
        g_fly.yaw = v.yaw, g_fly.pitch = v.pitch;
        g_fly_fovy = v.fovy;
        fly_submit(c);
    }, why, 5000);
}
// One mark: its world, its view, a picture; compared with its accepted picture (or the find). Pictures into `out_dir`.
Value check_one(const Value& m, const std::filesystem::path& dir, const std::filesystem::path& out_dir) {
    Value r;
    const int id = int(m.get("id").number);
    r["id"] = id;
    std::string why, note;
    if (m.get("world").type == Value::Object && !on_game([&](Cpu* c) { if (!world_apply(c, m.get("world"), note, why)) note = why; }, why, 5000))
        note = why;
    if (!note.empty()) r["note"] = note;
    if (!check_view_set(m.get("camera"), why)) {
        r["state"] = "failed", r["why"] = why;
        return r;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));  // the camera there and the sky's colours settled
    std::string png;
    if (!mark_picture(png, why)) {
        r["state"] = "failed", r["why"] = why;
        return r;
    }
    const marks::Image now = decode_picture(png);
    const std::string find_name = m.get("picture").string(), accepted_name = m.get("accepted").get("picture").string();
    const marks::Image find = find_name.empty() ? marks::Image{} : read_picture(dir / find_name);
    const marks::Image accepted = accepted_name.empty() ? marks::Image{} : read_picture(dir / accepted_name);
    const double score = marks::diff_score(accepted.w ? accepted : find, now);
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    const auto now_path = out_dir / ("mark-" + std::to_string(id) + "-now.png"), sheet_path = out_dir / ("mark-" + std::to_string(id) + "-sheet.png");
    write_picture(now_path, now);
    write_picture(sheet_path, marks::sheet({&find, &accepted, &now}, 480, 270));
    r["score"] = std::round(score * 10000) / 10000;
    r["state"] = marks::check_state(m.get("resolved").type != Value::Null, score);
    r["compared_with"] = accepted.w ? "accepted" : "find";
    r["now"] = now_path.string();
    r["sheet"] = sheet_path.string();
    return r;
}
// The marks given, checked here: the world kept first and put back afterwards (also when a check fails)
Value check_here(const std::vector<Value>& list, const std::filesystem::path& dir, const std::filesystem::path& out_dir, std::string& why) {
    Value results;
    results.type = Value::Array;
    Value before;
    if (!on_game([&](Cpu*) { before = world_now(); }, why, 5000)) return results;
    CheckView view;
    if (!check_view_begin(view, why)) return results;
    for (const Value& m : list) results.array.push_back(check_one(m, dir, out_dir));
    std::string note, fail;
    on_game([&](Cpu* c) { if (before.type == Value::Object) world_apply(c, before, note, fail); }, fail, 5000);
    check_view_end(view);
    LOG("[editor] check_marks: %zu checked here, the world put back%s", list.size(), fail.empty() ? "" : (" (" + fail + ")").c_str());
    return results;
}

// ---- the background game (marks on stages the player's game hasn't loaded): the same build and mod files, hidden and
// muted, in its own folder (manager Data, save, user, states: Data/<mod>/editor-marks/background); requests in
// requests/<job>.json, results in results/<job>.json (and results/<job>/*.png); it stays up keep_minutes after its last
// request, then quits.
std::filesystem::path g_bg_dir;  // the background game itself: its folder (WWHD_MARK_CHECK_DIR)
std::atomic<bool> g_auto_check{false};  // check_marks after each live room reload / stage rebuild
std::mutex g_claim_mu;                   // background_game: one agent at a time holds the claim (and gets the token)
std::string g_claim;
std::chrono::steady_clock::time_point g_claim_until;
int g_bg_keep = 5;                       // minutes the background game waits for more checks
#ifdef _WIN32
HANDLE g_bg_process = nullptr;
#else
pid_t g_bg_pid = 0;
#endif
bool bg_alive() {
#ifdef _WIN32
    return g_bg_process && WaitForSingleObject(g_bg_process, 0) == WAIT_TIMEOUT;
#else
    return g_bg_pid > 0 && waitpid(g_bg_pid, nullptr, WNOHANG) == 0;
#endif
}
std::mutex g_bg_start_mu;  // one start at a time (the warm start and a check)
std::string g_bg_token = [] {  // the background game's MCP token (64 hex digits)
    std::random_device rd;
    std::string t;
    static const char* d = "0123456789abcdef";
    for (int i = 0; i < 64; i++) t += d[rd() & 15];
    return t;
}();
// One step of a start (test_background_game's report, and the log): what it did, whether it went, how long it took.
struct StartSteps {
    std::vector<bg_game::Step>* out = nullptr;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    bool step(const std::string& what, bool ok, const std::string& detail = {}) {
        const auto now = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(now - t0).count();
        t0 = now;
        LOG("[editor] background game: %s %s (%.0f ms)%s%s", ok ? "OK" : "FAILED", what.c_str(), ms, detail.empty() ? "" : ": ", detail.c_str());
        if (out) out->push_back({what, ok, ms, detail});
        return ok;
    }
};
bool bg_start(const std::filesystem::path& bg, std::string& why, std::vector<bg_game::Step>* report = nullptr) {
    namespace fs = std::filesystem;
    std::lock_guard<std::mutex> start_lock(g_bg_start_mu);
    if (bg_alive()) return true;
    StartSteps steps{report};
    const auto& args = mods::code::launch_arguments();
    if (!steps.step("the game's command line", !args.empty(), args.empty() ? "unknown" : args[0]))
        return why = "the game's command line is not known (a background game needs it)", false;
    std::error_code ec;
    for (const char* sub : {"save", "user", "states", "manager/Data", "requests", "results"}) fs::create_directories(bg / sub, ec);
    if (!steps.step("its folder", !ec, ec ? ec.message() : bg.string())) return why = "cannot make " + bg.string() + ": " + ec.message(), false;
#ifdef _WIN32
    const bool windows = true;
#else
    const bool windows = false;
#endif
    // the same mod files (Mods, GuestBuild, story caches: shared), its own Data and profiles
    const fs::path manager = mods::packages::directory().empty() ? fs::path() : fs::path(mods::packages::directory()).parent_path();
    if (!manager.empty()) {
        std::vector<bg_game::Entry> entries;
        for (const auto& e : fs::directory_iterator(manager, ec)) entries.push_back({e.path().filename().string(), e.is_directory()});
        int shared = 0, failed = 0;
        std::string first_failure;
        for (const auto& p : bg_game::plan_manager(entries, windows)) {
            const fs::path from = manager / p.name, to = bg / "manager" / p.name;
            std::error_code e2;
            if (p.how == bg_game::Share::kSkip) continue;
            if (p.how == bg_game::Share::kCopy) fs::copy_file(from, to, fs::copy_options::overwrite_existing, e2);
            else if (fs::exists(to, e2)) continue;  // linked at the last start
            else if (p.how == bg_game::Share::kSymlink) fs::create_directory_symlink(from, to, e2);
            else {  // a directory junction: no administrator rights or developer mode needed
                const auto r = host::run_process({"cmd", "/c", "mklink", "/J", to.string(), from.string()});
                if (r.code != 0) e2 = std::make_error_code(std::errc::operation_not_permitted), first_failure = r.output + r.error;
            }
            if (e2) {
                failed++;
                if (first_failure.empty()) first_failure = p.name + ": " + e2.message();
            } else
                shared++;
        }
        steps.step("share the mod manager folder", failed == 0, std::to_string(shared) + " entries" + (failed ? ", " + std::to_string(failed) + " failed (" + first_failure + ")" : ""));
    }
    // the player's Data (the stage cache .mod-stages, the mods' built layouts and models): copy-on-write clones on macOS and
    // Linux, hard links on Windows (a copy across volumes), so nothing is built again; never the marks (this folder is in them)
    if (!manager.empty()) {
        uint64_t files = 0, linked = 0, copied = 0, bytes = 0, failed = 0;
        for (const auto& e : fs::directory_iterator(manager / "Data", ec)) {
            const fs::path to = bg / "manager" / "Data" / e.path().filename();
            std::error_code e2;
            if (!e.is_directory()) {
                if (!fs::exists(to, e2)) fs::copy_file(e.path(), to, e2);
                continue;
            }
#if defined(__APPLE__)
            if (fs::exists(to, e2)) continue;  // kept from the last start
            fs::create_directories(to, e2);
            for (const auto& f : fs::directory_iterator(e.path(), e2))
                if (f.path().filename() != marks::kFolder) host::run_process({"/bin/cp", "-cR", f.path().string(), (to / f.path().filename()).string()});
#elif !defined(_WIN32)
            if (fs::exists(to, e2)) continue;
            fs::create_directories(to, e2);
            for (const auto& f : fs::directory_iterator(e.path(), e2))
                if (f.path().filename() != marks::kFolder) host::run_process({"cp", "-R", "--reflink=auto", f.path().string(), (to / f.path().filename()).string()});
#else
            const auto r = bg_game::clone_tree(e.path(), to, true, {marks::kFolder});
            files += r.files, linked += r.linked, copied += r.copied, bytes += r.bytes, failed += r.failed;
#endif
        }
        char detail[160];
        std::snprintf(detail, sizeof detail, "%llu files: %llu hard links, %llu copied (%.1f MiB), %llu failed", (unsigned long long)files,
                      (unsigned long long)linked, (unsigned long long)copied, double(bytes) / 1048576.0, (unsigned long long)failed);
        steps.step("its Data (cloned)", failed == 0, windows ? detail : "copy-on-write clone");
    }
    // the shaders the player's game has (a copy: two games never write one file). Metal: shaders.bin; Vulkan: the
    // pipeline caches beside a WWHD_SHADER_CACHE file, else in the config folder's shadercache (as shaders.bin.<name>)
    {
        std::string cache;
        if (const char* e = std::getenv("WWHD_SHADER_CACHE")) cache = e;
#if defined(__APPLE__)
        else if (const char* home = std::getenv("HOME")) cache = std::string(home) + "/Library/Caches/wwhd/shaders.bin";
#endif
        int copied = 0;
        std::error_code e2;
        if (!cache.empty() && cache != "0") {
            if (fs::exists(cache, e2) && (fs::copy_file(cache, bg / "shaders.bin", fs::copy_options::overwrite_existing, e2), !e2)) copied++;
            const fs::path dir = fs::path(cache).parent_path();
            const std::string stem = fs::path(cache).filename().string() + ".";
            for (const auto& f : fs::directory_iterator(dir, e2))
                if (f.path().filename().string().rfind(stem, 0) == 0) {
                    std::error_code e3;
                    fs::copy_file(f.path(), bg / ("shaders.bin." + f.path().filename().string().substr(stem.size())), fs::copy_options::overwrite_existing, e3);
                    if (!e3) copied++;
                }
        }
#if !defined(__APPLE__)
        else {
            const fs::path dir = fs::path(host::config_dir()) / "shadercache";
            for (const auto& f : fs::directory_iterator(dir, e2)) {
                std::error_code e3;
                fs::copy_file(f.path(), bg / ("shaders.bin." + f.path().filename().string()), fs::copy_options::overwrite_existing, e3);
                if (!e3) copied++;
            }
        }
#endif
        steps.step("copy the shader caches", true, std::to_string(copied) + " files");
    }
    // the player's save, copied (never written); the current progress as a portable state when the game allows one
    std::string save_dir;
    std::vector<std::string> child;
    for (size_t i = 0; i < args.size(); i++) {
        if (args[i] == "--save" && i + 1 < args.size()) {
            save_dir = args[i + 1];
            child.push_back(args[i]), child.push_back((bg / "save").string());
            i++;
            continue;
        }
        child.push_back(args[i]);
    }
    if (std::find(child.begin(), child.end(), "--editor") == child.end()) child.push_back("--editor");
    child[0] = (fs::path(host::exe_dir()) / fs::path(args[0]).filename()).string();
    if (!save_dir.empty()) fs::copy(save_dir, bg / "save", fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    {
        struct Wait {
            std::mutex mu;
            std::condition_variable cv;
            bool done = false, ok = false;
            std::string why;
        };
        auto w = std::make_shared<Wait>();
        ss::request_save_portable_file((bg / "start.wwstate").string(), [w](bool ok, const std::string& reason) {
            std::lock_guard<std::mutex> lk(w->mu);
            w->done = true, w->ok = ok, w->why = reason;
            w->cv.notify_all();
        });
        std::unique_lock<std::mutex> lk(w->mu);
        w->cv.wait_for(lk, std::chrono::seconds(10), [&] { return w->done; });
        std::string how = w->ok ? "now" : "";
        if (!w->ok) {  // refused (the editor's view holds Link in its event): the state test mode began with, when there is one
            fs::remove(bg / "start.wwstate", ec);
            if (fs::exists(editor_dir() / "start.wwstate", ec) && (fs::copy_file(editor_dir() / "start.wwstate", bg / "start.wwstate", ec), !ec))
                how = "test mode's start (" + w->why + ")";
        }
        steps.step("the player's progress", true, how.empty() ? "none: the title and file select instead" : how);
    }
    std::map<std::string, std::string> env;
#ifdef _WIN32
    if (wchar_t* block = GetEnvironmentStringsW()) {
        for (const wchar_t* e = block; *e; e += std::wcslen(e) + 1) {
            const std::wstring kv = e;
            const size_t eq = kv.find(L'=', 1);
            if (eq == std::wstring::npos) continue;
            auto narrow = [](const std::wstring& w) {
                const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
                std::string s(n, 0);
                if (n) WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
                return s;
            };
            env[narrow(kv.substr(0, eq))] = narrow(kv.substr(eq + 1));
        }
        FreeEnvironmentStringsW(block);
    }
#else
    for (char** e = environ; e && *e; e++) {
        const std::string kv = *e;
        const size_t eq = kv.find('=');
        if (eq != std::string::npos) env[kv.substr(0, eq)] = kv.substr(eq + 1);
    }
#endif
    for (const char* drop : {"WWHD_TEST_EDITOR_MCP", "WWHD_TEST_EDITOR_MCP_TOKEN", "WWHD_TEST_EDITOR_MCP_ANSWER", "WWHD_EDITOR_SCRIPT", "WWHD_TEST_POST_KEYS",
                             "WWHD_PRESS", "WWHD_EXIT_AT_FRAME", "WWHD_DUMP_FRAMES", "WWHD_PORTABLE_LOAD", "WWHD_STICK"})
        env.erase(drop);
    env["WWHD_MARK_CHECK_DIR"] = bg.string();
    // its own MCP interface (background_game): agents drive it with every editor command; a port near 47800 (or any
    // free one: status.json says which), a token of its own, the editor's Allow questions answered for the session
    env["WWHD_TEST_EDITOR_MCP"] = "47800";
    env["WWHD_TEST_EDITOR_MCP_TOKEN"] = g_bg_token;
    env["WWHD_TEST_EDITOR_MCP_ANSWER"] = "session";
    env["WWHD_MARK_CHECK_KEEP"] = std::to_string(g_bg_keep);
    env["WWHD_EDITOR"] = "1";
    env["WWHD_MOD_MANAGER_DIR"] = (bg / "manager").string();
    env["WWHD_USER_DIR"] = (bg / "user").string();
    env["WWHD_STATE_DIR"] = (bg / "states").string();
    env["WWHD_SETTINGS"] = (bg / "settings.ini").string();
    env["WWHD_DISPLAY_SETTINGS"] = (bg / "display.plist").string();
    env["WWHD_LOG_FILE"] = (bg / "wwhd.log").string();
    env["WWHD_HIDDEN"] = env["WWHD_HIDDEN_WINDOWS"] = env["WWHD_NO_AUDIO"] = env["WWHD_NO_GAMEPAD"] = env["WWHD_NO_HOST_INPUT"] = "1";
    env["WWHD_LAST_SESSION"] = "0";
    env["WWHD_KEEP_BUILD"] = "1";  // this build, never the selected code-mod one (code_mods.cpp startup, #1101)
    env["WWHD_SIM_SCREEN"] = "1280x720";
    env["WWHD_DRC_MODE"] = "off";
    if (fs::exists(bg / "shaders.bin", ec) || !windows) env["WWHD_SHADER_CACHE"] = (bg / "shaders.bin").string();
    env["WWHD_UNCAPPED"] = "1";  // the boot (logos, title) as fast as the machine allows; off at its first arrival (bg_serve)
    // the player's progress: a portable state goes from the title straight into its place (savestate direct start, no
    // file select); without one, A through the title and file select, as the test runs do
    if (fs::exists(bg / "start.wwstate", ec)) env["WWHD_PORTABLE_LOAD"] = (bg / "start.wwstate").string();
    else env["WWHD_PRESS"] = "1200-1208:8000,1360-1368:8000,1420-1428:8000,1500-1508:8000";
#ifdef _WIN32
    auto wide = [](const std::string& s) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
        std::wstring w(n, 0);
        if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
        return w;
    };
    std::wstring command = wide(bg_game::command_line(child)), block = wide(bg_game::environment_block(env));
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(wide(child[0]).c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_UNICODE_ENVIRONMENT | BELOW_NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW, block.data(), nullptr, &si, &pi)) {
        const DWORD err = GetLastError();
        steps.step("start the game", false, "CreateProcessW error " + std::to_string(err));
        return why = "the background game did not start (Windows error " + std::to_string(err) + ")", false;
    }
    CloseHandle(pi.hThread);
    if (g_bg_process) CloseHandle(g_bg_process);
    g_bg_process = pi.hProcess;
    steps.step("start the game", true, "pid " + std::to_string(pi.dwProcessId));
    return true;
#else
    std::vector<std::string> envs;
    for (const auto& [k, v] : env) envs.push_back(k + "=" + v);
    std::vector<char*> argv, envp;
    for (auto& a : child) argv.push_back(a.data());
    argv.push_back(nullptr);
    for (auto& e : envs) envp.push_back(e.data());
    envp.push_back(nullptr);
    pid_t pid = 0;
    if (posix_spawn(&pid, child[0].c_str(), nullptr, nullptr, argv.data(), envp.data()) != 0) {
        steps.step("start the game", false, "posix_spawn failed");
        return why = "the background game did not start", false;
    }
    g_bg_pid = pid;
    setpriority(PRIO_PROCESS, pid, 10);  // below the player's game: its frames come first
    steps.step("start the game", true, "pid " + std::to_string(int(pid)));
    return true;
#endif
}
// the background game's side: requests in its folder, done one after another
void bg_serve() {
    namespace fs = std::filesystem;
    const fs::path bg = g_bg_dir;
    // no editor view of its own: the launch mode's fly camera would hold Link in its event, and the game refuses warps
    // during an event ("a scene transition is in progress"); the checks start the camera themselves (check_view_begin)
    g_manual_off = true;
    g_fly_want = 2;
    auto ready = [] { const auto lp = ss::link_place(); return lp.valid && ss::control_problem().empty() && !g_flying; };
    for (int i = 0; i < 600 && !ready(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(500));
    LOG("[editor] background check game: ready %d", int(ready()));
    std::string opened;
    auto last = std::chrono::steady_clock::now();
    int keep_minutes = std::getenv("WWHD_MARK_CHECK_KEEP") ? std::clamp(std::atoi(std::getenv("WWHD_MARK_CHECK_KEEP")), 1, 60) : 5;
    for (;;) {
        std::vector<fs::path> requests;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(bg / "requests", ec))
            if (e.path().extension() == ".json") requests.push_back(e.path());
        std::sort(requests.begin(), requests.end());
        {  // status.json for background_game: ready, where, the MCP port, an agent connected
            const auto lp = ss::link_place();
            const auto mcp = editor_mcp::status();
            Value st;
            st["ready"] = ready();
            st["stage"] = lp.valid ? lp.stage : std::string();
            st["room"] = lp.valid ? lp.room : -1;
            if (lp.valid) {
                const float pos[3] = {lp.pos[0], lp.pos[1], lp.pos[2]};
                st["link"]["position"] = mark_point(pos);
            }
            st["mcp_port"] = mcp.port;
            st["agent_connected"] = mcp.connected;
            st["mcp_calls"] = double(mcp.calls);
            st["time"] = marks::now_utc();
            if (mcp.connected) last = std::chrono::steady_clock::now();  // an agent at work keeps it up
            std::error_code se;
            {
                std::ofstream o(bg / "status.json.tmp", std::ios::binary);
                o << mods::json::dump(st);
            }
            fs::rename(bg / "status.json.tmp", bg / "status.json", se);
            if (fs::exists(bg / "stop", se)) {
                fs::remove(bg / "stop", se);
                LOG("[editor] background check game: asked to stop");
                break;
            }
        }
        if (requests.empty()) {
            if (std::chrono::steady_clock::now() - last > std::chrono::minutes(keep_minutes)) break;
            std::this_thread::sleep_for(std::chrono::seconds(2));
            continue;
        }
        const fs::path req = requests.front();
        const std::string job = req.stem().string();
        Value rq, out;
        {
            std::ifstream in(req, std::ios::binary);
            std::stringstream ss_;
            ss_ << in.rdbuf();
            try {
                rq = mods::json::parse(ss_.str());
            } catch (const std::exception&) {
            }
        }
        fs::remove(req, ec);
        keep_minutes = rq.get("keep_minutes").type == Value::Number ? int(rq.get("keep_minutes").number) : 5;
        const std::string mod = rq.get("mod").string();
        if (mod != opened) {
            run("open_mod", [&] { Value p; p["mod"] = mod; return p; }());
            Value t;
            t["on"] = true;
            run("test_mode", t);
            opened = mod;
        }
        const fs::path dir = rq.get("dir").string(), out_dir = bg / "results" / job;
        out["job"] = job;
        out["results"].type = Value::Array;
        for (const Value& m : rq.get("marks").array) {
            Value p;  // where Link stood at the mark (the game's own stage change; a room spawn without his place)
            p["stage"] = m.get("stage"), p["room"] = m.get("room");
            if (m.get("link").get("position").type == Value::Object) p["position"] = m.get("link").get("position"), p["angle"] = m.get("link").get("angle");
            Value w;
            bool there = false;
            for (int attempt = 0; attempt < 30 && !there; attempt++) {  // a stage change still in progress refuses the warp: again
                w = run("warp", p);
                if (!w.get("ok").boolean) {
                    std::this_thread::sleep_for(std::chrono::seconds(1));
                    continue;
                }
                for (int i = 0; i < 120 && !there; i++) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                    const auto lp = ss::link_place();
                    there = lp.valid && lp.stage == m.get("stage").string() && ss::control_problem().empty();
                }
            }
            if (there && gx2::uncapped()) gx2::set_uncapped(false);  // real time from the first arrival on (the boot and its
                                                                     // portable load ran as fast as the machine allows)
            Value r;
            if (!there) {
                r["id"] = m.get("id"), r["state"] = "failed";
                r["why"] = "the background game did not reach " + m.get("stage").string() + " (" + w.get("error").string("warp") + ")";
            } else {
                std::this_thread::sleep_for(std::chrono::seconds(2));  // the room's actors in place
                std::string why;
                const Value one = check_here({m}, dir, out_dir, why);
                if (one.array.empty()) r["id"] = m.get("id"), r["state"] = "failed", r["why"] = why;
                else r = one.array[0];
            }
            r["background"] = true;
            out["results"].array.push_back(r);
        }
        const fs::path tmp = bg / "results" / (job + ".json.tmp");
        {
            std::ofstream o(tmp, std::ios::binary);
            o << mods::json::dump(out);
        }
        fs::rename(tmp, bg / "results" / (job + ".json"), ec);
        LOG("[editor] background check game: job %s done (%zu marks)", job.c_str(), out.get("results").array.size());
        last = std::chrono::steady_clock::now();
        if (rq.get("quit_after").boolean) break;  // test_background_game: one picture, then quit
    }
    LOG("[editor] background check game: no more requests, quitting");
    {
        std::error_code se;
        fs::remove(bg / "status.json", se);
    }
    hostui::quit();
}

std::mutex g_mark_mu;
struct PendingMark {
    bool set = false;
    Value snap;
    std::string png;
    std::chrono::steady_clock::time_point at;
} g_mark;  // under g_mark_mu
std::atomic<bool> g_marking{false};  // the Mark shortcut's note box (or its picture) is up

class GameHost final : public Host {
public:
    std::string marks_dir(const std::string& mod) override {
        const std::string data = mods::packages::package_data_directory(mod);
        return data.empty() ? std::string() : (std::filesystem::path(data) / marks::kFolder).string();
    }
    bool mark_snapshot(bool pending, Value& snap, std::string& png, std::string& why) override {
        if (pending) {
            std::lock_guard<std::mutex> lk(g_mark_mu);
            if (!g_mark.set || std::chrono::steady_clock::now() - g_mark.at > std::chrono::minutes(30))
                return why = "no mark is waiting for its note (the Mark shortcut takes one)", false;
            snap = g_mark.snap, png = g_mark.png;
            g_mark = {};
            return true;
        }
        snap = mark_snapshot_now();
        std::string pwhy;
        if (!mark_picture(png, pwhy)) {
            png.clear();
            snap["picture_missing"] = pwhy;
        }
        return true;
    }
    bool check_marks(const std::string& mod, const std::string& dir, const std::string& checks, const std::vector<Value>& here,
                     const std::vector<Value>& elsewhere, Value& out, std::string& why) override {
        namespace fs = std::filesystem;
        out["results"].type = Value::Array;
        if (!here.empty()) {
            out["results"] = check_here(here, dir, checks, why);
            if (out.get("results").array.empty()) return false;
        }
        if (!elsewhere.empty()) {
            const fs::path bg = fs::path(dir) / "background";
            if (!bg_start(bg, why)) {
                out["background_failed"] = why;
                why.clear();
                return true;
            }
            const std::string job = "job-" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
            Value rq;
            rq["mod"] = mod, rq["dir"] = dir, rq["keep_minutes"] = g_bg_keep;
            rq["marks"].type = Value::Array;
            for (const Value& m : elsewhere) rq["marks"].array.push_back(m);
            std::error_code ec;
            const fs::path tmp = bg / "requests" / (job + ".tmp");
            {
                std::ofstream o(tmp, std::ios::binary);
                o << mods::json::dump(rq);
            }
            fs::rename(tmp, bg / "requests" / (job + ".json"), ec);
            out["job"] = job;
        }
        return true;
    }
    bool check_results(const std::string& mod, const std::string& job, Value& out, std::string& why) override {
        namespace fs = std::filesystem;
        const fs::path file = fs::path(marks_dir(mod)) / "background" / "results" / (job + ".json");
        std::error_code ec;
        if (!fs::exists(file, ec)) {
            out["done"] = false;
            out["running"] = bg_alive();
            if (!bg_alive()) out["note"] = "the background game is not running (its log: " + (fs::path(marks_dir(mod)) / "background" / "wwhd.log").string() + ")";
            return true;
        }
        std::ifstream in(file, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        try {
            out = mods::json::parse(text.str());
        } catch (const std::exception& e) {
            return why = std::string("the background game's results: ") + e.what(), false;
        }
        out["done"] = true;
        return true;
    }
    void set_auto_check(bool on) override { g_auto_check = on; }
    void set_check_keep(int minutes) override { g_bg_keep = minutes; }
    bool background_game(const std::string& mod, const std::string& action, const std::string& claim, double seconds, Value& out,
                         std::string& why) override {
        namespace fs = std::filesystem;
        const std::string dir = marks_dir(mod);
        if (dir.empty()) return why = "no data folder for mod " + mod, false;
        const fs::path bg = fs::path(dir) / "background";
        std::lock_guard<std::mutex> lk(g_claim_mu);
        const auto now = std::chrono::steady_clock::now();
        const bool claimed = !g_claim.empty() && now < g_claim_until;
        if (claimed && claim != g_claim && action != "status")
            return why = "another agent uses the background game (for " + std::to_string(int(std::chrono::duration_cast<std::chrono::seconds>(g_claim_until - now).count())) +
                         " s more, or until it stops): try again later", false;
        std::error_code ec;
        auto read_status = [&] {
            Value st;
            std::ifstream in(bg / "status.json", std::ios::binary);
            std::stringstream text;
            text << in.rdbuf();
            try {
                st = mods::json::parse(text.str());
            } catch (const std::exception&) {
            }
            return st;
        };
        if (action == "stop") {
            std::ofstream(bg / "stop") << "stop";
            g_claim.clear();
            out["stopping"] = bg_alive();
            return true;
        }
        if (action == "start") {
            if (!bg_alive() && !bg_start(bg, why)) return false;
            if (!claimed || claim != g_claim) {
                std::random_device rd;
                g_claim = "claim-" + std::to_string(rd()) + std::to_string(rd());
            }
        } else if (action != "status")
            return why = "action is start, status or stop", false;
        if (claimed && claim == g_claim) g_claim_until = now + std::chrono::milliseconds(int64_t(seconds * 1000));
        else if (action == "start") g_claim_until = now + std::chrono::milliseconds(int64_t(seconds * 1000));
        const Value st = read_status();
        out["running"] = bg_alive();
        out["ready"] = st.get("ready").boolean && st.get("mcp_port").number > 0;
        out["stage"] = st.get("stage"), out["room"] = st.get("room");
        out["agent_connected"] = st.get("agent_connected");
        out["folder"] = bg.string();
        const bool mine = !g_claim.empty() && claim == g_claim;
        if (action == "start" || mine) {  // the connection only to the agent that holds the claim
            out["claim"] = g_claim;
            out["claim_seconds"] = seconds;
            if (st.get("mcp_port").number > 0) {
                out["port"] = st.get("mcp_port");
                out["url"] = "http://127.0.0.1:" + std::to_string(int(st.get("mcp_port").number)) + "/mcp";
                out["token"] = g_bg_token;
            }
        } else if (claimed)
            out["claimed"] = true;
        if (!out.get("ready").boolean) out["next"] = "background_game status (with your claim) until ready: its port and token come with it";
        return true;
    }
    bool snapshot(const WorldPoint& eye, const WorldPoint& target, float fovy, unsigned w, unsigned h, const std::string& path, std::string& why) override {
        Value cam;
        cam["eye"]["x"] = double(eye.x), cam["eye"]["y"] = double(eye.y), cam["eye"]["z"] = double(eye.z);
        cam["target"]["x"] = double(target.x), cam["target"]["y"] = double(target.y), cam["target"]["z"] = double(target.z);
        cam["fovy"] = double(fovy);
        CheckView v;
        if (!check_view_begin(v, why)) return false;
        bool ok = check_view_set(cam, why);
        std::string png;
        if (ok) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));  // the camera there, the room's level of detail settled
            ok = mark_picture(png, why);
        }
        check_view_end(v);
        if (!ok) return false;
        marks::Image img = decode_picture(png);
        if (!img.w) return why = "the picture could not be read", false;
        if (w && h && (w != img.w || h != img.h)) img = marks::scale(img, w, h);
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
        return write_picture(path, img) || (why = "cannot write " + path, false);
    }
    bool test_background(const std::string& mod, Value& out, std::string& why) override {
        namespace fs = std::filesystem;
        const std::string dir = marks_dir(mod);
        if (dir.empty()) return why = "no data folder for mod " + mod, false;
        const fs::path bg = fs::path(dir) / "background", report = bg / "test-report.txt";
        Value here;  // where the player is: the background game goes there and takes one picture
        {
            const auto lp = ss::link_place();
            if (!lp.valid) return why = "Link is not in the world (start playing first)", false;
            here["id"] = 0, here["stage"] = lp.stage, here["room"] = lp.room;
            const float pos[3] = {lp.pos[0], lp.pos[1], lp.pos[2]};
            here["link"]["position"] = mark_point(pos), here["link"]["angle"] = lp.angle;
            const CameraView c = camera_view();
            if (c.valid) here["camera"]["eye"] = mark_point(c.eye), here["camera"]["target"] = mark_point(c.center), here["camera"]["fovy"] = double(c.fovy);
        }
        std::thread([bg, report, here, mod, dir] {
            std::vector<bg_game::Step> steps;
            bool finished = false;
            auto write = [&] {
                std::error_code e;
                fs::create_directories(bg, e);
                std::ofstream(report) << "Background game test (" << marks::now_utc() << ", " << build::version() << ")\n\n" << bg_game::report_text(steps, finished);
            };
            auto add = [&](const std::string& what, bool ok, double ms, const std::string& detail) {
                steps.push_back({what, ok, ms, detail});
                LOG("[editor] background game test: %s %s (%.0f ms)%s%s", ok ? "OK" : "FAILED", what.c_str(), ms, detail.empty() ? "" : ": ", detail.c_str());
                write();
            };
            if (bg_alive()) {  // a fresh start: the one running stops first
                std::ofstream(bg / "stop") << "stop";
                for (int i = 0; i < 80 && bg_alive(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(250));
            }
            std::string why;
            auto t = std::chrono::steady_clock::now();
            auto ms = [&] {
                const auto now = std::chrono::steady_clock::now();
                const double d = std::chrono::duration<double, std::milli>(now - t).count();
                t = now;
                return d;
            };
            const bool started = bg_start(bg, why, &steps);
            write();
            if (!started) {
                add("the background game is not available here", false, 0, why);
                return;
            }
            t = std::chrono::steady_clock::now();
            bool ready = false;
            Value st;
            for (int i = 0; i < 1200 && !ready && bg_alive(); i++) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                std::ifstream in(bg / "status.json", std::ios::binary);
                std::stringstream text;
                text << in.rdbuf();
                try {
                    st = mods::json::parse(text.str());
                } catch (const std::exception&) {
                }
                ready = st.get("ready").boolean;
            }
            add("it boots and is ready", ready, ms(), ready ? "its MCP interface on port " + std::to_string(int(st.get("mcp_port").number)) : bg_alive() ? "not within 5 minutes (its log: " + (bg / "wwhd.log").string() + ")" : "it ended (its log: " + (bg / "wwhd.log").string() + ")");
            if (!ready) return;
            const std::string job = "test-" + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
            Value rq;
            rq["mod"] = mod, rq["dir"] = dir, rq["quit_after"] = true, rq["keep_minutes"] = 1;
            rq["marks"].type = Value::Array;
            rq["marks"].array.push_back(here);
            {
                std::ofstream o(bg / "requests" / (job + ".tmp"), std::ios::binary);
                o << mods::json::dump(rq);
            }
            std::error_code ec;
            fs::rename(bg / "requests" / (job + ".tmp"), bg / "requests" / (job + ".json"), ec);
            Value res;
            for (int i = 0; i < 720 && bg_alive(); i++) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                if (!fs::exists(bg / "results" / (job + ".json"), ec)) continue;
                std::ifstream in(bg / "results" / (job + ".json"), std::ios::binary);
                std::stringstream text;
                text << in.rdbuf();
                try {
                    res = mods::json::parse(text.str());
                } catch (const std::exception&) {
                }
                break;
            }
            const Value r = res.get("results").array.empty() ? Value() : res.get("results").array[0];
            const bool pictured = r.get("state").type == Value::String && r.get("state").string() != "failed";
            add("it goes to " + here.get("stage").string() + " room " + std::to_string(int(here.get("room").number)) + " and takes a picture", pictured, ms(),
                pictured ? r.get("now").string() : r.get("why").string(res.type == Value::Null ? "no results (its log: " + (bg / "wwhd.log").string() + ")" : "failed"));
            for (int i = 0; i < 120 && bg_alive(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(250));
            finished = true;
            add("it quits", !bg_alive(), ms(), "");
        }).detach();
        out["report"] = report.string();
        out["running"] = true;
        out["next"] = "the report fills in step by step (also the log, \"[editor] background game test\"); a minute or two";
        return true;
    }
    void mod_opened(const std::string& mod) override {
        // warm start: a mod with marks on stages other than Link's gets its background game now, so its first check
        // finds it up (it waits keep_minutes for checks, then quits)
        if (std::getenv("WWHD_MARK_CHECK_DIR") || bg_alive()) return;
        const std::string dir = marks_dir(mod);
        if (dir.empty()) return;
        std::thread([dir] {
            Value list;
            std::string why;
            if (!marks::read(dir, list, why)) return;
            const auto lp = ss::link_place();
            bool other = false;
            for (const Value& m : list.get("marks").array) other |= !lp.valid || m.get("stage").string() != lp.stage;
            if (!other) return;
            if (bg_start(std::filesystem::path(dir) / "background", why)) LOG("[editor] check_marks: background game started ahead (warm start)");
            else LOG("[editor] check_marks: no warm start: %s", why.c_str());
        }).detach();
    }
    bool auto_check() override { return g_auto_check; }
    void after_reload(const std::string& mod) override {
        if (!g_auto_check) return;
        Value p;
        p["mod"] = mod;
        run_async("check_marks", p, [](const Value& r) {
            LOG("[editor] check_marks after the reload: %s", r.get("ok").boolean ? r.get("result").get("summary").string().c_str() : r.get("error").string().c_str());
        }, "auto");
    }
    bool view(const WorldPoint& eye, const WorldPoint& target, float fovy, std::string& why) override {
        if (!look(eye, target, why)) return false;
        g_fly_fovy = fovy > 1 && fovy < 170 ? fovy : 0;
        LOG("[editor] view_mark: eye %.1f %.1f %.1f target %.1f %.1f %.1f fovy %.2f", double(eye.x), double(eye.y), double(eye.z),
            double(target.x), double(target.y), double(target.z), double(fovy));
        return true;
    }
    bool apply_actors(const std::string& mod, const std::vector<story_notebook::ManifestActor>& actors, const std::vector<std::string>& changed,
                      std::string& note, std::string& why) override {
        (void)why;
        // what waits for a restart: start-up-only kinds, models not prepared yet (said at once; the game's
        // update below says it again with the exact reason)
        std::vector<std::string> later;
        for (const auto& a : actors)
            if (std::find(changed.begin(), changed.end(), a.id) != changed.end() && story_actors::editor_restart_only(a)) later.push_back(a.id);
        post([mod, actors, changed](Cpu* c) {
            std::string w;
            std::vector<std::string> pending;
            if (!story_actors::editor_update(mod, actors, changed, w, &pending, c)) set_status("Live update refused: " + w);
            else if (!pending.empty()) {
                // grass, flowers and small trees (game objects in the stage's shared batch) wait for the room, not a restart
                // a world object where it can't stand: not in the game until it is moved (said as such, not as a restart)
                std::string list, room, held;
                for (const auto& p : pending) {
                    // a model that could not be prepared: not in the game until its cause is fixed (a restart fails the same way)
                    const bool not_in_game = p.find(": can't stand here") != std::string::npos || p.find(" could not be prepared: ") != std::string::npos;
                    // a model still being prepared: it appears by itself when ready (no restart)
                    const bool soon = p.find("(Reload room)") != std::string::npos || p.find(" is being prepared: ") != std::string::npos;
                    std::string& to = soon ? room : not_in_game ? held : list;
                    to += (to.empty() ? "" : "; ") + p;
                }
                std::string status = held.empty() ? "" : "Not in the game: " + held;
                if (!list.empty() || !room.empty())
                    status += (status.empty() ? "" : ". ") + (list.empty() ? "Saved in the package; " + room : "Saved in the package; after a restart: " + list + (room.empty() ? "" : "; " + room));
                set_status(status);
            } else if (!changed.empty())
                set_status("Updated " + std::to_string(changed.size()) + " actor(s) in the game");
        });
        if (!later.empty()) {
            note = "Saved in the package. These take effect after a restart (save, then start the game again):";
            for (const auto& id : later) note += " " + id;
        } else
            note = changed.empty() ? "" : "Changed actors are created again in their room.";
        return true;
    }
    // a drag step, on the game thread (drag_tick): the actors that exist move in place
    bool pose_actors(const std::string& mod, const Value& poses, std::vector<std::string>& moved, std::string& why) override {
        if (!t_game) return why = "not on the game thread", false;
        for (const auto& pose : poses.array) {
            story_notebook::WorldPoint p, r;
            const Value &pv = pose.get("position"), &rv = pose.get("rotation");
            auto num = [](const Value& v, const char* k) { return float(v.get(k).number); };
            if (pv.type != Value::Object) continue;
            p = {num(pv, "x"), num(pv, "y"), num(pv, "z")};
            if (rv.type == Value::Object) r = {num(rv, "x"), num(rv, "y"), num(rv, "z")};
            if (story_actors::editor_pose(t_game, mod, pose.get("id").string(), p, r)) moved.push_back(pose.get("id").string());
        }
        return true;
    }
    bool preview_actors(const std::string& mod, const std::vector<story_notebook::ManifestActor>& actors, const std::vector<std::string>& changed,
                        std::vector<std::string>& later, std::string& why) override {
        // restart-only kinds keep their place until the change is saved and the game starts again
        std::vector<std::string> now;
        for (const auto& id : changed) {
            const auto it = std::find_if(actors.begin(), actors.end(), [&](const story_notebook::ManifestActor& a) { return a.id == id; });
            if (it != actors.end() && story_actors::editor_restart_only(*it)) later.push_back(id);
            else now.push_back(id);
        }
        if (now.empty()) return true;
        auto update = [mod, actors, now](Cpu*) {
            std::string w;
            std::vector<std::string> pending;
            if (!story_actors::editor_update(mod, actors, now, w, &pending)) set_status("Live update refused: " + w);
        };
        if (t_game) update(t_game);  // the drag's own step (drag_tick): at once
        else post(update);
        (void)why;
        return true;
    }
    bool apply_story(const std::string& mod, const std::string& name, const std::string& dir, const Value& started, const Value& manifest,
                     std::string& note, std::string& why) override {
        if (!story_notebook::installed())
            return why = "the story system was not running at start-up (it runs with the Story Notebook package on)", false;
        {
            std::lock_guard<std::mutex> lk(g_story_mu);
            g_story_pending[mod] = {name, dir, started, manifest};
        }
        const auto later = story_later(mod, started, manifest);
        note = "Quests, quest talks, letters and charts change in the game at the next calm moment (after a talk, a letter or a scene).";
        if (!later.empty()) note += " After a restart (save, then start the game again): " + joined(later) + ".";
        return true;
    }
    bool live_kind(const std::string& type, bool fallback) override { return story_actors::editor_kind_live(type, fallback); }
    // the game's residents the NPC catalogue knows, as the story notebook sees them in their process step
    bool searchlights(const std::string& mod, Value& out, std::string& why) override {
        (void)why;
        out = Value();
        out.type = Value::Array;
        for (const auto& [id, st] : story_actors::searchlight_states(mod)) {
            Value e;
            e["id"] = id;
            Value spot;
            spot["x"] = double(std::lround(st.spot[0])), spot["y"] = double(std::lround(st.spot[1])), spot["z"] = double(std::lround(st.spot[2]));
            e["spot"] = spot;
            e["mode"] = std::string(mod_searchlight::mode_name(st.mode));
            e["light"] = std::round(double(st.light) * 100) / 100;
            e["eye_inside"] = st.eye_inside;
            out.array.push_back(e);
        }
        return true;
    }
    bool villagers(Value& out, std::string& why) override {
        if (!story_notebook::installed()) return why = "the story notebook is not loaded (the Story Notebook package is needed for quest talks)", false;
        out = Value();
        out.type = Value::Array;
        const story_notebook::NpcCatalogue& catalogue = story_notebook::npc_catalogue();
        std::vector<story_notebook::LiveVillager> seen;
        {
            std::lock_guard<std::mutex> lk(g_villagers_mu);
            seen = g_villagers;
        }
        for (const auto& v : seen) {
            const story_notebook::NpcEntry* e = catalogue.entry(v.resident);
            if (!e) continue;
            Value x, pos;
            x["id"] = e->name;
            x["name"] = e->display();
            x["description"] = e->description;
            x["where"] = e->where;
            x["stage"] = v.stage;
            x["room"] = v.room;
            pos["x"] = double(v.x), pos["y"] = double(v.y), pos["z"] = double(v.z);
            x["position"] = pos;
            x["talks"] = e->talks();
            out.array.push_back(x);
        }
        return true;
    }
    // new_mod: the package goes through the mod manager's own install (checked as any package is, refused
    // for an installed ID) from a staging folder of its own, then is turned on in the current profile
    bool create_package(const Value& manifest, std::string& dir, std::string& why) override {
        const std::string mods_dir = mods::packages::directory();
        if (mods_dir.empty()) return why = "the mod manager's storage is unavailable", false;
        const std::string id = manifest.get("id").string();
        for (const auto& v : mods::packages::list())
            if (v.id == id) return why = "a mod with the id \"" + id + "\" is installed already", false;
        std::error_code ec;
        const fs::path stage = fs::temp_directory_path(ec) /
                               ("wwhd-new-mod-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        if (ec || !fs::create_directory(stage, ec)) return why = "cannot create a staging folder for the new mod", false;
        std::string staged, error;
        bool ok = write_package_folder(stage.string(), manifest, staged, why);
        if (ok && !mods::packages::install_new(staged, error)) ok = false, why = "the mod manager refused the new mod: " + error;
        fs::remove_all(stage, ec);  // the staging copy only
        if (!ok) return false;
        if (!mods::packages::enable(id, true, error)) {
            // the package this call just installed (still empty, never turned on) goes again
            std::string ignored;
            mods::packages::remove(id, ignored);
            return why = "the new mod could not be turned on: " + error, false;
        }
        dir = (fs::path(mods_dir) / id).string();
        set_status("New mod " + id + " created and turned on");
        return true;
    }
    std::string game_archive(const std::string& archive) override { return editor::game_archive(config::game_dir, archive); }
    // ---- the demo step's pickers
    bool stage_actor_names(std::vector<std::string>& out, std::string& why) override {
        // The game's object name table (dStage_searchName's): entries of {name[8], process u16, subtype u8}
        // (12 bytes). Found through a name the game surely has, then read both ways while entries look
        // like names. Read once; it is static game data.
        static std::vector<std::string> cached;
        static std::mutex mu;
        {
            std::lock_guard<std::mutex> lk(mu);
            if (!cached.empty()) return out = cached, true;
        }
        static const uint32_t scratch = mem::host_alloc(16, 16);
        uint32_t entry = 0;
        if (!on_game([&](Cpu* c) {
                for (const char* probe : {"Link", "Oyashi", "bk", "Bk", "kamome"}) {
                    std::memset(mem::ptr(scratch), 0, 16);
                    std::memcpy(mem::ptr(scratch), probe, std::strlen(probe));
                    if ((entry = call(c, kSearchName, {scratch})) != 0) break;
                }
            }, why))
            return false;
        if (!entry) return why = "the game's object name table was not found", false;
        auto name_at = [](uint32_t e, std::string& n) {
            n.clear();
            for (uint32_t i = 0; i < 8; i++) {
                const char ch = char(ld8(e + i));
                if (!ch) {
                    for (uint32_t k = i; k < 8; k++)
                        if (ld8(e + k)) return false;
                    return !n.empty();
                }
                if (ch < '!' || ch > '~') return false;
                n += ch;
            }
            return false;  // eight characters and no end
        };
        uint32_t first = entry;
        std::string n;
        for (int i = 0; i < 4096 && name_at(first - 12, n); i++) first -= 12;
        std::set<std::string> names;
        for (uint32_t e = first; names.size() < 4096 && name_at(e, n); e += 12) names.insert(n);
        std::lock_guard<std::mutex> lk(mu);
        cached.assign(names.begin(), names.end());
        LOG("[editor] the game's object name table: %zu stage actor names", cached.size());
        return out = cached, true;
    }
    bool archive_files(const std::string& archive, std::vector<std::string>& out, std::string& why) override {
        // a package's copy of a game archive with its own clips (AhM, kind game_clips): its model, clips and textures
        if (const auto* copy = game_archive_copies::find(archive)) return out = game_archive_copies::files(*copy), true;
        out = story_demo::resource_names(archive);
        if (out.empty()) return why = "the game has no object archive called " + archive, false;
        return true;
    }
    bool archive_joints(const std::string& archive, std::vector<std::string>& out, std::string& why) override {
        const auto* copy = game_archive_copies::find(archive);  // a copy (AhM) has the joints of its game archive (Ah)
        out = editor::archive_bones(config::game_dir, copy ? copy->archive : archive);
        if (out.empty()) return why = "no joints found in the archive " + archive, false;
        return true;
    }
    std::vector<std::string> game_archives() override {
        static std::vector<std::string> cached = editor::game_archive_names(config::game_dir);
        auto out = cached;  // and the packages' copies with clips of their own (AhM), made at start or by import_model
        for (const auto& n : game_archive_copies::names())
            if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
        return out;
    }
    std::vector<NamedActor> more_actor_names() override {
        std::vector<NamedActor> out;
        for (const auto& e : story_notebook::npc_catalogue().entries)
            for (const auto& a : e.actors)
                if (!a.code.empty()) out.push_back({a.code, e.display(), "", e.name, "residents"});
        for (const auto& e : story_game_objects::catalogue().entries)
            if (!e.native_name.empty()) out.push_back({e.native_name, e.label, e.archive, e.id, "game objects"});
        return out;
    }
    bool play_sound(uint32_t id, std::string& why) override {
        if (!id || id > 0xFFFF) return why = "not a sound id", false;
        post([id](Cpu* c) { call(c, kSeStartSystem, {id}); });
        return true;
    }
    bool reload_room(std::string& why) override {
        (void)why;
        when_free([](Cpu*) {
            const auto p = ss::link_place();
            if (!p.valid) return set_status("Reload room: Link is not in the scene");
            ss::Warp w;
            w.stage = p.stage;
            w.room = p.room;
            w.at_position = true;
            w.angle = p.angle;
            std::memcpy(w.pos, p.pos, sizeof w.pos);
            ss::request_warp(w, [](bool ok, const std::string& why) { set_status(ok ? "Reloading the room" : "Reload room: " + why); });
        });
        return true;
    }
    std::vector<std::pair<std::string, std::vector<int>>> stage_rooms() override { return game_stage_rooms(config::game_dir); }
    Value stage_templates(std::string& why) override { return ::mod_stages::templates(config::game_dir, why); }
    Value kit_materials(const std::string& stage, unsigned room, std::string& why) override { return ::mod_stages::kit_materials(config::game_dir, stage, room, why); }
    Value export_glb(const Value& request, std::string& why) override {
        // the player's own exports folder next to the mod manager's packages, never inside a package
        if (mods::packages::directory().empty()) return why = "the mod manager's folder is unknown", Value();
        const std::filesystem::path dir = std::filesystem::path(mods::packages::directory()).parent_path() / "Exports";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec || std::filesystem::is_symlink(dir)) return why = "the exports folder can't be made: " + dir.string(), Value();
        std::vector<std::string> what;
        std::filesystem::path recipe;
        const std::string piece = request.get("piece").string();
        if (!piece.empty()) {
            const auto* p = story_game_pieces::catalogue().find(piece);
            const auto* set = p ? story_game_pieces::catalogue().set(p->set) : nullptr;
            if (!set) return why = "\"" + piece + "\" is not in the game pieces catalogue (list_game_objects: Buildings, Island parts, Islands)", Value();
            recipe = dir / (".piece-" + set->id + ".recipe.json");
            std::ofstream f(recipe, std::ios::binary | std::ios::trunc);
            f << set->recipe;
            if (!f) return why = "the piece's recipe can't be written into the exports folder", Value();
            what = {"--piece", piece, "--recipe", recipe.string()};
        } else {
            what = {"--stage", request.get("stage").string(), "--room", std::to_string(int(request.get("room").number))};
            if (request.get("actors").boolean) what.push_back("--actors");
        }
        if (request.get("collision").boolean) what.push_back("--collision");
        if (request.get("max_texture").type == Value::Number) what.insert(what.end(), {"--max-texture", std::to_string(int(request.get("max_texture").number))});
        const std::filesystem::path out = dir / (request.get("name").string() + ".glb");
        Value r = ::mod_stages::export_glb(config::game_dir, out.string(), what, why);
        if (!recipe.empty()) std::filesystem::remove(recipe, ec);
        return r;
    }
    Value rebuild_stages(const std::string& mod, const Value& manifest, const std::string& dir, const std::string& only, std::string& why) override {
        std::string data = mods::packages::package_data_directory(mod);
        if (data.empty() && !mods::packages::directory().empty()) data = (std::filesystem::path(mods::packages::directory()).parent_path() / "Data" / mod).string();
        if (data.empty()) return why = "the mod manager's folder is unknown", Value();
        Value out;
        out.type = Value::Array;
        const std::string here = ss::link_place().stage;
        bool in_rebuilt = false;
        for (const auto& r : ::mod_stages::rebuild(mod, manifest, dir, data, config::game_dir, only)) {
            // the stage Link is in: its changed rooms are swapped in where he is (live rooms); a changed Stage archive
            // (its room table, lights, events) needs the stage loaded again
            in_rebuilt |= r.ok && r.name == here && r.stage_changed;
            Value v;
            v["id"] = r.id;
            v["ok"] = r.ok;
            if (!r.name.empty()) v["game_name"] = r.name;
            if (!r.error.empty()) v["problem"] = r.error;
            v["rooms"] = double(r.rooms);
            if (r.ok && r.name == here && !r.stage_changed) {
                Value& swapped = v["rooms_swapped"];
                swapped.type = Value::Array;
                for (unsigned n : r.rooms_changed) swapped.array.push_back(Value(double(n)));
            }
            if (!r.notes.empty()) {
                Value& notes = v["notes"];
                notes.type = Value::Array;
                for (const auto& n : r.notes) notes.array.push_back(Value(n));
            }
            out.array.push_back(v);
        }
        // Link is in a rebuilt stage: it loads again where he stands (after the rebuilt files take effect)
        if (in_rebuilt) {
            std::string ignored;
            reload_room(ignored);
        }
        return out;
    }
    bool notebook_page(bool open, bool give, std::string& why) override {
        if (give && !g_test) return why = "\"give\" puts the notebook into the save only in test mode (test_mode on)", false;
        // on the game thread at its next step (a script runs there too: never waited for); the log says how it went
        post([open, give](Cpu*) {
            if (give && !story_mail::notebook_owned()) story_mail::own_notebook_for_test();
            if (open) story_notebook::open_page("the editor");
            else if (story_notebook::page_open()) story_notebook::close_page();
        });
        return true;
    }
    bool reset_stage_save(const std::string& mod, const std::string& group, std::string& why) override {
        if (t_game) return ::mod_stages::reset_save(mod, group, why);  // a script's command: on the game thread already
        struct State {
            std::mutex m;
            std::condition_variable cv;
            bool finished = false, done = false;
            std::string failure;
        };
        auto state = std::make_shared<State>();
        post([state, mod, group](Cpu*) {  // the game thread: the save area and the working record are the game's
            std::string failure;
            const bool done = ::mod_stages::reset_save(mod, group, failure);
            std::lock_guard l(state->m);
            state->done = done, state->failure = failure, state->finished = true;
            state->cv.notify_all();
        });
        std::unique_lock l(state->m);
        if (!state->cv.wait_for(l, std::chrono::seconds(5), [&] { return state->finished; })) return why = "the game didn't answer", false;
        if (!state->done) why = state->failure;
        return state->done;
    }
    bool set_stage_switch(const std::string& mod, unsigned no, bool on, std::string& why) override {
        // the game thread: the working record is the game's. A script's command runs there already (it is done at once);
        // from another thread (MCP) the job waits for the game's next step. A busy game (a door event, a load) can take
        // longer than the wait: the switch is still set then, so the answer says so instead of failing (the slice
        // playtests' "the game didn't answer", though the switch came on)
        if (t_game) return ::mod_stages::set_switch(mod, no, on, why);
        struct State {
            std::mutex m;
            std::condition_variable cv;
            bool finished = false, done = false;
            std::string failure;
        };
        auto state = std::make_shared<State>();
        post([state, mod, no, on](Cpu*) {
            std::string failure;
            const bool done = ::mod_stages::set_switch(mod, no, on, failure);
            std::lock_guard l(state->m);
            state->done = done, state->failure = failure, state->finished = true;
            state->cv.notify_all();
        });
        std::unique_lock l(state->m);
        if (!state->cv.wait_for(l, std::chrono::seconds(3), [&] { return state->finished; })) {
            why = "queued: the game is busy (a scene, a load or a pause) and sets the switch at its next step; its log says \"switch N turned on by the editor\"";
            return true;
        }
        if (!state->done) why = state->failure;
        return state->done;
    }
    bool reload_room_live(const std::string& stage, unsigned room, const std::function<const Value*(const std::string& mod)>& open_manifest,
                          Value& answer, std::string& why) override {
        std::string name = stage.empty() ? ss::link_place().stage : ::mod_stages::resolve(stage);
        if (name.empty()) return why = "\"" + stage + "\" is no installed mod stage", false;
        ::mod_stages::Info info;
        if (!::mod_stages::find(name, info)) return why = name + " is no mod stage (live rooms swap a mod stage's rooms)", false;
        if (std::find(info.rooms.begin(), info.rooms.end(), room) == info.rooms.end()) return why = name + " has no room " + std::to_string(room), false;
        return ::mod_stages::live::reload(name, room, open_manifest ? open_manifest(info.mod) : nullptr, answer, why);
    }
    bool set_live_rooms(bool on, std::string& why) override {
        (void)why;
        ::mod_stages::live::set_watch(on);
        return true;
    }
    Value live_rooms() override { return ::mod_stages::live::state(); }
    std::vector<ModStage> mod_stages() override {
        std::vector<ModStage> out;
        for (const auto& s : ::mod_stages::stages()) {
            ModStage m{s.mod, s.id, s.name, {}};
            for (unsigned r : s.rooms) m.rooms.push_back(int(r));
            out.push_back(std::move(m));
        }
        return out;
    }
    bool warp(const Location& to, std::string& why) override {
        ss::Warp w;
        w.stage = to.stage;
        w.room = to.room;
        if (to.point == kAtPosition) {
            w.at_position = true;
            w.pos[0] = to.position.x, w.pos[1] = to.position.y, w.pos[2] = to.position.z;
            w.angle = to.angle;
        } else if (to.point >= 0)
            w.point = to.point;
        else {
            // the room's own spawn points (its PLYR list): point 0 when it has one, else the lowest one on
            // foot (100 and above are the boat's), else Link stands at the location's position
            const auto spawns = room_spawns(config::game_dir, to.stage, to.room);
            const Spawn* pick = nullptr;
            for (const auto& s : spawns)
                if (s.room == to.room && (!pick || (s.point < 100 && (pick->point >= 100 || s.point < pick->point)))) pick = &s;
            if (pick) w.point = pick->point;
            else if (to.stage == "sea") {
                w.at_position = true;
                w.pos[0] = to.position.x, w.pos[1] = to.position.y, w.pos[2] = to.position.z;
            } else
                return why = "no spawn point found for " + to.stage + " room " + std::to_string(to.room) + " in the game's files", false;
        }
        const std::string label = to.label.empty() ? to.stage : to.label;
        const bool play = to.play;
        when_free([w, label, play](Cpu*) {
            // the editor's view comes back at the destination, as the game's camera shows it; with "play", Play from Link
            // once it is back (as a quest step's start does)
            g_resume.set = false;
            ss::request_warp(w, [label, play](bool ok, const std::string& why) {
                set_status(ok ? "Warping to " + label : "Warp: " + why);
                if (ok && play) g_play_after = 1;
            });
        });
        return true;
    }
    Place link() override {
        const auto p = ss::link_place();
        Place out;
        out.valid = p.valid;
        out.stage = p.stage;
        out.room = p.room;
        out.position = {p.pos[0], p.pos[1], p.pos[2]};
        out.angle = p.angle;
        return out;
    }
    bool link_life(unsigned& life, unsigned& max) override {
        // dSv_player_status_a_c at the save's + 0x20: max life u16, life u16, in quarter hearts (cheats.cpp kMaxLife, kLife)
        const uint32_t save = ld32(GD(0x101F84DC));
        if (!save) return life = max = 0, false;
        max = ld16(save + 0x20), life = ld16(save + 0x22);
        return max > 0 && max <= 80 && life <= max;
    }
    bool busy(std::string& why) override {
        // the fly camera holds Link in an event of its own: what needs him free waits for it to stop
        why = story_scenes::active() ? "a mod scene is running" : g_flying ? "" : ss::control_problem();
        return !why.empty();
    }
    bool fly(bool on, bool place_link, std::string& why) override {
        if (on == g_flying.load()) return why = on ? "the fly camera is already on" : "the fly camera is off", false;
        g_manual_off = !on;
        g_fly_want = on ? 1 : place_link ? 3 : 2;
        if (on) overlay::set_open(false);  // the picture is the camera's
        return true;
    }
    Value fly_state() override {
        const FlyView v = fly_view();
        Value r;
        r["on"] = v.on;
        if (v.on) {
            r["position"] = point_value({v.eye[0], v.eye[1], v.eye[2]});
            r["target"] = point_value({v.target[0], v.target[1], v.target[2]});
            r["speed"] = double(v.speed);
            r["stage"] = v.stage;
            r["room"] = v.room;
        }
        return r;
    }
    bool set_test_mode(bool on, std::string& why) override {
        if (on == g_test.load()) return why = on ? "test mode is already on" : "test mode is off", false;
        if (on) {
            if (!test_save(why)) return false;
            when_free([](Cpu*) { test_start(nullptr); });
            return true;
        }
        g_test = false;
        ::mod_stages::live::set_watch(false);
        const std::string start = (editor_dir() / "start.wwstate").string();
        when_free([start](Cpu*) {
            hle_fs::set_save_root("");
            if (uint8_t* block = story_store::memory_block(); block && g_story_before.size() == story_store::kMemoryBytes)
                std::memcpy(block, g_story_before.data(), g_story_before.size());
            std::error_code ec;
            if (fs::exists(start, ec)) {
                set_status("Restoring the world...");
                ss::request_load_portable_file(start,[](bool ok,const std::string&why){
                    set_status(ok?"Test mode off: the world was restored":"The world could not be restored: "+why);
                });
                g_retry = 450;
            } else
                set_status("Test mode off: story progress restored (no return state)");
        });
        return true;
    }
    bool test_mode() override { return g_test; }
    bool reset_records(const std::string& mod, const std::vector<Record>& own, const std::vector<Record>& shared, unsigned& erased,
                       std::string& why) override {
        if (!story_store::ready()) return why = "no story progress in this game (no story mod is loaded)", false;
        erased = 0;
        post([mod, own, shared](Cpu*) {
            // the mod's items first, as taking them does (an item that waited for a place gets the freed one)
            for (const auto& item : story_items::installed()) {
                const Record count{story_items::kRecordItemCount, item.key};
                if (item.mod != mod || std::find(own.begin(), own.end(), count) == own.end() ||
                    std::find(shared.begin(), shared.end(), count) != shared.end())
                    continue;
                if (const int32_t n = story_items::count(mod, item.id); n > 0) story_items::take(mod, item.id, uint32_t(n));
            }
            story_mail::Book book = story_store::book();
            unsigned skipped = 0;
            const unsigned n = editor::reset_records(book, own, shared, skipped);
            set_status("Reset " + mod + ": " + std::to_string(n) + " record(s) erased" +
                       (skipped ? ", " + std::to_string(skipped) + " shared with another mod kept" : ""));
        });
        return true;
    }
    bool test_state(bool save,int slot,const std::string&mod,const std::vector<Record>&own,std::string&why) override {
        return test_state_format(save,slot,mod,own,false,why);
    }
    bool test_state_format(bool save,int slot,const std::string&mod,const std::vector<Record>&own,bool full,std::string&why) override {
        std::error_code ec;
        const fs::path dir=editor_dir()/safe(mod);
        fs::create_directories(dir,ec);
        const std::string state=(dir/("test"+std::to_string(slot)+(full?".bin":".wwstate"))).string();
        const std::string records=(dir/("test"+std::to_string(slot)+".records")).string();
        if(save){
            when_free([state,records,own,slot,full](Cpu*){
                if(!full){
                    story_mail::Book book=story_store::book();
                    Value list;list.type=Value::Array;
                    for(const auto&r:own)if(book.has(r.kind,r.key)){
                        Value v;v["kind"]=int(r.kind);v["key"]=int(r.key);v["value"]=int(book.get(r.kind,r.key));
                        list.array.push_back(v);
                    }
                    std::ofstream(records,std::ios::binary|std::ios::trunc)<<mods::json::dump(list);
                }
                auto done=[slot](bool ok,const std::string&why){set_status(ok?"Test state "+std::to_string(slot)+" saved":"Test state not saved: "+why);};
                if(full)ss::request_save_full_file(state,done);else ss::request_save_portable_file(state,done);
            });
            return true;
        }
        if(!fs::exists(state,ec))return why="test slot "+std::to_string(slot)+" is empty",false;
        uint64_t request=0;
        {
            std::lock_guard lock(g_status_mu);
            if(g_test_load_serial==UINT64_MAX)return why="state request IDs exhausted",false;
            request=++g_test_load_serial;
            g_test_load_result=Value();g_test_load_result["request"]=std::to_string(request);
            g_test_load_result["slot"]=slot;g_test_load_result["pending"]=true;
            g_test_load_result["kind"]=full?"full":"portable";
        }
        when_free([state,records,own,slot,request,full](Cpu*){
            set_status("Loading test state "+std::to_string(slot));
                if(!full){
                    std::ifstream file(records,std::ios::binary);std::stringstream text;text<<file.rdbuf();
                    try{
                        const auto list=mods::json::parse(text.str());
                        story_mail::Book book=story_store::book();
                        for(const auto&r:own)book.erase(r.kind,r.key);
                        for(const auto&v:list.array){
                            const Record r{uint8_t(v.get("kind").number),uint16_t(v.get("key").number)};
                            if(std::find(own.begin(),own.end(),r)!=own.end())book.set(r.kind,r.key,uint8_t(v.get("value").number));
                        }
                    }catch(const std::exception&){}
                }
            auto done=[slot,request](bool ok,const std::string&why){
                {
                    std::lock_guard lock(g_status_mu);
                    if(request!=g_test_load_serial)return;
                    g_test_load_result["pending"]=false;g_test_load_result["ok"]=ok;g_test_load_result["reason"]=why;
                }
                set_status(ok?"Test state "+std::to_string(slot)+" loaded":"The world could not be restored: "+why);
            };
            if(full)ss::request_load_full_file(state,done);else ss::request_load_portable_file(state,done);
            g_retry=450;
        });
        return true;
    }

    Value load_state_result() override {
        std::lock_guard lock(g_status_mu);
        return g_test_load_result;
    }

    // ---- building new content ----
    bool ground(const WorldPoint& above, float& height, std::string& why) override {
        bool found = false;
        if (!on_game([&](Cpu* c) { found = ground_below(c, above.x, above.y, above.z, height); }, why)) return false;
        return found || (why = "no ground below (outside the loaded rooms?)", false);
    }
    bool grounds(const std::vector<WorldPoint>& above, std::vector<float>& heights, std::vector<bool>& found, std::string& why) override {
        heights.assign(above.size(), 0);
        found.assign(above.size(), false);
        return on_game([&](Cpu* c) { grounds_below(c, above, heights, found); }, why, 3000);
    }
    // the room's own collision height range, from the player's stage files (cached by the placement index)
    bool room_height(const std::string& stage, int room, float& low, float& high, std::string& why) override {
        return mod_actor::room_height_range(stage, room, low, high, why);
    }
    Value route_state(const std::string& mod, const std::string& id) override {
        Value v;
        std::string why;
        story_actors::ResidentRoute route;
        bool known = false;
        if (!on_game([&](Cpu*) { known = story_actors::resident_route(mod, id, route); }, why) || !known || !route.declared) return v;
        v["declared"] = true;
        v["live"] = route.live;
        v["status"] = route.live ? route.status : std::string("not in the game (another room, or it appears after a reload)");
        return v;
    }
    bool apply_paths(const std::string& mod, const std::vector<story_room_path::Path>& paths, std::string& why) override {
        if (!story_room_paths::memory()) return why = "the game has no memory for mod paths in this session", false;
        post([mod, paths](Cpu*) {
            std::string w;
            if (!story_room_paths::declare(mod, paths, w)) set_status("Paths not updated in the game: " + w);
        });
        return true;
    }
    Value path_state() override {
        Value v;
        v.type = Value::Array;
        for (const auto& i : story_room_paths::list()) {
            Value e;
            e["mod"] = i.mod;
            e["id"] = i.id;
            e["stage"] = i.stage;
            e["room"] = double(i.room);
            e["number"] = double(i.number);
            e["points"] = double(i.points);
            e["closed"] = i.closed;
            e["valid"] = i.valid;
            v.array.push_back(e);
        }
        return v;
    }
    bool ray(const WorldPoint& from, const WorldPoint& direction, float range, WorldPoint& hit, std::string& why) override {
        bool found = false;
        if (!on_game([&](Cpu* c) { found = ray_hit(c, from, direction, range, hit); }, why, 3000)) return false;
        return found || (why = "the ray meets no ground in the loaded rooms", false);
    }
    Place camera() override {
        const FlyView v = fly_view();
        Place p;
        if (!v.on) return p;
        p.valid = true;
        p.stage = v.stage;
        p.position = {v.eye[0], v.eye[1], v.eye[2]};
        p.room = v.stage == "sea" ? sea_room(v.eye[0], v.eye[2]) : v.room;
        if (p.room < 0) p.room = 0;
        p.angle = int(std::lround(std::atan2(double(v.target[0]) - v.eye[0], double(v.target[2]) - v.eye[2]) * 32768 / kPi)) & 0xFFFF;
        return p;
    }
    bool focus(const WorldPoint& target, std::string& why) override {
        if (g_previewing) return why = "not while a scene preview plays (stop_scene first)", false;
        if (g_playing && !stop(why)) return false;  // in Play: Play stops and the editor's view comes back there
        {
            std::lock_guard<std::mutex> lk(g_focus_mu);
            g_focus_set = true;
            g_focus[0] = target.x, g_focus[1] = target.y, g_focus[2] = target.z;
            g_focus_back = 700, g_focus_turn = false;
        }
        if (!g_flying) {
            g_manual_off = false;
            g_fly_want = 1;
        }
        return true;
    }
    bool focus_view(const WorldPoint& target, float distance, float yaw_degrees, std::string& why) override {
        if (!focus(target, why)) return false;
        std::lock_guard<std::mutex> lk(g_focus_mu);
        g_focus_back = std::clamp(double(distance), 200.0, 100000.0);
        g_focus_turn = std::isfinite(yaw_degrees);
        if (g_focus_turn) g_focus_yaw = double(yaw_degrees) * 3.14159265358979323846 / 180;
        return true;
    }
    bool prepare_model(const std::string& mod, const std::string& dir, const Value& model, std::string& note, std::string& why) override {
        (void)why;
        // the model tool runs on a thread of its own; the game takes the result at its next pass
        if (model.get("kind").string() == "game_clips") {
            // a game character's clips: the renamed copy of its archive with them (game_clips.py), registered for the
            // game's file reads; a demo's model actor naming <archive>M plays them (an archive the game holds already
            // is read again when it next loads)
            std::thread([mod, dir, model] {
                std::string w;
                if (!guestmods::editor_prepare_game_clips(mod, dir, mods::packages::package_data_directory(mod), model, w))
                    return set_status("Model " + model.get("id").string() + " could not be prepared: " + w);
                set_status("Model " + model.get("id").string() + " is ready: a demo's model actor with archive " + model.get("archive").string() + "M plays its clips");
            }).detach();
            note = "The clips are being added to a copy of " + model.get("archive").string() + " (" + model.get("archive").string() + "M); a demo's model actor with that archive plays them.";
            return true;
        }
        if (model.get("kind").string() == "kit") {
            // a kit model: built from the player's game files (kit_model.py), registered like a game piece; a changed
            // model is a new archive (its identity follows its content), so the live actors take it
            // "being prepared" from now until the result is in the game (actor_model_cache::hold); its collision is
            // the build's too, so a world object changed to it is placed and checked when it is ready (as for a
            // static model's collision below)
            auto held = std::make_shared<Held>(mod, model.get("id").string());
            const std::pair<std::string, std::string> kit_key{mod, model.get("id").string()};
            {
                std::lock_guard guard(g_collision_mutex);
                g_collision_preparing.insert(kit_key);
            }
            struct KitDone {
                std::pair<std::string, std::string> key;
                ~KitDone() {
                    std::lock_guard guard(g_collision_mutex);
                    g_collision_preparing.erase(key);
                }
            };
            auto kit_done = std::make_shared<KitDone>(KitDone{kit_key});
            std::thread([mod, dir, model, held, kit_done] {
                std::shared_ptr<const story_game_pieces::BuiltSet> set;
                try {
                    set = guestmods::editor_build_kit_model(mod, dir, mods::packages::package_data_directory(mod), model);
                } catch (const std::exception& e) {
                    actor_model_cache::note_failure(mod, model.get("id").string(), e.what());
                    return set_status("Model " + model.get("id").string() + " could not be built: " + e.what());
                }
                post([mod, model, set, held, kit_done](Cpu*) {
                    std::string w;
                    if (!story_kit_models::register_for_mod(mod, model.get("id").string(), *set, true, w))
                        return set_status("Model " + model.get("id").string() + ": " + w + " (it is prepared when the game starts)");
                    actor_model_cache::clear_failure(mod, model.get("id").string());
                    set_status("Model " + model.get("id").string() + " is ready: built from your game files (" +
                               std::to_string(set->archive_bytes / 1024) + " KiB); actors can use it now");
                    reapply_mod(mod, model.get("id").string());
                });
            }).detach();
            note = "The model is being built from your game files; actors using it appear when it is ready.";
            return true;
        }
        const bool collision = model.get("collision").boolean;
        const std::pair<std::string, std::string> key{mod, model.get("id").string()};
        // replace_model (issue #287): the new file gets an archive of its own, so the actors drawing the model load it
        Value request = model;
        const bool replace = model.get("replace").boolean;
        if (replace) {
            static std::mutex generations_mutex;
            static std::map<std::pair<std::string, std::string>, unsigned> generations;
            std::lock_guard guard(generations_mutex);
            request["generation"] = double(++generations[key]);
        }
        if (collision) {
            std::lock_guard guard(g_collision_mutex);
            g_collision_preparing.insert(key);
        }
        auto held = std::make_shared<Held>(mod, key.second);
        std::thread([mod, dir, model = request, collision, key, replace, held] {
            struct Done {  // no longer "being prepared" once this ends (registered on the game thread, or failed)
                bool on;
                std::pair<std::string, std::string> key;
                ~Done() {
                    if (!on) return;
                    std::lock_guard guard(g_collision_mutex);
                    g_collision_preparing.erase(key);
                }
            };
            auto done = std::make_shared<Done>(collision, key);
            std::string archive, w;
            if (!guestmods::editor_prepare_model(mod, dir, mods::packages::package_data_directory(mod), model, archive, w)) {
                // remembered (actor_model_cache::failure_for): its actors say why, not "after a restart"
                actor_model_cache::note_failure(mod, model.get("id").string(), w);
                return set_status("Model " + model.get("id").string() + " could not be prepared, its actors are not in the game: " + w);
            }
            post([mod, model, archive, done, replace, held](Cpu*) {
                std::string w2;
                // a model the game started without (no placement used it then), or its collision
                const bool fresh = !story_actors::has_model(mod, model.get("id").string()) ||
                                   (model.get("collision").boolean && !mod_actor::has_collision(mod, model.get("id").string()));
                if (model.get("collision").boolean && !mod_actor::register_collision(mod, model.get("id").string(), actor_model_cache::collision_for(archive)))
                    return set_status("Model " + model.get("id").string() + ": prepared collision could not be registered");
                if (!story_actors::editor_register_model(mod, model.get("id").string(), archive, model.get("kind").string() == "skinned", w2))
                    return set_status("Model " + model.get("id").string() + ": " + w2 + " (it is prepared when the game starts)");
                set_status("Model " + model.get("id").string() + (replace ? " is replaced: its placements show the new version" : " is ready: actors can use it now"));
                // a replaced model: the actors drawing it (or standing on its collision) are declared again with it; a
                // fresh one (or its fresh collision): the placements changed to it meanwhile take it (issue #281: their
                // copy in the game still drew the model before, and the change waited for a restart)
                if (replace || fresh) reapply_mod(mod, model.get("id").string());
                else reapply_mod(mod);
            });
        }).detach();
        note = "The model is being prepared for the game; actors using it appear when it is ready.";
        return true;
    }
    bool model_ready(const std::string& mod, const std::string& model) override {
        if (actor_model_cache::preparing(mod, model)) return true;
        auto ready = std::make_shared<std::atomic<bool>>(true);  // unknown (the game did not answer): never prepared twice
        std::string w;
        on_game([ready, mod, model](Cpu*) { *ready = story_actors::has_model(mod, model); }, w);
        return *ready;
    }
    std::string model_failure(const std::string& mod, const std::string& model) override { return actor_model_cache::failure_for(mod, model); }
    Value package_state(const std::string& mod) override {
        const auto all = mods::packages::list();
        const auto by_id = [&](const std::string& id) -> const mods::packages::View* {
            for (const auto& v : all)
                if (v.id == id) return &v;
            return nullptr;
        };
        const auto* v = by_id(mod);
        Value out;
        if (!v) return out["found"] = false, out;
        out["found"] = true;
        out["kind"] = v->kind;
        out["status"] = v->status;
        out["reason"] = v->reason;
        out["enabled"] = v->enabled;
        out["active"] = v->active;
        out["compatible"] = v->compatible;
        out["native_confirmed"] = v->native_confirmed;
        out["dependencies"].type = Value::Array;
        for (const auto& dep : v->dependencies) {  // "id>=version"
            const auto at = dep.find(">=");
            Value d;
            d["id"] = dep.substr(0, at);
            d["version"] = at == std::string::npos ? std::string() : dep.substr(at + 2);
            const auto* w = by_id(d.get("id").string());
            d["installed"] = w != nullptr;
            if (w) d["installed_version"] = w->version, d["active"] = w->active;
            out["dependencies"].array.push_back(d);
        }
        return out;
    }

    int check_game_clips(const std::string& glb, const std::string& archive, const std::string& game_model, Value& info,
                         std::string& why) override {
        std::string result;
        const int r = guestmods::check_game_clips(glb, archive, game_model, result, why);
        if (r == 0) try { info = mods::json::parse(result); } catch (...) { info = Value(); }
        return r;
    }
    bool collision_preparing(const std::string& mod, const std::string& model) override {
        std::lock_guard guard(g_collision_mutex);
        return g_collision_preparing.contains({mod, model});
    }
    bool prepare_piece(const std::string& mod, const std::string& id, std::string& note, std::string& why) override {
        if (!story_game_pieces::catalogue().find(id)) return why = "no such building", false;
        {
            std::lock_guard guard(g_piece_mutex);
            auto& state = g_piece_states[{mod, id}];
            if (state == "preparing" || state == "ready") return true;
            state = "preparing";
        }
        const std::string cache = story_game_pieces::cache_directory(mods::packages::package_data_directory(mod));
        // the converter runs on a thread of its own; the game takes the result at its next pass
        std::thread([mod, id, cache] {
            auto finish = [mod, id](const std::string& state) {
                std::lock_guard guard(g_piece_mutex);
                g_piece_states[{mod, id}] = state;
            };
            std::shared_ptr<const story_game_pieces::BuiltSet> set;
            try {
                set = guestmods::editor_build_piece(id, cache);
            } catch (const std::exception& e) {
                finish(std::string("failed: ") + e.what());
                return set_status("Building " + id + ": " + e.what());
            }
            post([mod, id, set, finish](Cpu*) {
                std::string w;
                if (!story_game_pieces::register_for_mod(mod, *set, id, true, w)) {
                    finish("failed: " + w);
                    return set_status("Building " + id + ": " + w);
                }
                finish("ready");
                // a building placed while it was being made: its place is checked now (as the game does when
                // it creates it), and one that can't stand there is said here instead of just staying away
                const std::string refused = refused_pieces(mod, id);
                set_status(refused.empty() ? "Building " + id + " is ready"
                                           : "Building " + id + " is ready, but can't stand where it is placed: " + refused + ". Move it; selecting it shows what is in the way.");
                reapply_mod(mod);
            });
        }).detach();
        note = "preparing... the building is made from your game files and appears when it is ready";
        return true;
    }
    std::string piece_state(const std::string& mod, const std::string& id) override {
        {
            std::lock_guard guard(g_piece_mutex);
            auto found = g_piece_states.find({mod, id});
            if (found != g_piece_states.end()) return found->second;
        }
        return story_actors::has_model(mod, story_game_pieces::model_key(id)) ? "ready" : "";
    }
    bool world_object_query(const std::string& mod, const story_notebook::ManifestActor& actor, bool wireframe, Value& result, std::string& why) override {
        if (!mod_actor::world_object_query(mod, actor, wireframe, result, why)) return false;
        // what is in the way names the game's characters and objects as the catalogues do
        name_layout_conflicts(actor, result);
        return true;
    }
    bool world_object_query_with(const std::string& mod, const story_notebook::ManifestActor& actor, const story_world_collision::mesh::Mesh& collision,
                                 Value& result, std::string& why) override {
        if (!mod_actor::world_object_query(mod, actor, false, result, why, std::make_shared<const story_world_collision::mesh::Mesh>(collision))) return false;
        name_layout_conflicts(actor, result);
        return true;
    }
    bool preview_text(const std::string& text, bool close, std::string& why) override {
        if (close) {
            post([](Cpu*) { g_preview.close = true; });
            return true;
        }
        if (!g_flying) return why = "the preview shows in the editor's view (the fly camera)", false;
        if (!story_mail::can_say()) return why = "the game's message hooks are not installed (no story mod is loaded)", false;
        std::u16string u;
        if (!story_mail::append_utf16(text, true, u)) return why = "the text can't be shown (characters the game has no glyphs for?)", false;
        post([u](Cpu* c) {
            if (g_preview.phase) preview_end(c, true);  // a new text replaces the shown one
            g_preview = {};
            g_preview.text = u;
            story_mail::say(kCarrier, &g_preview.text);
            g_preview.phase = 1;
        });
        return true;
    }
    bool look(const WorldPoint& eye, const WorldPoint& target, std::string& why) override {
        if (g_previewing) return why = "not while a scene preview plays (stop_scene first)", false;
        // in Play (editor MCP gap 7): Play stops (as stop does) and the editor's view comes back looking there
        const bool was_playing = g_playing;
        if (g_playing && !stop(why)) return false;
        const double d[3] = {double(target.x) - eye.x, double(target.y) - eye.y, double(target.z) - eye.z};
        if (std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2]) < 1e-3) return why = "the eye and the target are one point", false;
        post([eye, d, was_playing](Cpu*) {
            ResumeView v;
            v.set = true;
            v.eye[0] = eye.x, v.eye[1] = eye.y, v.eye[2] = eye.z;
            v.yaw = std::atan2(d[0], d[2]);
            v.pitch = std::atan2(d[1], std::hypot(d[0], d[2]));
            v.speed = g_fly.active ? g_fly.speed : 1000;
            if (was_playing) {
                g_after_play = v;  // applied when the editor's view comes back (whatever view Play resumes)
            } else if (g_fly.active) {
                for (int i = 0; i < 3; i++) g_fly.eye[i] = v.eye[i];
                g_fly.yaw = v.yaw, g_fly.pitch = v.pitch;
            } else {
                g_resume = v;
                g_manual_off = false;
                g_fly_want = 1;
            }
        });
        return true;
    }
    bool preview_scene(const std::string& mod, const story_notebook::ManifestScene& scene, bool declared, bool restore, std::string& why) override {
        if (g_playing) return why = "Stop first: a scene preview starts from the editor's view", false;
        if (g_previewing) return why = "a scene preview plays already (skip_scene or stop_scene)", false;
        if (!g_flying) return why = "a scene preview starts from the editor's view (the fly camera)", false;
        bool turned = false;
        if (!g_test) {  // as Play does: in-game saves go to the test save from now on
            if (!test_save(why)) return false;
            turned = true;
        }
        g_previewing = true;
        post([mod, scene, declared, restore, turned](Cpu* c) {
            if (g_preview.phase) preview_end(c, true);
            g_scene = {};
            g_scene.phase = 1;
            g_scene.mod = mod, g_scene.scene = scene, g_scene.declared = declared, g_scene.restore = restore;
            g_scene.view = current_view();
            g_resume = g_scene.view;
            g_fly_want = 2;  // the fly camera stops; Link stays where he is
            publish_scene("starting", 0);
            g_free_jobs.push_back([turned](Cpu*) {
                auto request = [](bool) {
                    post([](Cpu*) {
                        if (!g_previewing || g_scene.phase != 1) return;
                        std::string w;
                        if (g_scene.stop) return scene_preview_end("Preview stopped");
                        if (!story_scenes::editor_preview(g_scene.mod, g_scene.scene, g_scene.declared, w)) return scene_preview_end("Preview: " + w);
                        g_scene.phase = 2;
                        g_scene.frames = 0;
                        set_status("Preview: scene " + g_scene.scene.id + " requested");
                    });
                };
                auto snapshot = [request](bool ok) {
                    (void)ok;
                    if (!g_scene.restore) return request(true);
                    post([request](Cpu*) {
                        if (uint8_t* block = story_store::memory_block()) g_scene.story.assign(block, block + story_store::kMemoryBytes);
                        std::error_code ec;
                        fs::create_directories(fs::path(preview_file()).parent_path(), ec);
                        ss::request_save_portable_file(preview_file(), [request](bool ok2, const std::string& why2) {
                            g_scene.snapshot = ok2;
                            // without the snapshot the world can't come back; and a scene that starts while the game
                            // still changes rooms (the last preview's restore loading, say) doesn't start: try again then
                            if (!ok2) return post([why2](Cpu*) { scene_preview_end("Preview not started: the world can't be saved to restore it afterwards (" + why2 + "); try again in a moment"); });
                            request(ok2);
                        });
                    });
                };
                if (turned) test_start(snapshot);
                else snapshot(true);
            });
        });
        return true;
    }
    bool scene_control(bool stop, std::string& why) override {
        if (!g_previewing) return why = "no scene preview plays", false;
        post([stop](Cpu*) {
            if (stop) g_scene.stop = true;
            else g_scene.skip = true;
        });
        return true;
    }
    Value scene_state() override {
        Value v;
        {
            std::lock_guard<std::mutex> lk(g_scene_mu);
            v = g_scene_state;
        }
        if (v.type == Value::Null) v["playing"] = false;
        // what else holds the picture: the game's own event (a stage event a gate or a door orders, the game's demos)
        // and a code mod's own shot (dCamera_c::Stop, or a mod actor's camera frame)
        std::string why;
        Value game;
        on_game([&](Cpu* c) {
            const uint32_t play = call(c, kPlayFn);
            if (!play) return;
            const bool running = ld8(play + 0x51D0 + 0xC2) != 0;  // dEvt_control_c::mMode (runCheck)
            game["event_running"] = running;
            if (running) {
                const uint32_t name = call(c, GC(0x02542E94), {play + 0x52C4});  // dEvent_manager_c::getCurrentEventName
                std::string text;
                for (uint32_t i = 0; name && i < 32; ++i) {
                    const char ch = char(ld8(name + i));
                    if (!ch) break;
                    text += ch;
                }
                if (!text.empty()) game["event"] = text;
            }
            std::string mod, actor, callname;
            uint32_t type = 0;
            bool lock = false;
            if (guestmods::code_camera(mod, callname)) {
                game["camera"]["held_by"] = "code";
                game["camera"]["mod"] = mod;
                game["camera"]["call"] = callname;
            } else if (mod_actor::camera_framed(mod, actor, type, lock)) {
                game["camera"]["held_by"] = "code";
                game["camera"]["mod"] = mod;
                game["camera"]["call"] = "wwhd_actor_camera_frame";
                game["camera"]["actor"] = actor;
                if (lock) game["camera"]["lock_on"] = true;
            }
        }, why);
        if (game.type == Value::Object) v["game"] = game;
        return v;
    }
    bool play(bool from_camera, bool restore, std::string& why) override { return request_play(from_camera, restore, why); }
    bool restart_and_return(std::string& why) override {
        if (!ss::in_gameplay()) return why = "no Quest Log is being played (nothing to return to)", false;
        const std::string path = (editor_dir() / "return.wwstate").string();
        const bool playing = g_playing.load(), test = g_test.load();
        std::error_code ec;
        fs::create_directories(editor_dir(), ec);
        set_status("Restart and return: saving where Link is...");
        ss::request_save_portable_file(path, [path, playing, test](bool ok, const std::string& w) {
            if (!ok) {
                set_status("Restart and return: not restarted, the place could not be saved (" + w + ")");
                return;
            }
            // the next start finds it (the environment is the new process's): return_tick() below
            set_env("WWHD_EDITOR_RETURN", path);
            set_env("WWHD_EDITOR_RETURN_MODE", playing ? "play" : test ? "test" : "edit");
            LOG("[editor] restart and return: %s saved, starting again", path.c_str());
            hostui::post([] {
                std::string e;
                if (!mods::code::relaunch(e)) set_status("Restart and return: the game could not start again (" + e + ")");
            });
        });
        return true;
    }
    bool stop(std::string& why) override;
    bool playing() override { return g_playing; }
    bool set_time(float hour, std::string& why) override {
        if (!ss::link_place().valid) return why = "no game in progress (Link is not in the world)", false;
        return on_game([hour](Cpu* c) {
            Cpu k = *c;
            k.f[1].ps0 = k.f[1].ps1 = double(hour) * 15.0;
            guest_call(&k, GC(0x0256076C), {});  // dKy_instant_timechg(hour * 15)
            LOG("[editor] set_time %.1f", double(hour));
        }, why, 3000);
    }
    bool answer_scene(unsigned option, std::string& why) override {
        (void)why;
        std::vector<test_input::Hold> seq;
        uint64_t at = 0;
        // the cursor one option on: the message window lays a choice's options side by side, so the D-pad right for 12
        // TV frames (6 of the game's), then let go long enough for the window to see neutral; then A
        for (unsigned k = 1; k < option; ++k) {
            seq.push_back({0x0400, 0, 0, at += 12});
            seq.push_back({0, 0, 0, at += 16});
        }
        seq.push_back({0x8000, 0, 0, at += 8});  // A
        test_input::queue().sequence(seq, render::frame_count());
        LOG("[editor] answer_scene %u", option);
        return true;
    }
    bool press(uint32_t buttons, float lx, float ly, unsigned frames, std::string& why) override {
        (void)why;
        test_input::queue().hold(buttons, lx, ly, render::frame_count(), frames);
        LOG("[editor] press %04X stick %.2f %.2f for %u frames", buttons, double(lx), double(ly), frames);
        return true;
    }
    bool touch(float x, float y, unsigned frames, std::string& why) override {
        (void)why;
        test_input::queue().touch(x, y, render::frame_count(), frames);
        LOG("[editor] touch %.3f %.3f for %u frames", double(x), double(y), frames);
        return true;
    }
    bool walk_to(const WorldPoint& to, float within, unsigned frames, std::string& why) override {
        if (!ss::link_place().valid) return why = "Link is not in the world", false;
        std::lock_guard l(g_walk_mu);
        g_walk = {};
        g_walk.active = true, g_walk.to = to, g_walk.within = within, g_walk.until = render::frame_count() + frames, g_walk.status = "walking";
        LOG("[editor] walk_to %.0f %.0f %.0f (within %.0f)", double(to.x), double(to.y), double(to.z), double(within));
        return true;
    }
    Value walk_state() override {
        std::lock_guard l(g_walk_mu);
        if (g_walk.status.empty()) return Value();
        Value w;
        w.type = Value::Object;
        w["to"].type = Value::Object;
        w["to"]["x"] = double(g_walk.to.x), w["to"]["y"] = double(g_walk.to.y), w["to"]["z"] = double(g_walk.to.z);
        w["within"] = double(g_walk.within);
        w["status"] = g_walk.status;
        if (!g_walk.why.empty()) w["why"] = g_walk.why;
        return w;
    }
    bool defeat_enemies(float radius, bool remove, unsigned& count, std::string& why) override {
        count = 0;
        const auto here = ss::link_place();
        if (!here.valid) return why = "no game in progress (Link is not in the world)", false;
        if (!remove && !strike::g_memory) return why = "the editor's colliders are not reserved (start with --editor)", false;
        auto found = std::make_shared<std::vector<strike::Target>>();
        const int room = here.room;
        const float lx = here.pos[0], lz = here.pos[2];
        if (!on_game([found, room, radius, lx, lz, remove](Cpu* c) {
                // g_fopAcTg_Queue (101F3328): {next +8, actor +0xC}; an actor's group +0x2DA (2 enemy), room +0x326, place +0x314
                uint32_t n = ld32(GD(0x101F3328));
                for (int k = 0; n && k < 4096; k++, n = ld32(n + 8)) {
                    if (n < 0x10000000 || n >= 0x50000000) break;
                    const uint32_t a = ld32(n + 0xC);
                    if (a < 0x10000000 || a >= 0x50000000 || ld8(a + 0x2DA) != 2 || int(int8_t(ld8(a + 0x326))) != room) continue;
                    const float dx = u32_as_f32(ld32(a + 0x314)) - lx, dz = u32_as_f32(ld32(a + 0x31C)) - lz;
                    if (radius > 0 && dx * dx + dz * dz > radius * radius) continue;
                    strike::Target t;
                    t.actor = a, t.pid = ld32(a + 4), t.profile = ld16(a + 0xE);
                    found->push_back(t);
                }
                if (remove) {  // the fallback: gone without their death (no drop, no death switch)
                    for (const auto& t : *found) call(c, GC(0x025D57E0), {t.actor});  // fopAcM_delete
                    LOG("[editor] defeat_enemies (remove): %zu deleted in room %d", found->size(), room);
                }
            }, why, 3000))
            return false;
        count = unsigned(found->size());
        if (remove || found->empty()) return true;
        std::lock_guard l(strike::g_mu);
        strike::g_state = {};
        if (found->size() > strike::kSlots) found->resize(strike::kSlots);
        strike::g_state.targets = *found, strike::g_state.active = true, strike::g_state.status = "striking";
        LOG("[editor] defeat_enemies: the light arrow's hit for %zu enemies in room %d", found->size(), room);
        return true;
    }
    Value defeat_state() override {
        std::lock_guard l(strike::g_mu);
        if (strike::g_state.status.empty()) return Value();
        Value v;
        v.type = Value::Object;
        unsigned hit = 0, gone = 0;
        for (const auto& t : strike::g_state.targets) hit += t.hit, gone += t.gone;
        v["status"] = strike::g_state.status;
        v["enemies"] = double(strike::g_state.targets.size());
        v["hit"] = double(hit);
        v["defeated"] = double(gone);
        if (!strike::g_state.why.empty()) v["why"] = strike::g_state.why;
        return v;
    }
    bool give_item(uint8_t item, std::string& why) override {
        if (!ss::link_place().valid) return why = "no game in progress (Link is not in the world)", false;
        return on_game([item](Cpu* c) { call(c, GC(0x0254DA38), {uint32_t(item)}); LOG("[editor] give_item %02X (execItemGet)", item); }, why, 3000);  // execItemGet(itemNo)
    }
    // any thread, cheap: the game thread's last copy of the story area (records_tick)
    bool read_records(const std::vector<Record>& records, std::vector<int>& values, std::string& why) override {
        std::lock_guard<std::mutex> lk(g_records_mu);
        if (g_records_copy.empty()) return why = "no story progress in this game yet (no story mod, or no save file loaded)", false;
        const story_mail::Book book(g_records_copy.data(), story_block::kAreaRecords);
        values.clear();
        for (const auto& r : records) values.push_back(book.has(r.kind, r.key) ? int(book.get(r.kind, r.key)) : -1);
        return true;
    }
    bool write_records(const std::string& mod, const std::vector<RecordValue>& values, std::string& why) override {
        if (!g_test) return why = "test mode only", false;
        if (!story_store::ready()) return why = "no story progress in this game (no story mod is loaded)", false;
        post([mod, values](Cpu*) {
            story_mail::Book book = story_store::book();
            unsigned n = 0;
            for (const auto& v : values) n += v.value < 0 ? book.erase(v.record.kind, v.record.key) : book.set(v.record.kind, v.record.key, uint8_t(v.value));
            set_status("Set " + std::to_string(n) + " flag(s) of " + mod + " (test mode)");
            records_tick(true);
        });
        return true;
    }
    bool advance_days(int days, std::string& why) override {
        if (!g_test) return why = "test mode only", false;
        post([days](Cpu*) {
            const uint32_t save = ld32(GD(0x101F84DC));  // the save base (d_com_inf_game)
            if (!save) return set_status("No save file loaded: the calendar stays");
            const uint16_t today = uint16_t(ld16(save + story_notebook::kSaveDay) + days);
            st16(save + story_notebook::kSaveDay, today);
            set_status("The game's calendar is at day " + std::to_string(today) + " (test mode)");
        });
        return true;
    }
    bool start_at_step(const std::string& mod, const std::vector<Record>& erase, const std::vector<RecordValue>& values,
                       const std::vector<std::pair<std::string, int>>& items, const Location& to, bool play, std::string& why) override {
        if (!story_store::ready()) return why = "no story progress in this game (no story mod is loaded)", false;
        if (g_playing) return why = "Stop first: a quest starts at a step from the editor's view", false;
        bool turned = false;
        if (!g_test) {  // as Play does: in-game saves go to the test save from now on
            if (!test_save(why)) return false;
            turned = true;
        }
        const bool warp = !to.id.empty();
        ss::Warp w;
        if (warp) {  // the start-at-step destinations stand at a position (an actor's front, a step's place)
            w.stage = to.stage;
            w.room = to.room;
            w.at_position = true;
            w.pos[0] = to.position.x, w.pos[1] = to.position.y, w.pos[2] = to.position.z;
            w.angle = to.angle;
        }
        const std::string label = to.label;
        // the records first, then the warp: one state request at a time (test mode's return state first)
        auto go = [mod, erase, values, items, warp, w, play, label]() {
            post([mod, erase, values, items, warp, w, play, label](Cpu*) {
                story_mail::Book book = story_store::book();
                for (const auto& r : erase) book.erase(r.kind, r.key);
                unsigned quest_step = 0;
                for (const auto& v : values) {
                    if (v.record.kind == story_mail::kRecordTracked) {  // never untrack another mod's quest
                        const uint16_t now = story_notebook::tracked_key(book);
                        if (now && now != v.record.key) continue;
                    }
                    if (v.record.kind == story_mail::kRecordQuest) quest_step = unsigned(v.value);
                    book.set(v.record.kind, v.record.key, uint8_t(v.value));
                }
                for (const auto& [id, n] : items) {
                    const int have = std::max(0, int(story_items::count(mod, id)));
                    if (have < n) story_items::give(mod, id, uint32_t(n - have), "the editor (start at a step)", false);
                    else if (have > n) story_items::take(mod, id, uint32_t(have - n));
                }
                records_tick(true);
                set_status("Quest of " + mod + " at step " + std::to_string(quest_step) + (warp ? ": warping to " + label : ""));
                if (warp) {
                    g_resume.set = false;  // the editor's view comes back at the destination
                    ss::request_warp(w, [play](bool ok, const std::string& why) {
                        if (!ok) set_status("Start at step: " + why);
                        else if (play) g_play_after = 1;
                    });
                } else if (play)
                    g_play_after = 1;
            });
        };
        when_free([turned, go](Cpu*) {
            if (turned) test_start([go](bool) { go(); });  // the story area and place from before the test, kept first
            else go();
        });
        return true;
    }
};

std::recursive_mutex g_mu;  // the session (recursive: a script runs on the game thread inside logic_service)
GameHost g_host;
Session g_session(&g_host);

// The mod's actors as the session has them, applied again (a model became ready, a restart-only change
// is not involved): what waited for the model is created now.
std::string refused_pieces(const std::string& mod, const std::string& piece) {
    std::vector<story_notebook::ManifestActor> actors;
    {
        std::lock_guard<std::recursive_mutex> lk(g_mu);
        const Value* m = g_session.manifest(mod);
        std::string ignored;
        if (!m || !story_notebook::parse_actors(*m, actors, ignored)) return "";
    }
    std::string refused;
    for (const auto& a : actors) {
        if (!a.game_piece() || a.piece != piece) continue;
        Value r;
        std::string w;
        if (!mod_actor::world_object_query(mod, a, false, r, w)) continue;
        name_layout_conflicts(a, r);
        if (r.get("clear").boolean || r.get("conflicts").array.empty()) continue;
        refused += (refused.empty() ? "" : "; ") + a.id + " (in the way: " + r.get("conflicts").array.front().get("message").string() + ")";
    }
    return refused;
}
void reapply_mod(const std::string& mod, const std::string& model) {
    std::vector<story_notebook::ManifestActor> actors;
    {
        std::lock_guard<std::recursive_mutex> lk(g_mu);
        const Value* m = g_session.manifest(mod);
        std::string why;
        if (!m || !story_notebook::parse_actors(*m, actors, why)) return;
    }
    // a model built again (a kit model's new archive): the actors that draw it are declared again with it
    std::vector<std::string> changed;
    if (!model.empty())
        for (const auto& a : actors)
            if (a.model == model || a.distant.model == model) changed.push_back(a.id);
    std::string why;
    std::vector<std::string> pending;
    if (!story_actors::editor_update(mod, actors, changed, why, &pending)) set_status("Live update refused: " + why);
}

// ---------------------------------------------------------------- the handle drag
// The render thread leaves the latest poses here (never waiting); the game thread shows them at most once per
// logic step, when the session is free (a command that waits for the game holds it: the next step then).
// An actor that exists in the game moves in place (story_actors::editor_pose); the release's command then
// keeps that copy when it stands where the command puts it (the drag's end check, editor_update).
std::mutex g_drag_mu;
struct DragSlot {
    std::string mod;
    Value poses;            // the latest poses (or the ids to put back, without places)
    uint64_t seq = 0, shown = 0;
    std::string note;       // what can't move live
} g_drag;
constexpr int kDragSettle = 4;  // logic steps a re-created actor shows before the next pose (its first frames draw nothing)
void drag_tick(Cpu* c) {
    // An actor without a copy to move (not created yet) is created again at its new place, and a new
    // actor takes a few logic steps to load and draw: the next pose waits until those actors exist and
    // have shown for kDragSettle steps, or a drag would remove them before they ever show.
    static int settled = kDragSettle;
    static std::vector<std::string> shown_ids;
    static std::string shown_mod;
    if (story_actors::editor_pending()) return;
    for (const auto& id : shown_ids)
        if (!story_actors::actor_address(c, shown_mod, id)) return void(settled = 0);
    if (settled < kDragSettle) return void(++settled);
    std::string mod;
    Value poses;
    uint64_t seq;
    {
        std::lock_guard<std::mutex> lk(g_drag_mu);
        if (g_drag.seq == g_drag.shown) return;
        mod = g_drag.mod, poses = g_drag.poses, seq = g_drag.seq;
    }
    std::unique_lock<std::recursive_mutex> session(g_mu, std::try_to_lock);
    if (!session.owns_lock()) return;  // the next logic step
    std::vector<std::string> later, in_place;
    std::string why;
    const bool ok = g_session.drag_preview(mod, poses, later, why, &in_place);
    session.unlock();
    std::string note;
    if (!ok) note = "Live move: " + why;
    else if (!later.empty()) {
        note = "Moves when you let go, shows after a restart:";
        for (const auto& id : later) note += " " + id;
    }
    // actors moved in place show at once; only those created again need their settle time
    shown_mod = mod, shown_ids.clear();
    if (ok)
        for (const auto& pose : poses.array) {
            const std::string id = pose.get("id").string();
            if (std::find(later.begin(), later.end(), id) == later.end() && std::find(in_place.begin(), in_place.end(), id) == in_place.end()) shown_ids.push_back(id);
        }
    settled = shown_ids.empty() ? kDragSettle : 0;
    std::lock_guard<std::mutex> lk(g_drag_mu);
    g_drag.shown = seq;
    g_drag.note = note;
}

// ---------------------------------------------------------------- scene preview (game thread)
// A queued load is not a completed restore. Keep both the status line and log
// honest on parse errors, gate refusals and failed arrival as well as success.
void restore_world(const std::string&path,const std::string&success,const std::vector<uint8_t>&story){
    // Portable states deliberately exclude mod records. Restore these before
    // the stage changes, so actors/triggers see the pre-preview progress.
    if(uint8_t*block=story_store::memory_block();block&&story.size()==story_store::kMemoryBytes)
        std::memcpy(block,story.data(),story.size());
    set_status("Restoring the world...");
    ss::request_load_portable_file(path,[success](bool ok,const std::string&why){
        set_status(ok?success:"The world could not be restored: "+why);
    });
}
void scene_preview_end(const std::string& status) {
    const bool restore = g_scene.restore && g_scene.snapshot;
    g_resume = g_scene.view;
    g_scene.phase = 4;
    g_previewing = false;
    g_manual_off = false;
    g_retry = 450;
    if (!launch_mode()) g_fly_want = 1;  // the launch mode's editor view comes back by itself once Link is free
    publish_scene("", 0);
    if(restore)restore_world(preview_file(),status+": the world was restored",g_scene.story);
    else set_status(status);
}
void scene_preview_tick() {
    if (!g_previewing || g_scene.phase < 2 || g_scene.phase > 3) return;
    bool waiting = false, playing = false, native = false;
    size_t step = 0;
    const std::string id = g_scene.declared ? g_scene.scene.id : std::string("editor-preview");
    story_scenes::editor_state(g_scene.mod, id, waiting, playing, native, step);
    if (g_scene.stop) {
        story_scenes::abort();  // ends the scene without its end actions, or drops the request
        if (!story_scenes::active()) return scene_preview_end("Preview stopped");
        return;
    }
    if (g_scene.skip && playing) {
        g_scene.skip = false;
        story_scenes::editor_skip();
    }
    if (g_scene.phase == 2) {
        if (playing) {
            g_scene.phase = 3;
            g_scene.native = native;
            set_status(std::string("Preview: scene ") + g_scene.scene.id + (native ? " plays (its native version)" : " plays"));
        } else if (!waiting || ++g_scene.frames > 30 * 20)
            return scene_preview_end(waiting ? "Preview: the scene did not start within 20 seconds" : "Preview: the game did not start the scene");
        else
            return publish_scene("starting", 0);
    }
    if (playing) return publish_scene("playing", step + 1);
    if (!story_scenes::active()) scene_preview_end("Preview ended");
}

// ---------------------------------------------------------------- Play / Stop
bool request_play(bool from_camera, bool restore, std::string& why) {
    if (g_playing) return why = "already playing (Stop first)", false;
    if (!g_flying) return why = "Play starts from the editor's view (the fly camera)", false;
    g_playing = true;
    bool turned_test = false;
    if (!g_test) {
        std::string w;
        turned_test = test_save(w);
        if (!turned_test) set_status("Play without test mode: " + w);
    }
    post([from_camera, restore, turned_test](Cpu* c) {
        if (g_preview.phase) preview_end(c, true);
        g_play.restore = restore;
        g_play.view = current_view();
        g_play.snapshot = false;
        g_fly_want = from_camera ? 3 : 2;
        // once Link is free: test mode's start, and the world as it is now (for Stop) after it: one state
        // request at a time
        g_free_jobs.push_back([restore, turned_test](Cpu*) {
            auto snapshot = [restore](bool) {
                if (!restore) return;
                post([](Cpu*) {
                    if (uint8_t* block = story_store::memory_block()) g_play.story.assign(block, block + story_store::kMemoryBytes);
                    else g_play.story.clear();
                    std::error_code ec;
                    fs::create_directories(fs::path(play_state_file()).parent_path(), ec);
                    ss::request_save_portable_file(play_state_file(), [](bool ok, const std::string& why) {
                        g_play.snapshot = ok;
                        if (!ok) set_status("Play: the world can't be restored at Stop (" + why + ")");
                    });
                });
            };
            if (turned_test) test_start(snapshot);
            else snapshot(true);
        });
        set_status(from_camera ? "Playing from the camera's place (Tab or Stop: back to the editor)" : "Playing from Link's place (Tab or Stop: back to the editor)");
    });
    return true;
}
bool GameHost::stop(std::string& why) {
    if (!g_playing) return why = "not playing", false;
    post([](Cpu*) {
        g_resume = g_play.view;
        if (g_play.restore && g_play.snapshot) {
            restore_world(play_state_file(),"Stopped: the world was restored to before Play",g_play.story);
        } else
            set_status("Stopped");
        g_playing = false;
        g_manual_off = false;
        if (!launch_mode()) {  // the launch mode's editor view comes back by itself once Link is in the world
            g_retry = 450;
            g_fly_want = 1;
        }
    });
    return true;
}

// ---------------------------------------------------------------- test script (WWHD_EDITOR_SCRIPT)
// "frame:{json request};frame:{...}" or "@file" with one "frame {json}" per line: each request runs at
// that TV frame; the results go to the log ([editor] script ...).
struct Scripted {
    uint64_t frame;
    std::string request;
};
std::vector<Scripted> parse_script() {
    std::vector<Scripted> out;
    const char* e = std::getenv("WWHD_EDITOR_SCRIPT");
    if (!e || !*e) return out;
    std::string text = e;
    if (text[0] == '@') {
        std::ifstream f(text.substr(1));
        std::stringstream s;
        s << f.rdbuf();
        text = s.str();
        for (char& ch : text)
            if (ch == '\n') ch = ';';
    }
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find(';', at);
        if (end == std::string::npos) end = text.size();
        const std::string item = text.substr(at, end - at);
        at = end + 1;
        const size_t split = item.find_first_of(": ");
        if (split == std::string::npos) continue;
        out.push_back({std::strtoull(item.c_str(), nullptr, 10), item.substr(split + 1)});
    }
    return out;
}
void run_script() {
    static const std::vector<Scripted> script = parse_script();
    static size_t next = 0;
    if (next >= script.size()) return;
    const uint64_t frame = render::frame_count();
    while (next < script.size() && script[next].frame <= frame) {
        const std::string out = run_json(script[next].request);
        LOG("[editor] script %s -> %s", script[next].request.c_str(), out.substr(0, 2000).c_str());
        next++;
    }
}
}  // namespace

bool launch_mode() {
    int v = g_enabled.load();
    if (v < 0) {
        v = env_on() ? 1 : 0;
        g_enabled = v;
    }
    return v == 1;
}
void set_launch_mode(bool on) {
    if (on) g_enabled = 1;
}

// ---- the Mark shortcut (overlay::activate_shortcut) and its GamePad touch: what the game shows now, then a note box
namespace {
std::string utf8_of(const std::u16string& t) {
    std::string out;
    for (size_t i = 0; i < t.size(); i++) {
        uint32_t c = t[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < t.size() && t[i + 1] >= 0xDC00 && t[i + 1] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (t[++i] - 0xDC00);
        if (c < 0x80) out += char(c);
        else if (c < 0x800) out += char(0xC0 | c >> 6), out += char(0x80 | (c & 63));
        else if (c < 0x10000) out += char(0xE0 | c >> 12), out += char(0x80 | ((c >> 6) & 63)), out += char(0x80 | (c & 63));
        else out += char(0xF0 | c >> 18), out += char(0x80 | ((c >> 12) & 63)), out += char(0x80 | ((c >> 6) & 63)), out += char(0x80 | (c & 63));
    }
    return out;
}
}  // namespace

bool start_mark() {
    if (!launch_mode()) return false;
    if (!g_test) {
        ss::notice("Mark: turn on test mode (or Play) to mark a spot");
        LOG("[editor] mark: not in test mode");
        return false;
    }
    if (g_marking.exchange(true)) return false;
    LOG("[editor] mark: taking the view");
    std::thread([] {
        Value snap = mark_snapshot_now();
        std::string png, why;
        if (!mark_picture(png, why)) png.clear(), snap["picture_missing"] = why;
        {
            std::lock_guard<std::mutex> lk(g_mark_mu);
            g_mark.set = true, g_mark.snap = snap, g_mark.png = png, g_mark.at = std::chrono::steady_clock::now();
        }
        text_entry::Request rq;
        rq.hint = u"Mark: what should change here?";
        rq.max_len = 200;
        const bool shown = text_entry::start(rq, [](bool ok, std::u16string text) {
            const std::string note = marks::clean_note(utf8_of(text));
            if (!ok || note.empty()) {
                std::lock_guard<std::mutex> lk(g_mark_mu);
                g_mark = {};
                g_marking = false;
                LOG("[editor] mark: cancelled");
                return;
            }
            Value p;
            p["note"] = note;
            p["pending"] = true;
            run_async("add_mark", p, [](const Value& r) {
                g_marking = false;
                if (r.get("ok").boolean) {
                    const Value& m = r.get("result").get("mark");
                    ss::notice("Mark " + std::to_string(int(m.get("id").number)) + " saved");
                    LOG("[editor] mark %d saved (%s)", int(m.get("id").number), m.get("note").string().c_str());
                } else {
                    ss::notice("Mark not saved: " + r.get("error").string());
                    LOG("[editor] mark not saved: %s", r.get("error").string().c_str());
                }
            }, "Mark");
        });
        if (!shown) {
            g_marking = false;
            LOG("[editor] mark: the note box cannot show");
        }
    }).detach();
    return true;
}

void mark_touch(bool down, float x, float y) {
    // a finger held still for a second in the GamePad picture's top right corner (the last 10% of its width, 15% of
    // its height): the Mark shortcut, for a player without a keyboard
    static bool holding = false, fired = false;
    static float x0 = 0, y0 = 0;
    static std::chrono::steady_clock::time_point since;
    if (!launch_mode() || !g_test || !down || x < 0.9f || y > 0.15f) {
        holding = fired = false;
        return;
    }
    if (!holding || std::fabs(x - x0) > 0.02f || std::fabs(y - y0) > 0.02f) {
        holding = true, fired = false, x0 = x, y0 = y, since = std::chrono::steady_clock::now();
        return;
    }
    if (!fired && std::chrono::steady_clock::now() - since >= std::chrono::seconds(1)) {
        fired = true;  // once per touch
        start_mark();
    }
}

void reserve_guest_memory() { reserve_strike_memory(); }
void register_package(const std::string& mod, const std::string& name, const std::string& dir, const Value& manifest) {
    bool content = false;  // world content, quests, letters, charts or items
    for (const char* k : {"actors", "models", "scenes", "quests", "letters", "charts", "items", "paths", "stages"}) content = content || manifest.get(k).type != Value::Null;
    // a code-only package (a guest or native mod, e.g. a test bot) too: open_mod + check_package (editor gap 6)
    if (!content && !code_only_manifest(manifest)) return;
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    g_session.add_package(mod, name, dir, manifest);
    LOG("[editor] package %s registered (%zu actors)", mod.c_str(), manifest.get("actors").array.size());
    // a model the start-up couldn't prepare: said in the status bar (its actors wait, the editor can prepare it again)
    for (const auto& note : guestmods::world_model_notes(mod)) set_status(mod + ": " + note);
}

Value run(const std::string& command, const Value& params) {
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    return g_session.run(command, params);
}
Value query(const std::string& command, const Value& params) {
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    return g_session.run(command, params, false);
}
std::string run_json(const std::string& request) {
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    return g_session.run_json(request);
}
void with_session(const std::function<void(Session&)>& f) {
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    f(g_session);
}
bool try_with_session(const std::function<void(Session&)>& f) {
    std::unique_lock<std::recursive_mutex> lk(g_mu, std::try_to_lock);
    if (!lk.owns_lock()) return false;
    f(g_session);
    return true;
}
// one worker runs the UI's commands in order: a command that waits for the game never holds up a frame
namespace {
struct Queued {
    std::string command;
    Value params;
    std::function<void(const Value&)> done;
    std::string source;
};
std::mutex g_queue_mu;
std::condition_variable g_queue_cv;
std::deque<Queued> g_queue;
std::atomic<int> g_queued{0};
}  // namespace
void run_async(const std::string& command, const Value& params, std::function<void(const Value&)> done, const std::string& source) {
    static std::once_flag started;
    std::call_once(started, [] {
        std::thread([] {
            for (;;) {
                Queued q;
                {
                    std::unique_lock<std::mutex> lk(g_queue_mu);
                    g_queue_cv.wait(lk, [] { return !g_queue.empty(); });
                    q = std::move(g_queue.front());
                    g_queue.pop_front();
                }
                // a command asked before the game is in memory (an MCP client during boot) waits for it: the commands
                // read the game's memory (Link's place, the stage)
                while (!mem::game_loaded()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
                Value r;
                {
                    std::lock_guard<std::recursive_mutex> lk(g_mu);
                    r = g_session.run(q.command, q.params, true, q.source);
                }
                if (q.done) q.done(r);
                --g_queued;
            }
        }).detach();
    });
    ++g_queued;
    std::lock_guard<std::mutex> lk(g_queue_mu);
    g_queue.push_back({command, params, std::move(done), source});
    g_queue_cv.notify_one();
}
bool commands_pending() { return g_queued.load() > 0; }
void drag_actors(const std::string& mod, const Value& poses) {
    std::lock_guard<std::mutex> lk(g_drag_mu);
    if (g_drag.mod == mod && g_drag.poses == poses) return;  // held still: nothing new to show
    g_drag.mod = mod;
    g_drag.poses = poses;
    ++g_drag.seq;
}
void end_drag(const std::string& mod, const std::vector<std::string>& ids, bool put_back) {
    std::lock_guard<std::mutex> lk(g_drag_mu);
    g_drag.note.clear();
    if (!put_back || ids.empty()) {
        g_drag.shown = g_drag.seq;  // nothing more to show: the released command applies the change
        g_drag.poses = Value();
        return;
    }
    Value back;
    back.type = Value::Array;
    for (const auto& id : ids) {
        Value pose;
        pose["id"] = id;
        back.array.push_back(pose);
    }
    g_drag.mod = mod;
    g_drag.poses = back;
    ++g_drag.seq;
}
std::string drag_note() {
    std::lock_guard<std::mutex> lk(g_drag_mu);
    return g_drag.note;
}
void note(const std::string& command, const Value& params, const Value& result, const std::string& source) {
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    g_session.note(command, params, result, source);
}
std::string status() {
    std::lock_guard<std::mutex> lk(g_status_mu);
    return g_status;
}

namespace {
void records_tick(bool now) {
    static int pass = 0;
    if (++pass % 8 && !now) return;  // about four times a second
    const uint8_t* area = story_store::ready() ? story_store::area() : nullptr;
    std::vector<uint8_t> copy;
    if (area) copy.assign(area, area + story_block::kAreaSize);
    std::lock_guard<std::mutex> lk(g_records_mu);
    g_records_copy = std::move(copy);
}
}  // namespace

namespace {
// the game thread, twice a second: the villagers in the actor list (see g_villagers)
void villagers_tick() {
    static unsigned n = 0;
    if (n++ % 15) return;
    const ss::LinkPlace at = ss::link_place();
    std::vector<story_notebook::LiveVillager> seen;
    if (at.valid) seen = story_notebook::scan_villagers(at.stage);
    std::lock_guard<std::mutex> lk(g_villagers_mu);
    g_villagers = std::move(seen);
}
}  // namespace

namespace {
// Restart and return (Host::restart_and_return): after the start, once the player picked the Quest Log and the
// editor's view is up, the saved place is loaded, then Play or test mode as before. Game thread.
void return_tick() {
    static std::string path = [] {
        const char* e = std::getenv("WWHD_EDITOR_RETURN");
        return std::string(e ? e : "");
    }();
    static const std::string mode = [] {
        const char* e = std::getenv("WWHD_EDITOR_RETURN_MODE");
        return std::string(e ? e : "edit");
    }();
    static bool told = false;
    if (path.empty()) return;
    if (!told) {
        told = true;
        set_status("Restart and return: choose your Quest Log; the game puts Link back where he was");
        // a later restart of this process starts as usual
        set_env("WWHD_EDITOR_RETURN", "");
    }
    if (!ss::in_gameplay() || !g_flying || !g_free_jobs.empty()) return;
    const std::string file = path;
    path.clear();
    LOG("[editor] restart and return: loading %s (%s)", file.c_str(), mode.c_str());
    ss::request_load_portable_file(file, [](bool ok, const std::string& why) {
        if (!ok) {
            set_status("Restart and return: the saved place could not be loaded (" + why + ")");
            return;
        }
        set_status("Restart and return: back where you were");
        if (mode == "play") g_play_after = 1;  // Play from Link once the editor's view is back
        else {
            std::string w;
            if (mode == "test" && !g_host.set_test_mode(true, w)) set_status("Restart and return: test mode: " + w);
            // the fly camera starts again at the game camera, behind Link at his place
            run_async("fly_camera", mods::json::parse(R"({"on": false})"), [](const Value&) {
                run_async("fly_camera", mods::json::parse(R"({"on": true})"), nullptr);
            });
        }
    });
}
}  // namespace

// watched model files (watch_model, issue #287): looked at twice a second on a thread of its own; a file that changed
// and settled replaces its model through the command queue, as a click on Replace from file would
void start_model_watch() {
    static std::once_flag started;
    std::call_once(started, [] {
        std::thread([] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                std::vector<Value> due;
                if (!try_with_session([&](Session& s) { due = s.watch_due(now); })) continue;
                for (const auto& d : due) {
                    LOG("[editor] watched file of model %s changed: %s", d.get("model").string().c_str(), d.get("file").string().c_str());
                    run_async("replace_model", d, [model = d.get("model").string()](const Value& r) {
                        set_status(r.get("ok").boolean ? r.get("result").get("note").string() : "Model " + model + " (watched file): " + r.get("error").string());
                    }, "watch");
                }
            }
        }).detach();
    });
}

// walk_to (MCP play-testing): Link walks to a point with the left stick, steered every logic step from his place and the
// camera's heading (j3dSys's view matrix, 104B45F8: its row 0 the camera's right, row 2 its back), as a player would
void walk_tick() {
    std::lock_guard l(g_walk_mu);
    if (!g_walk.active) return;
    const uint64_t now = render::frame_count();
    auto stop = [&](const char* status, const std::string& why) {
        g_walk.active = false, g_walk.status = status, g_walk.why = why;
        test_input::queue().stick(0, 0, now, 0);
        LOG("[editor] walk_to: %s%s%s", status, why.empty() ? "" : ": ", why.c_str());
    };
    if (!g_playing) return stop("stopped", "play stopped");
    const auto p = ss::link_place();
    if (!p.valid) return stop("stopped", "Link is not in the world");
    const double dx = double(g_walk.to.x) - p.pos[0], dz = double(g_walk.to.z) - p.pos[2], d = std::sqrt(dx * dx + dz * dz);
    if (d <= g_walk.within) return stop("arrived", "");
    if (now >= g_walk.until) return stop("stopped", "out of time " + std::to_string(int(d)) + " units away");
    if (d < g_walk.best - 5) g_walk.best = float(d), g_walk.since_best = 0;
    else if (++g_walk.since_best > 90) return stop("stopped", "no closer for 3 seconds, " + std::to_string(int(d)) + " units away (a wall, a gap or a ledge)");
    const uint32_t view = GD(0x104B45F8);
    const double rx = u32_as_f32(ld32(view)), rz = u32_as_f32(ld32(view + 8)), bx = u32_as_f32(ld32(view + 32)), bz = u32_as_f32(ld32(view + 40));
    const double rn = std::sqrt(rx * rx + rz * rz), fn = std::sqrt(bx * bx + bz * bz);
    if (!(rn > 1e-4 && fn > 1e-4)) return;
    // the stick: the way to go on the camera's right and forward (its back reversed), full tilt until close
    double sx = (dx * rx + dz * rz) / (rn * d), sy = -(dx * bx + dz * bz) / (fn * d);
    const double n = std::sqrt(sx * sx + sy * sy);
    if (n > 1e-6) sx /= n, sy /= n;
    const double tilt = d < 300 ? 0.6 : 1.0;
    test_input::queue().stick(float(sx * tilt), float(sy * tilt), now, 4);
}
void logic_service(Cpu* c) {
    if (!enabled()) return;
    start_model_watch();
    // the background check game (marks.h): serve the player's game's requests from its folder
    static const bool background = [] {
        const char* d = std::getenv("WWHD_MARK_CHECK_DIR");
        if (!d || !*d) return false;
        g_bg_dir = d;
        std::thread(bg_serve).detach();
        return true;
    }();
    (void)background;
    // a placement the game could not create says why (its archive did not load, the heap or the mod budget refused it)
    static const bool failures_said = (mod_actor::set_create_failure_sink([](const std::string& mod, const std::string& id, const std::string& why) {
        set_status("Actor " + id + " (" + mod + ") is not in the game: " + why);
    }), true);
    (void)failures_said;
    return_tick();
    t_game = c;
    records_tick();
    villagers_tick();
    // the jobs first: a command waiting on the game thread (a ground check) never waits for a script
    std::vector<std::function<void(Cpu*)>> jobs;
    {
        std::lock_guard<std::mutex> lk(g_jobs_mu);
        jobs.swap(g_jobs);
    }
    for (auto& job : jobs) job(c);
    run_free_jobs(c);
    story_tick();  // a story change at a calm moment
    // start at a step: Play from Link once the editor's view is back (after the warp), half a second calm
    if (g_play_after > 0) {
        if (g_playing) g_play_after = 0;
        else if (g_flying && g_free_jobs.empty()) {
            if (++g_play_after > 15) {
                g_play_after = 0;
                std::string why;
                if (!request_play(false, true, why)) set_status("Play: " + why);
            }
        } else
            g_play_after = 1;
    }
    run_script();
    walk_tick();
    strike::tick(c);
    scene_preview_tick();
    drag_tick(c);
    preview_tick(c);
    t_game = nullptr;
}

void camera_service(Cpu* c, bool logic_pass) {
    if (!enabled()) return;
    if (!logic_pass) return;  // an interpolation-only pass draws between logic steps: no state change
    t_game = c;
    // the launch mode's editor view: the fly camera whenever Link is in the world and free, unless playing
    // (or the fly camera was turned off by hand); it comes back after warps, loads and stage changes
    static int calm = 0;
    if (launch_mode() && logic_pass && !g_playing && !g_previewing && !g_manual_off && !g_fly.active && g_fly_want == 0 && g_free_jobs.empty()) {
        const uint32_t play = call(c, kPlayFn);
        const bool free = play && ld32(play + kPlayer) && !story_scenes::active() && ss::control_problem().empty();
        calm = free ? calm + 1 : 0;
        if (calm >= 20) {  // two thirds of a second under control: the world is there
            calm = 0;
            g_fly_want = 1;
            if (!g_resume.set) LOG("[editor] editor view: fly camera on");
        }
    } else
        calm = 0;
    fly_tick(c, 1.0 / 30);
    t_game = nullptr;
}

bool playing() { return g_playing; }
bool previewing() { return g_previewing; }
std::string preview_label() {
    std::lock_guard<std::mutex> lk(g_scene_mu);
    if (!g_scene_state.get("playing").boolean) return {};
    std::string s = "Scene " + g_scene_state.get("scene").string();
    if (g_scene_state.get("step").type == Value::Number) s += ": step " + std::to_string(int(g_scene_state.get("step").number));
    else s += ": " + g_scene_state.get("phase").string();
    if (g_scene_state.get("native").boolean) s += " (native)";
    return s;
}
bool editor_view() { return launch_mode() && !g_playing && !g_previewing && g_flying; }
void toggle_play() {
    std::string why;
    if (g_playing) {
        if (!g_host.stop(why)) set_status("Stop: " + why);
    } else if (!request_play(true, true, why))
        set_status("Play: " + why);
}
std::mutex g_view_mu;
CameraView g_camera;  // under g_view_mu
// the game camera as drawn last: the editor's overlays project with it, and (in every launch mode) a mod
// item's get icon (story_item_get_icon.h)
void camera_drawn(uint32_t cam) {
    if (!cam) return;
    CameraView v;
    v.valid = true;
    for (int i = 0; i < 3; i++) {
        v.eye[i] = float(ldf32(cam + 0xDC + 4 * i));
        v.center[i] = float(ldf32(cam + 0xE8 + 4 * i));
        v.up[i] = float(ldf32(cam + 0xF4 + 4 * i));
    }
    v.near_z = float(ldf32(cam + 0xCC));
    v.far_z = float(ldf32(cam + 0xD0));
    v.fovy = float(ldf32(cam + 0xD4));
    v.aspect = float(ldf32(cam + 0xD8));
    for (int i = 0; i < 16; i++) v.proj[i] = float(ldf32(cam + 0x1A4 + 4 * i));
    std::lock_guard<std::mutex> lk(g_view_mu);
    g_camera = v;
}
std::vector<std::string> items_after_restart(const std::string& mod) {
    static std::map<std::string, std::vector<std::string>> last;  // render thread
    try_with_session([&](Session& session) {
        const Value* started = session.started(mod);
        const Value* now = session.manifest(mod);
        last[mod] = started && now ? items_later(mod, *started, *now) : std::vector<std::string>{};
    });
    return last[mod];
}
CameraView camera_view() {
    std::lock_guard<std::mutex> lk(g_view_mu);
    return g_camera;
}
void add_look(float dx, float dy) {
    if (!g_flying.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lk(g_fly_mu);
    g_in.mdx += dx;
    g_in.mdy += dy;
}
void add_speed(float notches) {
    if (!g_flying.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lk(g_fly_mu);
    g_in.wheel += notches;
}

void filter_pad(input::PadState& s) {
    if (!g_flying.load(std::memory_order_relaxed)) return;
    if (overlay::wants_text()) s = input::PadState{};  // typing into the editor's fields moves nothing
    {
        std::lock_guard<std::mutex> lk(g_fly_mu);
        g_in.lx = s.lx, g_in.ly = s.ly, g_in.rx = s.rx, g_in.ry = s.ry;
        g_in.buttons = s.buttons;
    }
    s = input::PadState{};  // the game gets nothing while the camera flies
}
bool take_mouse(float dx, float dy) {
    if (!g_flying.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lk(g_fly_mu);
    g_in.mdx += dx;
    g_in.mdy += dy;
    return true;
}
bool take_wheel(float dy) {
    if (!g_flying.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lk(g_fly_mu);
    g_in.wheel += dy;
    return true;
}
FlyView fly_view() {
    std::lock_guard<std::mutex> lk(g_fly_mu);
    return g_view;
}

}  // namespace editor
