// The GamePad speaker's jitter buffer (jitter.h), with pieces made by the game's own encoder (protocol.cpp), as
// android-gamepad's SpeakerTest.java.
#include "jitter.h"

#include <cassert>
#include <cstdio>
#include <optional>
#include <vector>

using namespace gamepad;
using namespace remote_pad;

// a piece as it arrives: encoded by the game, parsed as the link parses it (the bytes live in *keep)
static AudioPiece piece(uint32_t seq, std::optional<int16_t> value, std::vector<uint8_t>* keep, uint16_t frames = 144) {
    std::vector<int16_t> lr(size_t(frames) * 2, value.value_or(0));
    *keep = encode_audio(1, seq, value ? lr.data() : nullptr, frames);
    const auto p = parse_audio(keep->data(), keep->size());
    assert(p && p->seq == seq && p->frames == frames && p->silent == !value);
    return *p;
}

static std::vector<int16_t> pull(JitterBuffer& b, int n) {
    std::vector<int16_t> out(size_t(n) * 2, -1);
    b.pull(n, out.data());
    return out;
}

static bool silent(const std::vector<int16_t>& out) {
    for (int16_t v : out)
        if (v != 0) return false;
    return true;
}

static void test_samples_as_sent() {
    // the game's packet (SpeakerTest.packetsMatchTheGame): two frames, left and right, little-endian
    const std::vector<uint8_t> wire = {0x57, 0x57, 0x47, 0x50, 0x01, 0x00, 0x08, 0x00, 0xd4, 0xc3, 0xb2, 0xa1, 0x09, 0x00,
                                       0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x01, 0x00, 0xfe, 0xff, 0x2c, 0x01, 0x70, 0xfe};
    const auto p = parse_audio(wire.data(), wire.size());
    assert(p && p->seq == 9 && p->frames == 2);
    JitterBuffer b(2, 1440);
    b.push(*p);
    assert(pull(b, 2) == (std::vector<int16_t>{1, -2, 300, -400}));
    // and the extremes survive the trip
    std::vector<int16_t> lr = {32767, -32768};
    const auto bytes = encode_audio(1, 10, lr.data(), 1);
    b.push(*parse_audio(bytes.data(), bytes.size()));
    b.push(*parse_audio(bytes.data(), bytes.size()));  // the same seq again: dropped
    assert(b.buffered() == 1);
    JitterBuffer c(1, 1440);
    c.push(*parse_audio(bytes.data(), bytes.size()));
    assert(pull(c, 1) == lr);
}

static void test_fills_to_the_target_before_playing() {
    std::vector<uint8_t> k;
    JitterBuffer b(480, 1440);
    b.push(piece(1, 1000, &k));  // 144 frames: not enough yet
    assert(silent(pull(b, 100)) && !b.playing());
    for (uint32_t s = 2; s <= 4; s++) b.push(piece(s, 1000, &k));  // 576 frames
    const auto out = pull(b, 100);
    assert(b.playing() && out[0] == 1000 && b.buffered() == 476);
}

static void test_running_out_fills_up_again() {
    std::vector<uint8_t> k;
    JitterBuffer b(288, 1440);
    b.push(piece(1, 1000, &k));
    b.push(piece(2, 1000, &k));
    pull(b, 288);
    assert(b.playing());
    assert(silent(pull(b, 10)) && !b.playing() && b.underruns == 1);  // empty: silence, then the target again
    b.push(piece(3, 1000, &k));
    assert(silent(pull(b, 10)));  // 144 < 288: still filling
    b.push(piece(4, 1000, &k));
    assert(pull(b, 10)[0] != 0);
}

static void test_too_much_is_dropped_to_the_target() {
    std::vector<uint8_t> k;
    JitterBuffer b(288, 720);
    for (uint32_t s = 1; s <= 6; s++) b.push(piece(s, 1000, &k));  // 864 > 720: down to 288
    assert(b.buffered() == 288 && b.dropped == 576 && b.trims == 1);
    b.push(piece(7, 1000, &k));
    b.trim();  // the output opening: what came meanwhile goes down to the target too
    assert(b.buffered() == 288 && b.trims == 2);
    b.trim();  // nothing over the target: no trim
    assert(b.buffered() == 288 && b.trims == 2);
}

static void test_silence_keeps_time_and_order_is_kept() {
    std::vector<uint8_t> k;
    JitterBuffer b(144, 1440);
    b.push(piece(1, std::nullopt, &k));
    b.push(piece(1, 1000, &k));  // repeated: dropped
    b.push(piece(0, 1000, &k));  // older: dropped
    assert(b.buffered() == 144);
    assert(silent(pull(b, 144)));
    b.push(piece(2, 16384, &k));
    assert(pull(b, 1)[0] == 16384);
    b.reset();
    b.push(piece(1, 1000, &k));  // a new session: any number is next
    assert(b.buffered() == 144);
}

static void test_sequence_numbers_wrap() {
    std::vector<uint8_t> k;
    JitterBuffer b(144, 1440);
    b.push(piece(0xFFFFFFFF, 1000, &k));
    b.push(piece(0, 1000, &k));  // after 2^32 - 1: next, not older
    assert(b.buffered() == 288);
    b.push(piece(0xFFFFFFFE, 1000, &k));
    assert(b.buffered() == 288);
    b.reset();
    b.push(piece(0x7FFFFFFF, 1000, &k));
    b.push(piece(0x80000000, 1000, &k));  // past the signed limit: next
    assert(b.buffered() == 288);
}

static void test_a_forged_jump_does_not_silence_the_rest() {
    // one piece numbered far ahead (as a forged one could be): taken, and the real ones after it still are
    std::vector<uint8_t> k;
    JitterBuffer b(144, 1440);
    b.push(piece(10, 1000, &k));
    b.push(piece(10 + 0x7FFFFFFFu, 1000, &k));
    b.push(piece(11, 1000, &k));
    b.push(piece(12, 1000, &k));
    assert(b.buffered() == 4 * 144);
    b.push(piece(12 - JitterBuffer::kReorderPieces + 1, 1000, &k));  // late, within the window: dropped
    assert(b.buffered() == 4 * 144);
}

static void test_big_pieces_stay_bounded() {
    // the biggest pieces a game can send, one after another: what is kept stays at the target, the newest frames
    std::vector<uint8_t> k;
    JitterBuffer b(10, 20);  // ring: 20 + 4800 frames
    for (uint32_t s = 1; s <= 15; s++) b.push(piece(s, int16_t(s), &k, kMaxAudioFrames));
    assert(b.buffered() == 10 && b.dropped == 15u * kMaxAudioFrames - 10);
    const auto out = pull(b, 10);
    assert(out[0] == 15 && out[19] == 15);  // the newest piece's last frames
}

int main() {
    test_samples_as_sent();
    test_fills_to_the_target_before_playing();
    test_running_out_fills_up_again();
    test_too_much_is_dropped_to_the_target();
    test_silence_keeps_time_and_order_is_kept();
    test_sequence_numbers_wrap();
    test_big_pieces_stay_bounded();
    test_a_forged_jump_does_not_silence_the_rest();
    puts("gamepad_sound_test: ok");
    return 0;
}
