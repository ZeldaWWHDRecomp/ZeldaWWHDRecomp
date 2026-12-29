// SPDX-License-Identifier: MPL-2.0
// Skip a cutscene: hold + (Start) during an event and the rest of it runs through at once, unseen and silent, until
// Link is under the player's control again (docs/cutscene-skip.md). Nothing is jumped over: every logic step of the
// event runs, so flags, items, positions, the next event and the music are the event's own.
// This header is pure: the rules on one PlayContext per shown frame (cutscene_skip_test). cutscene_skip.cpp runs them.
#pragma once
#include <algorithm>
#include <cstdint>

#include "play_context.h"

namespace mods::cutskip {
using namespace mods::playctx;

constexpr uint32_t kBtnA = 0x8000, kBtnSkip = 0x0008;  // VPAD bits (cutscene_skip.cpp checks them against input.h)
constexpr double kHoldSeconds = 0.8;                   // + held this long starts the skip
constexpr double kHintSeconds = 2.5;                   // the hint stays up this long after a short press
constexpr double kNoticeSeconds = 4;                   // why a skip stopped early stays up this long
constexpr uint64_t kPlaySteps = 4;                     // control held this many steps ends the skip (events chain)
constexpr uint64_t kStallSteps = 1800;                 // no progress of the event for a minute of game time
constexpr uint64_t kConductStallSteps = 300;           // the same while Link holds the Wind Waker
constexpr uint64_t kIconSteps = 15;                    // the "go on" icon is up this long before the game takes A

enum class Stop : uint8_t { kNone, kDone, kQuestion, kInput, kMenu, kStalled, kCancelled };

inline const char* stop_text(Stop s) {
    switch (s) {
        case Stop::kQuestion: return "Skip stopped: the scene asks you something.";
        case Stop::kInput: return "Skip stopped: the scene needs you to play here.";
        case Stop::kMenu: return "Skip stopped: a menu opened.";
        case Stop::kStalled: return "Skip stopped: this part cannot be skipped.";
        default: return "";
    }
}

// a scene the skip may run through: a story file is played, an event runs, nothing of the game's menus is open
inline bool skippable(const PlayContext& c) {
    return c.has(kInGame) && c.has(kEvent) && !c.has(kMenu | kQuestion | kChoice | kNumberEntry | kShop | kAlbum | kWindCompass);
}

// what the scene waits for that only the player can give
inline Stop needs_player(const PlayContext& c) {
    if (c.has(kChoice | kQuestion | kNumberEntry | kShop)) return Stop::kQuestion;
    if (c.has(kWindCompass | kPictoFinder | kAlbum | kZoomBar)) return Stop::kInput;
    if (c.has(kMenu)) return Stop::kMenu;
    return Stop::kNone;
}

// A message is up and neither opens, types nor closes. Its icon, a choice and a question are known only from a painted frame
// (PlayContext reads the drawn panes).
constexpr uint8_t kMesgOpening = 2, kMesgTyping = 6, kMesgClosing = 18;
inline bool needs_painting(const PlayContext& c) {
    return c.mesg_status != 0 && c.mesg_status != kMesgOpening && c.mesg_status != kMesgTyping && c.mesg_status != kMesgClosing;
}

struct In {
    double now = 0;         // host seconds
    uint64_t step = 0;      // logic step the context was read on
    uint64_t progress = 0;  // changes whenever the event moves on (its cuts, timers, demo frame, text)
    bool held = false;      // + on the controller
    bool blocked = false;   // Settings or the text prompt has the input
};

class Machine {
public:
    bool skipping() const { return skipping_; }
    bool pressing() const { return pressing_; }  // A is given to the game on this read
    Stop stop() const { return stop_; }
    // May a step go unpainted? A page is painted until its icon is seen, and once more right before A.
    bool may_run_unpainted(const PlayContext& c, uint64_t step) const {
        return needs_player(c) == Stop::kNone && !c.has(kInPlay) &&
               (!needs_painting(c) || (icon_ && step - icon_since_ + 1 < kIconSteps));
    }
    // 0..1 of the hold; the hint shows from the first press until it runs out
    float hold(double now) const { return down_since_ < 0 ? 0.f : float(std::clamp((now - down_since_) / kHoldSeconds, 0.0, 1.0)); }
    bool hint(double now) const { return !skipping_ && now < hint_until_; }
    bool notice(double now) const { return !skipping_ && now < notice_until_; }

    // One pad read on a new shown frame. Returns the buttons the game gets while the skip runs.
    uint32_t frame(const PlayContext& c, const In& in) {
        pressing_ = false;
        if (skipping_) return run(c, in);
        const bool offer = skippable(c) && !in.blocked;
        const bool pressed = in.held && !was_held_;
        was_held_ = in.held;
        if (!in.held) ours_ = false;
        if (!offer) hint_until_ = 0;
        if (!in.held || !offer) down_since_ = -1;
        if (pressed && offer) ours_ = true, down_since_ = in.now;  // a press that began in play stays the game's
        if (down_since_ < 0) return 0;
        hint_until_ = in.now + kHintSeconds;
        notice_until_ = 0;
        if (in.now - down_since_ >= kHoldSeconds) begin(in);
        return 0;
    }
    // a press of + that began in a skippable scene is not the game's, until it is let go
    bool takes_button() const { return skipping_ || ours_; }
    void cancel() {
        if (skipping_) end(Stop::kCancelled, 0);
        down_since_ = -1, hint_until_ = notice_until_ = 0;
    }

private:
    void begin(const In& in) {
        skipping_ = true, down_since_ = -1, hint_until_ = 0;
        stop_ = Stop::kNone;
        progress_ = in.progress, progress_step_ = in.step;
        play_since_ = icon_since_ = 0, in_play_ = icon_ = false;
    }
    void end(Stop s, double now) {
        skipping_ = pressing_ = false;
        stop_ = s;
        notice_until_ = *stop_text(s) ? now + kNoticeSeconds : 0;
    }
    uint32_t run(const PlayContext& c, const In& in) {
        if (const Stop s = needs_player(c); s != Stop::kNone) return end(s, in.now), 0;
        if (c.has(kInPlay)) {
            if (!in_play_) in_play_ = true, play_since_ = in.step;
            if (in.step - play_since_ >= kPlaySteps) return end(Stop::kDone, in.now), 0;
        } else {
            in_play_ = false;
        }
        if (in.progress != progress_ || c.has(kFade | kStageChange)) progress_ = in.progress, progress_step_ = in.step;
        const bool conducting = (c.player_status1 & kSt1Conduct) != 0;
        if (in.step - progress_step_ >= (conducting ? kConductStallSteps : kStallSteps))
            return end(conducting ? Stop::kInput : Stop::kStalled, in.now), 0;
        // a page waits for A: pressed for one frame, let go for the next
        // (a reading of the icon runs out over unpainted steps: the page keeps it, but A needs a fresh one)
        const bool icon = c.has(kKeyIcon);
        if (!icon && !needs_painting(c)) icon_ = false;
        if (icon && !icon_) icon_ = true, icon_since_ = in.step;
        pressing_ = icon && icon_ && in.step - icon_since_ >= kIconSteps;
        if (pressing_) icon_ = false;
        return pressing_ ? kBtnA : 0;
    }

    bool skipping_ = false, pressing_ = false, in_play_ = false, icon_ = false, ours_ = false, was_held_ = false;
    Stop stop_ = Stop::kNone;
    double down_since_ = -1, hint_until_ = 0, notice_until_ = 0;
    uint64_t progress_ = 0, progress_step_ = 0, icon_since_ = 0, play_since_ = 0;
};

}  // namespace mods::cutskip
