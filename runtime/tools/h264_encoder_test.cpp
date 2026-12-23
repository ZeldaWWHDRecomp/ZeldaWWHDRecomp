// The parts of the Linux game's GamePad picture that need no FFmpeg: Annex B to the protocol's AVCC, the colour
// conversion, the picture's size, the boot image, and FFmpeg's struct layouts against the headers of this machine.
#include "remote_pad/ffmpeg_abi.h"
#include "remote_pad/h264_encoder.h"
#include "remote_pad/host_video.h"

#ifdef WWHD_HAVE_AVCODEC_HEADERS
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
}
namespace abi = remote_pad::ffmpeg;
constexpr int kMajor = LIBAVCODEC_VERSION_MAJOR;
static_assert(LIBAVUTIL_VERSION_MAJOR == kMajor - 2);
static_assert(offsetof(AVFrame, linesize) == offsetof(abi::Frame, linesize));
static_assert(offsetof(AVFrame, width) == offsetof(abi::Frame, width));
static_assert(offsetof(AVFrame, format) == offsetof(abi::Frame, format));
static_assert(offsetof(AVFrame, pict_type) == offsetof(abi::Frame, pict) + 4 * abi::pict_type(kMajor));
static_assert(offsetof(AVFrame, pts) == offsetof(abi::Frame, pts));
static_assert(offsetof(AVPacket, data) == offsetof(abi::Packet, data));
static_assert(offsetof(AVPacket, size) == offsetof(abi::Packet, size));
static_assert(offsetof(AVBufferRef, data) == offsetof(abi::BufferRef, data));
static_assert(offsetof(AVCodecContext, hw_frames_ctx) == abi::hw_frames_ctx(kMajor));
static_assert(offsetof(AVHWFramesContext, initial_pool_size) == abi::hw_frames(kMajor));
static_assert(offsetof(AVHWFramesContext, sw_format) == abi::hw_frames(kMajor) + offsetof(abi::HwFrames, sw_format));
static_assert(offsetof(AVHWFramesContext, width) == abi::hw_frames(kMajor) + offsetof(abi::HwFrames, width));
static_assert(AV_PICTURE_TYPE_NONE == 0 && AV_PICTURE_TYPE_I == 1);
#endif

#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <cmath>
#include <fstream>
#include <random>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "../third_party/stb/stb_image.h"

void log_msg(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    puts("");
}

static std::vector<uint8_t> g_boot;
namespace remote_pad {
void set_boot_image(std::vector<uint8_t> jpeg) { g_boot = std::move(jpeg); }
bool video_wanted() { return false; }
bool take_keyframe_request() { return false; }
void send_video(const uint8_t*, size_t, bool, uint64_t, uint16_t, uint16_t) {}
}

using namespace remote_pad;
using Bytes = std::vector<uint8_t>;

static std::optional<AccessUnit> au(const Bytes& b) { return access_unit(b.data(), b.size()); }

static void test_access_unit() {
    // a keyframe with 4 and 3-byte start codes and a trailing zero: SPS, PPS, IDR
    auto k = au({0, 0, 0, 1, 0x67, 1, 2, 0, 0, 1, 0x68, 3, 0, 0, 0, 1, 0x65, 9, 0, 0, 3, 1, 0});
    assert(k && k->key && k->sets);
    assert(k->avcc == (Bytes{0, 0, 0, 3, 0x67, 1, 2, 0, 0, 0, 2, 0x68, 3, 0, 0, 0, 6, 0x65, 9, 0, 0, 3, 1}));
    auto p = au({0, 0, 1, 0x41, 7});
    assert(p && !p->key && !p->sets && p->avcc == (Bytes{0, 0, 0, 2, 0x41, 7}));
    // an IDR without its SPS or PPS, or with them after it, is not one a phone can start from
    assert(!au({0, 0, 1, 0x65, 9})->sets && !au({0, 0, 1, 0x67, 1, 0, 0, 1, 0x65, 9})->sets);
    assert(!au({0, 0, 1, 0x65, 9, 0, 0, 1, 0x67, 1, 0, 0, 1, 0x68, 1})->sets);
    // not Annex B: empty, no start code, a start code and nothing, two in a row, AVCC
    assert(!au({}) && !au({0, 0, 0}) && !au({1, 2, 3}) && !au({0, 0, 1}) && !au({0, 0, 1, 0, 0, 1, 0x41}));
    assert(!au({0, 0, 0, 2, 0x41, 7}));
}

static void test_yuv() {
    struct { uint8_t r, g, b; int y, u, v; } colours[] = {  // BT.709, video range
        {0, 0, 0, 16, 128, 128}, {255, 255, 255, 235, 128, 128}, {128, 128, 128, 126, 128, 128},
        {255, 0, 0, 63, 102, 240}, {0, 255, 0, 173, 42, 26}, {0, 0, 255, 32, 240, 118}};
    for (const auto& c : colours)
        for (bool bgra : {false, true}) {
            Bytes px;
            for (int i = 0; i < 4 * 2; i++) for (uint8_t v : {bgra ? c.b : c.r, c.g, bgra ? c.r : c.b, uint8_t(7)}) px.push_back(v);
            Bytes y(16, 0xEE), uv(8, 0xEE);  // rows wider than the picture: the rest stays
            to_yuv420(px.data(), bgra, 4, 2, y.data(), 8, uv.data(), uv.data() + 1, 8, 2);
            for (int i = 0; i < 16; i++) assert(i % 8 < 4 ? y[i] == c.y : y[i] == 0xEE);
            for (int i = 0; i < 8; i++) assert(i < 4 ? uv[i] == (i & 1 ? c.v : c.u) : uv[i] == 0xEE);
            Bytes u(3, 0xEE), v(3, 0xEE);
            to_yuv420(px.data(), bgra, 4, 2, y.data(), 8, u.data(), v.data(), 2, 1);
            assert(u == (Bytes{uint8_t(c.u), uint8_t(c.u), 0xEE}) && v == (Bytes{uint8_t(c.v), uint8_t(c.v), 0xEE}));
        }
}

static void test_size() {
    int w = 0, h = 0;
    assert(host_video_size(854, 480, &w, &h) && w == 854 && h == 480);
    assert(host_video_size(1708, 960, &w, &h) && w == 1280 && h == 720);
    assert(host_video_size(855, 481, &w, &h) && w % 2 == 0 && h % 2 == 0);
    assert(!host_video_size(0, 0, &w, &h) && !host_video_size(1, 480, &w, &h) && !host_video_size(NAN, 480, &w, &h));
    assert(!host_video_size(1e9f, 480, &w, &h) && !host_video_size(4000, 2, &w, &h) && !host_video_size(2, 16000, &w, &h));
}

static void test_bits() {
    assert(host_video_bits(854, 480, nullptr) == 854 * 480 * 5 && host_video_bits(1280, 720, "") == 1280 * 720 * 5);
    assert(host_video_bits(64, 64, "0") == 1'500'000 && host_video_bits(1280, 4096, "x") == 6'000'000);
    assert(host_video_bits(854, 480, "3000") == 3'000'000 && host_video_bits(854, 480, "1") == 100'000);
    for (const char* huge : {"100001", "9223372036854775807", "99999999999999999999999"})
        assert(host_video_bits(854, 480, huge) == 100'000'000);
}

static void test_boot_image() {
    const auto dir = std::filesystem::temp_directory_path() / ("wwhd-boot-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directory(dir);
    const std::string path = (dir / "boot.tga").string();
    auto load = [&](const Bytes& b) {
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
        g_boot.clear();
        load_boot_image(path);
    };
    // 16 x 16, 24 bits, bottom row first: the lower half red, the upper half blue (BGR), a 2-byte id
    Bytes tga = {2, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 16, 0, 24, 0, 'i', 'd'};
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) for (uint8_t v : {y < 8 ? 0 : 255, 0, y < 8 ? 255 : 0}) tga.push_back(v);
    load(tga);
    int w = 0, h = 0, n = 0;
    uint8_t* px = stbi_load_from_memory(g_boot.data(), int(g_boot.size()), &w, &h, &n, 3);
    assert(px && w == 16 && h == 16);
    assert(px[2] > 200 && px[0] < 60 && px[3 * 16 * 15] > 200 && px[3 * 16 * 15 + 2] < 60);
    stbi_image_free(px);
    auto cut = tga;
    cut.pop_back();
    load(cut);
    assert(g_boot.empty());
    auto other = tga;
    for (auto [at, v] : {std::pair{1, 1}, {2, 10}, {16, 16}, {12, 0}, {13, 255}}) {  // palette, RLE, 16 bits, no width, too wide
        other = tga;
        other[size_t(at)] = uint8_t(v);
        load(other);
        assert(g_boot.empty());
    }
    load({1, 2, 3});
    assert(g_boot.empty());
    load_boot_image((dir / "none.tga").string());
    assert(g_boot.empty());
    std::filesystem::remove_all(dir);
}

int main() {
    test_access_unit();
    test_yuv();
    test_size();
    test_bits();
    test_boot_image();
    assert(!host_video_wanted() && !host_video_frame({}));
    puts("h264_encoder_test: ok");
}
