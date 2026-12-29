// SPDX-License-Identifier: MPL-2.0
// Android: the "Keep off the fastest cores" setting (core_choice.h has the rules, core_mover.h the system calls).
#ifdef __ANDROID__
#include "core_mover.h"

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

#include "../runtime.h"
#include "host.h"

namespace core_choice {
namespace {
struct Shared {
    std::mutex mu;
    std::condition_variable wake;
    Mover<LinuxSystem> mover;
    int refused = 0, refused_error = 0;  // at the last check
    std::chrono::steady_clock::time_point read_at{};
    bool running = false;  // the keeper thread (started with the first "on")
    bool on = false;
};
// (never destroyed: the keeper thread runs until the process ends)
Shared& shared() {
    static Shared* s = new Shared;
    return *s;
}
std::atomic<int> g_chosen{-1};  // -1: not asked yet

// The layout doesn't change, but while a core is offline its figures may be missing: until it is known it is read
// again, at most every 2 s.
const Layout& layout_locked(Shared& s) {
    const auto now = std::chrono::steady_clock::now();
    if (s.mover.layout.state == State::kUnreadable &&
        (s.read_at == std::chrono::steady_clock::time_point{} || now - s.read_at >= std::chrono::seconds(2))) {
        s.read_at = now;
        s.mover.layout = layout(read_cores("/sys/devices/system/cpu", int(sysconf(_SC_NPROCESSORS_CONF))));
    }
    return s.mover.layout;
}

void log_sweep(const Mover<LinuxSystem>& m, const Mover<LinuxSystem>::Result& r) {
    static std::string last;
    static int lines = 0;
    if (m.frame_threads.empty()) return;  // (nothing to say before the game runs)
    char line[256];
    if (r.refused)
        snprintf(line, sizeof line, "[perf] keep off the fastest cores: the system refused cores %s for %d frame threads (%s)",
                 names(m.layout.frame).c_str(), r.refused, strerror(r.error));
    else
        snprintf(line, sizeof line, "[perf] keep off the fastest cores: on, %s left free; %zu frame threads on cores %s, other threads on %s",
                 names(m.layout.fastest).c_str(), m.frame_threads.size(), names(r.frame_now).c_str(), names(m.layout.rest).c_str());
    // a line for each change (a frame thread more, refused, allowed again), not for every check
    if (last == line) {
        if (r.frame_moved && lines < 40) {
            lines++;
            LOG("[perf] keep off the fastest cores: %d frame threads had been given other cores, moved back", r.frame_moved);
        }
        return;
    }
    last = line;
    if (lines++ < 40) LOG("%s", line);
}

void keeper() {
    host::set_thread_name("core choice");
    Shared& s = shared();
    std::unique_lock lk(s.mu);
    bool applied = false, told = false;
    for (;;) {
        if (s.on) {
            if (layout_locked(s).usable()) {
                applied = true;
                const auto r = s.mover.sweep();
                s.refused = r.refused, s.refused_error = r.error;
                log_sweep(s.mover, r);
            } else if (!told) {
                told = true;
                LOG("[perf] keep off the fastest cores: %s", status(s.mover.layout, true).c_str());
            }
            s.wake.wait_for(lk, std::chrono::seconds(2));
        } else {
            if (applied) {
                applied = false;
                s.refused = 0;
                if (const int n = s.mover.restore())
                    LOG("[perf] keep off the fastest cores: off, but the system refused %d frame threads their cores (restart the game)", n);
                else LOG("[perf] keep off the fastest cores: off, frame threads on cores %s again", names(s.mover.pinned).c_str());
            }
            s.wake.wait(lk);
        }
    }
}

void apply_locked(Shared& s, bool on) {
    s.on = on;
    if (on && !s.running) {
        s.running = true;
        std::thread(keeper).detach();
    }
    s.wake.notify_all();
}
}  // namespace

bool env_override() {
    static const bool set = getenv("WWHD_AVOID_FASTEST_CORES") != nullptr;
    return set;
}
bool chosen() {
    int v = g_chosen.load();
    if (v < 0) {
        const char* e = getenv("WWHD_AVOID_FASTEST_CORES");
        g_chosen = v = e && atoi(e) != 0;
    }
    return v != 0;
}
void choose(bool on) {
    g_chosen = on;
    Shared& s = shared();
    std::lock_guard lk(s.mu);
    if (s.on != on) apply_locked(s, on);
}
std::string device_status(bool& available) {
    Shared& s = shared();
    std::lock_guard lk(s.mu);
    const Layout& l = layout_locked(s);
    available = l.usable();
    if (available && s.on && s.refused) return std::string("The system doesn't let the game choose its cores (") + strerror(s.refused_error) + ").";
    return status(l, s.on);
}
void frame_thread(bool add) {
    Shared& s = shared();
    std::lock_guard lk(s.mu);
    const pid_t tid = gettid();
    if (!add) {
        s.mover.frame_threads.erase(tid);
        return;
    }
    s.mover.frame_threads.insert(tid);
    if (!s.mover.pinned) s.mover.pinned = s.mover.sys.cores_of(tid);  // (the same for all of them)
    if (chosen()) apply_locked(s, true);
}
}  // namespace core_choice
#endif
