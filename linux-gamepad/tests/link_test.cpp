// wwhd-gamepad's link over loopback UDP: against the game's own server (runtime/src/remote_pad/server.cpp),
// and against a fake game that sends what a real one never would.
#include "link.h"
#include "remote_pad/pairing.h"
#include "remote_pad/server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <cmath>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

void log_msg(const char* fmt, ...) {  // the server's log
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

using namespace gamepad;
using namespace remote_pad;
using State = Link::State;

struct Pad : Link::Source {
    std::mutex mu;
    Input now;
    void read(Input& in) override {
        std::lock_guard lk(mu);
        const auto seq = in.seq;
        const auto t = in.time_ns;
        in = now;
        in.seq = seq;
        in.time_ns = t;
    }
    ControllerInfo info() override { return {"Test pad", "", "", {"Button A", "Button B", "Button X", "Button Y"}}; }
};

// what the link reported, waited on
struct Seen {
    std::mutex mu;
    std::condition_variable cv;
    std::vector<std::pair<State, std::string>> states;
    std::vector<int> attempts;
    std::optional<Bytes16> token;
    std::string label;
    Link::Callbacks callbacks() {
        return {[this](State s, const std::string& text, int a) {
                    std::lock_guard lk(mu);
                    states.emplace_back(s, text);
                    attempts.push_back(a);
                    cv.notify_all();
                },
                [this](const std::string& l, const Bytes16& t) {
                    std::lock_guard lk(mu);
                    label = l;
                    token = t;
                    cv.notify_all();
                }};
    }
    bool wait(State s, int ms = 3000) {
        std::unique_lock lk(mu);
        return cv.wait_for(lk, std::chrono::milliseconds(ms), [&] {
            for (auto& x : states) if (x.first == s) return true;
            return false;
        });
    }
    bool has(State s) {
        std::lock_guard lk(mu);
        for (auto& x : states) if (x.first == s) return true;
        return false;
    }
    std::string text(State s) {
        std::lock_guard lk(mu);
        for (auto& x : states) if (x.first == s) return x.second;
        return {};
    }
    State last() {
        std::lock_guard lk(mu);
        return states.back().first;
    }
};

static bool until(const std::function<bool()>& f, int ms = 3000) {
    for (int i = 0; i < ms / 5; i++) {
        if (f()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return f();
}

static Link::Options to(uint16_t port) {
    Link::Options o;
    o.to = {"127.0.0.1", port};
    o.label = "127.0.0.1:" + std::to_string(port);
    o.device = "Test Ally";
    o.controller = "Test pad";
    o.id[0] = 0x42;
    return o;
}

// controls and touch reach the game's server: Hello, Welcome, ControllerInfo, Input (now and on a change), Bye
static void test_against_server() {
    std::atomic<int> connects{0}, inputs{0};
    std::atomic<uint32_t> buttons{0};
    std::mutex why_mu;
    std::string why;
    Server server({[&](const Server::Snapshot&) { connects++; },
                   [&](const Input& in) { inputs++; buttons = in.buttons; },
                   [&](const std::string& w) { std::lock_guard lk(why_mu); why = w; }},
                  "Test-Mac");
    assert(server.start(0));
    Pad pad;
    pad.now.controller = true;
    pad.now.lx = 0.5f;
    pad.now.touch = true;
    pad.now.tx = 0.25f;
    pad.now.ty = 0.75f;
    Seen seen;
    Link link(seen.callbacks(), &pad);
    link.connect(to(server.port()));
    assert(seen.wait(State::kConnected) && seen.text(State::kConnected) == "Test-Mac");
    assert(until([&] { return inputs > 5; }));
    const auto snap = server.snapshot();
    assert(snap.connected && snap.device == "Test Ally" && snap.controller == "Test pad");
    assert(until([&] { return server.snapshot().info.name == "Test pad"; }));
    assert(server.snapshot().info.faces[0] == "Button A");
    assert(std::fabs(server.snapshot().input.lx - 0.5f) < 1e-3f);
    const auto in = server.snapshot().input;
    assert(in.touch && std::fabs(in.tx - 0.25f) < 1e-3f && std::fabs(in.ty - 0.75f) < 1e-3f);
    // the server's inputs come about every 8 ms: in 400 ms, about 50
    const int before = inputs;
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const int got = inputs - before;
    assert(got > 30 && got < 80);
    link.disconnect();  // says Bye
    assert(until([&] { return !server.snapshot().connected; }, 1000));
    {
        std::lock_guard lk(why_mu);
        assert(why == "it said goodbye");
    }
    assert(connects == 1);
    server.stop();
}

// a change goes out at once, not at the next tick: with ticks 600 ms apart it still arrives within 100 ms
static void test_change_at_once() {
    std::atomic<uint32_t> buttons{0};
    Server server({nullptr, [&](const Input& in) { buttons = in.buttons; }}, "Test-Mac");
    assert(server.start(0));
    Pad pad;
    pad.now.controller = true;  // (without one the protocol sends no buttons)
    Seen seen;
    Link link(seen.callbacks(), &pad);
    auto o = to(server.port());
    o.tick_ns = 600'000'000;
    link.connect(o);
    assert(seen.wait(State::kConnected));
    std::this_thread::sleep_for(std::chrono::milliseconds(150));  // just after a tick's input
    {
        std::lock_guard lk(pad.mu);
        pad.now.buttons = kA | kDUp;
    }
    link.input_changed();
    assert(until([&] { return buttons == (kA | kDUp); }, 100));
    link.disconnect();
    server.stop();
}

// what the link hands on of the picture
struct Screen : Link::Display {
    std::mutex mu;
    std::vector<Frame> frames;
    std::atomic<int> resets{0};
    std::atomic<bool> refuse{false};
    void reset() override { resets++; }
    bool show(Frame f) override {
        std::lock_guard lk(mu);
        frames.push_back(std::move(f));
        return !refuse;
    }
    size_t count() {
        std::lock_guard lk(mu);
        return frames.size();
    }
};

// the picture from the game's server: asked for in the Hello, a frame of several pieces arrives whole, and a
// frame the screen could not show asks for a keyframe
static void test_picture_from_server() {
    std::atomic<int> keyframes{0};
    Server server({nullptr, nullptr, nullptr, [&] { keyframes++; }}, "Test-Mac");
    assert(server.start(0));
    Pad pad;
    Seen seen;
    Screen screen;
    Link link(seen.callbacks(), &pad, &screen);
    link.connect(to(server.port()));
    assert(seen.wait(State::kConnected));
    assert(until([&] { return server.snapshot().video; }) && screen.resets == 1);
    std::vector<uint8_t> avcc(3000);  // three pieces
    for (size_t i = 0; i < avcc.size(); i++) avcc[i] = uint8_t(i * 7);
    assert(until([&] { return server.send_video(avcc.data(), avcc.size(), true, 1234, 854, 480); }));
    assert(until([&] { return screen.count() == 1; }));
    {
        std::lock_guard lk(screen.mu);
        const Frame& f = screen.frames[0];
        assert(f.data == avcc && f.key && f.time_ns == 1234 && f.width == 854 && f.height == 480);
    }
    assert(keyframes == 0);
    {
        std::lock_guard lk(screen.mu);
        const uint64_t now = clock_ns();
        assert(screen.frames[0].arrived_ns > 0 && screen.frames[0].arrived_ns <= now);
    }
    // the computer's clock from the pings: the same machine here, so within a few milliseconds of none
    assert(until([&] { return link.computer_clock_offset().has_value(); }, 2000));
    assert(std::llabs(*link.computer_clock_offset()) < 5'000'000);
    screen.refuse = true;  // the decoder could not take it
    assert(server.send_video(avcc.data(), 100, false, 1235, 854, 480));
    assert(until([&] { return keyframes == 1; }));
    link.disconnect();
    server.stop();
}

// pairing: the code the computer shows, a wrong one first; the token comes back and the next Hello is welcomed
static void test_pairing() {
    Pairing pr;
    std::atomic<uint32_t> code{0};
    Server::Callbacks cb;
    cb.pairing = [&](const std::string& name, uint32_t c) { assert(name == "Test Ally"); code = c; };
    Server server(cb, "Test-Mac", &pr);
    assert(server.start(0));
    Pad pad;
    Seen seen;
    Link link(seen.callbacks(), &pad);
    auto o = to(server.port());
    link.connect(o);
    assert(seen.wait(State::kEnterCode) && code != 0);
    link.submit_code((code + 1) % 1'000'000);
    assert(seen.wait(State::kWrongCode));
    {
        std::lock_guard lk(seen.mu);
        assert(seen.attempts.back() == 2);
    }
    link.submit_code(code);
    assert(seen.wait(State::kConnected));
    assert(seen.token && seen.label == o.label && pr.trusted(o.id, *seen.token));
    link.disconnect();
    // with the token, the next connection is welcomed at once: no code
    const uint32_t first = code;
    Seen again;
    Link second(again.callbacks(), &pad);
    o.token = *seen.token;
    second.connect(o);
    assert(again.wait(State::kConnected) && !again.has(State::kEnterCode) && code == first);
    second.disconnect();
    server.stop();
}

// the game goes away: LOST after its silence, then Hello again; nothing listening: FAILED with what to check
static void test_lost_and_no_answer() {
    Server server({}, "Test-Mac");
    assert(server.start(0));
    Pad pad;
    Seen seen;
    Link link(seen.callbacks(), &pad);
    auto o = to(server.port());
    o.lost_ns = 300'000'000;
    link.connect(o);
    assert(seen.wait(State::kConnected));
    server.stop();
    assert(seen.wait(State::kLost, 2000));
    link.disconnect();
    // the same port, nothing on it now: the computer refuses (ICMP), so the game is the one not answering
    Seen none;
    Link nobody(none.callbacks(), &pad);
    o.answer_ns = 400'000'000;
    nobody.connect(o);
    assert(none.wait(State::kFailed, 3000));
    assert(none.text(State::kFailed).find("does not answer on UDP port") != std::string::npos);
    nobody.disconnect();
}

// A fake game on a socket of its own: what it gets, and what it sends that the link must not take
struct FakeGame {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in me{}, peer{};
    socklen_t peer_len = sizeof peer;
    FakeGame() {
        me.sin_family = AF_INET;
        me.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        assert(bind(s, reinterpret_cast<sockaddr*>(&me), sizeof me) == 0);
        socklen_t l = sizeof me;
        getsockname(s, reinterpret_cast<sockaddr*>(&me), &l);
        timeval tv{0, 200'000};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    }
    ~FakeGame() { close(s); }
    uint16_t port() const { return ntohs(me.sin_port); }
    // the next datagram of this type (others are skipped)
    std::optional<std::vector<uint8_t>> next(uint8_t type, int tries = 20) {
        uint8_t b[2048];
        for (int i = 0; i < tries; i++) {
            peer_len = sizeof peer;
            const ssize_t n = recvfrom(s, b, sizeof b, 0, reinterpret_cast<sockaddr*>(&peer), &peer_len);
            if (n <= 0) continue;
            const auto h = parse_header(b, size_t(n));
            if (h && h->type == type) return std::vector<uint8_t>(b, b + n);
        }
        return std::nullopt;
    }
    void send(const std::vector<uint8_t>& p) { sendto(s, p.data(), p.size(), 0, reinterpret_cast<sockaddr*>(&peer), peer_len); }
};

static void test_hostile() {
    FakeGame game;
    Pad pad;
    Seen seen;
    Link link(seen.callbacks(), &pad);
    link.connect(to(game.port()));
    const auto hello = game.next(kHello);
    assert(hello);
    const auto h = parse_hello(hello->data(), hello->size());
    assert(h && h->nonce != 0 && h->device == "Test Ally" && h->id[0] == 0x42);
    // another nonce, session 0, garbage, a cut Welcome: none is a Welcome to this link
    game.send(encode_welcome(5, {h->nonce + 1, "Evil"}));
    game.send(encode_welcome(0, {h->nonce, "Evil"}));
    game.send({'W', 'W', 'G', 'P', 1, 0});
    auto w = encode_welcome(5, {h->nonce, "Evil"});
    w.resize(w.size() - 3);
    game.send(w);
    game.send(encode_pairing({h->nonce + 1, kEnterCode, 3}));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    assert(!seen.has(State::kConnected) && !seen.has(State::kEnterCode));
    // the right nonce from another socket on the same machine: the link's socket is connected, so it never
    // sees it
    {
        int other = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        dst.sin_port = htons(link.local_port());
        const auto p = encode_welcome(9, {h->nonce, "Spoof"});
        assert(link.local_port() != 0);
        sendto(other, p.data(), p.size(), 0, reinterpret_cast<sockaddr*>(&dst), sizeof dst);
        close(other);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        assert(!seen.has(State::kConnected));
    }
    // the real Welcome; the computer's name is shown without its control characters
    game.send(encode_welcome(5, {h->nonce, "Mac\x1b[31m\n"}));
    assert(seen.wait(State::kConnected) && seen.text(State::kConnected) == "Mac[31m");
    // in the session another session id is not taken: inputs keep session 5
    game.send(encode_welcome(6, {h->nonce, "Other"}));
    for (int i = 0; i < 5; i++) {
        const auto in = game.next(kInput);
        assert(in && parse_header(in->data(), in->size())->session == 5);
    }
    // a Pairing or a version change in the session is not the game's: ignored
    game.send(encode_pairing({h->nonce, kEnterCode, 3}));
    auto v2 = encode_welcome(5, {h->nonce, "x"});
    v2[4] = 2;
    game.send(v2);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    assert(!seen.has(State::kEnterCode) && !seen.has(State::kFailed));
    link.disconnect();
    assert(game.next(kBye));
}

// the picture from a fake game: a lost piece asks for a keyframe (not more than every 250 ms); a piece of another
// session, or past the bounds, is not taken
static void test_picture_hostile() {
    FakeGame game;
    Pad pad;
    Seen seen;
    Screen screen;
    Link link(seen.callbacks(), &pad, &screen);
    link.connect(to(game.port()));
    const auto hello = game.next(kHello);
    assert(hello && parse_header(hello->data(), hello->size())->flags & kWantsVideo);
    assert(!(parse_header(hello->data(), hello->size())->flags & kWantsAudio));  // no speaker: the computer keeps it
    const uint32_t nonce = parse_hello(hello->data(), hello->size())->nonce;
    game.send(encode_welcome(5, {nonce, "Mac"}));
    assert(seen.wait(State::kConnected));
    game.send(encode_audio(5, 1, nullptr, 144));  // sound it did not ask for, with no sink to take it: no crash
    const std::vector<uint8_t> one(100, 1);
    // a whole keyframe, then frame 2 loses its second piece: frame 3 asks for a keyframe
    game.send(encode_video(5, 1, true, 1, 854, 480, one.data(), one.size())[0]);
    assert(until([&] { return screen.count() == 1; }));
    const auto two = encode_video(5, 2, false, 2, 854, 480, std::vector<uint8_t>(2000, 2).data(), 2000);
    assert(two.size() == 2);
    game.send(two[0]);
    game.send(encode_video(5, 3, false, 3, 854, 480, one.data(), one.size())[0]);
    assert(game.next(kKeyframe));
    // within 250 ms another loss asks no more
    game.send(encode_video(5, 5, false, 5, 854, 480, one.data(), one.size())[0]);
    assert(!game.next(kKeyframe, 1));
    // another session's frame, a frame with 65535 pieces, a zero-sized picture: none reaches the screen
    game.send(encode_video(6, 10, true, 10, 854, 480, one.data(), one.size())[0]);
    auto many = encode_video(5, 11, true, 11, 854, 480, one.data(), one.size())[0];
    many[kHeaderSize + 6] = 0xFF;  // count u16
    many[kHeaderSize + 7] = 0xFF;
    game.send(many);
    game.send(encode_video(5, 12, true, 12, 0, 0, one.data(), one.size())[0]);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    assert(screen.count() == 1);
    // the next keyframe shows again
    game.send(encode_video(5, 13, true, 13, 854, 480, one.data(), one.size())[0]);
    assert(until([&] { return screen.count() == 2; }));
    // a computer whose clock is 1 s ahead: answered pings say so; another session's answer is not taken
    assert(!link.computer_clock_offset());
    const auto ping = game.next(kPing);
    assert(ping);
    const uint64_t phone = *parse_ping(ping->data(), ping->size());
    game.send(encode_pong(6, {phone, phone + 9'000'000'000ULL}));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    assert(!link.computer_clock_offset());
    // (its answer half way through the round trip, as on a network with the same delay each way)
    game.send(encode_pong(5, {phone, phone + (clock_ns() - phone) / 2 + 1'000'000'000ULL}));
    assert(until([&] { return link.computer_clock_offset().has_value(); }, 1000));
    assert(std::llabs(*link.computer_clock_offset() - 1'000'000'000LL) < 20'000'000);
    link.disconnect();
}

// what the link hands on of the GamePad speaker: each piece's sequence number and samples (none: silent)
struct Ears : Link::Sound {
    std::mutex mu;
    std::vector<std::pair<uint32_t, std::vector<int16_t>>> pieces;
    std::atomic<int> resets{0};
    void reset() override { resets++; }
    void push(const AudioPiece& p) override {
        std::vector<int16_t> lr;
        for (int i = 0; !p.silent && i < 2 * p.frames; i++) lr.push_back(int16_t(uint16_t(p.data[2 * i] | (p.data[2 * i + 1] << 8))));
        std::lock_guard lk(mu);
        pieces.emplace_back(p.seq, std::move(lr));
    }
    size_t count() {
        std::lock_guard lk(mu);
        return pieces.size();
    }
};

// the GamePad speaker from the game's server: asked for in the Hello only with a speaker, its samples as sent;
// without one the computer keeps it
static void test_sound_from_server() {
    std::vector<int16_t> lr(288);
    for (size_t i = 0; i < lr.size(); i++) lr[i] = int16_t(int(i) * 100 - 14000);
    {
        Server server({nullptr}, "Test-Mac");
        assert(server.start(0));
        Pad pad;
        Seen seen;
        Ears ears;
        Link link(seen.callbacks(), &pad, nullptr, &ears);
        link.connect(to(server.port()));
        assert(seen.wait(State::kConnected));
        assert(until([&] { return server.snapshot().audio; }) && !server.snapshot().video && ears.resets == 1);
        assert(until([&] { return server.send_audio(lr.data(), 144); }));
        assert(until([&] { return ears.count() == 1; }));
        {
            std::lock_guard lk(ears.mu);
            assert(ears.pieces[0].second == lr);
        }
        link.disconnect();
        server.stop();
    }
    Server server({nullptr}, "Test-Mac");
    assert(server.start(0));
    Pad pad;
    Seen seen;
    Link link(seen.callbacks(), &pad);
    link.connect(to(server.port()));
    assert(seen.wait(State::kConnected));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    assert(!server.snapshot().audio && !server.send_audio(lr.data(), 144));
    link.disconnect();
    server.stop();
}

// what a game, or something else on the network, could send as sound: only the session's own whole pieces
static void test_sound_hostile() {
    FakeGame game;
    Pad pad;
    Seen seen;
    Ears ears;
    Link link(seen.callbacks(), &pad, nullptr, &ears);
    link.connect(to(game.port()));
    const auto hello = game.next(kHello);
    assert(hello);
    const uint8_t flags = parse_header(hello->data(), hello->size())->flags;
    assert((flags & kWantsAudio) && !(flags & kWantsVideo));
    const uint32_t nonce = parse_hello(hello->data(), hello->size())->nonce;
    const std::vector<int16_t> lr(288, 7);
    game.send(encode_audio(5, 1, lr.data(), 144));  // before any session
    game.send(encode_audio(0, 1, lr.data(), 144));  // ... even one naming no session
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    assert(ears.count() == 0);
    game.send(encode_welcome(5, {nonce, "Mac"}));
    assert(seen.wait(State::kConnected) && until([&] { return ears.resets == 1; }));
    game.send(encode_audio(6, 2, lr.data(), 144));  // another session's
    auto cut = encode_audio(5, 3, lr.data(), 144);
    cut.pop_back();  // a sample short
    game.send(cut);
    auto many = encode_audio(5, 4, nullptr, 1);
    many[kAudioHeaderSize - 2] = uint8_t((kMaxAudioFrames + 1) & 0xFF);  // frames u16: one more than fits
    many[kAudioHeaderSize - 1] = uint8_t((kMaxAudioFrames + 1) >> 8);
    game.send(many);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    assert(ears.count() == 0);
    // the session's own pieces, with samples and silent
    game.send(encode_audio(5, 5, lr.data(), 144));
    game.send(encode_audio(5, 6, nullptr, 144));
    assert(until([&] { return ears.count() == 2; }));
    {
        std::lock_guard lk(ears.mu);
        assert(ears.pieces[0].first == 5 && ears.pieces[0].second == lr);
        assert(ears.pieces[1].first == 6 && ears.pieces[1].second.empty());
    }
    link.disconnect();
}

// a game that speaks another protocol version: FAILED at once, saying which side to update
static void test_version() {
    for (const uint8_t v : {uint8_t(2), uint8_t(0)}) {
        FakeGame game;
        Pad pad;
        Seen seen;
        Link link(seen.callbacks(), &pad);
        link.connect(to(game.port()));
        const auto hello = game.next(kHello);
        assert(hello);
        auto w = encode_welcome(5, {parse_hello(hello->data(), hello->size())->nonce, "Mac"});
        w[4] = v;
        game.send(w);
        assert(seen.wait(State::kFailed, 1000));
        assert(seen.text(State::kFailed).find(v > 1 ? "Update this app" : "Update the game") != std::string::npos);
        link.disconnect();
    }
}

int main() {
    test_against_server();
    test_change_at_once();
    test_pairing();
    test_lost_and_no_answer();
    test_hostile();
    test_picture_from_server();
    test_picture_hostile();
    test_sound_from_server();
    test_sound_hostile();
    test_version();
    puts("gamepad_link_test: ok");
    return 0;
}
