#include "decoder.h"

#include "video.h"

#ifdef WWHD_GAMEPAD_HAVE_AVCODEC
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
}
#include <dlfcn.h>

#include <algorithm>
#include <cstring>
#endif

namespace gamepad {

#ifdef WWHD_GAMEPAD_HAVE_AVCODEC
#define WWHD_STR2(x) #x
#define WWHD_STR(x) WWHD_STR2(x)

struct Decoder::Lib {
    void* codec_so = nullptr;
    void* util_so = nullptr;
#define WWHD_FN(name) decltype(&::name) name = nullptr;
    WWHD_FN(avcodec_version) WWHD_FN(avcodec_find_decoder) WWHD_FN(avcodec_alloc_context3) WWHD_FN(avcodec_open2)
    WWHD_FN(avcodec_free_context) WWHD_FN(avcodec_send_packet) WWHD_FN(avcodec_receive_frame)
    WWHD_FN(avcodec_flush_buffers) WWHD_FN(av_packet_alloc) WWHD_FN(av_packet_free) WWHD_FN(avutil_version)
    WWHD_FN(av_frame_alloc) WWHD_FN(av_frame_free) WWHD_FN(av_frame_unref) WWHD_FN(av_opt_set)
#undef WWHD_FN
    AVCodecContext* ctx = nullptr;
    AVPacket* pkt = nullptr;
    AVFrame* frame = nullptr;
    std::vector<uint8_t> padded;

    ~Lib() {
        if (frame) av_frame_free(&frame);
        if (pkt) av_packet_free(&pkt);
        if (ctx) avcodec_free_context(&ctx);
        if (codec_so) dlclose(codec_so);
        if (util_so) dlclose(util_so);
    }
};

namespace {

// by the versioned name only: the system's library directories (and on macOS Homebrew's, for development)
void* load(const char* base, int major) {
#ifdef __APPLE__
    // absolute paths only: dyld looks for a bare name in the current folder too
    const std::string names[] = {"/opt/homebrew/opt/ffmpeg/lib/" + std::string(base) + "." + std::to_string(major) + ".dylib",
                                 "/usr/local/opt/ffmpeg/lib/" + std::string(base) + "." + std::to_string(major) + ".dylib"};
#else
    const std::string names[] = {std::string(base) + ".so." + std::to_string(major)};
#endif
    for (const auto& n : names)
        if (void* h = dlopen(n.c_str(), RTLD_NOW | RTLD_LOCAL)) return h;
    return nullptr;
}

}  // namespace

Decoder::Decoder() = default;
Decoder::~Decoder() = default;

bool Decoder::open(std::string* why) {
    auto lib = std::make_unique<Lib>();
    lib->util_so = load("libavutil", LIBAVUTIL_VERSION_MAJOR);
    lib->codec_so = lib->util_so ? load("libavcodec", LIBAVCODEC_VERSION_MAJOR) : nullptr;
    if (!lib->codec_so) {
        *why = "no FFmpeg libavcodec " WWHD_STR(LIBAVCODEC_VERSION_MAJOR) " (FFmpeg's libraries of that version)";
        return false;
    }
    bool all = true;
#define WWHD_SYM(so, name) all = (lib->name = reinterpret_cast<decltype(lib->name)>(dlsym(lib->so, #name))) && all;
    WWHD_SYM(codec_so, avcodec_version) WWHD_SYM(codec_so, avcodec_find_decoder) WWHD_SYM(codec_so, avcodec_alloc_context3)
    WWHD_SYM(codec_so, avcodec_open2) WWHD_SYM(codec_so, avcodec_free_context) WWHD_SYM(codec_so, avcodec_send_packet)
    WWHD_SYM(codec_so, avcodec_receive_frame) WWHD_SYM(codec_so, avcodec_flush_buffers) WWHD_SYM(codec_so, av_packet_alloc)
    WWHD_SYM(codec_so, av_packet_free) WWHD_SYM(util_so, avutil_version) WWHD_SYM(util_so, av_frame_alloc)
    WWHD_SYM(util_so, av_frame_free) WWHD_SYM(util_so, av_frame_unref) WWHD_SYM(util_so, av_opt_set)
#undef WWHD_SYM
    if (!all) {
        *why = "FFmpeg's libraries lack a function this build uses";
        return false;
    }
    // the structs read below are laid out as in this major's headers
    if (lib->avcodec_version() >> 16 != LIBAVCODEC_VERSION_MAJOR || lib->avutil_version() >> 16 != LIBAVUTIL_VERSION_MAJOR) {
        *why = "FFmpeg's libraries are another version than this build's";
        return false;
    }
    const AVCodec* h264 = lib->avcodec_find_decoder(AV_CODEC_ID_H264);
    lib->ctx = h264 ? lib->avcodec_alloc_context3(h264) : nullptr;
    if (!lib->ctx) {
        *why = "FFmpeg has no H.264 decoder";
        return false;
    }
    // no frame held back for reordering the stream does not have (protocol.h), even where its SPS does not say so
    lib->av_opt_set(lib->ctx, "flags", "+low_delay", 0);
    lib->pkt = lib->av_packet_alloc();
    lib->frame = lib->av_frame_alloc();
    if (!lib->pkt || !lib->frame || lib->avcodec_open2(lib->ctx, h264, nullptr) < 0) {
        *why = "FFmpeg's H.264 decoder would not open";
        return false;
    }
    lib_ = std::move(lib);
    return true;
}

bool Decoder::ready() const { return lib_ != nullptr; }

bool Decoder::decode(const std::vector<uint8_t>& au, Picture* out, bool* got) {
    *got = false;
    if (!lib_) return false;
    Lib& l = *lib_;
    l.padded.assign(au.begin(), au.end());
    l.padded.resize(au.size() + AV_INPUT_BUFFER_PADDING_SIZE, 0);  // the parser reads past the end
    l.pkt->data = l.padded.data();
    l.pkt->size = int(au.size());
    const int sent = l.avcodec_send_packet(l.ctx, l.pkt);
    l.pkt->data = nullptr;
    l.pkt->size = 0;
    if (sent < 0 && sent != AVERROR(EAGAIN)) return false;
    bool ok = true;
    while (true) {
        const int r = l.avcodec_receive_frame(l.ctx, l.frame);
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) break;
        if (r < 0) {
            ok = false;
            break;
        }
        const AVFrame& f = *l.frame;
        const bool yuv420 = f.format == AV_PIX_FMT_YUV420P || f.format == AV_PIX_FMT_YUVJ420P;
        if (!yuv420 || f.width <= 0 || f.height <= 0 || f.width > kMaxPictureSide || f.height > kMaxPictureSide) {
            l.av_frame_unref(l.frame);
            ok = false;
            continue;
        }
        out->width = f.width;
        out->height = f.height;
        for (int p = 0; p < 3; p++) {
            const int w = p == 0 ? f.width : (f.width + 1) / 2, h = p == 0 ? f.height : (f.height + 1) / 2;
            out->pitch[p] = w;
            out->plane[p].resize(size_t(w) * size_t(h));
            for (int y = 0; y < h; y++) memcpy(out->plane[p].data() + size_t(y) * size_t(w), f.data[p] + ptrdiff_t(y) * f.linesize[p], size_t(w));
        }
        *got = true;
        l.av_frame_unref(l.frame);
    }
    return ok;
}

void Decoder::flush() {
    if (lib_) lib_->avcodec_flush_buffers(lib_->ctx);
}

#else  // built without FFmpeg's headers

struct Decoder::Lib {};
Decoder::Decoder() = default;
Decoder::~Decoder() = default;
bool Decoder::open(std::string* why) {
    *why = "built without FFmpeg's headers";
    return false;
}
bool Decoder::ready() const { return false; }
bool Decoder::decode(const std::vector<uint8_t>&, Picture*, bool* got) {
    *got = false;
    return false;
}
void Decoder::flush() {}

#endif

}  // namespace gamepad
