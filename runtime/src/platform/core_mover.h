// SPDX-License-Identifier: MPL-2.0
// Moves the game's threads for core_choice.h. `System` does the system calls (LinuxSystem below on Android and, for
// core_mover_linux_test, Linux; a simulated one in core_choice_test). Not thread safe: core_choice.cpp holds its lock.
#pragma once
#include "core_choice.h"

#include <cerrno>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace core_choice {
template <class System>
struct Mover {
    System sys;
    Layout layout;
    Mask pinned = 0;              // the frame threads' cores without the option (perf_hint.cpp)
    std::set<int> frame_threads;
    std::map<int, Mask> before;   // the cores of the threads moved so far, for the way back

    struct Result {
        int frame_moved = 0, others_moved = 0;
        int refused = 0, error = 0;  // frame threads the system didn't move, and why
        Mask frame_now = 0;          // the cores the frame threads have now, as the system says
    };

    bool ours(Mask m) const { return m == layout.frame || m == layout.rest; }

    void move(int t, bool frame, Result& r) {
        const Mask now = sys.cores_of(t);
        if (!now) return;  // ended
        const Mask want = wanted(layout, frame, now, pinned);
        if (want != now) {
            if (const int e = sys.give_cores(t, want); e == 0) {
                // the first move counts: later the system may have widened it. Cores the option gave (to the thread
                // that started this one) are none of its own.
                if (!ours(now)) before.emplace(t, now);
                (frame ? r.frame_moved : r.others_moved)++;
            } else if (frame && e != ESRCH) {
                r.refused++;
                r.error = e;
            }
        }
        if (frame) r.frame_now |= sys.cores_of(t);
    }
    // Every thread of the game. Repeated while the option is on: threads start later (and inherit their starter's
    // cores), and the system may give a thread all cores again when the game comes back to the foreground.
    Result sweep() {
        Result r;
        const std::vector<int> threads = sys.threads();
        const std::set<int> alive(threads.begin(), threads.end());
        if (!threads.empty()) std::erase_if(before, [&](const auto& e) { return !alive.count(e.first); });
        for (int t : threads) move(t, frame_threads.count(t) != 0, r);
        return r;
    }
    // Off again: each thread gets the cores it had; one started meanwhile gets all of them. Returns how many frame
    // threads the system refused.
    int restore() {
        int refused = 0;
        for (int t : sys.threads()) {
            const auto b = before.find(t);
            const Mask now = sys.cores_of(t), want = b != before.end() ? b->second : now && ours(now) ? layout.all : 0;
            if (!want) continue;
            const int e = sys.give_cores(t, want);
            if (e && e != ESRCH && frame_threads.count(t)) refused++;
        }
        before.clear();
        return refused;
    }
};
}  // namespace core_choice

#ifdef __linux__
#include <dirent.h>
#include <sched.h>

#include <cstdio>
#include <cstdlib>

namespace core_choice {
inline long read_number(const std::string& path) {
    long v = 0;
    if (FILE* f = fopen(path.c_str(), "r")) {
        if (fscanf(f, "%ld", &v) != 1 || v < 0) v = 0;
        fclose(f);
    }
    return v;
}
inline std::vector<Core> read_cores(const std::string& root, int cores) {
    std::vector<Core> r(cores > 0 ? size_t(cores) : 0);
    for (size_t i = 0; i < r.size(); i++) {
        const std::string cpu = root + "/cpu" + std::to_string(i);
        r[i] = {read_number(cpu + "/cpu_capacity"), read_number(cpu + "/cpufreq/cpuinfo_max_freq")};
    }
    return r;
}

struct LinuxSystem {
    Mask cores_of(int tid) const {  // 0: the thread ended
        cpu_set_t set;
        CPU_ZERO(&set);
        if (sched_getaffinity(tid, sizeof set, &set) != 0) return 0;
        Mask m = 0;
        for (int i = 0; i < 64; i++)
            if (CPU_ISSET(i, &set)) m |= Mask(1) << i;
        return m;
    }
    int give_cores(int tid, Mask m) const {  // 0 or errno
        cpu_set_t set;
        CPU_ZERO(&set);
        for (int i = 0; i < 64; i++)
            if (m >> i & 1) CPU_SET(i, &set);
        return sched_setaffinity(tid, sizeof set, &set) == 0 ? 0 : errno;
    }
    std::vector<int> threads() const {
        std::vector<int> r;
        if (DIR* d = opendir("/proc/self/task")) {
            while (dirent* e = readdir(d))
                if (const int t = atoi(e->d_name); t > 0) r.push_back(t);
            closedir(d);
        }
        return r;
    }
};
}  // namespace core_choice
#endif
