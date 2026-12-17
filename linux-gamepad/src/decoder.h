// The GamePad picture's H.264 decoder: the system's libavcodec, loaded at run time (dlopen) so wwhd-gamepad
// runs without FFmpeg, only without the picture. Only the major version it was built against is taken (the
// layouts of AVFrame and AVPacket it reads change between majors), by its versioned name, never by a path.
// Software decoding, one thread, no frame delay: the stream has no reordering (protocol.h).
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace gamepad {

// A decoded picture, 4:2:0, planes Y U V
struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> plane[3];
    int pitch[3] = {};
    uint64_t time_ns = 0, arrived_ns = 0, decoded_ns = 0;  // its frame's (video.h), and when it was decoded here
};

class Decoder {
public:
    Decoder();
    ~Decoder();
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    // false and *why: no libavcodec of the right version, or it would not open
    bool open(std::string* why);
    bool ready() const;
    // One Annex-B access unit. true: decoded (*out holds the picture when one came out); false: the decoder
    // refused it, so the next frame should be a keyframe.
    bool decode(const std::vector<uint8_t>& annex_b, Picture* out, bool* got);
    void flush();  // a new session: forget the reference frames

private:
    struct Lib;
    std::unique_ptr<Lib> lib_;
};

}  // namespace gamepad
