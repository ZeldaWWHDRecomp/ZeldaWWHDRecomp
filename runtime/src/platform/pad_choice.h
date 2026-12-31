// SPDX-License-Identifier: MPL-2.0
// One controller for this copy of the game (two copies on one computer, docs/online-coop.md): the copy
// reads the chosen controller and ignores every other one, also while its window is not in front.
// Keyboard and mouse still follow the window focus. Nothing chosen (the default): every controller, as
// before. Used by both desktop hosts (input_sdl.cpp, gfx/input.mm).
//
// What names a controller, from strong to weak: its serial number (the Bluetooth address on PlayStation
// and Switch pads; many pads have none), the host's device path (the same for every program while the pad
// stays connected; a reconnect or a restart may change it), its model (SDL's GUID, else its name: two
// identical pads share it). Where the model alone is left and several pads fit, or the choice says two
// identical pads are around ("ask"), no pad is taken until L + R are held on one: two copies never end up
// on the same pad by a guess. The macOS app (GameController) has only names.
//
// Order of precedence: the running "Play on this computer" session (set_session), WWHD_CONTROLLER, the
// Controls setting. A choice is a text "name=...;guid=...;serial=...;path=...;ask=1"; a text without "="
// is a controller's name. Plain C++ (runtime/tools/pad_choice_test.cpp).
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace pad_choice {

struct Device {
    uint64_t id = 0;  // the host's device id
    std::string guid, name, serial, path;
};
struct Spec {
    std::string guid, name, serial, path;
    bool ask = false;  // several pads like this one: never taken by model alone
    bool empty() const { return guid.empty() && name.empty() && serial.empty() && path.empty(); }
};

inline std::string encode(const Spec& s) {
    std::string out;
    auto add = [&](const char* key, std::string v) {
        if (v.empty()) return;
        std::replace(v.begin(), v.end(), ';', ',');
        out += (out.empty() ? "" : ";") + std::string(key) + "=" + v;
    };
    add("name", s.name);
    add("guid", s.guid);
    add("serial", s.serial);
    add("path", s.path);
    if (s.ask) add("ask", "1");
    return out;
}
inline Spec parse(const std::string& text) {
    Spec s;
    if (text.find('=') == std::string::npos) {
        s.name = text;
        return s;
    }
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find(';', at);
        if (end == std::string::npos) end = text.size();
        const std::string part = text.substr(at, end - at);
        at = end + 1;
        const size_t eq = part.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = part.substr(0, eq), value = part.substr(eq + 1);
        if (key == "name") s.name = value;
        else if (key == "guid") s.guid = value;
        else if (key == "serial") s.serial = value;
        else if (key == "path") s.path = value;
        else if (key == "ask") s.ask = value == "1";
    }
    return s;
}

// the same kind of pad (GUID where both have one, else the name), and not provably another unit
inline bool same_model(const Spec& s, const Device& d) {
    if (!s.serial.empty() && !d.serial.empty() && s.serial != d.serial) return false;
    if (!s.guid.empty() && !d.guid.empty()) return s.guid == d.guid;
    // (a choice naming only a serial or a path has no model to fall back on)
    std::string n = d.name;
    std::replace(n.begin(), n.end(), ';', ',');
    return !s.name.empty() && s.name == n;
}

// the choice that names `d` among the connected pads
inline Spec spec_of(const Device& d, const std::vector<Device>& present) {
    Spec s{d.guid, d.name, d.serial, d.path, false};
    std::replace(s.name.begin(), s.name.end(), ';', ',');
    if (d.serial.empty())
        s.ask = std::count_if(present.begin(), present.end(), [&](const Device& o) { return o.id != d.id && same_model(s, o); }) > 0;
    return s;
}

// the hosts' controller list (input.h ControllerInfo) as devices
template <class Info> std::vector<Device> devices_of(const std::vector<Info>& list) {
    std::vector<Device> out;
    for (const auto& c : list) out.push_back({c.id, c.guid, c.name, c.serial, c.path});
    return out;
}
// its name in a list of the connected pads: identical ones numbered
inline std::string label(const Device& d, const std::vector<Device>& present) {
    int n = 0, at = 0;
    for (const Device& o : present)
        if (o.name == d.name) {
            n++;
            if (o.id == d.id) at = n;
        }
    return d.name + (n > 1 ? " (" + std::to_string(at) + ")" : std::string());
}

enum class State { kAll, kBound, kWaiting, kAsk };  // all pads; one; chosen pad missing; hold L + R

class Selector {
public:
    // `id`: the very pad meant, when the caller knows it (picked in this process)
    void set(const Spec& spec, std::optional<uint64_t> id = std::nullopt) {
        spec_ = spec;
        bound_ = id;
        others_.clear();
        state_ = spec.empty() ? State::kAll : State::kWaiting;
    }
    State state() const { return state_; }
    bool restricted() const { return state_ != State::kAll; }
    std::optional<uint64_t> bound() const { return bound_; }
    const Spec& spec() const { return spec_; }
    bool uses(uint64_t id) const { return !restricted() || (bound_ && *bound_ == id); }

    // the connected pads now; returns the state
    State update(const std::vector<Device>& present) {
        if (spec_.empty()) return state_ = State::kAll;
        auto here = [&](uint64_t id) {
            return std::any_of(present.begin(), present.end(), [&](const Device& d) { return d.id == id; });
        };
        if (bound_) {
            for (const Device& d : present)
                if (d.id == *bound_) return state_ = State::kBound;
            // gone: the pads that were there beside it are other players' and are not taken by model
            bound_.reset();
            others_ = seen_;
        }
        seen_.clear();
        for (const Device& d : present) seen_.push_back(d.id);
        std::erase_if(others_, [&](uint64_t id) { return !here(id); });
        if (!spec_.serial.empty())
            for (const Device& d : present)
                if (d.serial == spec_.serial) return bind(d, present);
        const auto other = [&](const Device& d) { return std::find(others_.begin(), others_.end(), d.id) != others_.end(); };
        if (!spec_.path.empty())
            for (const Device& d : present)
                if (d.path == spec_.path && same_model(spec_, d) && !other(d)) return bind(d, present);
        const Device* found = nullptr;
        int n = 0;
        for (const Device& d : present)
            if (same_model(spec_, d) && !other(d)) found = &d, n++;
        if (n == 1 && !spec_.ask) return bind(*found, present);
        return state_ = n ? State::kAsk : State::kWaiting;
    }
    // L + R held on pad `id` while no pad is bound: it is this copy's, if it is the chosen kind
    bool claim(uint64_t id, const std::vector<Device>& present) {
        if (state_ != State::kAsk) return false;
        for (const Device& d : present)
            if (d.id == id && same_model(spec_, d)) {
                bind(d, present);
                return true;
            }
        return false;
    }

private:
    State bind(const Device& d, const std::vector<Device>& present) {
        bound_ = d.id;
        // what this unit looks like now, for its next reconnect
        if (!d.serial.empty()) spec_.serial = d.serial;
        if (!d.path.empty()) spec_.path = d.path;
        seen_.clear();
        for (const Device& o : present) seen_.push_back(o.id);
        others_.clear();
        return state_ = State::kBound;
    }
    Spec spec_;
    std::optional<uint64_t> bound_;
    std::vector<uint64_t> seen_, others_;
    State state_ = State::kAll;
};

// ---- this process's choice -------------------------------------------------------------------------
struct Process {
    std::mutex mu;                   // session_*
    std::string session;             // "Play on this computer": not saved
    std::optional<uint64_t> session_id;
    uint32_t session_gen = 0;
    // main thread
    Selector selector;
    std::string source;
    uint32_t source_gen = ~0u;
    std::atomic<bool> restricted{false};
};
inline Process& process() {
    static Process p;
    return p;
}
// any thread; an empty text ends the session's choice
inline void set_session(const std::string& spec, std::optional<uint64_t> id = std::nullopt) {
    Process& p = process();
    std::lock_guard lk(p.mu);
    p.session = spec;
    p.session_id = id;
    p.session_gen++;
}
// any thread: this copy reads one controller only
inline bool restricted() { return process().restricted.load(std::memory_order_relaxed); }
// main thread, each poll: `setting` is the Controls choice, `present` every connected pad
inline Selector& update(const std::string& setting, const std::vector<Device>& present) {
    Process& p = process();
    std::string source;
    std::optional<uint64_t> id;
    uint32_t gen;
    {
        std::lock_guard lk(p.mu);
        source = p.session;
        id = p.session_id;
        gen = p.session_gen;
    }
    if (source.empty()) {
        const char* env = std::getenv("WWHD_CONTROLLER");
        source = env && *env ? env : setting;
        id.reset();
    }
    if (source != p.source || gen != p.source_gen) {
        p.source = source;
        p.source_gen = gen;
        p.selector.set(parse(source), id);
    }
    p.selector.update(present);
    p.restricted.store(p.selector.restricted(), std::memory_order_relaxed);
    return p.selector;
}
// main thread, after update(): what to tell the player now (empty: nothing), repeated while it lasts
inline std::string message(double now_s) {
    static State last = State::kAll;
    static double again = 0;
    const State s = process().selector.state();
    const bool changed = s != last;
    last = s;
    if (s != State::kAsk && s != State::kWaiting) return {};
    if (!changed && now_s < again) return {};
    again = now_s + 6;
    if (changed && s == State::kWaiting) again = now_s + 3;  // (pads still arriving at start)
    const std::string name = process().selector.spec().name;
    if (s == State::kAsk) return "Hold L + R on the controller for this game";
    if (changed) return {};
    return "Controller for this game not connected" + (name.empty() ? std::string() : ": " + name);
}

}  // namespace pad_choice
