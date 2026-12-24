// H264Encoder against a stand-in FFmpeg (this program) with a VA-API device whose calls fail one at a time: whatever
// fails, everything made is released, and no frame is filled while it still holds a surface.
#include "remote_pad/ffmpeg_abi.h"
#include "remote_pad/h264_encoder.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

using namespace remote_pad;
namespace abi = remote_pad::ffmpeg;
constexpr int kMajor = 62;

static int g_live = 0, g_calls = 0, g_fail_at = -1;
static bool g_fail_from = false;  // every call from g_fail_at on, as a broken driver
static bool fails() {
    const int n = g_calls++;
    return g_fail_at >= 0 && (n == g_fail_at || (g_fail_from && n > g_fail_at));
}

struct Shared { int refs; uint8_t data[256]; };
static abi::BufferRef* new_ref(Shared* s) {
    g_live++;
    s->refs++;
    return new abi::BufferRef{s, s->data};
}
struct FakeFrame { abi::Frame f; abi::BufferRef* surface; std::vector<uint8_t>* planes; };
static FakeFrame* fake(abi::Frame* f) { return reinterpret_cast<FakeFrame*>(f); }
static uint8_t g_context[4096];
static bool g_key = false;
static uint8_t g_packet[] = {0, 0, 1, 0x67, 1, 0, 0, 1, 0x68, 1, 0, 0, 1, 0x65, 9, 0, 0, 1, 0x41, 7};

extern "C" {
void* dlopen(const char* name, int) noexcept {
    static auto real = reinterpret_cast<void* (*)(const char*, int)>(dlsym(RTLD_NEXT, "dlopen"));
    return name && std::string(name) == "libavcodec.so." + std::to_string(kMajor) ? real(nullptr, RTLD_NOW) : nullptr;
}
int access(const char* path, int) noexcept { return strcmp(path, "/dev/dri/renderD128") ? -1 : 0; }

unsigned avcodec_version() { return kMajor << 16; }
unsigned avutil_version() { return (kMajor - 2) << 16; }
void av_log_set_level(int) {}
const void* avcodec_find_encoder_by_name(const char* name) { return strcmp(name, "h264_vaapi") ? nullptr : g_context; }
void av_buffer_unref(abi::BufferRef** r) {
    if (!*r) return;
    auto* s = static_cast<Shared*>((*r)->buffer);
    assert(s->refs > 0);
    if (--s->refs == 0) delete s;
    delete *r;
    *r = nullptr;
    g_live--;
}
abi::BufferRef* av_buffer_ref(const abi::BufferRef* r) { return fails() ? nullptr : new_ref(static_cast<Shared*>(r->buffer)); }
void* avcodec_alloc_context3(const void*) {
    if (fails()) return nullptr;
    g_live++;
    memset(g_context, 0, sizeof g_context);
    return g_context;
}
void avcodec_free_context(void** c) {
    if (!*c) return;
    av_buffer_unref(reinterpret_cast<abi::BufferRef**>(g_context + abi::hw_frames_ctx(kMajor)));
    *c = nullptr;
    g_live--;
}
int avcodec_open2(void*, const void*, void**) { return fails() ? -1 : 0; }
int avcodec_send_frame(void*, const abi::Frame* f) {
    g_key = f->pict[abi::pict_type(kMajor)] == 1;
    return fails() ? -1 : 0;
}
int avcodec_receive_packet(void*, abi::Packet* p) {
    if (fails()) return -1;
    p->data = g_key ? g_packet : g_packet + 15;
    p->size = g_key ? 15 : 5;
    return 0;
}
abi::Packet* av_packet_alloc() { return fails() ? nullptr : (g_live++, new abi::Packet{}); }
void av_packet_unref(abi::Packet*) {}
void av_packet_free(abi::Packet** p) {
    if (*p) g_live--;
    delete *p;
    *p = nullptr;
}
abi::Frame* av_frame_alloc() { return fails() ? nullptr : (g_live++, &(new FakeFrame{})->f); }
void av_frame_unref(abi::Frame* f) {
    av_buffer_unref(&fake(f)->surface);
    delete fake(f)->planes;
    *fake(f) = {};
}
void av_frame_free(abi::Frame** f) {
    if (!*f) return;
    av_frame_unref(*f);
    delete fake(*f);
    *f = nullptr;
    g_live--;
}
int av_frame_get_buffer(abi::Frame* f, int) {
    if (fails()) return -1;
    const size_t luma = size_t(f->width) * size_t(f->height);
    fake(f)->planes = new std::vector<uint8_t>(luma * 3 / 2);
    f->data[0] = fake(f)->planes->data();
    f->data[1] = f->data[0] + luma;
    f->linesize[0] = f->linesize[1] = f->width;
    return 0;
}
int av_frame_make_writable(abi::Frame*) { return fails() ? -1 : 0; }
int av_opt_set(void*, const char*, const char*, int) { return fails() ? -1 : 0; }
int av_get_pix_fmt(const char*) { return 1; }
int av_hwdevice_find_type_by_name(const char*) { return 1; }
int av_hwdevice_ctx_create(abi::BufferRef** out, int, const char*, void*, int) {
    if (fails()) return -1;
    *out = new_ref(new Shared{});
    return 0;
}
abi::BufferRef* av_hwframe_ctx_alloc(abi::BufferRef*) {
    if (fails()) return nullptr;
    auto* s = new Shared{};
    auto* r = new_ref(s);
    // AVBufferRef::data is the frames context, whose last field we write ends well inside it
    static_assert(sizeof s->data >= abi::hw_frames(kMajor) + sizeof(abi::HwFrames));
    return r;
}
int av_hwframe_ctx_init(abi::BufferRef*) { return fails() ? -1 : 0; }
int av_hwframe_get_buffer(abi::BufferRef* frames, abi::Frame* f, int) {
    if (fails()) return -1;
    assert(!fake(f)->surface);  // FFmpeg overwrites it: that surface would never be released
    fake(f)->surface = new_ref(static_cast<Shared*>(frames->buffer));
    return 0;
}
int av_hwframe_transfer_data(abi::Frame*, const abi::Frame*, int) { return fails() ? -1 : 0; }
}

int main() {
    const std::vector<uint8_t> px(64 * 64 * 4);
    std::string why;
    int calls = 0;
    {
        H264Encoder e;
        assert(e.open(64, 64, 1'000'000, &why) && e.name() == "h264_vaapi (/dev/dri/renderD128)");
        assert(e.encode(px.data(), false, false) && g_live > 0);
        calls = g_calls;
    }
    assert(g_live == 0 && calls > 30);
    for (const bool from : {false, true})
        for (int n = 0; n < calls; n++) {
            g_calls = 0;
            g_fail_at = n;
            g_fail_from = from;
            {
                H264Encoder e;
                if (e.open(64, 64, 1'000'000, &why)) e.encode(px.data(), false, false);
                assert(e.ready() || g_live == 0);
            }
            assert(g_live == 0);
        }
    printf("h264_encoder_fail_test: ok (%d calls)\n", calls);
}
