// The GamePad speaker's samples waiting to play, as android-gamepad's JitterBuffer.java: fills to target
// before playing (again after running out) and drops the oldest down to target past limit. Not thread-safe.
#pragma once
#include "remote_pad/protocol.h"

#include <cstdint>
#include <vector>

namespace gamepad {

class JitterBuffer {
public:
    static constexpr int kRate = 48'000;  // frames per second (protocol.h kAudio)
    // a piece fewer than this many behind the last one taken (0: the same) is late or repeated; further is a jump
    static constexpr uint32_t kReorderPieces = 1000;  // 3 s

    JitterBuffer() : JitterBuffer(kRate * 40 / 1000, kRate * 120 / 1000) {}
    JitterBuffer(int target, int limit);

    int buffered() const { return count_; }
    bool playing() const { return playing_; }

    // one piece (its data only for the call): late and repeated pieces are dropped, lost ones not filled in
    void push(const remote_pad::AudioPiece& p);
    // drops the oldest frames down to target (also once the output has started: what came while it opened)
    void trim();
    // n frames into out (interleaved left, right): silence while filling up or after running out
    void pull(int n, int16_t* out);
    // a new session: empty, and any sequence number is next
    void reset();

    const int target, limit;
    uint64_t played = 0, dropped = 0;
    int underruns = 0, trims = 0;

private:
    std::vector<int16_t> ring_;
    int read_ = 0, count_ = 0;  // frames (2 samples each)
    bool playing_ = false, started_ = false;
    uint32_t last_seq_ = 0;
};

}  // namespace gamepad
