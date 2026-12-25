#include "host_video.h"

#include "h264_encoder.h"
#include "remote_pad.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../../third_party/stb/stb_image_write.h"

void log_msg(const char* fmt, ...);

namespace remote_pad {
namespace {

using Clock = std::chrono::steady_clock;

#if defined(__linux__) && !defined(__ANDROID__)
constexpr bool kSupported = true;
#else
constexpr bool kSupported = false;
#endif

struct Out {
    std::mutex mu;
    std::condition_variable cv;
    std::thread thread;                // mu
    std::optional<HostPicture> next;   // mu: the one waiting (one more is being encoded)
    bool stop = false, running = false;  // mu
    HostVideo state{kSupported, {}, {}};  // mu
    std::atomic<bool> failed{false};   // no encoder: no pictures until the phone asks again
};
Out& out() {
    static Out& o = *new Out;  // (never destroyed: the game leaves by _Exit, with the thread in a driver perhaps)
    return o;
}

struct Stats {  // the log, every 10 s
    Clock::time_point at = Clock::now();
    int frames = 0;
    double encode_ms = 0, max_ms = 0, age_ms = 0;
    size_t bytes = 0;
    void add(double ms, double age, size_t n) {
        frames++; encode_ms += ms; max_ms = std::max(max_ms, ms); age_ms += age; bytes += n;
        const double s = std::chrono::duration<double>(Clock::now() - at).count();
        if (s < 10) return;
        log_msg("[remote video] %.1f pictures/s, encoded in %.2f ms (at most %.2f), sent %.1f ms after their present began, %.2f Mbit/s",
                frames / s, encode_ms / frames, max_ms, age_ms / frames, double(bytes) * 8 / s / 1e6);
        *this = {};
    }
};

void run() {
    Out& o = out();
    H264Encoder enc;
    Stats stats;
    bool key = true;
    Clock::time_point key_at{};
    std::unique_lock lk(o.mu);
    while (!o.stop && video_wanted()) {
        if (!o.next || o.failed) {
            o.next.reset();
            o.cv.wait_for(lk, std::chrono::milliseconds(500));
            continue;
        }
        const HostPicture p = std::move(*o.next);
        o.next.reset();
        lk.unlock();
        if (enc.width() != p.width || enc.height() != p.height || !enc.ready()) {
            std::string why;
            const int64_t bits = host_video_bits(p.width, p.height, getenv("WWHD_REMOTE_VIDEO_KBPS"));
            const bool ok = enc.open(p.width, p.height, bits, &why);
            if (ok) log_msg("[remote video] GamePad screen to the phone: %s, H.264 %dx%d, %.1f Mbit/s", enc.name().c_str(),
                            p.width, p.height, double(bits) / 1e6);
            else log_msg("[remote video] no picture on the phone: %s", why.c_str());
            key = true;
            stats = {};
            lk.lock();
            o.state.encoder = enc.name();
            o.state.problem = why;
            if (!ok) {
                o.failed = true;
                continue;
            }
            lk.unlock();
        }
        const auto t0 = Clock::now();
        // (a phone that asks all the time still gets mostly small pictures)
        if (t0 - key_at >= std::chrono::milliseconds(250) && take_keyframe_request()) key = true;
        const std::string name = enc.name();
        if (const auto au = enc.encode(p.pixels, p.bgra, key)) {
            const auto t1 = Clock::now();
            send_video(au->avcc.data(), au->avcc.size(), au->key, p.time_ns, uint16_t(p.width), uint16_t(p.height));
            if (au->key) key_at = t0;
            key = false;
            const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
            stats.add(ms(t1 - t0), ms(t1.time_since_epoch()) - double(p.time_ns) / 1e6, au->avcc.size());
        } else {
            log_msg("[remote video] %s stopped working: trying another encoder", name.c_str());
        }
        lk.lock();
    }
    lk.unlock();
    enc.close();  // before `running` clears: the renderer joins this thread then
    lk.lock();
    o.next.reset();
    o.running = false;
    o.state = {kSupported, {}, {}};
    o.failed = false;
}

}  // namespace

static std::function<bool(HostPicture)> g_test_sink;  // render thread
void host_video_test_sink(std::function<bool(HostPicture)> sink) { g_test_sink = std::move(sink); }

bool host_video_wanted() {
    if (g_test_sink) return true;
    return kSupported && video_wanted() && !out().failed.load(std::memory_order_relaxed);
}

bool host_video_size(float pw, float ph, int* w, int* h) {
    if (!(pw >= 2) || !(ph >= 2) || pw > 16384 || ph > 16384) return false;
    *w = std::min(int(std::lround(pw / 2)) * 2, 1280);
    *h = int(std::lround(float(*w) * ph / pw / 2)) * 2;
    return *h >= 2 && *h <= 4096;
}

int64_t host_video_bits(int w, int h, const char* kbps) {
    const int64_t asked = kbps ? strtoll(kbps, nullptr, 10) : 0;
    return asked > 0 ? std::clamp<int64_t>(asked, 100, 100'000) * 1000
                     : std::clamp<int64_t>(int64_t(w) * h * 5, 1'500'000, 6'000'000);  // remote_video.mm's
}

bool host_video_frame(HostPicture p) {
    if (g_test_sink) return g_test_sink(std::move(p));
    if (!host_video_wanted()) return false;
    Out& o = out();
    std::lock_guard lk(o.mu);
    o.next = std::move(p);
    if (!o.running) {
        if (o.thread.joinable()) o.thread.join();  // (it left its loop: at most its last few instructions)
        o.running = true;
        o.stop = false;
        o.thread = std::thread(run);
    }
    o.cv.notify_one();
    return true;
}

void host_video_stop() {
    Out& o = out();
    std::thread t;
    {
        std::lock_guard lk(o.mu);
        o.stop = true;
        o.cv.notify_one();
        t = std::move(o.thread);
    }
    if (t.joinable()) t.join();
}

HostVideo host_video() {
    std::lock_guard lk(out().mu);
    return out().state;
}

void load_boot_image(const std::string& tga) {
    std::ifstream f(tga, std::ios::binary);
    std::vector<uint8_t> d(18);
    if (!f.read(reinterpret_cast<char*>(d.data()), 18)) return;
    // no colour map, uncompressed true colour, 24 or 32 bits a pixel (Wind Waker HD's is 24)
    if (d[1] != 0 || d[2] != 2 || (d[16] != 24 && d[16] != 32)) return;
    const size_t w = d[12] | d[13] << 8, h = d[14] | d[15] << 8, bpp = d[16] / 8;
    if (!w || !h || w > 4096 || h > 4096) return;
    f.seekg(d[0], std::ios::cur);
    std::vector<uint8_t> src(w * h * bpp), rgb(w * h * 3);
    if (!f.read(reinterpret_cast<char*>(src.data()), std::streamsize(src.size()))) return;
    const bool top_down = d[17] & 0x20;  // otherwise the first row is the bottom one
    for (size_t y = 0; y < h; y++)
        for (size_t x = 0; x < w; x++) {
            const uint8_t* s = &src[((top_down ? y : h - 1 - y) * w + x) * bpp];
            uint8_t* t = &rgb[(y * w + x) * 3];
            t[0] = s[2]; t[1] = s[1]; t[2] = s[0];
        }
    std::vector<uint8_t> jpeg;
    stbi_write_jpg_to_func([](void* v, void* p, int n) {
        auto& o = *static_cast<std::vector<uint8_t>*>(v);
        o.insert(o.end(), static_cast<uint8_t*>(p), static_cast<uint8_t*>(p) + n);
    }, &jpeg, int(w), int(h), 3, rgb.data(), 85);
    if (jpeg.empty()) return;
    log_msg("[remote video] the GamePad boot image for the phone: %zux%zu, %zu KB", w, h, jpeg.size() >> 10);
    set_boot_image(std::move(jpeg));
}

}  // namespace remote_pad
