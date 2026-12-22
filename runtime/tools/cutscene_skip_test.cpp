// The rules of the cutscene skip (mods/cutscene_skip.h) on hand-made readings, no game files.
#include "mods/cutscene_race.h"
#include "mods/cutscene_skip.h"

#include <cassert>
#include <cmath>
#include <cstring>

using namespace mods::cutskip;

namespace {
struct Run {
    Machine m;
    PlayContext c{};
    In in{};
    uint32_t step(uint32_t flags, bool held = false, bool progress = true) {
        c.flags = kInGame | flags;
        in.now += 1.0 / 30, in.step++, in.held = held;
        if (progress) in.progress++;
        return m.frame(c, in);
    }
    void start() {
        for (int i = 0; i < 30; i++) step(kEvent, true);
        assert(m.skipping());
    }
};
}  // namespace

int main() {
    {  // a short press shows the hint and is kept from the game; a hold starts the skip
        Run r;
        r.step(kEvent);
        for (int i = 0; i < 5; i++) r.step(kEvent, true);
        assert(!r.m.skipping() && r.m.takes_button() && r.m.hint(r.in.now) && r.m.hold(r.in.now) > 0);
        r.step(kEvent);
        assert(!r.m.takes_button() && r.m.hint(r.in.now) && r.m.hold(r.in.now) == 0);
        r.start();
    }
    {  // a press that began in play stays the game's, also when a scene starts under it
        Run r;
        r.step(kInPlay, true);
        for (int i = 0; i < 60; i++) r.step(kEvent, true);
        assert(!r.m.skipping() && !r.m.takes_button());
    }
    for (uint32_t f : {kMenu, kQuestion, kChoice, kNumberEntry, kShop, kAlbum, kWindCompass}) {  // not offered
        Run r;
        r.step(kEvent | f);
        for (int i = 0; i < 60; i++) r.step(kEvent | f, true);
        assert(!r.m.skipping());
    }
    {  // pages: A for one step once the icon has stayed, then let go; never without the icon
        Run r;
        r.start();
        int presses = 0;
        for (int i = 0; i < 40; i++) {
            const bool a = r.step(kEvent | kMessage) != 0;
            assert(!a);
        }
        bool last = false;
        for (int i = 0; i < 80; i++) {
            const uint32_t b = r.step(kEvent | kMessage | kKeyIcon);
            assert(b == 0 || b == kBtnA);
            assert(!(last && b));
            last = b != 0, presses += last;
        }
        assert(presses >= 2 && presses <= int(80 / kIconSteps));
    }
    {  // steps go unpainted while no message is up or its text is typed; what a waiting page shows must be painted
        PlayContext c{};
        assert(!needs_painting(c));
        for (uint8_t s : {kMesgOpening, kMesgTyping, kMesgClosing}) {
            c.mesg_status = s;
            assert(!needs_painting(c));
        }
        c.mesg_status = 14;
        assert(needs_painting(c));
    }
    {  // a waiting page is painted until its icon is seen, then again on the step right before A
        Run r;
        r.start();
        r.c.mesg_status = 14;
        r.step(kEvent | kMessage);
        assert(!r.m.may_run_unpainted(r.c, r.in.step));
        r.step(kEvent | kMessage | kKeyIcon);
        const uint64_t seen = r.in.step;
        assert(r.m.may_run_unpainted(r.c, seen));
        assert(r.m.may_run_unpainted(r.c, seen + kIconSteps - 2));
        assert(!r.m.may_run_unpainted(r.c, seen + kIconSteps - 1));
        // the reading has run out when the next painted step reads the pad: no A yet, and no new wait
        r.in.step = seen + kIconSteps;
        assert(r.step(kEvent | kMessage) == 0 && !r.m.may_run_unpainted(r.c, r.in.step));
        assert(r.step(kEvent | kMessage | kKeyIcon) == kBtnA);
        r.step(kEvent | kMessage | kKeyIcon);
        r.c.flags |= kChoice;
        assert(!r.m.may_run_unpainted(r.c, r.in.step));
    }
    const struct { uint32_t flag; Stop stop; } stops[] = {
        {kChoice, Stop::kQuestion}, {kQuestion, Stop::kQuestion}, {kNumberEntry, Stop::kQuestion}, {kShop, Stop::kQuestion},
        {kWindCompass, Stop::kInput}, {kPictoFinder, Stop::kInput}, {kMenu, Stop::kMenu},
    };
    for (const auto& s : stops) {  // the player's turn ends it, without a button, and says why
        Run r;
        r.start();
        assert(r.step(kEvent | kKeyIcon | s.flag) == 0);
        assert(!r.m.skipping() && r.m.stop() == s.stop && r.m.notice(r.in.now) && std::strlen(stop_text(s.stop)));
    }
    {  // control for a moment between two events does not end it; control that stays does, without a notice
        Run r;
        r.start();
        r.step(kInPlay), r.step(kInPlay), r.step(kEvent);
        assert(r.m.skipping());
        for (int i = 0; i < 6; i++) r.step(kInPlay);
        assert(!r.m.skipping() && r.m.stop() == Stop::kDone && !r.m.notice(r.in.now));
    }
    {  // an event that no longer moves on is given back; a fade counts as moving
        Run r;
        r.start();
        for (uint64_t i = 0; i < 2 * kStallSteps; i++) r.step(kEvent | kFade, false, false);
        assert(r.m.skipping());
        for (uint64_t i = 0; i <= kStallSteps; i++) r.step(kEvent, false, false);
        assert(!r.m.skipping() && r.m.stop() == Stop::kStalled);
    }
    {  // the Wind Waker waits for the player much sooner
        Run r;
        r.start();
        r.c.player_status1 = kSt1Conduct;
        for (uint64_t i = 0; i <= kConductStallSteps; i++) r.step(kEvent, false, false);
        assert(!r.m.skipping() && r.m.stop() == Stop::kInput);
    }
    {  // a short skip is a fade to black and back; a long one shows the scene from two seconds on
        using namespace mods::cutrace;
        assert(cover(0, -1) == 0 && cover(1, -1) == 1 && cover(kBlackUntil + kFadeSeconds, -1) == 0);
        assert(cover(1, 0) == 1 && cover(1 + kFadeSeconds, kFadeSeconds) == 0);
        assert(cover(5, 0) == 0);
        for (double t = 0; t < 4; t += 0.01) assert(std::abs(cover(t + 0.01, -1) - cover(t, -1)) < 0.05);
        assert(share(0) == 0 && share(0.066) < 0.2 && share(10) > 0.99);
    }
    {  // a cancel (state load, focus) ends it quietly
        Run r;
        r.start();
        r.m.cancel();
        assert(!r.m.skipping() && r.m.stop() == Stop::kCancelled && !r.m.notice(r.in.now));
    }
}
