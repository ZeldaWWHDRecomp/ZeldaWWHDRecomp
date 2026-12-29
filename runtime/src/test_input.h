// SPDX-License-Identifier: MPL-2.0
// Input an MCP client plays into the game (the world editor's "press", "touch" and "walk_to", for play-testing a build):
// held buttons, a held left stick or a finger on the GamePad's screen for a number of TV frames, merged into the pad the game reads (platform input's
// read(), after the scripted test input), so the game sees them as a controller's. walk_to steers the stick toward a
// point each frame from Link's place and the camera's heading (editor_game's tick) until he is there or it times out.
#pragma once
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace test_input {

// VPAD bits (input.h) by the names the tools take
inline bool button_bit(std::string_view name, uint32_t& bit) {
    struct N { const char* n; uint32_t b; };
    static const N names[] = {{"A", 0x8000}, {"B", 0x4000}, {"X", 0x2000}, {"Y", 0x1000}, {"L", 0x0020}, {"R", 0x0010},
                              {"ZL", 0x0080}, {"ZR", 0x0040}, {"plus", 0x0008}, {"minus", 0x0004}, {"up", 0x0200},
                              {"down", 0x0100}, {"left", 0x0800}, {"right", 0x0400}};
    for (const auto& x : names)
        if (name == x.n) return bit = x.b, true;
    return false;
}
inline const char* kButtonNames = "A, B, X, Y, L, R, ZL, ZR, plus, minus, up, down, left, right";

struct Hold {
    uint32_t buttons = 0;
    float lx = 0, ly = 0;
    uint64_t until = 0;  // TV frame (exclusive)
};

class Queue {
public:
    void hold(uint32_t buttons, float lx, float ly, uint64_t now, unsigned frames) {
        std::lock_guard<std::mutex> lk(mu_);
        h_ = {buttons, lx, ly, now + frames};
    }
    // a finger on the GamePad's screen at (x, y), 0..1 from its top left (input.h PadState tx / ty)
    void touch(float x, float y, uint64_t now, unsigned frames) {
        std::lock_guard<std::mutex> lk(mu_);
        t_ = {0, x, y, now + frames};
    }
    void stick(float lx, float ly, uint64_t now, unsigned frames) {  // walk_to's steering: the stick only
        std::lock_guard<std::mutex> lk(mu_);
        s_ = {0, lx, ly, now + frames};
    }
    // presses one after another (a choice: down, down, then A), each its own frames with a gap after it
    void sequence(const std::vector<Hold>& relative, uint64_t now) {
        std::lock_guard<std::mutex> lk(mu_);
        seq_.clear();
        for (const auto& x : relative) seq_.push_back({x.buttons, x.lx, x.ly, now + x.until});
        seq_from_ = now;
    }
    void clear() {
        std::lock_guard<std::mutex> lk(mu_);
        h_ = s_ = t_ = {};
        seq_.clear();
    }
    // into the pad of TV frame `now`
    template <class Pad> void apply(Pad& p, uint64_t now) {
        std::lock_guard<std::mutex> lk(mu_);
        // the sequence: entry k is held from the previous one's end (the gaps are entries without input)
        uint64_t from = seq_from_;
        for (const auto& x : seq_) {
            if (now >= from && now < x.until) {
                p.buttons |= x.buttons;
                if (x.lx || x.ly) p.lx = x.lx, p.ly = x.ly;
            }
            from = x.until;
        }
        for (const Hold* x : {&s_, &h_})
            if (now < x->until) {
                p.buttons |= x->buttons;
                if (x->lx || x->ly) p.lx = x->lx, p.ly = x->ly;
            }
    }
    // the finger, after the host's own touch (mouse, remote GamePad) is merged: it wins while it is down
    template <class Pad> void apply_touch(Pad& p, uint64_t now) {
        std::lock_guard<std::mutex> lk(mu_);
        if (now < t_.until) p.touch = true, p.tx = t_.lx, p.ty = t_.ly;
    }
    bool active(uint64_t now) {
        std::lock_guard<std::mutex> lk(mu_);
        return now < t_.until || now < h_.until || now < s_.until || (!seq_.empty() && now < seq_.back().until);
    }

private:
    std::mutex mu_;
    Hold h_, s_, t_;  // t_: the finger (lx, ly its place)
    std::vector<Hold> seq_;  // `until` absolute
    uint64_t seq_from_ = 0;
};
Queue& queue();

}  // namespace test_input
