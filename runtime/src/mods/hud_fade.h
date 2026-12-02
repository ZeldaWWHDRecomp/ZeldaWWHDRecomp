// SPDX-License-Identifier: MPL-2.0
// HUD fades (controls plan P3, all platforms): the game's hearts, rupee counter and magic bar fade out
// while they tell nothing new, each by its own option (Display > Screen (HUD); all off by default).
// Pure rules, so hud_fade_test checks them; hud_fade.cpp reads the game once per logic step and
// aspect.cpp applies the alpha to the panes (L_HeartAll_00, L_Rupy_00, L_MagicBar_00).
//
//   Hearts  shown with the sword in hand, while locked on, for 5 s after the life changed (a hit, a
//           heart picked up) and whenever life is low (a quarter of the hearts or less, or one heart)
//   Rupees  shown for 4 s after the count changed, and in shops
//   Magic   shown for 2 s after the magic changed (the Deku Leaf, Fire / Ice / Light Arrows, a refill)
//   Buttons (#453) the button cluster (A, B, X, Y, R and ZR with their action words) and the d-pad's
//           shortcut icons: shown while locked on and while an item is in Link's hand or aimed, for 4 s
//           after an item on X / Y / R changed, and when a button's word turns into a context prompt (A's
//           Open, Speak, Climb, Lift...; B or ZR words other than their usual ones): for 4 s, or until that
//           prompt goes away again, whichever comes first. The usual words (A's Roll while running, B's
//           sword, ZR's Crouch / Defend, or none) change all the time while Link runs and stops, so they
//           don't count.
// Anything but Link in play (title, menus, events, talks, fades) shows them as the game does. The first
// reading never counts as a change. The Show HUD shortcut (show_all) brings every element back for 5 s.
// Minimal HUD (hud_fade.cpp) is all four options at once.
//
// Idea from the GreenNaugahyde Android fork (GreenNaugahyde/ZeldaWWHDRecompAndroid, MPL-2.0), its
// "hearts only in combat" options; reimplemented.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace mods::hudfade {

enum Element : int { kHearts, kRupees, kMagic, kButtons, kCount };

constexpr uint64_t kHeartsAfterChange = 150, kRupeesAfterChange = 120, kMagicAfterChange = 60;  // logic steps
constexpr uint64_t kButtonsAfterChange = 120, kShowAll = 150;

// The prompts on A, B and ZR (play_context.h Action codes): whether a word is a context prompt, i.e. one
// the player should notice. None, hidden (0x3E) and each button's usual words are not.
enum Button : int { kA, kB, kZR, kButtonCount };
inline bool context_prompt(int button, uint8_t word) {
    if (word == 0x00 || word == 0x3E) return false;
    switch (button) {
        case kA: return word != 0x0C;                                   // Roll (running)
        case kB: return word != 0x35 && word != 0x0C;                   // the sword, Attack
        default: return word != 0x0F && word != 0x36;                   // Crouch, Defend
    }
}

struct In {
    bool play = false;       // Link is under the player's control (PlayContext kInPlay)
    bool save = false;       // the values below were read (a Quest Log is loaded)
    uint16_t life = 0, max_life = 0, rupees = 0;
    uint8_t magic = 0;
    bool sword = false;      // the sword in Link's hand
    bool locked = false;     // the lock-on holds
    bool shop = false;       // a shop's item choice
    uint8_t word[kButtonCount] = {};  // the words on A, B, ZR (Action codes)
    uint8_t items[3] = {0xFF, 0xFF, 0xFF};  // the items on X, Y, R
    bool item = false;       // an item in Link's hand or aimed (not the sword, Wind Waker, Deku Leaf)
};

inline bool low_life(uint16_t life, uint16_t max_life) {  // life in quarter hearts
    return life <= 4 || life * 4 <= max_life;  // (#797: not "3 hearts or less", a new game has only 3)
}

class Rules {
public:
    // one logic step: whether each element should be visible now
    void step(const In& in, uint64_t now, bool out[kCount]) {
        if (in.play) {
            for (int b = 0; b < kButtonCount; b++) {
                if (in.word[b] == word_[b]) continue;
                // a new context prompt: a few seconds; back to a usual word (or none): its time ends
                if (context_prompt(b, in.word[b])) prompt_until_[b] = now + kButtonsAfterChange;
                else prompt_until_[b] = 0;
                word_[b] = in.word[b];
            }
            if (items_seen_ && memcmp(in.items, items_, sizeof items_)) items_until_ = now + kButtonsAfterChange;
            memcpy(items_, in.items, sizeof items_);
            items_seen_ = true;
        } else {
            // (an event, a menu: what changes there is the game's; back in play the words count from there)
            memcpy(word_, in.word, sizeof word_);
            for (auto& u : prompt_until_) u = 0;
            if (in.save) memcpy(items_, in.items, sizeof items_), items_seen_ = true;
        }
        if (in.save) {
            if (seen_ && in.life != life_) hearts_until_ = now + kHeartsAfterChange;
            if (seen_ && in.rupees != rupees_) rupees_until_ = now + kRupeesAfterChange;
            if (seen_ && in.magic != magic_) magic_until_ = now + kMagicAfterChange;
            life_ = in.life, rupees_ = in.rupees, magic_ = in.magic, seen_ = true;
        } else {
            seen_ = false;  // a new file: its first reading is no change
            items_seen_ = false;
        }
        if (!in.play || !in.save) {
            for (int i = 0; i < kCount; i++) out[i] = true;
            return;
        }
        const bool all = now < show_until_;
        out[kHearts] = all || in.sword || in.locked || now < hearts_until_ || low_life(in.life, in.max_life);
        out[kRupees] = all || in.shop || now < rupees_until_;
        out[kMagic] = all || now < magic_until_;
        bool prompt = false;
        for (uint64_t u : prompt_until_) prompt |= now < u;
        out[kButtons] = all || in.locked || in.item || prompt || now < items_until_;
    }
    // the Show HUD shortcut: everything for kShowAll steps from now
    void show_all(uint64_t now) { show_until_ = now + kShowAll; }

private:
    bool seen_ = false;
    uint16_t life_ = 0, rupees_ = 0;
    uint8_t magic_ = 0;
    uint64_t hearts_until_ = 0, rupees_until_ = 0, magic_until_ = 0;
    uint8_t word_[kButtonCount] = {};
    uint8_t items_[3] = {0xFF, 0xFF, 0xFF};
    bool items_seen_ = false;
    uint64_t prompt_until_[kButtonCount] = {}, items_until_ = 0, show_until_ = 0;
};

// The element's opacity toward wanted: in over about a quarter second, out over about two thirds;
// snaps at the ends (0 = not drawn at all)
constexpr float kInRate = 4.f, kOutRate = 1.5f;  // per second
inline float fade(float alpha, bool wanted, float seconds) {
    if (!(seconds > 0.f)) return alpha;
    alpha += wanted ? seconds * kInRate : -seconds * kOutRate;
    return std::clamp(alpha, 0.f, 1.f);
}

}  // namespace mods::hudfade
