// SPDX-License-Identifier: MPL-2.0
// Live rooms: the game part (mod_stages_live.h has the plan and the steps; docs/mod-stages.md "Live rooms").
//
// A swap is the game's own room change done on one room: its status gets the delete flag (d_s_room dScnRoom_Execute
// deletes its room scene: its actors, its collision process and its Room archive go, dScnRoom_Delete), then
// dStage_roomControl_c::loadRoom with the stay room's list makes it again (createRoomScene: the Room archive is read
// again, from the stage cache's rebuilt file, and its layout and collision made from it). While the room is out the
// other rooms' actors, Link and the camera wait (fpcM_Execute held, game_hooks.cpp), so nothing stands on a missing
// floor and the camera keeps its place. Where Link stands in the room, the rebuilt room's floor under him is read from
// its archive first (story_world_placement's reader of the room's collision): he is set on it after the swap, or the
// swap waits until he is in another room when it has none near his feet.
//
// The file watch (test mode): every few logic passes the files the stage Link is in is built from (live_source: the
// manifest, the rooms' ground models and pictures) are looked at; once a change has settled (the same on two looks)
// the stage is built again in the background (rebuild with swap_rooms: the builder's room cache builds only the rooms
// whose inputs changed) and apply_pending queues the changed rooms here.
#include "mod_stages.h"
#include "mod_stages_live.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <thread>

#include "guest_addr.h"
#include "mod_json.h"
#include "packages.h"
#include "runtime.h"
#include "story_world_placement.h"
#include "../savestate.h"

namespace mod_stages::live {
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

// the game's memory (as mod_stages.cpp and walk_doors.cpp read it)
uint32_t game_info() { return GD(0x1046F0B0); }
uint32_t link_actor() { return ld32(game_info() + GI(0x5B34)); }  // play.mpPlayerPtr[0]
constexpr uint32_t kRoomStride = 0x22C;
uint32_t room_status(unsigned room) { return GD(0x1047E8E8) + room * kRoomStride; }  // dStage_roomStatus_c mFlags
int stay_no() { return int8_t(ld8(GD(0x1047E6C8))); }                                // dStage_roomControl_c::mStayNo
std::string start_stage() {
    char s[9] = {};
    for (int i = 0; i < 8; i++) s[i] = char(ld8(game_info() + 0x5134 + uint32_t(i)));
    return s;
}
bool guest_ptr(uint32_t a) { return a >= 0x10000000 && a < 0x50000000; }
// fopAc_ac_c: actor_type (the same in every actor), current.roomNo, old.pos, current.pos, speed.y; daPy_lk_c's fall
// height (cheats.cpp's)
constexpr uint32_t kActorType = 0xC4, kOldPos = 0x300, kPos = 0x314, kSpeedY = 0x340, kFallHeight = 0x6A48;
// dBgS::GroundCross with a dBgS_ObjGndChk of our own (as the editor's ground checks)
const uint32_t kGndCtor = GC(0x0237AABC), kGroundCross = GC(0x02008974);
constexpr uint32_t kBgs = 0x12A0;
uint32_t g_gnd = 0;
bool game_ground(Cpu* c, float x, float y, float z, float& h) {
    if (!guest_ptr(link_actor())) return false;
    if (!g_gnd) {
        g_gnd = mem::host_alloc(0x80, 16);
        std::memset(mem::ptr(g_gnd), 0, 0x80);
        Cpu k = *c;
        guest_call(&k, kGndCtor, {g_gnd});
    }
    stf32(g_gnd + 0x24, x);
    stf32(g_gnd + 0x28, y);
    stf32(g_gnd + 0x2C, z);
    st32(g_gnd + 8, 0xFFFFFFFFu);
    Cpu k = *c;
    guest_call(&k, kGroundCross, {game_info() + kBgs, g_gnd});
    const double r = k.f[1].ps0;
    if (!std::isfinite(r) || r < -1e8) return false;
    h = float(r);
    return true;
}

struct Request {
    std::string stage, why;
    unsigned room = 0;
    Clock::time_point since;
};
std::mutex g_mu;  // g_queue, g_line, g_last_*
std::deque<Request> g_queue;
std::atomic<bool> g_watch{false};
std::atomic<bool> g_building{false};
std::string g_line;  // the last swap's line (read_state)
double g_last_seconds = -1;
std::string g_last_plan;

// game thread only
std::optional<Swap> g_swap;
Request g_req;
bool g_hold = false;
unsigned g_hold_room = 0;
uint32_t g_max_id = 0;   // the highest process id seen running (base_process_class::mBsPcId; ids only grow)
uint32_t g_hold_id = 0;  // the swap holds the actors up to this id: every actor made before it began
float g_target = 0;  // Resnap: the rebuilt floor's height under Link
Vec g_link_at;       // where Link was held
std::vector<unsigned> g_phase_steps;  // the steps each phase took (the log's line)
double g_floor_ms = 0;                 // reading the rebuilt room's floor took
unsigned g_steps = 0;

void say(const std::string& line, double seconds = -1, const std::string& plan = {}) {
    LOG("[mod-stages] live rooms: %s", line.c_str());
    std::lock_guard lock(g_mu);
    g_line = line;
    if (seconds >= 0) g_last_seconds = seconds, g_last_plan = plan;
}

// the rebuilt room's floor triangles (its collision as the stage cache's archive has it now)
std::vector<Triangle> room_floor(const std::string& stage, unsigned room) {
    std::vector<Triangle> out;
    const auto index = story_world_placement::load_native_room(config::game_dir, stage, int(room));
    for (const auto& b : index.bounds) {
        if (b.kind != "collision" || !b.triangle || b.room != int(room)) continue;
        Triangle t;
        for (int i = 0; i < 3; i++) t[size_t(i)] = Vec{b.corners[size_t(i)].x, b.corners[size_t(i)].y, b.corners[size_t(i)].z};
        out.push_back(t);
    }
    return out;
}

void start(Cpu* c, const Request& r) {
    g_req = r;
    g_phase_steps.clear(), g_steps = 0;
    const uint32_t link = link_actor();
    const bool in_room = stay_no() == int(r.room) && guest_ptr(link);
    bool floor = false;
    if (in_room) {
        g_link_at = Vec{u32_as_f32(ld32(link + kPos)), u32_as_f32(ld32(link + kPos + 4)), u32_as_f32(ld32(link + kPos + 8))};
        const auto t0 = Clock::now();
        const auto tris = room_floor(r.stage, r.room);
        g_floor_ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        floor = floor_under(tris, g_link_at.x, g_link_at.y, g_link_at.z, kResnapUp, kResnapDown, g_target);
        if (tris.empty()) LOG("[mod-stages] live rooms: room %u's rebuilt collision couldn't be read: the swap waits until Link is in another room", r.room);
    }
    (void)c;
    g_swap.emplace(r.room, plan(in_room, floor));
    char line[256];
    std::snprintf(line, sizeof line, "%s room %u (%s): %s", r.stage.c_str(), r.room, r.why.c_str(), plan_words(g_swap->plan()));
    if (g_swap->plan() == Plan::Resnap)
        std::snprintf(line + std::strlen(line), sizeof line - std::strlen(line), " (from y %.0f to %.0f; its floor read in %.0f ms)", g_link_at.y, g_target, g_floor_ms);
    say(line);
}

void resnap() {
    const uint32_t link = link_actor();
    if (!guest_ptr(link)) return;
    for (uint32_t base : {kPos, kOldPos}) {
        stf32(link + base, g_link_at.x);
        stf32(link + base + 4, g_target);
        stf32(link + base + 8, g_link_at.z);
    }
    stf32(link + kSpeedY, 0);
    st32(link + kFallHeight, f32_as_u32(g_target));  // no fall damage
}

// ---- the file watch ----
std::string g_watch_stage;
std::vector<Stamp> g_stamps, g_seen;  // last built from; last looked at (a change counts once it holds for two looks)
unsigned g_pass = 0;
constexpr unsigned kWatchPasses = 2;  // a look every 2 logic passes (15 a second: a few file times)
LiveSource g_source;

std::vector<Stamp> stamps(const std::vector<std::string>& files) {
    std::vector<Stamp> out;
    for (const auto& f : files) {
        Stamp s;
        s.path = f;
        std::error_code ec;
        const auto size = fs::file_size(f, ec);
        if (!ec) {
            s.size = (long long)size;
            const auto t = fs::last_write_time(f, ec);
            if (!ec) s.time = (long long)t.time_since_epoch().count();
        }
        out.push_back(s);
    }
    return out;
}

void build_in_background(const LiveSource& src) {
    g_building = true;
    std::thread([src] {
        const auto t0 = Clock::now();
        try {
            std::ifstream f(fs::path(src.package_dir) / "manifest.json", std::ios::binary);
            const Value manifest = mods::json::parse(std::string(std::istreambuf_iterator<char>(f), {}));
            std::string data = mods::packages::package_data_directory(src.mod);
            if (data.empty() && !mods::packages::directory().empty()) data = (fs::path(mods::packages::directory()).parent_path() / "Data" / src.mod).string();
            const auto results = rebuild(src.mod, manifest, src.package_dir, data, config::game_dir, src.id, true);
            const double took = std::chrono::duration<double>(Clock::now() - t0).count();
            for (const auto& r : results) {
                if (!r.ok) {
                    say("the files of " + src.name + " changed; it couldn't be built: " + r.error);
                    continue;
                }
                std::string rooms;
                for (unsigned n : r.rooms_changed) rooms += (rooms.empty() ? "" : ", ") + std::to_string(n);
                char line[256];
                std::snprintf(line, sizeof line, "the files of %s changed: built again in %.1f s, rooms changed: %s%s", src.name.c_str(), took,
                              rooms.empty() ? "none" : rooms.c_str(), r.stage_changed ? " (and its Stage archive)" : "");
                say(line);
            }
        } catch (const std::exception& e) {
            say("the files of " + src.name + " changed; it couldn't be built: " + e.what());
        }
        g_building = false;
    }).detach();
}

void watch_tick(const std::string& here) {
    if (!g_watch || ++g_pass % kWatchPasses) return;
    if (here != g_watch_stage) {
        g_watch_stage = here;
        g_stamps.clear(), g_seen.clear();
        if (!live_source(here, g_source)) return;
        g_stamps = g_seen = stamps(g_source.inputs);
        LOG("[mod-stages] live rooms: watching the %zu files %s is built from", g_source.inputs.size(), here.c_str());
        return;
    }
    if (g_source.name != here || g_building) return;
    const auto now = stamps(g_source.inputs);
    const bool settled = now == g_seen;
    g_seen = now;
    if (!settled || !changed(g_stamps, now)) return;
    g_stamps = now;
    // the manifest may name other files now
    LiveSource fresh;
    if (live_source(here, fresh)) g_source = fresh;
    build_in_background(g_source);
}
}  // namespace

void set_watch(bool on) {
    if (g_watch.exchange(on) != on) LOG("[mod-stages] live rooms: the file watch is %s", on ? "on" : "off");
}
bool watching() { return g_watch; }

bool queue(const std::string& stage, unsigned room, const std::string& why) {
    if (room >= 64) return false;
    std::lock_guard lock(g_mu);
    for (const auto& r : g_queue)
        if (r.stage == stage && r.room == room) return true;
    g_queue.push_back(Request{stage, why, room, Clock::now()});
    return true;
}

bool reload(const std::string& stage, unsigned room, const Value* manifest, Value& answer, std::string& why) {
    LiveSource src;
    if (!live_source(stage, src)) return why = stage + " is not a built mod stage", false;
    const auto place = ss::link_place();
    if (!place.valid || place.stage != stage) return why = "Link is not in " + stage + " (a room is swapped in where he is)", false;
    Value disk;
    if (!manifest) {
        try {
            std::ifstream f(fs::path(src.package_dir) / "manifest.json", std::ios::binary);
            disk = mods::json::parse(std::string(std::istreambuf_iterator<char>(f), {}));
        } catch (const std::exception& e) {
            return why = std::string("the package's manifest can't be read: ") + e.what(), false;
        }
        manifest = &disk;
    }
    std::string data = mods::packages::package_data_directory(src.mod);
    if (data.empty() && !mods::packages::directory().empty()) data = (fs::path(mods::packages::directory()).parent_path() / "Data" / src.mod).string();
    if (data.empty()) return why = "the mod manager's folder is unknown", false;
    const auto t0 = Clock::now();
    // the changed rooms are queued by apply_pending (swap_rooms); the asked one is queued here when it didn't change
    const auto results = rebuild(src.mod, *manifest, src.package_dir, data, config::game_dir, src.id, true);
    const double took = std::chrono::duration<double>(Clock::now() - t0).count();
    if (results.empty() || !results[0].ok) return why = results.empty() ? "the stage wasn't built" : results[0].error, false;
    bool known = false;
    for (unsigned r : results[0].rooms_changed) known |= r == room;
    if (!known && !queue(stage, room, "reload_room")) return why = "room " + std::to_string(room) + " can't be swapped", false;
    answer["stage"] = stage;
    answer["room"] = double(room);
    answer["built_seconds"] = took;
    answer["stage_changed"] = results[0].stage_changed;
    Value& changed_rooms = answer["rooms_changed"];
    changed_rooms.type = Value::Array;
    for (unsigned r : results[0].rooms_changed) changed_rooms.array.push_back(Value(double(r)));
    if (!results[0].notes.empty()) {
        Value& notes = answer["notes"];
        notes.type = Value::Array;
        for (const auto& n : results[0].notes) notes.array.push_back(Value(n));
    }
    return true;
}

Value state() {
    Value v;
    v["watch"] = bool(g_watch);
    v["building"] = bool(g_building);
    std::lock_guard lock(g_mu);
    v["queued"] = double(g_queue.size());
    if (!g_line.empty()) v["last"] = g_line;
    if (g_last_seconds >= 0) v["last_swap_seconds"] = g_last_seconds, v["last_plan"] = g_last_plan;
    return v;
}

void tick(Cpu* c) {
    const std::string here = start_stage();
    watch_tick(here);
    if (!g_swap) {
        Request r;
        {
            std::lock_guard lock(g_mu);
            if (g_queue.empty()) return;
            r = g_queue.front();
            g_queue.pop_front();
        }
        if (r.stage != here) {
            say(r.stage + " room " + std::to_string(r.room) + ": Link is not in that stage any more; it loads rebuilt from his next way in");
            return;
        }
        start(c, r);
    }
    Inputs in;
    in.flags = ld8(room_status(g_swap->room()));
    in.stay = stay_no();
    for (unsigned i = 0; i < 64; i++)
        if (i != g_swap->room() && (ld8(room_status(i)) & (kReload | kDelete))) in.busy = true;
    const bool was_deleting = g_swap->phase() == Phase::Deleting;
    if (was_deleting && in.flags == 0) in.listed = room_listed(c, g_swap->room());
    if (g_swap->plan() == Plan::Resnap && g_swap->phase() == Phase::Settling) {
        float h = 0;
        in.floor_back = game_ground(c, g_link_at.x, g_target + 50, g_link_at.z, h) && std::fabs(h - g_target) < 10;
    }
    const Phase before = g_swap->phase();
    const Actions a = g_swap->step(in);
    if (g_swap->phase() != before) g_phase_steps.push_back(g_steps), g_steps = 0;
    ++g_steps;
    if (a.mark_delete) {
        st8(room_status(g_swap->room()), uint8_t(in.flags | kDelete));
        g_hold_room = g_swap->room();
        g_hold_id = g_max_id;
    }
    if (a.load_rooms) {
        bool listed = false;
        load_rooms_again(c, g_swap->room(), listed);
    }
    if (a.resnap) resnap();
    g_hold = a.hold;
    if (!a.log.empty()) say(here + " room " + std::to_string(g_swap->room()) + ": " + a.log);
    if (a.done || a.failed) {
        const double took = std::chrono::duration<double>(Clock::now() - g_req.since).count();
        if (a.done && a.log.empty()) {
            char line[256];
            std::string steps;  // logic steps waiting for the game, deleting, loading, settling
            for (unsigned n : g_phase_steps) steps += (steps.empty() ? "" : "/") + std::to_string(n);
            std::snprintf(line, sizeof line, "%s room %u swapped in, %.2f s after it was asked for (%s; steps %s)", here.c_str(), g_swap->room(), took,
                          plan_words(g_swap->plan()), steps.c_str());
            say(line, took, plan_words(g_swap->plan()));
        }
        g_swap.reset();
        g_hold = false;
    }
}

void note(uint32_t proc) {
    const uint32_t id = ld32(proc + 4);  // base_process_class::mBsPcId
    if (id > g_max_id && id < 0x7FFFFFFF) g_max_id = id;
}
bool holding() { return g_hold; }
bool holds(uint32_t proc, bool camera) {
    if (!g_hold) return false;
    if (camera) return true;
    const uint32_t link = link_actor();
    if (!guest_ptr(link)) return false;
    if (proc == link) return true;
    if (ld32(proc + kActorType) != ld32(link + kActorType)) return false;  // not an actor (a room scene, ...)
    // every actor made before the swap waits (the other rooms', the stage's own: its doors, which would see the room
    // without its enemies and open); the room's new ones (its collision among them) are made and run
    return ld32(proc + 4) <= g_hold_id;
}

}  // namespace mod_stages::live
