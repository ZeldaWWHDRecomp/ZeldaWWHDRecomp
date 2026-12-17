// The picture's decoder (decoder.h) on a real H.264 stream, and on what no game sends. Skipped (exit 77) only in
// a build without FFmpeg's headers; with them, a libavcodec that does not load is a failure.
#include "decoder.h"
#include "picture.h"
#include "tiny_h264.h"
#include "video.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>

using namespace gamepad;

int main() {
    Decoder d;
    std::string why;
    if (!d.open(&why)) {
#ifdef WWHD_GAMEPAD_HAVE_AVCODEC
        printf("gamepad_decoder_test: FAILED: %s\n", why.c_str());
        return 1;
#else
        printf("gamepad_decoder_test: skipped: %s\n", why.c_str());
        return 77;
#endif
    }
    // the stream as the game sends it (AVCC), through annex_b, each frame out at once (no frame held back)
    Picture pic;
    for (const auto& avcc : kTinyH264) {
        const auto au = annex_b(avcc);
        assert(au);
        bool got = false;
        assert(d.decode(*au, &pic, &got) && got);
        assert(pic.width == 64 && pic.height == 64 && pic.pitch[0] == 64 && pic.pitch[1] == 32 && pic.pitch[2] == 32);
        assert(pic.plane[0].size() == 64 * 64 && pic.plane[1].size() == 32 * 32 && pic.plane[2].size() == 32 * 32);
    }
    // a real picture: the test pattern is not one flat colour
    uint8_t lo = 255, hi = 0;
    for (uint8_t v : pic.plane[0]) lo = std::min(lo, v), hi = std::max(hi, v);
    assert(hi - lo > 64);
    // after a flush a frame that refers to the keyframe gives no picture
    d.flush();
    bool got = true;
    d.decode(*annex_b(kTinyH264[1]), &pic, &got);
    assert(!got);
    // garbage, an empty frame, a cut keyframe, an oversized one: refused or no picture, never a crash
    const std::vector<uint8_t> junk = {0, 0, 0, 1, 0x65, 0xFF, 0xFF, 0xFF, 0x00, 0x13};
    d.decode(junk, &pic, &got);
    assert(!d.decode(std::vector<uint8_t>(64, 0), &pic, &got) && !got);  // no start code: refused
    assert(!d.decode({}, &pic, &got) && !got);
    // an empty frame did not end the stream: the next keyframe decodes without a flush
    assert(d.decode(*annex_b(kTinyH264[0]), &pic, &got) && got);
    auto cut = *annex_b(kTinyH264[0]);
    cut.resize(cut.size() / 2);
    d.decode(cut, &pic, &got);
    assert(!d.decode(std::vector<uint8_t>(kMaxFrameBytes, 0), &pic, &got) && !got);
    // and the stream decodes again from its keyframe
    d.flush();
    assert(d.decode(*annex_b(kTinyH264[0]), &pic, &got) && got && pic.width == 64);

    // the feed's stop: a refused frame's callback still running when stop() is called has finished when it
    // returns, and none comes after it (main stops the feed before the link the callback calls goes away)
    {
        std::atomic<int> entered{0}, finished{0};
        PictureFeed feed([&] {
            entered++;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            finished++;
        });
        assert(feed.start(&why));
        Frame bad;
        bad.data = {0, 0, 0, 9, 1, 2, 3};  // a NAL longer than the frame: annex_b refuses it
        assert(feed.show(bad));
        for (int i = 0; i < 200 && !entered; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        assert(entered == 1);
        feed.stop();
        assert(finished == 1);
        feed.show(bad);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        assert(entered == 1);
        feed.stop();  // twice, and the destructor after it: harmless
    }
    puts("gamepad_decoder_test: ok");
    return 0;
}
