#include "h264_encoder.h"

#include <algorithm>
#include <cstring>

#if defined(__linux__) && !defined(__ANDROID__) && defined(__LP64__)
#define WWHD_FFMPEG_ENCODER 1
#include "ffmpeg_abi.h"

#include <cstdlib>
#include <dlfcn.h>
#include <set>
#include <unistd.h>
#endif

namespace remote_pad {

std::optional<AccessUnit> access_unit(const uint8_t* d, size_t size) {
    AccessUnit au;
    bool sps = false, pps = false;
    auto start = [&](size_t at) { return at + 3 <= size && d[at] == 0 && d[at + 1] == 0 && d[at + 2] == 1; };
    size_t at = 0;
    while (at < size && !start(at)) if (d[at++] != 0) return std::nullopt;
    if (at >= size) return std::nullopt;
    au.avcc.reserve(size + 16);
    while (at < size) {
        at += 3;
        size_t end = at;
        while (end < size && !start(end)) end++;
        const size_t next = end;
        while (end > at && d[end - 1] == 0) end--;  // a 4-byte start code's first 0, trailing zeros
        if (end == at) return std::nullopt;
        const int type = d[at] & 31;
        if (type == 7) sps = true;
        else if (type == 8) pps = true;
        else if (type == 5 && !au.key) au.key = true, au.sets = sps && pps;
        const auto n = uint32_t(end - at);
        for (int s = 24; s >= 0; s -= 8) au.avcc.push_back(uint8_t(n >> s));
        au.avcc.insert(au.avcc.end(), d + at, d + end);
        at = next;
    }
    return au;
}

void to_yuv420(const uint8_t* px, bool bgra, int w, int h, uint8_t* y, int y_pitch, uint8_t* u, uint8_t* v, int uv_pitch,
               int step) {
    const int ri = bgra ? 2 : 0, bi = 2 - ri;
    const size_t row = size_t(w) * 4;
    for (int j = 0; j < h; j++) {
        const uint8_t* s = px + size_t(j) * row;
        uint8_t* o = y + ptrdiff_t(j) * y_pitch;
        for (int i = 0; i < w; i++)
            o[i] = uint8_t((11966 * s[4 * i + ri] + 40254 * s[4 * i + 1] + 4064 * s[4 * i + bi] + (16 << 16) + 32768) >> 16);
    }
    for (int j = 0; j < h / 2; j++) {
        const uint8_t *s = px + size_t(j) * 2 * row, *t = s + row;
        uint8_t *ou = u + ptrdiff_t(j) * uv_pitch, *ov = v + ptrdiff_t(j) * uv_pitch;
        for (int i = 0; i < w / 2; i++) {
            auto sum = [&](int c) { return s[8 * i + c] + s[8 * i + 4 + c] + t[8 * i + c] + t[8 * i + 4 + c]; };
            const int r = sum(ri), g = sum(1), b = sum(bi);
            ou[i * step] = uint8_t((-6596 * r - 22189 * g + 28785 * b + (128 << 18) + (1 << 17)) >> 18);
            ov[i * step] = uint8_t((28785 * r - 26145 * g - 2640 * b + (128 << 18) + (1 << 17)) >> 18);
        }
    }
}

#ifdef WWHD_FFMPEG_ENCODER

namespace {

using ffmpeg::BufferRef;
using ffmpeg::Frame;
using ffmpeg::Packet;

struct Lib {
    void* so = nullptr;
    int major = 0;
#define WWHD_FUNCTIONS(X) \
    X(unsigned, avcodec_version, ()) X(unsigned, avutil_version, ()) X(void, av_log_set_level, (int)) \
    X(const void*, avcodec_find_encoder_by_name, (const char*)) X(void*, avcodec_alloc_context3, (const void*)) \
    X(int, avcodec_open2, (void*, const void*, void**)) X(void, avcodec_free_context, (void**)) \
    X(int, avcodec_send_frame, (void*, const Frame*)) X(int, avcodec_receive_packet, (void*, Packet*)) \
    X(Packet*, av_packet_alloc, ()) X(void, av_packet_free, (Packet**)) X(void, av_packet_unref, (Packet*)) \
    X(Frame*, av_frame_alloc, ()) X(void, av_frame_free, (Frame**)) X(void, av_frame_unref, (Frame*)) X(int, av_frame_get_buffer, (Frame*, int)) \
    X(int, av_frame_make_writable, (Frame*)) X(int, av_opt_set, (void*, const char*, const char*, int)) \
    X(int, av_get_pix_fmt, (const char*)) X(int, av_hwdevice_find_type_by_name, (const char*)) \
    X(int, av_hwdevice_ctx_create, (BufferRef**, int, const char*, void*, int)) \
    X(BufferRef*, av_hwframe_ctx_alloc, (BufferRef*)) X(int, av_hwframe_ctx_init, (BufferRef*)) \
    X(int, av_hwframe_get_buffer, (BufferRef*, Frame*, int)) X(int, av_hwframe_transfer_data, (Frame*, const Frame*, int)) \
    X(BufferRef*, av_buffer_ref, (const BufferRef*)) X(void, av_buffer_unref, (BufferRef**))
#define X(ret, name, args) ret(*name) args = nullptr;
    WWHD_FUNCTIONS(X)
#undef X

    bool load(std::string* why) {
        for (int m = ffmpeg::kNewest; m >= ffmpeg::kOldest && !so; m--)
            if ((so = dlopen(("libavcodec.so." + std::to_string(m)).c_str(), RTLD_NOW | RTLD_LOCAL))) major = m;
        if (!so) {
            *why = "FFmpeg's libavcodec is not installed (FFmpeg 4.4 to 9)";
            return false;
        }
        bool all = true;
        // libavutil's functions too: dlsym also looks in the libraries this one was linked with
#define X(ret, name, args) all = (name = reinterpret_cast<decltype(name)>(dlsym(so, #name))) && all;
        WWHD_FUNCTIONS(X)
#undef X
        if (!all || int(avcodec_version() >> 16) != major || int(avutil_version() >> 16) != major - 2) {
            *why = "the installed FFmpeg (libavcodec " + std::to_string(major) + ") is not one the game knows";
            return false;
        }
        av_log_set_level(-8);  // an encoder that does not open is tried and passed over: no errors on the terminal
        return true;
    }
};

struct Candidate { const char *codec, *device; bool low_power; };

}  // namespace

struct H264Encoder::Impl {
    Lib lib;
    bool loaded = false;
    std::set<std::string> failed;  // names that stopped working while in use
    std::string name;
    int width = 0, height = 0;
    void* ctx = nullptr;
    Frame *sw = nullptr, *hw = nullptr;
    Packet* pkt = nullptr;
    BufferRef *device = nullptr, *frames = nullptr;
    int64_t pts = 0;

    ~Impl() { close(); }  // (the library stays loaded: drivers leave threads and thread-local data behind)

    void close() {
        if (!loaded) return;
        lib.avcodec_free_context(&ctx);
        lib.av_frame_free(&sw);
        lib.av_frame_free(&hw);
        lib.av_packet_free(&pkt);
        lib.av_buffer_unref(&frames);
        lib.av_buffer_unref(&device);
        name.clear();
        width = height = 0;
        pts = 0;
    }

    bool set(const char* key, const std::string& value) { return lib.av_opt_set(ctx, key, value.c_str(), 1) >= 0; }

    bool open_vaapi(const Candidate& c, int w, int h) {
        const int type = lib.av_hwdevice_find_type_by_name("vaapi"), surface = lib.av_get_pix_fmt("vaapi");
        if (!type || surface < 0 || lib.av_hwdevice_ctx_create(&device, type, c.device, nullptr, 0) < 0) return false;
        if (!(frames = lib.av_hwframe_ctx_alloc(device))) return false;
        *reinterpret_cast<ffmpeg::HwFrames*>(frames->data + ffmpeg::hw_frames(lib.major)) =
            {4, surface, lib.av_get_pix_fmt("nv12"), w, h};
        if (lib.av_hwframe_ctx_init(frames) < 0 || !(hw = lib.av_frame_alloc())) return false;
        BufferRef* ref = lib.av_buffer_ref(frames);
        if (!ref) return false;
        memcpy(static_cast<uint8_t*>(ctx) + ffmpeg::hw_frames_ctx(lib.major), &ref, sizeof ref);  // (the context's now)
        if (c.low_power) set("low_power", "1");
        set("async_depth", "1");
        return true;
    }

    bool open(const Candidate& c, int w, int h, int64_t bits) {
        const void* codec = lib.avcodec_find_encoder_by_name(c.codec);
        if (!codec || !(ctx = lib.avcodec_alloc_context3(codec))) return false;
        const std::string size = std::to_string(w) + "x" + std::to_string(h);
        const bool vaapi = !strcmp(c.codec, "h264_vaapi"), planar = !strcmp(c.codec, "libopenh264");
        // The rate is per frame at 60 a second, peaks at most 1.5 times the average (remote_video.mm says why). The
        // pixels are sRGB, so the stream says so (transfer 13): tagged BT.709 the phone shows them darker.
        if (!set("video_size", size) || !set("pixel_format", vaapi ? "vaapi" : planar ? "yuv420p" : "nv12") ||
            !set("time_base", "1/60") || !set("b", std::to_string(bits)) || !set("bf", "0") || !set("g", "600"))
            return false;
        set("maxrate", std::to_string(bits * 3 / 2));
        set("bufsize", std::to_string(bits));
        set("color_range", "tv");
        set("colorspace", "bt709");
        set("color_primaries", "bt709");
        set("color_trc", "iec61966-2-1");
        set("threads", "1");
        set("forced-idr", "1");
        if (!strcmp(c.codec, "h264_nvenc")) {
            set("preset", "p2");
            set("tune", "ull");
            set("zerolatency", "1");
            set("delay", "0");
        } else if (!strcmp(c.codec, "libx264")) {
            set("preset", "superfast");
            set("tune", "zerolatency");
            set("x264-params", "scenecut=0");  // keyframes only when asked for
        }
        if (vaapi && !open_vaapi(c, w, h)) return false;
        if (lib.avcodec_open2(ctx, codec, nullptr) < 0) return false;
        if (!(sw = lib.av_frame_alloc()) || !(pkt = lib.av_packet_alloc())) return false;
        sw->width = w;
        sw->height = h;
        sw->format = lib.av_get_pix_fmt(planar ? "yuv420p" : "nv12");
        if (lib.av_frame_get_buffer(sw, 0) < 0) return false;
        width = w;
        height = h;
        // a keyframe with its SPS and PPS at once, and a frame after it: what the phone needs, on this device
        const std::vector<uint8_t> black(size_t(w) * h * 4, 0);
        const auto key = encode(black.data(), false, true), next = encode(black.data(), false, false);
        const auto again = encode(black.data(), false, true);
        return key && key->key && key->sets && next && !next->key && again && again->key && again->sets;
    }

    std::optional<AccessUnit> encode(const uint8_t* px, bool bgra, bool key) {
        if (lib.av_frame_make_writable(sw) < 0) return std::nullopt;
        const bool nv12 = !sw->data[2];
        to_yuv420(px, bgra, width, height, sw->data[0], sw->linesize[0], sw->data[1], nv12 ? sw->data[1] + 1 : sw->data[2],
                  sw->linesize[1], nv12 ? 2 : 1);
        Frame* f = sw;
        if (hw) {
            if (lib.av_hwframe_get_buffer(frames, hw, 0) < 0) return std::nullopt;
            if (lib.av_hwframe_transfer_data(hw, sw, 0) < 0) {
                lib.av_frame_unref(hw);  // get_buffer overwrites what a frame still holds
                return std::nullopt;
            }
            f = hw;
        }
        f->pict[ffmpeg::pict_type(lib.major)] = key ? 1 : 0;  // AV_PICTURE_TYPE_I, _NONE
        f->pts = pts++;
        const int sent = lib.avcodec_send_frame(ctx, f);
        if (hw) lib.av_frame_unref(hw);  // the surface back to its pool once the encoder is done with it
        if (sent < 0 || lib.avcodec_receive_packet(ctx, pkt) < 0) return std::nullopt;
        auto au = access_unit(pkt->data, size_t(std::max(pkt->size, 0)));
        lib.av_packet_unref(pkt);
        if (au && au->key && !au->sets) return std::nullopt;
        return au;
    }
};

H264Encoder::H264Encoder() : impl_(std::make_unique<Impl>()) {}
H264Encoder::~H264Encoder() = default;

bool H264Encoder::open(int width, int height, int64_t bits, std::string* why) {
    Impl& m = *impl_;
    m.close();
    if (!m.loaded && !(m.loaded = m.lib.load(why))) return false;
    std::vector<std::string> nodes;
    for (int i = 128; i < 144; i++)
        if (const std::string n = "/dev/dri/renderD" + std::to_string(i); access(n.c_str(), R_OK | W_OK) == 0) nodes.push_back(n);
    std::vector<Candidate> all;
    for (const auto& n : nodes) {
        all.push_back({"h264_vaapi", n.c_str(), false});
        all.push_back({"h264_vaapi", n.c_str(), true});  // (newer Intel GPUs encode only this way)
    }
    for (const char* c : {"h264_nvenc", "libx264", "libopenh264"}) all.push_back({c, "", false});
    const char* only = getenv("WWHD_REMOTE_VIDEO_ENCODER");
    for (const auto& c : all) {
        if (only && *only && strcmp(only, c.codec)) continue;
        std::string name = c.codec;
        if (*c.device) name += " (" + std::string(c.device) + (c.low_power ? ", low power)" : ")");
        if (m.failed.count(name)) continue;
        if (m.open(c, width, height, bits)) {
            m.name = name;
            return true;
        }
        m.close();
    }
    *why = "the installed FFmpeg has no working H.264 encoder (VA-API, NVENC, libx264 or OpenH264)";
    return false;
}

void H264Encoder::close() { impl_->close(); }
bool H264Encoder::ready() const { return !impl_->name.empty(); }
const std::string& H264Encoder::name() const { return impl_->name; }
int H264Encoder::width() const { return impl_->width; }
int H264Encoder::height() const { return impl_->height; }

std::optional<AccessUnit> H264Encoder::encode(const uint8_t* pixels, bool bgra, bool key) {
    if (!ready()) return std::nullopt;
    auto au = impl_->encode(pixels, bgra, key);
    if (!au) {
        impl_->failed.insert(impl_->name);
        impl_->close();
    }
    return au;
}

#else

struct H264Encoder::Impl { std::string name; };
H264Encoder::H264Encoder() : impl_(std::make_unique<Impl>()) {}
H264Encoder::~H264Encoder() = default;
bool H264Encoder::open(int, int, int64_t, std::string* why) {
    *why = "not on this system";
    return false;
}
void H264Encoder::close() {}
bool H264Encoder::ready() const { return false; }
const std::string& H264Encoder::name() const { return impl_->name; }
int H264Encoder::width() const { return 0; }
int H264Encoder::height() const { return 0; }
std::optional<AccessUnit> H264Encoder::encode(const uint8_t*, bool, bool) { return std::nullopt; }

#endif

}  // namespace remote_pad
