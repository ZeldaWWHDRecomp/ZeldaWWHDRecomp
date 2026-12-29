// SPDX-License-Identifier: MPL-2.0
// Measurement aid: what a room's actors cost (docs/mod-stages.md "How many actors a room holds"). WWHD_ROOM_LOAD_TRACE=path
// writes, every 30 logic steps, the live actors, the game's fixed tables they share, its free heaps and the host CPU time
// of the game's actor executes and draws, per process profile. Off (the default): one test of a flag per process.
#pragma once
#include "runtime.h"
namespace room_load_trace {
bool on();
// around fpcM_Execute / fpcM_Draw of a process (they nest: a scene executes its actors)
struct Scope {
    Scope(Cpu* c, uint32_t process, bool draw);
    ~Scope();
    Cpu* c;
    uint32_t process;
    bool active, draw;
};
}  // namespace room_load_trace
