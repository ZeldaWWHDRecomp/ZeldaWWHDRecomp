// Durations for the stats line, as android-gamepad's Samples.java: added from any thread, drained as percentiles.
#pragma once
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace gamepad {

class Samples {
public:
    void add(int64_t ns);
    // "p50 1.00 p95 2.00 max 3.00 ms (n 100)" (nearest rank), or "none"; then empty
    std::string drain(std::initializer_list<int> percents);

private:
    std::mutex mu_;
    std::vector<int64_t> ns_;
};

}  // namespace gamepad
