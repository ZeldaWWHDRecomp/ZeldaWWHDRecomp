// SPDX-License-Identifier: MPL-2.0
// Limits of a mod's skinned models and the bookkeeping of a playing clip (docs/mod-sdk-v3.md "Clips from code"): pure
// values, no game memory. The runtime plays a clip with the game's own mDoExt_McaMorf; after its frame moved on, the
// step is recorded here so that a code mod can ask "did the clip pass frame 12?" and get one yes, at any speed.
#pragma once
#include <cmath>
#include <cstdint>
namespace mod_actor {
// Bones per model: the matrix table of the game's skinning shaders has 64 entries (MdlMtx, 3072 bytes), and every part of a
// model uses the whole skeleton.
inline constexpr unsigned kMaxBones=64;
}
namespace mod_actor::clip {
// Clips per model: each is one animation resource (a few KiB for its curve tables); what they really cost is their sampled
// curves, which have their own limit (skinned_model_validation.h: 2 MiB per model). Ganondorf, the game's longest list, has 54.
inline constexpr unsigned kMaxClips=64;
inline constexpr float kMaxSpeed=8;  // frames a logic step (1: 30 frames a second, as authored)
// One logic step of a clip: its frame went from `from` to `to`. A looping clip of last frame `end` goes back to 0 at `end`
// (frame `end` is frame 0 again); a clip played once stops there.
struct Step {float from=0,to=0,end=0;bool first=false,wrapped=false,finished=false,loop=false,backwards=false;};
// Did the step reach or pass `frame`? Steps meet without overlap (the start of one is the end of the one before, and
// belongs to that one), so a frame is passed in exactly one step of each run through the clip. The first step of a clip also
// has its start frame.
inline bool passed(const Step& s,float frame){
    if(!std::isfinite(frame)||frame<0||frame>s.end||!(s.end>0))return false;
    if(s.loop&&frame==s.end)frame=0;
    const float to=s.finished&&!s.backwards?s.end:s.finished?0:s.to;
    if(s.first&&frame==s.from)return true;
    if(!s.backwards){
        if(s.wrapped)return frame>s.from||frame<=to;
        return frame>s.from&&frame<=to;
    }
    // backwards: from `from` down to `to`; a loop goes on at `end`
    if(s.wrapped)return frame<s.from||frame>=to;
    return frame<s.from&&frame>=to;
}
inline bool valid_speed(float speed){return std::isfinite(speed)&&std::fabs(speed)<=kMaxSpeed;}
}
