// SPDX-License-Identifier: MPL-2.0
// Live rooms (docs/mod-stages.md, "Live rooms"): in the editor's test mode a room of the mod stage Link is in is built
// again and swapped into the running game, without a restart or a warp, the way the game itself swaps rooms on a room
// change: the room's status gets the game's "delete" flag (its room scene, d_s_room dScnRoom_Execute, deletes itself
// with its actors, its collision and its archive), and dStage_roomControl_c::loadRoom makes it again from the
// (rebuilt) Room archive. The game part is mod_stages_live.cpp; this is the pure part: the plan for Link and the
// swap's steps, unit-tested in mod_stages_live_test.cpp.
//
// The rules:
//   - collision is never taken from under Link: when he stands in the room (the game's stay room), the rebuilt room's
//     floor under him is looked up first. With one within kResnapUp above or kResnapDown below his feet he is held
//     where he is while the room is swapped and then set on that floor ("re-snap"); without one the swap waits until
//     he is in another room ("delay"). The log says which.
//   - while the room is out (a few steps), every actor made before the swap (the other rooms', the stage's own as its
//     doors), Link and the camera wait (their execute is held, as the game's own room change holds the world behind its
//     fade): nothing falls through the missing floor, a door doesn't see the room without its enemies and open, the
//     camera stays where it is, and the other rooms' actors are kept (only the swapped room's own are made again,
//     from its rebuilt layout).
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace mod_stages::live {

// a room's status flags (dStage_roomStatus_c::mFlags, d_s_room.h RoomFlag)
constexpr uint8_t kActive = 1, kReload = 2, kDelete = 4, kHidden = 8;

// how far the rebuilt floor may be from Link's feet to set him on it (game units: 100 a metre)
constexpr float kResnapUp = 300, kResnapDown = 500;
// a floor triangle as the game sorts its collision (cBgW: ground when the normal's upward share is at least 0.5)
constexpr float kFloorFacing = 0.5f;
// steps (30 a second) a swap may take before it gives up holding the world
constexpr unsigned kMaxSteps = 150;
// steps the world still waits after the room is back (its collision is made one step after the room: d_s_room
// objectSetCheck creates its background process, which registers the collision at its own first step)
constexpr unsigned kSettleSteps = 3;

struct Vec {
    float x = 0, y = 0, z = 0;
};
using Triangle = std::array<Vec, 3>;

// The highest floor of `triangles` under (x, z) at most `up` above y and at least `down` below it: its height.
// False when there is none in that range.
inline bool floor_under(const std::vector<Triangle>& triangles, float x, float y, float z, float up, float down, float& height) {
    bool found = false;
    for (const auto& t : triangles) {
        const Vec e1{t[1].x - t[0].x, t[1].y - t[0].y, t[1].z - t[0].z}, e2{t[2].x - t[0].x, t[2].y - t[0].y, t[2].z - t[0].z};
        const Vec n{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
        const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (!(len > 0)) continue;
        // facing up either way round (the game's triangles wind one way; a model's may wind the other)
        if (std::fabs(n.y) / len < kFloorFacing) continue;
        // (x, z) inside the triangle's footprint (barycentric, edges included)
        const float d = e1.x * e2.z - e1.z * e2.x;
        if (d == 0) continue;
        const float px = x - t[0].x, pz = z - t[0].z;
        const float u = (px * e2.z - pz * e2.x) / d, v = (e1.x * pz - e1.z * px) / d;
        constexpr float kEdge = -1e-4f;
        if (u < kEdge || v < kEdge || u + v > 1 - kEdge) continue;
        const float h = t[0].y + u * e1.y + v * e2.y;
        if (h > y + up || h < y - down) continue;
        if (!found || h > height) height = h, found = true;
    }
    return found;
}

// what the swap does about Link
enum class Plan {
    Swap,    // he is in another room: the room is swapped at once
    Resnap,  // he stands in it, and the rebuilt room has a floor under him: he is held and set on it
    Delay,   // he stands in it, and the rebuilt room has no floor under him: the swap waits until he is elsewhere
};
inline Plan plan(bool link_in_room, bool floor_found) { return !link_in_room ? Plan::Swap : floor_found ? Plan::Resnap : Plan::Delay; }
inline const char* plan_words(Plan p) {
    return p == Plan::Swap ? "Link is in another room" : p == Plan::Resnap ? "Link is held and set on the new floor" : "the swap waits until Link is in another room";
}

// One room's swap, step by step (one step per game logic pass). The game part reads the inputs and does the actions.
struct Inputs {
    uint8_t flags = 0;    // the room's status flags
    int stay = -1;        // the room Link is in (dStage_roomControl_c::mStayNo)
    bool busy = false;    // some room is being made or deleted (another room's flags have kReload or kDelete)
    bool listed = true;   // the room is in the stay room's room list (loadRoom makes it again)
    bool floor_back = false;  // Resnap: the game's own ground check finds the new floor under Link
};
struct Actions {
    bool mark_delete = false;  // set kDelete on the room's status (its room scene deletes itself)
    bool load_rooms = false;   // dStage_roomControl_c::loadRoom with the stay room's list (makes the room again)
    bool resnap = false;       // set Link on the new floor
    bool hold = false;         // the world waits this step (all but the room's own actors)
    bool done = false, failed = false;
    std::string log;           // a line for the log, when something happened
};
enum class Phase { Waiting, Deleting, Loading, Settling, Done, Failed };

class Swap {
public:
    Swap() = default;
    Swap(unsigned room, Plan plan) : room_(room), plan_(plan) {}
    unsigned room() const { return room_; }
    Plan plan() const { return plan_; }
    Phase phase() const { return phase_; }
    // the plan again when Link has moved (Delay: he left the room, or a floor under him turned up)
    void replan(Plan p) {
        if (phase_ == Phase::Waiting) plan_ = p;
    }
    Actions step(const Inputs& in) {
        Actions a;
        ++steps_;
        switch (phase_) {
        case Phase::Waiting:
            if (plan_ == Plan::Delay) {
                if (in.stay == int(room_)) return a;  // still in it: wait (no hold)
                plan_ = Plan::Swap;
            }
            if (!(in.flags & kActive)) {
                a.done = true, phase_ = Phase::Done;
                a.log = "it isn't loaded now: the rebuilt room loads the next time Link comes near";
                return a;
            }
            if (in.busy || (in.flags & (kReload | kDelete))) return a;  // the game is making or deleting rooms: next step
            a.mark_delete = a.hold = true;
            phase_ = Phase::Deleting, steps_ = 0;
            return a;
        case Phase::Deleting:
            a.hold = true;
            if (in.flags != 0) return timeout(a);  // its room scene deletes itself (flags back to 0 at its end)
            if (!in.listed) {
                phase_ = Phase::Done, a.done = true, a.hold = false;
                a.log = "it is not in Link's room list any more: the rebuilt room loads the next time he comes near";
                return a;
            }
            a.load_rooms = true, phase_ = Phase::Loading;
            return a;
        case Phase::Loading:
            a.hold = true;
            if (!(in.flags & kActive)) {
                if (!(in.flags & kReload)) a.load_rooms = true;  // not being made yet (loadRoom waited for another room): ask again
                return timeout(a);
            }
            phase_ = Phase::Settling, settle_ = 0;
            return a;
        case Phase::Settling:
            a.hold = true;
            if (++settle_ < kSettleSteps || (plan_ == Plan::Resnap && !in.floor_back)) return timeout(a);
            a.resnap = plan_ == Plan::Resnap;
            a.hold = false, a.done = true, phase_ = Phase::Done;
            return a;
        case Phase::Done:
        case Phase::Failed:
            return a;
        }
        return a;
    }

private:
    Actions timeout(Actions a) {
        if (steps_ < kMaxSteps) return a;
        // the world goes on (a room that never came back: the log says so); Link is still set on the expected floor
        a.resnap = plan_ == Plan::Resnap && phase_ == Phase::Settling;
        a.hold = false, a.failed = true, phase_ = Phase::Failed;
        a.log = "the swap took more than " + std::to_string(kMaxSteps) + " steps: the world goes on";
        return a;
    }
    unsigned room_ = 0;
    Plan plan_ = Plan::Swap;
    Phase phase_ = Phase::Waiting;
    unsigned steps_ = 0, settle_ = 0;
};

// The files a stage is built from, as last seen (size and modification time): changed() says whether any differs.
struct Stamp {
    std::string path;
    long long size = -1, time = 0;
    bool operator==(const Stamp&) const = default;
};
inline bool changed(const std::vector<Stamp>& before, const std::vector<Stamp>& now) { return before != now; }

}  // namespace mod_stages::live
