#include "speaker.h"

namespace gamepad {

bool Speaker::open(std::string* why) {
    close();
    const SDL_AudioSpec spec{SDL_AUDIO_S16LE, 2, JitterBuffer::kRate};
    chunk_.reserve(size_t(8192) * 2);  // the audio thread then allocates nothing for a usual request
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &Speaker::feed, this);
    if (!stream_ || !SDL_ResumeAudioStreamDevice(stream_)) {
        *why = SDL_GetError();
        close();
        return false;
    }
    return true;
}

void Speaker::close() {
    if (stream_) SDL_DestroyAudioStream(stream_);  // (waits for a feed that is running)
    stream_ = nullptr;
}

void Speaker::reset() {
    std::lock_guard lk(mu_);
    buffer_.reset();
}

void Speaker::push(const remote_pad::AudioPiece& p) {
    std::lock_guard lk(mu_);
    buffer_.push(p);
}

Speaker::Stats Speaker::stats() {
    std::lock_guard lk(mu_);
    return {buffer_.played, buffer_.dropped, buffer_.underruns, buffer_.trims, buffer_.buffered()};
}

void Speaker::feed(void* self, SDL_AudioStream* stream, int additional, int) {
    auto* s = static_cast<Speaker*>(self);
    const int frames = additional / 4;
    if (frames <= 0) return;
    {
        std::lock_guard lk(s->mu_);
        // what came while the output opened would stay as extra latency
        if (!s->output_started_) s->buffer_.trim();
        s->output_started_ = true;
        s->chunk_.resize(size_t(frames) * 2);
        s->buffer_.pull(frames, s->chunk_.data());
    }
    SDL_PutAudioStreamData(stream, s->chunk_.data(), frames * 4);
}

}  // namespace gamepad
