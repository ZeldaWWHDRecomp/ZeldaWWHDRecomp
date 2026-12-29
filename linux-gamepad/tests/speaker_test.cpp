// The GamePad speaker (speaker.h) on SDL's disk output, which takes samples at the real rate and writes what
// reaches the output to a file: what is pushed is heard as sent, running out is an underrun, a missing output
// says so, and close() ends it.
#include "speaker.h"

#include <cassert>
#include <cstdlib>
#include <unistd.h>
#include <fstream>
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>

using namespace gamepad;
using namespace remote_pad;

static void push_ms(Speaker& s, uint32_t* seq, int ms) {
    std::vector<int16_t> lr(288);
    for (size_t i = 0; i < lr.size(); i += 2) lr[i] = 1000, lr[i + 1] = -2000;  // left, right
    for (int i = 0; i < ms / 3; i++) {
        const auto bytes = encode_audio(1, ++*seq, lr.data(), 144);
        s.push(*parse_audio(bytes.data(), bytes.size()));
    }
}

static bool until(const std::function<bool()>& f, int ms) {
    for (int i = 0; i < ms / 5; i++) {
        if (f()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return f();
}

int main() {
    // no such output: refused with a reason, nothing to close
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "no-such-driver");
    SDL_Init(SDL_INIT_AUDIO);  // it may fail here already: the open below must refuse either way
    {
        Speaker s;
        std::string why;
        assert(!s.open(&why) && !why.empty());
    }
    SDL_Quit();

    char dir[] = "/tmp/wwhd-speaker-test.XXXXXX";
    assert(mkdtemp(dir));
    const std::string out = std::string(dir) + "/out.raw";
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
    SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, out.c_str());
    assert(SDL_Init(SDL_INIT_AUDIO));
    Speaker s;
    std::string why;
    // what came while the output opened is cut to the 40 ms target when it starts, not kept as extra delay
    uint32_t seq = 0;
    push_ms(s, &seq, 99);
    assert(s.open(&why));
    assert(until([&] { return s.stats().played > 0; }, 2000));
    assert(s.stats().trims == 1 && s.stats().dropped == (99 - 40) * 48);
    assert(until([&] { return s.stats().underruns == 1; }, 2000) && s.stats().played == 40 * 48);
    s.reset();
    seq = 0;
    push_ms(s, &seq, 90);  // 30 pieces: past the 40 ms target, under the 120 ms limit
    // all of it played at the real rate, then the end is an underrun (silence, waiting for the target again)
    assert(until([&] { return s.stats().played >= (40 + 90) * 48 && s.stats().underruns == 2; }, 2000));
    assert(s.stats().buffered == 0);
    // a new session: any sequence number is next, and it plays again
    s.reset();
    seq = 0;
    push_ms(s, &seq, 60);
    assert(until([&] { return s.stats().underruns == 3; }, 2000) && s.stats().trims == 1);
    // closed: SDL calls nothing more, so what is pushed now stays
    s.close();
    const uint64_t played = s.stats().played;
    push_ms(s, &seq, 60);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    assert(s.stats().played == played && s.stats().buffered == 60 * 48);
    s.close();  // twice: harmless
    SDL_Quit();
    // what reached the output (16-bit stereo, as asked for): every played frame, left and right as sent, and
    // silence otherwise
    std::ifstream f(out, std::ios::binary);
    std::vector<char> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    uint64_t heard = 0, other = 0;
    for (size_t i = 0; i + 4 <= raw.size(); i += 4) {
        const auto sample = [&](size_t at) { return int16_t(uint16_t(uint8_t(raw[at]) | (uint8_t(raw[at + 1]) << 8))); };
        const int16_t l = sample(i), r = sample(i + 2);
        if (l == 1000 && r == -2000) heard++;
        else if (l != 0 || r != 0) other++;
    }
    assert(heard == played && other == 0);
    unlink(out.c_str());
    rmdir(dir);
    puts("gamepad_speaker_test: ok");
    return 0;
}
