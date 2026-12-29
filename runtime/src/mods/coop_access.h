// SPDX-License-Identifier: MPL-2.0
// Who may join a game hosted directly (coop_net.cpp): the address a hello may come from and the join code the host
// shows. Neither encrypts anything: play over the internet belongs on a VPN (docs/online-coop.md).
// No game here: tested in runtime/tools/coop_guard_test.cpp.
#pragma once
#include <cstdint>
#include <string>

namespace mods::coop::access {

// an IPv4 address (host byte order) on this computer, the local network or a VPN: 127/8, 10/8, 172.16/12,
// 192.168/16, 169.254/16 (link local) and 100.64/10 (carrier NAT space, which Tailscale uses)
constexpr bool local_address(uint32_t a) {
    return a >> 24 == 127 || a >> 24 == 10 || (a & 0xFFF00000u) == 0xAC100000u || (a & 0xFFFF0000u) == 0xC0A80000u ||
           (a & 0xFFFF0000u) == 0xA9FE0000u || (a & 0xFFC00000u) == 0x64400000u;
}

// a join code: kCodeLength of these (no 0/O, 1/I/L, which are read for each other)
inline constexpr char kCodeLetters[] = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
constexpr int kCodeLength = 6;
// as typed: capitals, no spaces or dashes, at most 16
inline std::string clean_code(const std::string& typed) {
    std::string out;
    for (const char c : typed)
        if (c != ' ' && c != '-' && out.size() < 16) out += c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
    return out;
}
template <class Random> std::string new_code(Random&& random) {
    std::string out;
    for (int i = 0; i < kCodeLength; i++) out += kCodeLetters[random() % (sizeof kCodeLetters - 1)];
    return out;
}
// (every character looked at, whatever differs first)
inline bool same_code(const std::string& a, const std::string& b) {
    unsigned diff = (unsigned)(a.size() ^ b.size());
    for (size_t i = 0; i < a.size(); i++) diff |= (unsigned char)a[i] ^ (b.empty() ? 0u : (unsigned char)b[i % b.size()]);
    return diff == 0;
}

// wrong codes: after kTries from one address it is not heard for kLockMs; kAllTries from all addresses together in that
// time close the door to every new player until it passes (so guessing from many addresses is as slow). A game sends
// its hello again until it hears the answer: the same `attempt` (its port and code; 0: none) again is one guess
struct Guesses {
    static constexpr int kTries = 5, kAllTries = 30, kAddresses = 64;
    static constexpr uint32_t kLockMs = 60000;
    struct One { uint32_t addr = 0, since = 0; int wrong = 0; uint64_t last = 0; } one[kAddresses];
    uint32_t since = 0;
    int all = 0;
    bool locked(uint32_t addr, uint32_t now) const {
        if (all >= kAllTries && now - since < kLockMs) return true;
        for (const One& o : one)
            if (o.wrong >= kTries && o.addr == addr && now - o.since < kLockMs) return true;
        return false;
    }
    void wrong(uint32_t addr, uint32_t now, uint64_t attempt = 0) {
        if (attempt)
            for (const One& o : one)
                if (o.wrong && o.addr == addr && o.last == attempt && now - o.since < kLockMs) return;
        if (!all || now - since >= kLockMs) since = now, all = 0;
        all++;
        One* slot = &one[0];
        for (One& o : one) {
            if (o.wrong && o.addr == addr) { slot = &o; break; }
            if (!o.wrong || now - o.since > now - slot->since) slot = &o;  // (else a free one or the oldest)
        }
        if (slot->addr != addr || now - slot->since >= kLockMs) *slot = {addr, now, 0};
        slot->wrong++;
        slot->last = attempt;
    }
};

}  // namespace mods::coop::access
