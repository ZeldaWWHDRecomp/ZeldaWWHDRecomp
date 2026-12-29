// The GamePad picture as it arrives (protocol.h kVideo), as android-gamepad's FrameAssembler, H264 and
// FrameQueue (ios/WWHDGamePad/Video.swift): pieces into whole frames, AVCC into Annex B for the decoder, and
// a short queue to the decoder's thread. Every count and size from the network is bounded before it is used.
#pragma once
#include "remote_pad/protocol.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

namespace gamepad {

constexpr size_t kMaxFrameBytes = 2u << 20;
constexpr size_t kMaxVideoPieces = (kMaxFrameBytes + remote_pad::kMaxVideoPayload - 1) / remote_pad::kMaxVideoPayload;
constexpr uint16_t kMaxPictureSide = 4096;
constexpr uint32_t kReorderFrames = 300;  // 5 s: a frame further away than this is a jump, not a late one

struct Frame {
    uint32_t id = 0;
    bool key = false;
    uint64_t time_ns = 0;  // the computer's clock when it was drawn
    uint16_t width = 0, height = 0;
    std::vector<uint8_t> data;  // AVCC
    uint64_t arrived_ns = 0;  // this device's clock (remote_pad::clock_ns) when its last piece came
};

// A piece the protocol's parser took, checked against the bounds above: nullopt for one a real game never sends
std::optional<remote_pad::VideoPiece> bounded(const remote_pad::VideoPiece& p);

// A frame missing a piece is dropped, and every frame after it until a keyframe (they refer to the lost one);
// the game is asked for that keyframe at most every kKeyRequestNs.
class FrameAssembler {
public:
    static constexpr uint64_t kKeyRequestNs = 250'000'000;
    struct Result {
        std::optional<Frame> frame;
        bool need_key = false;
    };
    Result add(const remote_pad::VideoPiece& p);  // p already bounded()
    bool key_request_due(uint64_t now_ns);
    bool broken() const { return broken_; }

private:
    bool has_current_ = false, has_done_ = false, asked_ = false, broken_ = true;
    uint32_t current_ = 0, last_done_ = 0;
    std::vector<std::vector<uint8_t>> pieces_;
    std::vector<bool> got_;
    size_t have_ = 0, bytes_ = 0;
    uint16_t width_ = 0, height_ = 0;
    bool key_ = false;
    uint64_t time_ = 0, last_ask_ = 0;
};

// AVCC (4-byte big-endian lengths) to Annex B (start codes); nullopt when the lengths do not add up to the frame
std::optional<std::vector<uint8_t>> annex_b(const std::vector<uint8_t>& avcc);

// Whole frames from the link's thread to the decoder's. At most kMax wait: a decoder that far behind loses
// them all, and every frame after them until a keyframe.
class FrameQueue {
public:
    static constexpr size_t kMax = 4;
    bool offer(Frame f);  // false: dropped, so ask the game for a keyframe
    std::optional<Frame> poll();
    void clear();

private:
    std::mutex mu_;
    std::deque<Frame> frames_;
    bool skipping_ = false;
};

}  // namespace gamepad
