// The computer's side of the remote GamePad protocol (protocol.h): one UDP socket on a background
// thread, one phone at a time (like the one Wii U GamePad).
//
// A Hello takes the GamePad when nobody has it, when it comes from the phone that has it (it
// reconnected), or when the phone that has it stopped sending (kTimeout). Inputs are kept only from the
// phone with the session and only when newer. Silence for kTimeout or a Bye ends the session.
// Video, audio, rumble and text wait for the phone's first packet with its session: a Hello's source address
// may be forged. A wrong session from that address puts this off by kGuessGap, so that guessing gets nowhere.
//
// Threads: the callbacks run on the server thread with its lock held: they must be short and must not
// call back into the Server. Everything else is safe from any thread; stop() joins the thread.
#pragma once
#include "pairing.h"
#include "protocol.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace remote_pad {

class Server {
public:
    static constexpr std::chrono::milliseconds kTimeout{1500}, kGuessGap{250};

    struct Snapshot {
        bool connected = false;
        uint32_t session = 0;
        std::string device, controller, address;
        ControllerInfo info;         // the phone's controller as its kControllerInfo says (empty until then)
        bool video = false;          // the phone asked for the GamePad screen (kWantsVideo)
        bool audio = false;          // ... and for the GamePad speaker (kWantsAudio)
        Input input;                 // the latest (all zero until the first Input)
        uint64_t inputs = 0;         // Inputs taken this session
    };
    struct Callbacks {
        std::function<void(const Snapshot&)> connected;  // a phone took the GamePad
        std::function<void(const Input&)> input;         // a newer Input from it
        std::function<void(const std::string& why)> disconnected;
        std::function<void()> keyframe;                  // the phone lost a piece of video
        std::function<void(const Snapshot&)> flags;      // the phone takes video or audio from now on, or changed what it wants
        std::function<void(const std::string& name, uint32_t code)> pairing;  // show this code (a new one)
        std::function<void(const std::string& name)> paired;                 // trusted now (save the list)
        std::function<void(const TextInput&)> text_input;                    // the phone's text for a prompt
    };

    // pairing: who may connect (pairing.h); nullptr lets every phone in (the tests)
    explicit Server(Callbacks cb, std::string host_name = {}, Pairing* pairing = nullptr);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // binds every address (IPv6 and IPv4) on `port` (0: any free port, see port()); false on failure
    bool start(uint16_t port);
    void stop();
    bool running() const { return running_.load(); }
    uint16_t port() const { return port_; }
    Snapshot snapshot() const;
    // Any thread: one encoded frame to the phone (protocol.h kVideo) if it asked for video; false when
    // nobody takes it. Sent from the caller's thread, outside the server's lock.
    bool send_video(const uint8_t* data, size_t size, bool key, uint64_t time_ns, uint16_t width, uint16_t height);
    // Any thread: the GamePad motor's strength (protocol.h kRumble) to the connected phone
    bool send_rumble(uint8_t level);
    // Any thread: one audio frame of the GamePad speaker (protocol.h kAudio), if the phone asked for it
    bool send_audio(const int16_t* lr, uint16_t frames);
    // Any thread: the game's text prompt as it is now (protocol.h kText). Sent at once when it changed,
    // every kTextRepeat while open, and kTextCloses times once it closes; a new phone gets it too.
    void set_text(const TextPrompt& t);
    // Any thread: the running game's GamePad boot image (protocol.h kBootImage), JPEG; sent to a phone that
    // shows another (kBootImageWant). Empty: none.
    void set_boot_image(std::vector<uint8_t> jpeg);
    static constexpr std::chrono::milliseconds kTextRepeat{500}, kTextCloseGap{150};
    static constexpr int kTextCloses = 3;

private:
    void run();
    void end_session(const char* why);  // mu_ held
    void send_text_locked();            // mu_ held: text_ to the phone now

    Callbacks cb_;
    std::string host_;
    Pairing* pairing_ = nullptr;
    int sock_ = -1;
    uint16_t port_ = 0;
    std::atomic<bool> running_{false};
    std::thread thread_;
    mutable std::mutex mu_;
    std::mutex send_mu_;             // held while sending from another thread: stop() closes the socket under it
    Snapshot state_;
    uint8_t peer_[128] = {};         // the phone's sockaddr_storage (no socket headers here: Windows builds this)
    uint32_t peer_len_ = 0;
    std::chrono::steady_clock::time_point seen_{}, keepalive_{};
    uint32_t hello_nonce_ = 0;
    bool confirmed_ = false;         // mu_: a packet with the session came from the phone's address
    std::chrono::steady_clock::time_point guess_{};  // mu_: the last wrong session from an unconfirmed peer
    uint32_t video_frame_ = 0;       // mu_
    uint32_t rumble_seq_ = 0;        // mu_
    uint32_t audio_seq_ = 0;         // mu_
    TextPrompt text_;                // mu_
    std::vector<uint8_t> boot_image_;  // mu_
    uint32_t boot_image_id_ = 0;     // mu_
    std::chrono::steady_clock::time_point boot_image_sent_{};  // mu_
    int text_closes_ = 0;            // mu_: closed repeats still due
    std::chrono::steady_clock::time_point text_sent_{};  // mu_
};

}  // namespace remote_pad
