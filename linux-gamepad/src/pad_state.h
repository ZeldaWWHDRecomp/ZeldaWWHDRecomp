// What the link sends (link.h Source), as android-gamepad's PadState.java: the handheld's own controls and
// motion (deck_hid.h), an attached gamepad's controls (SDL), and the finger on the GamePad screen. Each
// part is written by its own thread; the link reads them together.
#pragma once
#include "deck_hid.h"
#include "link.h"

#include <mutex>
#include <optional>
#include <string>

namespace gamepad {

class PadState : public Link::Source {
public:
    // DeckHid's thread: the handheld's latest report and when it was read; true: its controls changed (the
    // link sends them at once then, as for a press on an attached gamepad)
    bool deck(const DeckReport& r, uint64_t time_ns);
    // DeckHid's thread: the device went away, so its controls are let go
    void deck_lost();
    // flip: the device's accelerometer y is the other way round (deck_hid.h); name: what the game shows
    void set_deck_device(const std::string& name, bool flip_accel_y);
    // an attached gamepad's controls (buttons, sticks, triggers), nullopt when there is none
    void sdl(const std::optional<remote_pad::Input>& controls, const std::string& name);
    // the finger on the GamePad screen, x and y 0..1 from its top left
    void touch(bool down, float x, float y);

    // Both controls count: buttons together, each stick and trigger from whichever is pushed further. A
    // motion sample goes out once, with the first Input after its report.
    void read(remote_pad::Input& in) override;
    remote_pad::ControllerInfo info() override;

private:
    std::mutex mu_;
    std::optional<DeckReport> deck_;
    uint64_t deck_ns_ = 0;
    std::optional<uint32_t> sent_packet_;
    bool flip_ = false;
    std::string deck_name_, sdl_name_;
    std::optional<remote_pad::Input> sdl_;
    bool touch_ = false;
    float tx_ = 0, ty_ = 0;
};

}  // namespace gamepad
