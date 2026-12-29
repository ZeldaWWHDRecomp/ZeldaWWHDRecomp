#include "jitter.h"

namespace gamepad {

JitterBuffer::JitterBuffer(int target, int limit)
    : target(target), limit(limit), ring_(size_t(limit + kRate / 10) * 2) {}

void JitterBuffer::push(const remote_pad::AudioPiece& p) {
    // a jump far either way is taken: one forged number then cannot silence the rest of the session
    if (started_ && last_seq_ - p.seq < kReorderPieces) return;
    started_ = true;
    last_seq_ = p.seq;
    const int capacity = int(ring_.size() / 2);
    for (int f = 0; f < p.frames; f++) {
        if (count_ == capacity) {
            read_ = (read_ + 1) % capacity;
            count_--;
            dropped++;
        }
        const int w = (read_ + count_) % capacity;
        for (int c = 0; c < 2; c++) {
            const uint8_t* s = p.silent ? nullptr : p.data + 4 * f + 2 * c;  // little-endian int16
            ring_[size_t(2 * w + c)] = s ? int16_t(uint16_t(s[0] | (s[1] << 8))) : 0;
        }
        count_++;
    }
    if (count_ > limit) trim();
}

void JitterBuffer::trim() {
    const int drop = count_ - target;
    if (drop <= 0) return;
    read_ = (read_ + drop) % int(ring_.size() / 2);
    count_ -= drop;
    dropped += uint64_t(drop);
    trims++;
}

void JitterBuffer::pull(int n, int16_t* out) {
    if (!playing_ && count_ >= target) playing_ = true;
    const int capacity = int(ring_.size() / 2);
    for (int i = 0; i < n; i++) {
        if (playing_ && count_ > 0) {
            out[2 * i] = ring_[size_t(2 * read_)];
            out[2 * i + 1] = ring_[size_t(2 * read_ + 1)];
            read_ = (read_ + 1) % capacity;
            count_--;
            played++;
        } else {
            out[2 * i] = out[2 * i + 1] = 0;
            if (playing_) {
                playing_ = false;
                underruns++;
            }
        }
    }
}

void JitterBuffer::reset() {
    read_ = count_ = 0;
    playing_ = started_ = false;
}

}  // namespace gamepad
