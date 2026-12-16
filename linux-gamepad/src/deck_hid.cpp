#include "deck_hid.h"

#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef __linux__
#include <dirent.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <fstream>
#endif

namespace gamepad {
using namespace remote_pad;

namespace {

int16_t i16(const uint8_t* p) { return int16_t(p[0] | (p[1] << 8)); }
uint16_t u16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }

// STEAMDECK_LBUTTON_* / _HBUTTON_* (bit numbers in the 64-bit field) to the protocol's buttons. The back
// buttons, the pads and Quick Access (Steam's own) are left to Steam.
constexpr std::pair<int, uint32_t> kButtons[] = {
    {7, kA}, {5, kB}, {6, kX}, {4, kY}, {3, kLB}, {2, kRB}, {22, kL3}, {26, kR3},
    {14, kMenu}, {12, kOptions}, {13, kHome},
    {8, kDUp}, {11, kDDown}, {10, kDLeft}, {9, kDRight},
};

float stick(int16_t v) { return std::max(-1.0f, v / 32767.0f); }

}  // namespace

std::optional<DeckReport> parse_deck_report(const uint8_t* d, size_t n) {
    // ValveInReportHeader_t: version u16 = 1, type u8 = 9 (the Deck's state), length u8
    if (n != kDeckReportSize || d[0] != 1 || d[1] != 0 || d[2] != 9) return std::nullopt;
    DeckReport r;
    r.packet = uint32_t(d[4] | (d[5] << 8) | (d[6] << 16) | (uint32_t(d[7]) << 24));
    for (int i = 0; i < 8; i++) r.buttons |= uint64_t(d[8 + i]) << (8 * i);
    for (int k = 0; k < 3; k++) {
        r.accel[k] = i16(d + 24 + 2 * k);
        r.gyro[k] = i16(d + 30 + 2 * k);
    }
    r.lt = std::min<uint16_t>(u16(d + 44), 32767);
    r.rt = std::min<uint16_t>(u16(d + 46), 32767);
    r.lx = i16(d + 48);
    r.ly = i16(d + 50);
    r.rx = i16(d + 52);
    r.ry = i16(d + 54);
    return r;
}

void deck_controls(const DeckReport& r, Input& in) {
    in.controller = true;
    in.buttons = 0;
    for (const auto& [bit, b] : kButtons)
        if (r.buttons >> bit & 1) in.buttons |= b;
    in.lx = stick(r.lx);
    in.ly = stick(r.ly);
    in.rx = stick(r.rx);
    in.ry = stick(r.ry);
    in.lt = r.lt / 32767.0f;
    in.rt = r.rt / 32767.0f;
}

void deck_motion(const DeckReport& r, bool flip_y, float gyro[3], float accel[3]) {
    // SDL's scales: gyro 2000 deg/s at 32768, accel 2 g at 32768
    constexpr float kGyro = 2000.0f / 32768.0f * 3.14159265358979f / 180.0f, kAccel = 2.0f * 9.80665f / 32768.0f;
    for (int k = 0; k < 3; k++) {
        gyro[k] = r.gyro[k] * kGyro;
        accel[k] = r.accel[k] * kAccel;
    }
    if (flip_y) {
        gyro[1] = -gyro[1];
        accel[1] = -accel[1];
    }
}

#ifdef __linux__
namespace {
// the first 28DE:12FD hidraw device that opens, read-only; -1 and *why when none
int find_device(std::string* name, std::string* why) {
    DIR* dir = opendir("/sys/class/hidraw");
    if (!dir) { *why = "no hidraw devices"; return -1; }
    int found = -1;
    std::string denied;
    while (dirent* e = readdir(dir)) {
        if (strncmp(e->d_name, "hidraw", 6) != 0) continue;
        // HID_ID=bus:vendor:product (8 hex digits each), HID_NAME=the product
        std::ifstream ue(std::string("/sys/class/hidraw/") + e->d_name + "/device/uevent");
        std::string line, id, product_name;
        for (int i = 0; i < 32 && std::getline(ue, line); i++) {
            if (line.rfind("HID_ID=", 0) == 0) id = line.substr(7);
            if (line.rfind("HID_NAME=", 0) == 0) product_name = line.substr(9, 128);
        }
        unsigned bus = 0, vendor = 0, product = 0;
        if (sscanf(id.c_str(), "%x:%x:%x", &bus, &vendor, &product) != 3 || vendor != kValve || product != kInputPlumberDeck) continue;
        const std::string dev = std::string("/dev/") + e->d_name;
        const int fd = ::open(dev.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) {
            denied = dev + ": " + strerror(errno);
            continue;
        }
        // the device behind the descriptor, not only the name in /sys
        hidraw_devinfo info{};
        if (ioctl(fd, HIDIOCGRAWINFO, &info) != 0 || uint16_t(info.vendor) != kValve || uint16_t(info.product) != kInputPlumberDeck) {
            ::close(fd);
            continue;
        }
        found = fd;
        *name = printable(product_name, kMaxName);
        break;
    }
    closedir(dir);
    if (found < 0) *why = denied.empty() ? "no InputPlumber controller (28DE:12FD)" : denied;
    return found;
}
}  // namespace

bool DeckHid::open(OnReport on_report, OnLost on_lost, std::string* why) {
    close();
    std::string found_name;
    fd_ = find_device(&found_name, why);
    if (fd_ < 0) return false;
    name_ = found_name.empty() ? "Handheld controls" : found_name;
    run_ = true;
    thread_ = std::thread([this, on_report = std::move(on_report), on_lost = std::move(on_lost)] {
        uint8_t buf[256];
        while (run_) {
            if (fd_ < 0) {  // gone (InputPlumber restarted, say): looked for again every second
                for (int i = 0; i < 10 && run_; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
                std::string name, why;
                if (run_) fd_ = find_device(&name, &why);
                continue;
            }
            pollfd p{fd_, POLLIN, 0};
            if (poll(&p, 1, 100) <= 0) continue;
            bool gone = p.revents & (POLLERR | POLLHUP | POLLNVAL);
            if (!gone) {
                const ssize_t n = read(fd_, buf, sizeof buf);
                gone = n < 0 && errno != EAGAIN && errno != EINTR;
                if (n > 0) {
                    if (const auto r = parse_deck_report(buf, size_t(n))) on_report(*r, clock_ns());
                }
            }
            if (gone) {
                ::close(fd_);
                fd_ = -1;
                on_lost();  // its last report is not held
            }
        }
    });
    return true;
}

void DeckHid::close() {
    run_ = false;
    if (thread_.joinable()) thread_.join();
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}
#else
bool DeckHid::open(OnReport, OnLost, std::string* why) {
    *why = "hidraw is Linux only";
    return false;
}
void DeckHid::close() {}
#endif

}  // namespace gamepad
