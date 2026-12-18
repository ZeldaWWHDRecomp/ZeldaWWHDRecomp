#include "video.h"

namespace gamepad {
using remote_pad::VideoPiece;

std::optional<VideoPiece> bounded(const VideoPiece& p) {
    if (p.count == 0 || p.count > kMaxVideoPieces || p.index >= p.count || p.size > remote_pad::kMaxVideoPayload ||
        p.width == 0 || p.height == 0 || p.width > kMaxPictureSide || p.height > kMaxPictureSide)
        return std::nullopt;
    return p;
}

FrameAssembler::Result FrameAssembler::add(const VideoPiece& p) {
    Result r;
    // a within kReorderFrames before b; further either way is a jump, so one forged frame id cannot freeze the picture
    auto older = [](uint32_t a, uint32_t b) { return b - a - 1 < kReorderFrames; };
    if (has_current_ && p.frame != current_) {
        if (older(p.frame, current_)) return r;  // an older frame's late piece
        broken_ = true;                           // the current one stays incomplete
        r.need_key = true;
        has_current_ = false;
    }
    if (!has_current_) {
        if (has_done_ && (p.frame == last_done_ || older(p.frame, last_done_))) return r;  // already shown
        if (has_done_ && p.frame != last_done_ + 1) {            // whole frames missed
            broken_ = true;
            r.need_key = true;
        }
        has_current_ = true;
        current_ = p.frame;
        pieces_.assign(p.count, {});
        got_.assign(p.count, false);
        have_ = bytes_ = 0;
        key_ = p.key;
        width_ = p.width;
        height_ = p.height;
        time_ = p.time_ns;
    }
    if (p.count != pieces_.size() || got_[p.index]) return r;  // another frame's count, or a repeat
    pieces_[p.index].assign(p.data, p.data + p.size);
    got_[p.index] = true;
    bytes_ += p.size;
    if (++have_ != pieces_.size()) return r;
    has_done_ = true;
    last_done_ = p.frame;
    has_current_ = false;
    if (broken_ && !key_) {
        r.need_key = true;
        return r;
    }
    broken_ = false;
    Frame f{p.frame, key_, time_, width_, height_, {}};
    f.data.reserve(bytes_);
    for (const auto& piece : pieces_) f.data.insert(f.data.end(), piece.begin(), piece.end());
    pieces_.clear();
    got_.clear();
    r.frame = std::move(f);
    return r;
}

bool FrameAssembler::key_request_due(uint64_t now_ns) {
    if (asked_ && now_ns - last_ask_ < kKeyRequestNs) return false;
    asked_ = true;
    last_ask_ = now_ns;
    return true;
}

std::optional<std::vector<uint8_t>> annex_b(const std::vector<uint8_t>& d) {
    std::vector<uint8_t> out;
    out.reserve(d.size() + 64);
    size_t at = 0;
    while (at + 4 <= d.size()) {
        const uint64_t n = uint64_t(d[at]) << 24 | uint64_t(d[at + 1]) << 16 | uint64_t(d[at + 2]) << 8 | d[at + 3];
        at += 4;
        if (n == 0 || n > d.size() - at) return std::nullopt;
        static constexpr uint8_t kStart[4] = {0, 0, 0, 1};
        out.insert(out.end(), kStart, kStart + 4);
        out.insert(out.end(), d.begin() + long(at), d.begin() + long(at + n));
        at += n;
    }
    if (at != d.size() || out.empty()) return std::nullopt;
    return out;
}

bool FrameQueue::offer(Frame f) {
    std::lock_guard lk(mu_);
    if (frames_.size() >= kMax) {
        frames_.clear();
        skipping_ = true;
    }
    if (skipping_ && !f.key) return false;
    skipping_ = false;
    frames_.push_back(std::move(f));
    return true;
}

std::optional<Frame> FrameQueue::poll() {
    std::lock_guard lk(mu_);
    if (frames_.empty()) return std::nullopt;
    Frame f = std::move(frames_.front());
    frames_.pop_front();
    return f;
}

void FrameQueue::clear() {
    std::lock_guard lk(mu_);
    frames_.clear();
    skipping_ = false;
}

}  // namespace gamepad
