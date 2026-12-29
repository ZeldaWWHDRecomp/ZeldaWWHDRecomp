// The GamePad speaker on this device's sound output (SDL3), as android-gamepad's Speaker.java: the link's thread
// fills the jitter buffer (jitter.h), SDL's audio thread drains it.
#pragma once
#include "jitter.h"
#include "link.h"

#include <SDL3/SDL.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace gamepad {

class Speaker : public Link::Sound {
public:
    ~Speaker() override { close(); }
    // the default output, 48 kHz stereo; false: none (*why says why), so the computer keeps the GamePad speaker
    bool open(std::string* why);
    // before SDL_Quit: once it returns SDL calls nothing here
    void close();

    void reset() override;
    void push(const remote_pad::AudioPiece& p) override;

    struct Stats {
        uint64_t played = 0, dropped = 0;  // frames
        int underruns = 0, trims = 0, buffered = 0;
    };
    Stats stats();

private:
    static void SDLCALL feed(void* self, SDL_AudioStream* stream, int additional, int total);
    std::mutex mu_;
    JitterBuffer buffer_;
    bool output_started_ = false;
    std::vector<int16_t> chunk_;
    SDL_AudioStream* stream_ = nullptr;
};

}  // namespace gamepad
