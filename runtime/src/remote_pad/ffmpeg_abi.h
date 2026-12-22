// The few FFmpeg struct fields h264_encoder.cpp touches, for libavcodec 58 to 63. Everything else goes through
// functions and named options, which do not change. h264_encoder_test checks these against the headers it finds.
#pragma once
#include <cstddef>
#include <cstdint>

namespace remote_pad::ffmpeg {

constexpr int kOldest = 58, kNewest = 63;  // libavcodec's major version; libavutil's is 2 less

struct Frame {  // AVFrame up to pts
    uint8_t* data[8];
    int linesize[8];
    uint8_t** extended_data;
    int width, height, nb_samples, format;
    int pict[4];  // before libavcodec 62 key_frame comes first, then pict_type; sample_aspect_ratio
    int64_t pts;
};
struct Packet {  // AVPacket up to flags
    void* buf;
    int64_t pts, dts;
    uint8_t* data;
    int size, stream_index, flags;
};
struct BufferRef { void* buffer; uint8_t* data; };

constexpr size_t pict_type(int major) { return major < 62 ? 1 : 0; }  // in Frame::pict
constexpr size_t hw_frames_ctx(int major) {                          // in AVCodecContext, bytes
    return major == 58 ? 1008 : major == 59 ? 848 : major == 60 ? 840 : 552;
}
struct HwFrames { int initial_pool_size, format, sw_format, width, height; };
constexpr size_t hw_frames(int major) { return major < 61 ? 64 : 56; }  // HwFrames in AVHWFramesContext, bytes

}  // namespace remote_pad::ffmpeg
