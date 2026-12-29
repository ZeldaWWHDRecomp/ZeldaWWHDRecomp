// The handheld's own controls and motion sensors, read from the Steam Deck state report (64 bytes, report
// version 1, type 9; SDL 3.4.22's SteamDeckStatePacket_t, src/joystick/hidapi/steam/controller_structs.h).
//
// InputPlumber (ROG Ally and other handhelds on SteamOS-like systems) presents the controls as a virtual
// Valve HID device, 28DE:12FD, that sends this report; SDL opens no gamepad for it (only the Deck's 28DE:1205
// is a Deck to SDL), so it is read here. On the Ally X with InputPlumber 0.86 its y axis has the opposite
// sign of the Deck's for both sensors (stood on its bottom edge the accelerometer reads -1 g where a Deck
// reads +1 g; held upright and turned right the gyro's y reads positive where a Deck's reads negative), so
// both are turned for 12FD. Button bits as SDL's STEAMDECK_*BUTTON_*, each checked on an Ally X.
#pragma once
#include "remote_pad/protocol.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <thread>

namespace gamepad {

constexpr uint16_t kValve = 0x28DE, kInputPlumberDeck = 0x12FD;
constexpr size_t kDeckReportSize = 64;

struct DeckReport {
    uint32_t packet = 0;   // +1 per report
    uint64_t buttons = 0;  // STEAMDECK_LBUTTON_* in the low 32 bits, _HBUTTON_* in the high
    int16_t accel[3] = {}, gyro[3] = {};  // x right, y to the top edge, z out of the screen
    uint16_t lt = 0, rt = 0;              // 0..32767
    int16_t lx = 0, ly = 0, rx = 0, ry = 0;  // +y up
};
// nullopt: not exactly one state report
std::optional<DeckReport> parse_deck_report(const uint8_t* data, size_t size);

// the report's controls into an Input (buttons, sticks, triggers, controller)
void deck_controls(const DeckReport& r, remote_pad::Input& in);
// its motion in the protocol's units (rad/s, m/s^2 with +9.81 on z face up) and axes for quarter_turns 0:
// a landscape handheld's screen axes are what device_to_sdl (motion/fusion.cpp) takes at 0 turns
void deck_motion(const DeckReport& r, bool flip_y, float gyro[3], float accel[3]);

// Reads InputPlumber's 28DE:12FD device on a thread of its own (Linux; elsewhere open() finds nothing).
class DeckHid {
public:
    // each report, with the time it was read (remote_pad::clock_ns)
    using OnReport = std::function<void(const DeckReport&, uint64_t time_ns)>;
    // the device went away; it is looked for again every second, and its reports follow when it is back
    using OnLost = std::function<void()>;
    ~DeckHid() { close(); }
    // the first matching device, opened read-only; false: none, or not readable (*why says which)
    bool open(OnReport on_report, OnLost on_lost, std::string* why);
    void close();
    const std::string& name() const { return name_; }  // its product name, printable

private:
    [[maybe_unused]] int fd_ = -1;  // (Linux only)
    std::string name_;
    std::atomic<bool> run_{false};
    std::thread thread_;
};

}  // namespace gamepad
