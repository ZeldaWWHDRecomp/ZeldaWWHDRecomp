#include "samples.h"

#include <algorithm>
#include <cstdio>

namespace gamepad {

void Samples::add(int64_t ns) {
    std::lock_guard lk(mu_);
    if (ns_.size() < 100000) ns_.push_back(ns);
}

std::string Samples::drain(std::initializer_list<int> percents) {
    std::vector<int64_t> s;
    {
        std::lock_guard lk(mu_);
        s.swap(ns_);
    }
    if (s.empty()) return "none";
    std::sort(s.begin(), s.end());
    std::string out;
    char b[64];
    for (const int p : percents) {
        const size_t rank = std::max<size_t>(1, (size_t(p) * s.size() + 99) / 100);
        snprintf(b, sizeof b, "p%d %.2f ", p, s[rank - 1] / 1e6);
        out += b;
    }
    snprintf(b, sizeof b, "max %.2f ms (n %zu)", s.back() / 1e6, s.size());
    return out + b;
}

}  // namespace gamepad
