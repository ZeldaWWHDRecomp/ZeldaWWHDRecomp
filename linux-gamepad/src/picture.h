// The GamePad picture between the link and the window: whole frames from the link's thread go to a decoder
// thread of their own (so the link never waits for the codec), and the window takes the newest picture.
#pragma once
#include "decoder.h"
#include "link.h"
#include "video.h"

#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace gamepad {

class PictureFeed : public Link::Display {
public:
    // refused: on the decoder's thread, a frame it could not decode (ask the game for a keyframe)
    explicit PictureFeed(std::function<void()> refused) : refused_(std::move(refused)) {}
    ~PictureFeed() override { stop(); }
    bool start(std::string* why);  // false: no picture here (why says what is missing)
    // ends the decoder's thread: once it returns, refused is not running and is not called again
    void stop();

    void reset() override;
    bool show(Frame f) override;

    // the window's thread: the newest picture, when there is one newer than *serial
    bool latest(uint64_t* serial, Picture* out);

private:
    void run();
    std::function<void()> refused_;
    Decoder decoder_;
    FrameQueue queue_;
    std::mutex mu_;
    std::condition_variable cv_;
    bool stop_ = false, flush_ = false;
    Picture picture_;
    uint64_t serial_ = 0;
    std::thread thread_;
};

}  // namespace gamepad
