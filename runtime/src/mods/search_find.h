// SPDX-License-Identifier: MPL-2.0
// wwhd_search_find: a mod lamp's catch, played as the Forsaken Fortress's searchlight plays its own (d_a_obj_search
// modeFind, HD 0238CC18). The lamp orders the catch event by name (fopAcM_orderOtherEvent2(lamp, name, 1, 0xFFFF)):
// "Search_Light_Find", "_With_Barrel" with Link in a barrel (his grab offset below 0) or "_Wall" with his back to a wall
// (player status bit 1). While the event runs (the lamp's eventInfo command 2) Link is turned to face the lens (demo
// type 3, then 2 within 0x500, his yaw eased by addCalcAngleS2(4, 0x400) and set through his virtual +0x114) and the
// staff "Search" ends its cut each step; when the event ends (endCheckOld) the alarm SE 0x834 stops (seStop 20) and the
// stage changes: the game's own request (setNextStage("majroom", 0, 0, -1)) rewritten to the mod's place, as
// mod_stages::SearchCatch does for a stage's searchlight. The events come from the stage's event list: a mod stage
// gets them with a caught searchlight or "search_events": true (the builder's stage_events.search_event).
#pragma once
#include <cstdint>
#include <string>

struct Cpu;
namespace search_find {

// the eased yaw (cLib_addCalcAngleS2: a step of the difference / scale, at most max_step, the short way round)
inline int16_t add_calc_angle(int16_t current, int16_t target, int scale, int max_step) {
    const int diff = int16_t(target - current);
    int step = diff / scale;
    if (step > max_step) step = max_step;
    if (step < -max_step) step = -max_step;
    if (step == 0 && diff != 0) step = diff > 0 ? 1 : -1;
    return int16_t(current + step);
}
// the shortest distance of two angles (cLib_distanceAngleS)
inline int distance_angle(int16_t a, int16_t b) {
    const int d = int16_t(a - b);
    return d < 0 ? -d : d;
}

struct Request {
    uint32_t lamp = 0, pid = 0;        // the lamp's actor and its process id
    float lens[3] = {0, 0, 0};        // where Link looks
    std::string stage;                 // the game's name of the stage the catch sends Link to
    unsigned room = 0, point = 0;
};
// false (and why) when another catch or an event runs, Link isn't free or the stage has no catch event
bool start(Cpu* c, const Request& r, std::string& why);
// each logic step (after the actors' execute): the order, then the event, then the stage change
void tick(Cpu* c);
bool active();
// the game's own line check against the stage's collision (d_a_obj_search's recipe: a dBgS_LinChk on the background
// group 3, the camera passing through, cBgS::LineCross): true with the first cross point in `hit` when a wall or floor
// lies between a and b (b in `hit` otherwise); false too when not configured or out of the game's play
bool line_cross(Cpu* c, const float a[3], const float b[3], float hit[3], uint32_t scratch = 0);  // (scratch: another's, as configure's)
inline constexpr uint32_t kScratchBytes = 0x100;  // the names (0x40), the line check (0x70) and its two points
void configure(uint32_t scratch);  // kScratchBytes of runtime guest memory (guest_mods: when a mod imports wwhd_search_find)

}  // namespace search_find
