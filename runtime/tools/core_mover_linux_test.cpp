// SPDX-License-Identifier: MPL-2.0
// platform/core_mover.h against a real Linux kernel: the figures are read from a made-up /sys folder, the threads are
// this test's own. Needs four cores the process may use; with fewer it says so and passes.
#include "platform/core_mover.h"

#include <sys/syscall.h>
#include <unistd.h>

#include <atomic>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace core_choice;

int main() {
    LinuxSystem sys;
    const int me = int(syscall(SYS_gettid));
    const Mask allowed = sys.cores_of(me);
    std::vector<int> cpu;
    for (int i = 0; i < 64; i++)
        if (allowed >> i & 1) cpu.push_back(i);
    if (cpu.size() < 4) {
        std::printf("core mover: skipped, %zu cores allowed (needs 4)\n", cpu.size());
        return 0;
    }
    // the last two allowed cores are the fastest, the others performance cores
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / ("wwhd-core-mover-" + std::to_string(getpid()));
    const int n = cpu.back() + 1;
    for (int i = 0; i < n; i++) {
        const fs::path dir = root / ("cpu" + std::to_string(i));
        fs::create_directories(dir / "cpufreq");
        const bool fast = i == cpu.back() || i == cpu[cpu.size() - 2];
        std::ofstream(dir / "cpu_capacity") << (fast ? 1024 : 791) << "\n";
        std::ofstream(dir / "cpufreq/cpuinfo_max_freq") << (fast ? 4320000 : 3532800) << "\n";
    }
    Mover<LinuxSystem> m;
    m.layout = layout(read_cores(root.string(), n));
    assert(m.layout.usable() && count(m.layout.fastest) == 2);
    assert(layout(read_cores(root.string() + "/none", n)).state == State::kUnreadable);
    fs::remove_all(root);

    // a frame thread on the fastest cores, as perf_hint.cpp leaves it, that starts another thread
    std::atomic<int> frame{0}, child{0}, late{0};
    std::atomic<bool> start_late{false}, stop{false};
    std::thread t([&] {
        const int self = int(syscall(SYS_gettid));
        assert(sys.give_cores(self, m.layout.fastest) == 0);
        std::thread c([&] { child = int(syscall(SYS_gettid)); while (!stop) std::this_thread::yield(); });
        while (!child) std::this_thread::yield();
        frame = self;
        while (!start_late) std::this_thread::yield();
        std::thread l([&] { late = int(syscall(SYS_gettid)); while (!stop) std::this_thread::yield(); });
        c.join();
        l.join();
    });
    while (!frame) std::this_thread::yield();
    assert(sys.cores_of(child) == m.layout.fastest);  // inherited: why the option moves every thread
    m.pinned = m.layout.fastest;
    m.frame_threads = {frame};
    const auto r = m.sweep();
    assert(r.frame_moved == 1 && r.others_moved >= 2 && !r.refused);
    for (int tid : sys.threads()) assert(!(sys.cores_of(tid) & m.layout.fastest));
    start_late = true;
    while (!late) std::this_thread::yield();
    m.sweep();
    assert(!(sys.cores_of(late) & m.layout.fastest));
    assert(m.restore() == 0);
    assert(sys.cores_of(frame) == m.layout.fastest && sys.cores_of(child) == m.layout.fastest);
    assert(sys.cores_of(me) == allowed && (sys.cores_of(late) & m.layout.fastest));
    stop = true;
    t.join();
    std::puts("core mover: ok");
}
