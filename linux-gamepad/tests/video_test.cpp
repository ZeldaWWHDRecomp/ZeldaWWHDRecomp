// The GamePad picture before the decoder (video.h): ios/WWHDGamePadTests/VideoTests.swift's FrameAssembler
// cases as android-gamepad's FrameAssemblerTest, its FrameQueueTest and H264Test, and pieces no game sends.
#include "video.h"

#include <cassert>
#include <cstdio>
#include <vector>

using namespace gamepad;
using remote_pad::VideoPiece;

static std::vector<std::vector<uint8_t>> g_keep;  // the pieces' bytes live as long as the test

static VideoPiece piece(uint32_t frame, uint16_t index, uint16_t count, bool key = false, std::vector<uint8_t> bytes = {1}) {
    g_keep.push_back(std::move(bytes));
    VideoPiece p;
    p.frame = frame;
    p.index = index;
    p.count = count;
    p.key = key;
    p.width = 854;
    p.height = 480;
    p.data = g_keep.back().data();
    p.size = g_keep.back().size();
    return p;
}

static bool data(const FrameAssembler::Result& r, std::vector<uint8_t> want) { return r.frame && r.frame->data == want; }

static void frames_in_order() {
    FrameAssembler a;
    assert(!a.add(piece(1, 0, 2, true, {1, 2})).frame);
    const auto r = a.add(piece(1, 1, 2, true, {3}));
    assert(data(r, {1, 2, 3}) && r.frame->key);
    assert(data(a.add(piece(2, 0, 1, false, {9})), {9}));
    // pieces may come out of order within a frame
    assert(!a.add(piece(3, 1, 2, false, {5})).frame);
    assert(data(a.add(piece(3, 0, 2, false, {4})), {4, 5}));
    // a repeated piece of a shown frame is ignored
    assert(!a.add(piece(3, 0, 2, false, {4})).frame);
}

static void duplicate_piece_within_a_frame_is_ignored() {
    FrameAssembler a;
    assert(!a.add(piece(1, 0, 2, true, {1})).frame);
    const auto r = a.add(piece(1, 0, 2, true, {7}));
    assert(!r.frame && !r.need_key);
    assert(data(a.add(piece(1, 1, 2, true, {2})), {1, 2}));
}

static void first_frame_must_be_a_keyframe() {
    FrameAssembler a;
    const auto r = a.add(piece(5, 0, 1));
    assert(!r.frame && r.need_key);
    assert(a.add(piece(6, 0, 1, true)).frame);
    assert(a.add(piece(7, 0, 1)).frame);
}

static void a_forged_frame_id_does_not_freeze_the_picture() {
    // a whole frame numbered far ahead, then a lone piece far ahead: the real frames still come, from a keyframe
    FrameAssembler a;
    assert(a.add(piece(1, 0, 1, true)).frame);
    assert(a.add(piece(1 + 0x7FFFFFFFu, 0, 1, true)).frame);
    assert(a.add(piece(2, 0, 1, true)).frame);
    assert(!a.add(piece(2 + 0x7FFFFFFFu, 0, 2, true)).frame);
    assert(a.add(piece(3, 0, 1, true)).frame);
    // a late frame within the window is still dropped
    assert(!a.add(piece(3 - kReorderFrames, 0, 1, true)).frame);
}

static void loss_drops_frames_until_the_next_keyframe() {
    FrameAssembler a;
    assert(a.add(piece(1, 0, 1, true)).frame);
    // frame 2 loses its second piece: frame 3's first piece gives it up and asks for a keyframe
    assert(!a.add(piece(2, 0, 2)).frame);
    const auto r = a.add(piece(3, 0, 1));
    assert(r.need_key && !r.frame && a.broken());
    // frame 2's late piece changes nothing
    assert(!a.add(piece(2, 1, 2)).frame);
    assert(!a.add(piece(4, 0, 1)).frame);
    assert(a.add(piece(5, 0, 1, true)).frame && !a.broken());
    assert(a.add(piece(6, 0, 1)).frame);
}

static void whole_frames_missed() {
    FrameAssembler a;
    assert(a.add(piece(1, 0, 1, true)).frame);
    const auto r = a.add(piece(4, 0, 1));  // frames 2 and 3 never arrived
    assert(r.need_key && !r.frame);
    assert(a.add(piece(5, 0, 1, true)).frame);
}

static void frame_numbers_wrap() {
    FrameAssembler a;
    assert(a.add(piece(0xFFFFFFFF, 0, 1, true)).frame);
    assert(a.add(piece(0, 0, 1)).frame);
    assert(!a.add(piece(0xFFFFFFFF, 0, 1, true)).frame);  // across the wrap, the frame before is still older
    FrameAssembler b;
    assert(b.add(piece(0x7FFFFFFF, 0, 1, true)).frame);
    assert(!b.add(piece(0x80000000, 1, 2)).frame);
    assert(!b.add(piece(0x7FFFFFFF, 0, 2, true)).frame);  // late: dropped, not a new frame
    assert(b.add(piece(0x80000000, 0, 2)).frame);
}

static void a_piece_with_another_count_is_ignored() {
    FrameAssembler a;
    assert(!a.add(piece(1, 0, 2, true, {1})).frame);
    assert(!a.add(piece(1, 2, 3, true, {9})).frame);  // the same frame said to have 3 pieces: not taken
    assert(data(a.add(piece(1, 1, 2, true, {2})), {1, 2}));
}

static void keyframe_requests_at_most_every_250_ms() {
    FrameAssembler a;
    const uint64_t t = 5'000'000'000;
    assert(a.key_request_due(t) && !a.key_request_due(t + 249'000'000));
    assert(a.key_request_due(t + 250'000'000) && !a.key_request_due(t + 300'000'000));
}

// what the parser takes but a game never sends
static void bounds() {
    assert(bounded(piece(1, 0, 1)));
    VideoPiece p = piece(1, 0, uint16_t(kMaxVideoPieces));
    assert(bounded(p));
    p.count = uint16_t(kMaxVideoPieces + 1);  // more than 2 MiB of pieces
    assert(!bounded(p));
    p = piece(1, 0, 65535);
    assert(!bounded(p));
    p = piece(1, 3, 3);  // index past the count
    assert(!bounded(p));
    p = piece(1, 0, 1);
    p.size = remote_pad::kMaxVideoPayload + 1;
    assert(!bounded(p));
    p = piece(1, 0, 1);
    p.width = 0;
    assert(!bounded(p));
    p = piece(1, 0, 1);
    p.height = kMaxPictureSide + 1;
    assert(!bounded(p));
    assert(kMaxVideoPieces * remote_pad::kMaxVideoPayload >= kMaxFrameBytes &&
           (kMaxVideoPieces - 1) * remote_pad::kMaxVideoPayload < kMaxFrameBytes);
    // a flood of pieces for frames that never complete keeps at most one frame's pieces
    FrameAssembler a;
    for (uint32_t f = 1; f < 5000; f++) assert(!a.add(*bounded(piece(f, 0, uint16_t(kMaxVideoPieces)))).frame);
}

static void annex_b_conversion() {
    const auto out = annex_b({0, 0, 0, 2, 7, 8, 0, 0, 0, 1, 5});
    assert(out && *out == (std::vector<uint8_t>{0, 0, 0, 1, 7, 8, 0, 0, 0, 1, 5}));
    assert(!annex_b({0, 0, 0, 9, 1}));           // longer than the frame
    assert(!annex_b({0, 0, 0, 0}));              // an empty unit
    assert(!annex_b({0, 0, 0, 1, 5, 0}));        // a stray byte after the last unit
    assert(!annex_b({0x80, 0, 0, 1, 5}));        // a length past 2 GiB
    assert(!annex_b({0xFF, 0xFF, 0xFF, 0xFF}));  // the largest length, nothing after it
    assert(!annex_b({}));
}

static Frame frame(uint32_t id, bool key) { return Frame{id, key, id, 854, 480, {uint8_t(id)}}; }

static void queue() {
    FrameQueue q;
    assert(q.offer(frame(1, true)) && q.offer(frame(2, false)));
    assert(q.poll()->id == 1 && q.poll()->id == 2 && !q.poll());
    // a full queue drops everything until a keyframe
    for (uint32_t i = 1; i <= FrameQueue::kMax; i++) assert(q.offer(frame(i, i == 1)));
    assert(!q.offer(frame(5, false)) && !q.poll());
    assert(!q.offer(frame(6, false)) && q.offer(frame(7, true)) && q.offer(frame(8, false)));
    assert(q.poll()->id == 7 && q.poll()->id == 8);
    // a keyframe arriving at a full queue starts it again
    for (uint32_t i = 1; i <= FrameQueue::kMax; i++) q.offer(frame(i, false));
    assert(q.offer(frame(9, true)) && q.poll()->id == 9 && !q.poll());
    // clear forgets the skip
    for (uint32_t i = 1; i <= FrameQueue::kMax + 1; i++) q.offer(frame(i, false));
    q.clear();
    assert(q.offer(frame(10, false)));
}

int main() {
    a_forged_frame_id_does_not_freeze_the_picture();
    frames_in_order();
    duplicate_piece_within_a_frame_is_ignored();
    first_frame_must_be_a_keyframe();
    loss_drops_frames_until_the_next_keyframe();
    whole_frames_missed();
    frame_numbers_wrap();
    a_piece_with_another_count_is_ignored();
    keyframe_requests_at_most_every_250_ms();
    bounds();
    annex_b_conversion();
    queue();
    puts("gamepad_video_test: ok");
    return 0;
}
