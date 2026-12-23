// The Linux game's GamePad picture end to end over loopback, received and decoded by linux-gamepad's own code.
// Skipped (exit 77) without FFmpeg or an encoder. WWHD_REMOTE_VIDEO_ENCODER chooses the encoder.
#include "remote_pad/h264_encoder.h"
#include "remote_pad/host_video.h"
#include "remote_pad/remote_pad.h"
#include "remote_pad/pairing.h"
#include "remote_pad/protocol.h"
#include "decoder.h"
#include "link.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <dlfcn.h>
#include <netinet/in.h>
#include <set>
#include <sys/socket.h>
#include <unistd.h>

namespace mods { double game_time() { return 0; } }  // (motion.cpp)
static std::mutex g_log_mu;
static std::string g_log;
void log_msg(const char* fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    puts(line);
    std::lock_guard lk(g_log_mu);
    g_log += std::string(line) + "\n";
}
static bool logged(const char* what) {
    std::lock_guard lk(g_log_mu);
    return g_log.find(what) != std::string::npos;
}

// a machine without FFmpeg: this program's dlopen comes before the C library's
static std::atomic<bool> g_no_ffmpeg{false};
extern "C" void* dlopen(const char* name, int flags) noexcept {
    static auto real = reinterpret_cast<void* (*)(const char*, int)>(dlsym(RTLD_NEXT, "dlopen"));
    if (g_no_ffmpeg && name && strstr(name, "libavcodec")) {
        usleep(20000);  // (time for a second picture to wait)
        return nullptr;
    }
    return real(name, flags);
}

using namespace remote_pad;
using Clock = std::chrono::steady_clock;

struct Screen : gamepad::Link::Display {
    std::mutex mu;
    std::condition_variable cv;
    std::deque<gamepad::Frame> frames;
    void reset() override {}
    bool show(gamepad::Frame f) override {
        std::lock_guard lk(mu);
        frames.push_back(std::move(f));
        cv.notify_one();
        return true;
    }
    std::optional<gamepad::Frame> next(int ms = 3000) {
        std::unique_lock lk(mu);
        if (!cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return !frames.empty(); })) return std::nullopt;
        auto f = std::move(frames.front());
        frames.pop_front();
        return f;
    }
};
struct NoPad : gamepad::Link::Source {
    void read(Input&) override {}
    ControllerInfo info() override { return {}; }
};

template <class F> static bool until(F f, int ms = 3000) {
    for (int i = 0; i < ms / 5; i++) {
        if (f()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return f();
}

static std::atomic<int> g_alive{0};  // pictures the encoder still holds
static bool show(int w, int h, uint8_t r, uint8_t g, uint8_t b, bool noise = false) {
    auto px = std::make_shared<std::vector<uint8_t>>(size_t(w) * h * 4);
    static uint32_t seed = 1;
    for (size_t i = 0; i < px->size(); i += 4) {
        const uint8_t n = noise ? uint8_t((seed = seed * 1664525 + 1013904223) >> 28) : 0;
        (*px)[i] = b ^ n; (*px)[i + 1] = g ^ n; (*px)[i + 2] = r ^ n; (*px)[i + 3] = 255;
    }
    g_alive++;
    std::shared_ptr<const void> owner(px.get(), [px](const void*) { g_alive--; });
    return host_video_frame({px->data(), true, w, h, clock_ns(), owner});
}
static int luma(int r, int g, int b) { return int(16.5 + (0.2126 * r + 0.7152 * g + 0.0722 * b) * 219 / 255); }

// this machine's FFmpeg can encode H.264 without a graphics card: then a failure to open one is not a reason to skip
static bool has_software_encoder() {
    for (int major = 63; major >= 58; major--)
        if (void* lib = dlopen(("libavcodec.so." + std::to_string(major)).c_str(), RTLD_NOW)) {
            auto find = reinterpret_cast<const void* (*)(const char*)>(dlsym(lib, "avcodec_find_encoder_by_name"));
            return find && (find("libx264") || find("libopenh264"));
        }
    return false;
}

// a phone that asks for a keyframe before every picture: one at most every 250 ms, and still some
static void test_greedy_phone(const Bytes16& id, const Bytes16& token) {
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(26993);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(s >= 0 && connect(s, reinterpret_cast<sockaddr*>(&to), sizeof to) == 0);
    Hello hello;
    hello.nonce = 77;
    hello.id = id;
    hello.token = token;
    hello.video = true;
    auto out = [&](const std::vector<uint8_t>& b) { assert(::send(s, b.data(), b.size(), 0) == ssize_t(b.size())); };
    uint32_t session = 0;
    std::set<uint32_t> frames, keys;
    auto in = [&] {
        uint8_t b[2048];
        for (ssize_t n; (n = recv(s, b, sizeof b, MSG_DONTWAIT)) > 0;) {
            const auto h = parse_header(b, size_t(n));
            if (h && h->type == kWelcome) session = h->session;
            const auto v = h && h->type == kVideo ? parse_video(b, size_t(n)) : std::nullopt;
            if (v) frames.insert(v->frame);
            if (v && v->key) keys.insert(v->frame);
        }
    };
    out(encode_hello(hello));
    assert(until([&] { in(); return session != 0; }));
    out(encode_controller_info(session, {}));  // as the apps do once they have the Welcome
    assert(until(host_video_wanted));
    const auto t0 = Clock::now();
    for (int i = 0; i < 100; i++) {
        out(encode_keyframe_request(session));
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        assert(show(854, 480, uint8_t(i), 0, 0));
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        in();
    }
    const double s250 = std::chrono::duration<double>(Clock::now() - t0).count() / 0.25;
    printf("%zu pictures, a keyframe asked for each: %zu keyframes\n", frames.size(), keys.size());
    assert(frames.size() > 20 && keys.size() >= 2 && double(keys.size()) <= s250 + 2);
    out(encode_bye(session));
    close(s);
}

int main() {
    assert(!host_video_wanted() && !show(64, 64, 0, 0, 0) && g_alive == 0);  // nobody asks: nothing kept
    std::string why;
    {
        H264Encoder probe;
        if (!probe.open(854, 480, 2'000'000, &why)) {
            assert(!has_software_encoder());
            printf("host_video_test: skipped: %s\n", why.c_str());
            return 77;
        }
        printf("host_video_test: %s\n", probe.name().c_str());
        assert(host_video().supported);
    }
    gamepad::Decoder dec;
    if (!dec.open(&why)) {
        printf("host_video_test: skipped: %s\n", why.c_str());
        return 77;
    }
    // a phone paired before: the game's saved list knows it
    Pairing saved;
    Bytes16 id{}, token{};
    id[0] = 0x42;
    const auto ask = saved.request(id, "Test", 1);
    assert(saved.answer(id, ask.code, 2, &token, nullptr) == Pairing::kPaired);
    setenv("WWHD_REMOTE_PAD", "26993", 1);
    start_from_env();
    load_paired(saved.save());
    assert(!video_wanted());

    NoPad pad;
    Screen screen;
    gamepad::Link link({[](auto, const auto&, int) {}, [](const auto&, const auto&) {}}, &pad, &screen);
    gamepad::Link::Options o;
    o.to = {"127.0.0.1", 26993};
    o.label = "test";
    o.id = id;
    o.token = token;
    link.connect(o);
    assert(until(host_video_wanted));

    gamepad::Picture pic;
    auto decode = [&](const gamepad::Frame& f) {
        const auto au = gamepad::annex_b(f.data);
        bool got = false;
        return au && dec.decode(*au, &pic, &got) && got;  // each frame out at once
    };
    auto shown = [&](int r, int g, int b) {
        const int at = pic.height / 2 * pic.pitch[0] + pic.width / 2;
        return std::abs(pic.plane[0][size_t(at)] - luma(r, g, b)) <= 3;
    };
    // the first frame is a keyframe, the next is not; colours and the picture's time arrive
    const uint64_t before = clock_ns();
    assert(show(854, 480, 255, 0, 0));
    auto f = screen.next();
    assert(f && f->key && f->width == 854 && f->height == 480 && f->time_ns >= before && f->time_ns <= clock_ns());
    assert(decode(*f) && pic.width == 854 && pic.height == 480 && shown(255, 0, 0));
    assert(!host_video().encoder.empty() && host_video().problem.empty() && logged("GamePad screen to the phone"));
    assert(show(854, 480, 0, 255, 0) && (f = screen.next()) && !f->key && decode(*f) && shown(0, 255, 0));
    // a lost piece: the next frame is a keyframe
    link.request_keyframe();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));  // (at most one every 250 ms)
    assert(show(854, 480, 0, 0, 255) && (f = screen.next()) && f->key && decode(*f) && shown(0, 0, 255));
    // another size: a keyframe of that size, for a phone that decodes only from there
    dec.flush();
    assert(show(1280, 720, 128, 128, 128) && (f = screen.next()) && f->key && f->width == 1280 && decode(*f) &&
           pic.width == 1280 && pic.height == 720 && shown(128, 128, 128));
    // two seconds of a busy picture: each arrives and decodes, near the bit rate
    size_t bytes = 0;
    double slowest = 0, total = 0;
    for (int i = 0; i < 120; i++) {
        const auto t0 = Clock::now();
        assert(until([&] { return show(1280, 720, uint8_t(i * 2), 90, 40, true); }) && (f = screen.next()) && !f->key);
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        total += ms;
        slowest = std::max(slowest, ms);
        bytes += f->data.size();
        assert(decode(*f));
    }
    printf("1280x720 noise: %.2f ms from hand-over to arrival (at most %.2f), %.2f Mbit/s at 60 a second\n", total / 120, slowest,
           double(bytes) * 8 / 2 / 1e6);
    assert(double(bytes) * 8 / 2 < 4.6e6 * 1.6);
    // an encoder that is behind: pictures are left out, never queued; what arrives decodes, the newest last
    auto px = std::make_shared<std::vector<uint8_t>>(size_t(1280) * 720 * 4);
    for (int i = 0; i < 200; i++) {
        if (i == 199) px = std::make_shared<std::vector<uint8_t>>(px->size(), uint8_t(255));
        g_alive++;
        assert(host_video_frame({px->data(), true, 1280, 720, clock_ns(), std::shared_ptr<const void>(px.get(), [px](const void*) { g_alive--; })}));
        assert(g_alive <= 2);
    }
    int arrived = 0;
    while ((f = screen.next(300))) arrived++, assert(decode(*f));
    assert(arrived >= 1 && arrived < 200 && shown(255, 255, 255) && g_alive == 0);
    // the phone leaves: the encoder closes and nothing is taken; it comes back: from a keyframe
    link.disconnect();
    assert(until([] { return !host_video_wanted(); }) && !show(854, 480, 1, 1, 1));
    assert(until([] { return host_video().encoder.empty(); }));
    link.connect(o);
    assert(until(host_video_wanted));
    dec.flush();
    assert(show(854, 480, 255, 255, 255) && (f = screen.next()) && f->key && decode(*f) && shown(255, 255, 255));
    // stopped with a picture under way: no thread, no picture left behind; the next picture starts it again
    show(854, 480, 9, 9, 9);
    host_video_stop();
    assert(g_alive == 0 && host_video().encoder.empty());
    host_video_stop();
    // without FFmpeg: no picture, the reason for Settings and the log, and no more pictures asked for
    while (screen.next(100)) {}
    g_no_ffmpeg = true;
    assert(host_video_wanted() && show(854, 480, 0, 0, 0));
    usleep(5000);
    assert(show(854, 480, 0, 0, 0));
    assert(until([] { return !host_video_wanted(); }) && !show(854, 480, 0, 0, 0));
    assert(host_video().problem.find("not installed") != std::string::npos && logged("no picture on the phone: FFmpeg"));
    usleep(150000);
    assert(g_alive == 0 && g_log.find("no picture") == g_log.rfind("no picture"));  // tried once, nothing kept
    assert(!screen.next(100) && status().video);  // (the phone still asks and keeps the rest)
    // a phone that comes back asks again: FFmpeg may be there by now
    g_no_ffmpeg = false;
    link.disconnect();
    assert(until([] { return !video_wanted() && host_video().problem.empty(); }));
    link.connect(o);
    assert(until(host_video_wanted) && show(854, 480, 255, 0, 0) && (f = screen.next()) && f->key);
    link.disconnect();
    assert(until([] { return !video_wanted(); }));
    test_greedy_phone(id, token);
    host_video_stop();
    stop();
    puts("host_video_test: ok");
}
