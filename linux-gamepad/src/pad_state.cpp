#include "pad_state.h"

#include <algorithm>
#include <cmath>

namespace gamepad {
using namespace remote_pad;

bool PadState::deck(const DeckReport& r, uint64_t time_ns) {
    std::lock_guard lk(mu_);
    const bool changed = !deck_ || deck_->buttons != r.buttons || deck_->lx != r.lx || deck_->ly != r.ly ||
                         deck_->rx != r.rx || deck_->ry != r.ry || deck_->lt != r.lt || deck_->rt != r.rt;
    deck_ = r;
    deck_ns_ = time_ns;
    return changed;
}

void PadState::deck_lost() {
    std::lock_guard lk(mu_);
    deck_.reset();
    sent_packet_.reset();
}

void PadState::set_deck_device(const std::string& name, bool flip_accel_y) {
    std::lock_guard lk(mu_);
    deck_name_ = name;
    flip_ = flip_accel_y;
}

void PadState::sdl(const std::optional<Input>& controls, const std::string& name) {
    std::lock_guard lk(mu_);
    sdl_ = controls;
    sdl_name_ = controls ? name : "";
}

void PadState::touch(bool down, float x, float y) {
    std::lock_guard lk(mu_);
    touch_ = down;
    tx_ = down ? std::clamp(x, 0.0f, 1.0f) : 0;
    ty_ = down ? std::clamp(y, 0.0f, 1.0f) : 0;
}

void PadState::read(Input& in) {
    std::lock_guard lk(mu_);
    Input d, s;
    if (deck_) deck_controls(*deck_, d);
    if (sdl_) s = *sdl_;
    auto further = [](float a, float b) { return std::fabs(a) >= std::fabs(b) ? a : b; };
    in.controller = d.controller || s.controller;
    in.buttons = d.buttons | s.buttons;
    // a stick from one source as a whole (x and y together), the one pushed further
    const bool left = d.lx * d.lx + d.ly * d.ly >= s.lx * s.lx + s.ly * s.ly;
    in.lx = left ? d.lx : s.lx;
    in.ly = left ? d.ly : s.ly;
    const bool right = d.rx * d.rx + d.ry * d.ry >= s.rx * s.rx + s.ry * s.ry;
    in.rx = right ? d.rx : s.rx;
    in.ry = right ? d.ry : s.ry;
    in.lt = further(d.lt, s.lt);
    in.rt = further(d.rt, s.rt);
    in.touch = touch_;
    in.tx = tx_;
    in.ty = ty_;
    in.motion = false;
    if (deck_ && sent_packet_ != deck_->packet) {
        sent_packet_ = deck_->packet;
        in.motion = true;
        in.quarter_turns = 0;
        in.motion_ns = deck_ns_;
        deck_motion(*deck_, flip_, in.gyro, in.accel);
    }
}

ControllerInfo PadState::info() {
    std::lock_guard lk(mu_);
    const std::string& name = sdl_ ? sdl_name_ : deck_ ? deck_name_ : sdl_name_;
    if (name.empty()) return {};
    // no vendor: a Nintendo one would make the game swap the faces (android-gamepad PadState.java)
    return {name, "", "", {"Button A", "Button B", "Button X", "Button Y"}};
}

}  // namespace gamepad
