// H.264 for protocol.h kVideo from the system's libavcodec 58 to 63, loaded at run time and built without its headers
// (ffmpeg_abi.h), so a released build is not tied to one distribution's FFmpeg. Linux only; elsewhere open() fails.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace remote_pad {

// An encoder's output (Annex B) as the protocol's AVCC; nullopt when it is not one
struct AccessUnit {
    std::vector<uint8_t> avcc;
    bool key = false;   // an IDR picture
    bool sets = false;  // ... with its SPS and PPS ahead of it
};
std::optional<AccessUnit> access_unit(const uint8_t* annex_b, size_t size);

// 8-bit RGBA or BGRA to 4:2:0 BT.709, video range. step 1: u and v are planes of their own; 2: NV12 (v = u + 1)
void to_yuv420(const uint8_t* pixels, bool bgra, int width, int height, uint8_t* y, int y_pitch, uint8_t* u, uint8_t* v,
               int uv_pitch, int step);

// One thread at a time.
class H264Encoder {
public:
    H264Encoder();
    ~H264Encoder();
    H264Encoder(const H264Encoder&) = delete;
    H264Encoder& operator=(const H264Encoder&) = delete;

    // The first encoder of VA-API, NVENC, libx264 and OpenH264 that makes a keyframe of this size. false and *why:
    // none does, or no FFmpeg. WWHD_REMOTE_VIDEO_ENCODER=<name> allows only that one (a test).
    bool open(int width, int height, int64_t bits_per_second, std::string* why);
    void close();
    bool ready() const;
    const std::string& name() const;  // "h264_vaapi (/dev/dri/renderD128)"
    int width() const;
    int height() const;
    // One picture in, its frame out at once. nullopt: the encoder failed; open() again, which leaves that one out
    std::optional<AccessUnit> encode(const uint8_t* pixels, bool bgra, bool key);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace remote_pad
