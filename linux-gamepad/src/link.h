// The GamePad link (runtime/src/remote_pad/protocol.h), as android-gamepad's GamePadLink.java and
// ios/WWHDGamePad/GamePadLink.swift: one thread per connection owns a UDP socket connected to the
// computer, says Hello until it is welcomed, then sends Input every tick (and at once on a change),
// ControllerInfo and Ping. The kernel drops datagrams from any other address (the socket is connected);
// Welcome, Pairing and Paired count only with this connection's nonce, everything else only with its
// session.
#pragma once
#include "remote_pad/protocol.h"
#include "video.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace gamepad {

struct Address {
    std::string host;
    uint16_t port = remote_pad::kDefaultPort;
    bool operator==(const Address&) const = default;
};
// "192.168.1.20", "pc.local" or either with ":port"; "[IPv6]:port"; a bare IPv6 address keeps its colons.
// false: empty, or a bad port.
bool parse_address(const std::string& text, Address& out);

class Link {
public:
    enum class State { kConnecting, kConnected, kLost, kEnterCode, kWrongCode, kNoCode, kChecking, kUnanswered, kFailed };
    static const char* state_name(State s);

    static constexpr uint64_t kTickNs = 8'000'000, kHelloNs = 500'000'000, kPingNs = 500'000'000,
                              kInfoNs = 2'000'000'000, kLostNs = 3'000'000'000, kAnswerNs = 5'000'000'000,
                              kPairNs = 3'000'000'000;
    // input packets are this far apart at least: a moved stick changes the input on every event
    static constexpr uint64_t kMinInputNs = 4'000'000;

    // Called on the link thread, only for the current connection.
    struct Callbacks {
        // text: the computer's name (kConnected), the target, or what to check (kFailed); attempts: tries
        // left (kWrongCode)
        std::function<void(State, const std::string& text, int attempts)> state;
        // the computer trusts this device now: keep the token for `label` (pairing_store.h)
        std::function<void(const std::string& label, const remote_pad::Bytes16& token)> paired;
    };
    // The GamePad picture, called on the link thread (as android-gamepad's GamePadLink.Display)
    struct Display {
        virtual ~Display() = default;
        virtual void reset() = 0;           // a new session: its picture starts at a keyframe
        virtual bool show(Frame f) = 0;     // one whole frame; false: not shown, so ask for a keyframe
    };
    // The GamePad speaker, called on the link thread (as android-gamepad's GamePadLink.Sound)
    struct Sound {
        virtual ~Sound() = default;
        virtual void reset() = 0;                                // a new session
        virtual void push(const remote_pad::AudioPiece& p) = 0;  // its samples live only for the call
    };
    // Read on the link thread; must be thread-safe against the caller's own updates.
    struct Source {
        virtual ~Source() = default;
        virtual void read(remote_pad::Input& in) = 0;
        virtual remote_pad::ControllerInfo info() = 0;
    };
    struct Options {
        Address to;
        std::string label;      // what the token is kept under (the address as typed)
        std::string device;     // this device's name, shown on the computer
        std::string controller; // the controller's name
        remote_pad::Bytes16 id{}, token{};  // pairing.h; token zero: not paired with this computer
        // the tests shorten these
        uint64_t tick_ns = kTickNs, lost_ns = kLostNs, answer_ns = kAnswerNs, pair_ns = kPairNs;
    };

    // display, sound: nullptr asks the game for no picture, or leaves the GamePad speaker on the computer
    Link(Callbacks cb, Source* source, Display* display = nullptr, Sound* sound = nullptr);
    ~Link();
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;

    void connect(const Options& o);  // replaces any connection
    void disconnect();               // says Bye if connected, joins the thread
    void input_changed();            // any thread: send the latest input now rather than at the next tick
    void submit_code(uint32_t code); // the 6-digit code the computer shows
    void request_new_code();         // after an expired or refused code: Hello again
    void request_keyframe();         // any thread: the decoder refused a frame
    uint16_t local_port() const;     // the connection's own UDP port (tests); 0 before it has one
    // the computer's clock minus this device's (remote_pad::clock_ns), from the pings' answers; nullopt before one
    std::optional<int64_t> computer_clock_offset() const;

private:
    struct Conn;
    void post(std::function<void(Conn&)> task);
    Callbacks cb_;
    Source* source_;
    Display* display_;
    Sound* sound_;
    mutable std::mutex mu_;
    std::shared_ptr<Conn> conn_;
    std::thread thread_;
};

// What to show for a pairing state (as Messages.java): host is the label or the computer's name
std::string pairing_text(Link::State s, const std::string& host, int attempts);

}  // namespace gamepad
