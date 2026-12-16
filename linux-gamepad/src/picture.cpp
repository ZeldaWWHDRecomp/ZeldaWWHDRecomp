#include "picture.h"

namespace gamepad {

PictureFeed::~PictureFeed() {
    {
        std::lock_guard lk(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

bool PictureFeed::start(std::string* why) {
    if (!decoder_.open(why)) return false;
    thread_ = std::thread([this] { run(); });
    return true;
}

void PictureFeed::reset() {
    queue_.clear();
    {
        std::lock_guard lk(mu_);
        flush_ = true;
    }
    cv_.notify_all();
}

bool PictureFeed::show(Frame f) {
    const bool taken = queue_.offer(std::move(f));
    { std::lock_guard lk(mu_); }  // the decoder's thread is waiting, or will see the frame before it does
    cv_.notify_all();
    return taken;
}

bool PictureFeed::latest(uint64_t* serial, Picture* out) {
    std::lock_guard lk(mu_);
    if (serial_ == *serial) return false;
    *serial = serial_;
    *out = picture_;
    return true;
}

void PictureFeed::run() {
    Picture pic;
    while (true) {
        std::optional<Frame> f;
        {
            std::unique_lock lk(mu_);
            cv_.wait_for(lk, std::chrono::milliseconds(20), [&] { return stop_ || flush_ || (f = queue_.poll()); });
            if (stop_) return;
            if (flush_) {
                flush_ = false;
                lk.unlock();
                decoder_.flush();
                continue;
            }
        }
        if (!f) continue;
        bool got = false;
        const auto au = annex_b(f->data);
        if (!au || !decoder_.decode(*au, &pic, &got)) {
            refused_();
            continue;
        }
        if (got) {
            pic.time_ns = f->time_ns;
            pic.arrived_ns = f->arrived_ns;
            pic.decoded_ns = remote_pad::clock_ns();
            std::lock_guard lk(mu_);
            std::swap(picture_, pic);
            serial_++;
        }
    }
}

}  // namespace gamepad
