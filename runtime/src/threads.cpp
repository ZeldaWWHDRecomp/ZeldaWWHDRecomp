#include "game_clock.h"
#include "mods/fast_forward.h"
#include "mods/story_native_stage_owner.h"
// Guest threads run on host pthreads. OS synchronization objects live in guest
// memory (the game allocates them) and are backed by host objects keyed by
// their guest address.
#ifndef _WIN32
#include <dlfcn.h>
#endif
#ifdef __APPLE__
#include <mach/mach.h>
#endif
#include "platform/host.h"
#include "platform/sleep.h"
#ifdef __APPLE__
#include <pthread/qos.h>
#endif


#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <set>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "runtime.h"
#include "hot_wait.h"
#include "native_quiescence.h"
#include "native_quiescence_audit.h"
#include "savestate.h"
#include "state_metadata_validation.h"
#include "scheduler_tick.h"
#include "no_destroy.h"
#include "rendezvous.h"
#include "render_prof.h"
#include "hle/os_time.h"
#include "fixed_seed.h"
#include "platform/perf_hint.h"
#include "platform/thread_sampler.h"
#if defined(WWHD_DECOMP_FAST_MUTEX) || defined(WWHD_MSGQ_FAST)
#include "addr_cache.h"
#endif
#include "guest_addr.h"
#include "thread_chain.h"

static void wake_timed_events();

// ---------------------------------------------------------------- time
namespace timebase {
static const auto g_boot = std::chrono::steady_clock::now();
uint64_t now() {
    auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - g_boot).count();
    return (uint64_t)((unsigned __int128)ns * kTicksPerSec / 1000000000ull);
}
static std::atomic<int64_t> g_guest_offset{0};
uint64_t simulation_now() {
    if (!game_clock::shifted()) return now();
    const auto s = game_clock::sample();
    const auto boot = std::chrono::duration_cast<std::chrono::nanoseconds>(g_boot.time_since_epoch()).count();
    return uint64_t((unsigned __int128)(s.guest - boot) * kTicksPerSec / 1000000000ull);
}
uint64_t guest_now() { return simulation_now() + (uint64_t)g_guest_offset.load(std::memory_order_relaxed); }
uint64_t to_guest(uint64_t host_ticks) { return host_ticks + (uint64_t)g_guest_offset.load(std::memory_order_relaxed); }
uint64_t to_host(uint64_t guest_ticks) { return guest_ticks - (uint64_t)g_guest_offset.load(std::memory_order_relaxed); }
void set_guest_now(uint64_t guest_ticks) { g_guest_offset = (int64_t)(guest_ticks - simulation_now()); }
}  // namespace timebase

extern "C" uint64_t ppc_timebase(void) { return timebase::guest_now(); }

static std::chrono::nanoseconds ticks_to_ns(uint64_t t) {
    return std::chrono::nanoseconds((int64_t)((unsigned __int128)t * 1000000000ull / timebase::kTicksPerSec));
}

// ---------------------------------------------------------------- OSThread
// Offsets into the guest OSThread structure (see Cemu coreinit_Thread.h)
namespace osthread {
constexpr uint32_t kSize = 0x6A0;
constexpr uint32_t kState = 0x324;
constexpr uint32_t kAttr = 0x325;
constexpr uint32_t kId = 0x326;
constexpr uint32_t kSuspend = 0x328;
constexpr uint32_t kEffPrio = 0x32C;
constexpr uint32_t kBasePrio = 0x330;
constexpr uint32_t kExitValue = 0x334;
constexpr uint32_t kStackBase = 0x394;
constexpr uint32_t kStackEnd = 0x398;
constexpr uint32_t kEntry = 0x39C;
constexpr uint32_t kSpecific = 0x57C;
constexpr uint32_t kName = 0x5C0;
constexpr uint32_t kAffinity = 0x304;
enum State : uint8_t { NONE = 0, READY = 1, RUNNING = 2, WAITING = 4, MORIBUND = 8 };
}  // namespace osthread

struct HostThread {
    uint32_t guest = 0;  // OSThread*
    Cpu cpu{};
    // Captured once at create_thread, separate from mutable guest OSThread
    // fields. threads_ss_load leaves these invalid for recreated threads.
    uint32_t stack_bottom = 0, stack_top = 0;
    bool stack_bounds_valid = false;
    std::mutex m;
    std::condition_variable cv;
    int suspend = 1;
    std::atomic<bool> initialized{false};
    std::atomic<bool> started{false};
    std::atomic<bool> exited{false};
    uint32_t exit_value = 0;
    uint32_t entry = 0, argc = 0, argv = 0;
    uint32_t core = 1;  // emulated core this thread is bound to (for OSGetCoreId)
#ifdef _WIN32
    HANDLE pt = nullptr;
#else
    pthread_t pt{};
#endif
    // scheduling
    int prio = 16;            // lower runs first; service threads (alarms, audio) use -1
    bool holds_core = false;
    uint32_t held_core = 0;   // core actually held (affinity may change while holding)
    int irq_off = 0;          // OSDisableInterrupts: no preemption
    std::chrono::steady_clock::time_point ready_since;  // when it started waiting for its core
    bool service = false;
    // statistics
    std::chrono::steady_clock::time_point acquired;
    std::atomic<uint64_t> held_ns{0}, wait_ns{0};
    bool is_main = false;      // the game's main thread (run_main; main_profile.h)
#ifdef __APPLE__
    mach_port_t mach = 0;     // for CPU time statistics
    uint64_t last_cpu_us = 0;
#endif
    // save states: whether the thread is parked at a point where its whole state is its Cpu plus
    // guest memory plus the HLE objects (see park_wait)
    std::atomic<int> wst{0};   // kRunning, kParked or kRequester
    uint8_t wait_kind = 0;     // WaitKind of the park
    uint32_t wait_obj = 0;     // guest address of the object waited on
    bool woken = false;        // wakeup token of OSWaitEvent / OSSleepThread (guarded by the object's mutex)
#ifdef WWHD_DECOMP_FAST
    int8_t spin_ok = -1;       // WWHD_DECOMP_FAST_SPIN_THREADS: this thread may spin before a receive sleeps (-1: not decided yet)
#endif
    // loading a save state: park at this function entry (thread saved there, see try_entry_park)
    bool has_target = false;
    uint32_t tgt_fn = 0, tgt_r1 = 0, tgt_lr = 0;
};
enum WaitState { kRunning = 0, kParked = 1, kRequester = 2 };
enum WaitKind : uint8_t { W_NONE, W_MUTEX, W_EVENT, W_MSG_SEND, W_MSG_RECV, W_SLEEPQ, W_JOIN, W_RDV, W_SLEEP, W_SERVICE, W_ENTRY };

// core from an affinity mask (bit0 = core 0, bit1 = core 1, bit2 = core 2); fallback if none set
static uint32_t core_from_affinity(uint32_t mask, uint32_t fallback) {
    mask &= 7;
    if (!mask || mask == 7) return fallback;
    return (uint32_t)__builtin_ctz(mask);
}

bool g_trace_msg = getenv("WWHD_TRACE_MSG") != nullptr;
static std::mutex g_threads_mutex;
static std::unordered_map<uint32_t, HostThread*> g_threads;  // by guest OSThread*
static thread_local HostThread* t_self = nullptr;
static thread_local Cpu* t_cpu = nullptr;
static uint32_t g_sda_base, g_sda2_base;
static uint16_t g_next_id = 1;

namespace threads {
Cpu* current() { return t_cpu; }
uint32_t current_thread() { return t_self ? t_self->guest : 0; }
bool current_stack_bounds(const Cpu* c, uint32_t& bottom, uint32_t& top) {
    bottom=top=0;
    HostThread* const t=t_self;
    if(!c||!t||t_cpu!=c||c!=&t->cpu||c->thread!=t||!t->guest||
       !t->stack_bounds_valid)return false;
    const uint32_t sp=c->r[1];
    // Native callers can reserve frames such as 0x18; stack ownership is a
    // read-only query. Invocation adapters enforce their own alignment.
    if((sp&7)||uint64_t(sp)<uint64_t(t->stack_bottom)+0x40||
       sp>t->stack_top)return false;
    bottom=t->stack_bottom;top=t->stack_top;
    return true;
}
}  // namespace threads

// ---------------------------------------------------------------- per-core scheduling
// Each emulated core runs one guest thread at a time; a ready thread with a higher priority than
// the running one sets g_core_preempt, and the running thread yields at its next function entry.
// WWHD_NO_SCHED=1 lets all threads run freely (the old behaviour).
volatile int g_core_preempt[3];
static const bool g_sched_on = getenv("WWHD_NO_SCHED") == nullptr;

struct CoreSched {
    std::mutex m;
    std::condition_variable cv;
    HostThread* owner = nullptr;
    std::deque<HostThread*> ready;  // FIFO among equal priorities
};
// never destroyed (no_destroy.h): the tick thread and guest threads waiting for a core may still wait on them at exit
static NoDestroy<CoreSched[3]> g_sched_store;
static CoreSched (&g_sched)[3] = g_sched_store.value;
static NoDestroy<threads::SchedulerTick> g_tick_store;
static threads::SchedulerTick& g_tick = g_tick_store.value;

#if defined(WWHD_DECOMP_FAST) || defined(WWHD_MSGQ_FAST)
// Fast decomp build only (with WWHD_MSGQ_FAST also the message queues of any build) (step d, WWHD_DECOMP_FAST_WAKES; the normal and the default decomp build keep the code
// below the #else branches): a notify is sent only when a thread may be asleep on that condition. Android's bionic
// makes every notify_one / notify_all a futex syscall, sleeper or not; the game thread sent ~2.9k per logic step
// at the cliff (OSSendMessage to the update_ubo queue, OSUnlockMutex), ~2.6k with nobody to wake.
// `unsignaled` (guarded by the object's mutex) counts the times a waiter's predicate failed right before it went to
// sleep, since the last notify_all; it is never below the number of threads in the condition's wait set (spurious
// wakeups and other notifiers only lower that number), so skipping the notify at 0 never strands a waiter. Message
// order, blocking and every result stay as before. WWHD_DECOMP_FAST_WAKES=0 (env): notify always, as before.
// (read at first use: Android sets the app's variables after the library's static initialisation)
static bool fast_wakes() {
    static const bool on = [] { const char* e = getenv("WWHD_DECOMP_FAST_WAKES"); return !(e && e[0] == '0'); }();
    return on;
}
// the predicate a waiter sleeps on, counting each failed check (made with the object's mutex held, right before
// the wait releases it)
template <class O, class P> static auto counted_pred(O* o, P pred) {
    return [o, pred]() mutable { if (pred()) return true; o->unsignaled++; return false; };
}
// with the object's mutex held: whether a notify_all is needed (and the waiters counted so far are then signaled)
template <class O> static bool take_wake_all(O* o) {
    if (!fast_wakes()) return true;
    const bool w = o->unsignaled != 0;
    o->unsignaled = 0;
    return w;
}
// with the object's mutex held: whether a notify_one is needed
template <class O> static bool take_wake_one(O* o) {
    if (!fast_wakes()) return true;
    if (!o->unsignaled) return false;
    o->unsignaled--;
    return true;
}
#endif

static HostThread* best_ready(CoreSched& k) {  // k.m held
    HostThread* b = nullptr;
    for (HostThread* t : k.ready)  // priority, then FIFO
        if (!b || t->prio < b->prio) b = t;
    return b;
}

static void sched_tick_thread();
static void mem_watch_thread();
#ifdef WWHD_MSGQ_FAST
static void msgq_stats_report();
#endif

static void core_acquire(HostThread* t) {
    if (!g_sched_on || t->holds_core) return;
    mainprof::Mark main_mark(&t->cpu, "core wait");
    static std::once_flag tick;
    std::call_once(tick, [] {
        std::thread(sched_tick_thread).detach();
        if (getenv("WWHD_WATCH_MEM")) std::thread(mem_watch_thread).detach();
    });
    uint32_t core = t->core;
    CoreSched& k = g_sched[core];
    std::unique_lock<std::mutex> lk(k.m);
    k.ready.push_back(t);
    const bool queued = k.owner || best_ready(k) != t;
    if (queued) g_tick.ready_delta(1);
    if (k.owner && t->prio < k.owner->prio) g_core_preempt[core] = 1;
    auto start = std::chrono::steady_clock::now();
    t->acquired = start;
    t->ready_since = start;
    bool warned = false;
    while (k.owner || best_ready(k) != t) {
        k.cv.wait_for(lk, std::chrono::seconds(2));
        if (!warned && std::chrono::steady_clock::now() - start > std::chrono::seconds(10)) {
            warned = true;
            std::string a = mem::read_cstr(ld32(t->guest + osthread::kName));
            std::string b = k.owner ? mem::read_cstr(ld32(k.owner->guest + osthread::kName)) : "-";
            LOG("[sched] \"%s\" (prio %d) waiting >10s for core %u held by \"%s\" (prio %d, pc %08X)", a.c_str(), t->prio, core,
                b.c_str(), k.owner ? k.owner->prio : 0, k.owner ? k.owner->cpu.lr : 0);
        }
    }
    for (auto it = k.ready.begin(); it != k.ready.end(); ++it)
        if (*it == t) { k.ready.erase(it); if (queued) g_tick.ready_delta(-1); break; }
    k.owner = t;
    t->holds_core = true;
    t->held_core = core;
    auto now = std::chrono::steady_clock::now();
    t->wait_ns += (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(now - start).count();
    t->acquired = now;
    t->cpu.core = core;
    HostThread* next = best_ready(k);
    g_core_preempt[core] = next && next->prio < t->prio;
}

static void core_release(HostThread* t) {
    if (!g_sched_on || !t->holds_core) return;
    CoreSched& k = g_sched[t->held_core];
#ifdef WWHD_DECOMP_FAST
    bool wake = true;
#endif
    {
        std::lock_guard<std::mutex> lk(k.m);
#ifdef WWHD_DECOMP_FAST
        wake = !fast_wakes() || !k.ready.empty();  // a core waiter stays in k.ready until it takes the core
#endif
        if (k.owner == t) k.owner = nullptr;
        t->holds_core = false;
        const uint64_t held = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t->acquired).count();
        t->held_ns += held;
        if (mainprof::on(&t->cpu)) mainprof::note_release(held);
        g_core_preempt[t->held_core] = 0;
    }
#ifdef WWHD_DECOMP_FAST
    if (wake)
#endif
    k.cv.notify_all();
}

// Like Cafe OS (and Cemu): strict priority, and equal-priority threads round-robin every time slice
// (games busy-wait on other threads of the same core and priority). Lower priorities never preempt.
static constexpr auto kSlice = std::chrono::microseconds(500);

static bool should_yield(CoreSched& k, HostThread* t) {  // k.m held
    HostThread* next = best_ready(k);
    if (!next) return false;
    if (next->prio < t->prio) return true;
    return next->prio == t->prio && std::chrono::steady_clock::now() - t->acquired >= kSlice;
}

// save states: threads that do not reach an HLE wait (pollers) park at a guest function entry.
// 0 off, 1 any thread may (saving), 2 only threads at their saved place (loading)
static std::atomic<int> g_entry_parks{0};
static void try_entry_park(HostThread* t, Cpu* c);
namespace threads { static std::string thread_name(HostThread* t); }

extern "C" void ppc_preempt(Cpu* c) {
    HostThread* t = (HostThread*)c->thread;
    if (__builtin_expect(g_entry_parks.load(std::memory_order_relaxed) != 0, 0) && t) try_entry_park(t, c);
    if (!t || !t->holds_core || t->irq_off) return;
    {
        CoreSched& k = g_sched[t->held_core];
        std::lock_guard<std::mutex> lk(k.m);
        g_core_preempt[t->held_core] = 0;
        if (!should_yield(k, t)) return;
    }
    core_release(t);
    core_acquire(t);
}

// scheduler tick: requests time-slice / starvation preemption on cores that need it
namespace threads { void report_sched(); }

// debug: WWHD_WATCH_MEM=addr|*ptr+off[,...] polls guest words and logs every change together with
// where each guest thread is (lr), to find who writes a flag
static void mem_watch_thread() {
    host::set_thread_name("mem watch");
    struct W { bool deref; uint32_t a, off; uint32_t last; bool init = false; };
    std::vector<W> ws;
    const char* e = getenv("WWHD_WATCH_MEM");
    while (e && *e) {
        W w{};
        if (*e == '*') { w.deref = true; e++; }
        char* p;
        w.a = (uint32_t)strtoul(e, &p, 16);
        if (*p == '+') w.off = (uint32_t)strtoul(p + 1, &p, 16);
        ws.push_back(w);
        e = *p == ',' ? p + 1 : p;
        if (*p != ',') break;
    }
    for (;;) {
        std::this_thread::sleep_for(std::chrono::microseconds(100));
        for (auto& w : ws) {
            uint32_t addr = w.deref ? ld32(w.a) + w.off : w.a + w.off;
            if (!addr || (w.deref && ld32(w.a) == 0)) continue;
            uint32_t v = ld32(addr);
            if (w.init && v == w.last) continue;
            std::string who;
            {
                std::lock_guard<std::mutex> lk(g_threads_mutex);
                for (auto& [g, t] : g_threads) {
                    char b[96];
                    snprintf(b, sizeof b, " %s@%08X", mem::read_cstr(ld32(t->guest + osthread::kName)).c_str(), t->cpu.lr);
                    who += b;
                }
            }
            LOG("[memwatch] t=%.2fs %08X: %08X -> %08X |%s", timebase::now() / (double)timebase::kTicksPerSec, addr, w.last, v,
                who.c_str());
            w.last = v;
            w.init = true;
        }
    }
}
static void sched_tick_thread() {
    host::set_thread_name("sched tick");
    static const bool timed_stats = getenv("WWHD_SCHED_STATS") && atoi(getenv("WWHD_SCHED_STATS")) == 2;
    auto next_report = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    static const bool tick_stats = getenv("WWHD_TICK_STATS") != nullptr;
    auto tick_start = std::chrono::steady_clock::now();
    uint64_t tick_cpu = tick_stats ? rprof::thread_cpu_ns() : 0, tick_wakes = 0;
    for (;;) {
        // Ready contenders still need the original 500 us round-robin cadence even
        // when no guest deadline exists. New waits/alarms interrupt the idle wait.
        if (!g_tick.wait_idle()) std::this_thread::sleep_for(kSlice);
        ++tick_wakes;
#ifdef WWHD_MSGQ_FAST
        msgq_stats_report();
#endif
        if (tick_stats && std::chrono::steady_clock::now() - tick_start >= std::chrono::seconds(5)) {
            auto now = std::chrono::steady_clock::now();
            uint64_t cpu = rprof::thread_cpu_ns();
            double seconds = std::chrono::duration<double>(now - tick_start).count();
            LOG("[tick] CPU %.6f ms/s, wakes %.2f/s", (cpu - tick_cpu) / 1e6 / seconds, tick_wakes / seconds);
            tick_start = now; tick_cpu = cpu; tick_wakes = 0;
        }
        if (timed_stats && std::chrono::steady_clock::now() >= next_report) {
            next_report += std::chrono::seconds(5);
            threads::report_sched();
        }
        // Timed waits retain the polling cadence, but cannot require preemption
        // without a ready contender. Queue insertion accounts for contenders
        // under the core lock and requests higher-priority preemption directly.
        // A contender arriving after this check is examined on the next tick,
        // just as one arriving after its core was scanned in the original loop.
        if (!g_tick.has_ready_contender()) continue;
        for (int core = 0; core < 3; core++) {
            CoreSched& k = g_sched[core];
            std::lock_guard<std::mutex> lk(k.m);
            if (k.owner && !k.ready.empty() && should_yield(k, k.owner)) g_core_preempt[core] = 1;
        }
    }
}

// debug: WWHD_LOG_LONGWAIT=1 reports blocking calls that took longer than 2 s (who waited, from where)
static const bool g_log_longwait = getenv("WWHD_LOG_LONGWAIT") != nullptr;
static thread_local std::chrono::steady_clock::time_point t_block_start;

namespace threads {
// share of wall time each thread held / waited for its core since the last report
void report_sched() {
    static auto last = std::chrono::steady_clock::now();
    auto now = std::chrono::steady_clock::now();
    double span = std::chrono::duration<double, std::nano>(now - last).count();
    last = now;
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    std::string out;
    for (auto& [g, t] : g_threads) {
        uint64_t h = t->held_ns.exchange(0), w = t->wait_ns.exchange(0);
        if (h < span * 0.02 && w < span * 0.02) continue;
        std::string name = mem::read_cstr(ld32(t->guest + osthread::kName));
        // actual CPU time the host gave this thread (vs. time it held its emulated core)
        double cpu = 0;
#ifdef __APPLE__
        if (t->mach) {
            thread_basic_info_data_t info;
            mach_msg_type_number_t cnt = THREAD_BASIC_INFO_COUNT;
            if (thread_info(t->mach, THREAD_BASIC_INFO, (thread_info_t)&info, &cnt) == KERN_SUCCESS) {
                uint64_t us = (uint64_t)info.user_time.seconds * 1000000 + info.user_time.microseconds +
                              (uint64_t)info.system_time.seconds * 1000000 + info.system_time.microseconds;
                cpu = 100.0 * (us - t->last_cpu_us) * 1000.0 / span;
                t->last_cpu_us = us;
            }
        }
 #endif
        char buf[192];
        snprintf(buf, sizeof buf, " [%s c%u p%d run %.0f%% cpu %.0f%% wait %.0f%%]", name.empty() ? "main" : name.c_str(), t->core,
                 t->prio, 100.0 * h / span, cpu, 100.0 * w / span);
        out += buf;
    }
    LOG("[sched]%s", out.c_str());
}
void block_begin() {
    if (g_log_longwait) t_block_start = std::chrono::steady_clock::now();
    if (t_self) core_release(t_self);
}
void block_end() {
    if (g_log_longwait && t_self) {
        double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t_block_start).count();
        if (sec > 2.0)
            LOG("[longwait] \"%s\" blocked %.1f s (lr %08X)", mem::read_cstr(ld32(t_self->guest + osthread::kName)).c_str(), sec,
                t_self->cpu.lr);
    }
    if (t_self) core_acquire(t_self);
}
bool ensure_core() {
    if (!t_self || t_self->holds_core || !g_sched_on) return false;
    core_acquire(t_self);
    return true;
}
void release_core() { if (t_self) core_release(t_self); }
void set_service_core(uint32_t core) { if (t_self) t_self->core = t_self->cpu.core = core; }
}  // namespace threads

static HostThread* host_thread(uint32_t t) {
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    auto it = g_threads.find(t);
    return it == g_threads.end() ? nullptr : it->second;
}


// ---------------------------------------------------------------- save-state freeze
// A save state is taken (or restored) while every guest thread is parked: blocked in an HLE wait
// whose outcome is decided only by HLE objects (re-checked after waking), or idle (service threads).
// A parked thread that wakes while frozen stops at the gate before it consumes anything, so the HLE
// objects and guest memory fully describe where it will continue.
// never destroyed (no_destroy.h): a thread may wait at the gate when the process exits
static NoDestroy<std::mutex> g_frz_m_store;
static std::mutex& g_frz_m = g_frz_m_store.value;
static NoDestroy<std::condition_variable> g_frz_cv_store;
static std::condition_variable& g_frz_cv = g_frz_cv_store.value;
static bool g_frozen = false;
static HostThread* g_frz_owner = nullptr;
static threads::detail::FreezeOwnership g_freeze_ownership;
static bool g_freeze_success=false;
static thread_local std::vector<threads::detail::FreezeClaim> legacy_freeze_attempts;
static const void* freeze_owner_tag(){return t_self?static_cast<const void*>(t_self):static_cast<const void*>(&t_cpu);}


static void park_gate(HostThread* t) {
    std::unique_lock<std::mutex> l(g_frz_m);
    while (g_frozen && t != g_frz_owner) g_frz_cv.wait(l);
    t->wst.store(kRunning);
}

#ifdef WWHD_DECOMP
#ifdef __APPLE__
#include <execinfo.h>
#endif
// WWHD_DECOMP_PARK_GUARD=abort: stop at the first event (tests); otherwise one log line per (kind, LR)
[[gnu::cold, gnu::noinline]] static void native_park_report(Cpu* c, uint8_t kind, uint32_t obj) {
    static std::mutex m;
    static std::set<uint64_t> seen;
    std::lock_guard lk(m);
    if (seen.insert((uint64_t)kind << 32 | c->lr).second) {
        LOG("[decomp] PARK GUARD: a thread parks inside %u native call(s) (wait kind %u, object %08X, lr %08X, sp %08X)",
            c->native_depth, kind, obj, c->lr, c->r[1]);
#ifdef __APPLE__
        // the host stack names the native callers (diagnosis of the rule that missed the path)
        void* bt[64];
        int n = backtrace(bt, 64);
        backtrace_symbols_fd(bt, n, 2);
#endif
    }
    static const bool stop = [] { const char* e = getenv("WWHD_DECOMP_PARK_GUARD"); return e && !strcmp(e, "abort"); }();
    if (stop) fatal("[decomp] park guard (WWHD_DECOMP_PARK_GUARD=abort)");
}
#endif

// wait on a host condition with the core given up; `lk` is held on entry and exit. The predicate is
// re-checked after every wakeup (also after a save state was loaded). False on timeout.
template <class Pred>
static bool park_wait(std::unique_lock<std::mutex>& lk, std::condition_variable& cv, Pred pred, uint8_t kind, uint32_t obj,
                      const std::chrono::steady_clock::time_point* deadline = nullptr, const uint64_t* simulation_deadline = nullptr) {
    HostThread* t = t_self;
    while (!pred()) {
        const bool virtual_wait = simulation_deadline && (mods::fast_forward() || game_clock::shifted());
        if (virtual_wait ? timebase::simulation_now() >= *simulation_deadline :
            deadline && std::chrono::steady_clock::now() >= *deadline) return false;
        static const char* const kWaitNames[] = {"wait", "wait: mutex", "wait: event", "wait: message send",
                                                 "wait: message receive", "wait: sleep queue", "wait: join", "wait: rendezvous",
                                                 "wait: sleep", "wait: service", "wait: entry"};
        mainprof::Mark main_mark(t ? &t->cpu : nullptr, kind < 11 ? kWaitNames[kind] : "wait");
        if (t) {
            t->wait_kind = kind;
            t->wait_obj = obj;
            t->wst.store(kParked);
#ifdef WWHD_DECOMP
            // the decomp build's park guard: a thread parks inside a native call between decompiled functions
            // (no guest frame for it on the parked chain); the native-call rules missed a path to a wait
            if (__builtin_expect(t->cpu.native_depth != 0, 0)) native_park_report(&t->cpu, kind, obj);
#endif
        }
        lk.unlock();
        threads::block_begin();
        lk.lock();
        if (deadline) {
            threads::SchedulerTick::TimedWait timed(g_tick);
            if (virtual_wait) {
                const auto now = timebase::simulation_now();
                const auto left = now < *simulation_deadline ? ticks_to_ns(*simulation_deadline - now) / game_clock::rate() : std::chrono::nanoseconds(0);
                cv.wait_for(lk, std::min(left, std::chrono::nanoseconds(1000000)), pred);
            } else if (simulation_deadline) {
                cv.wait_until(lk, *deadline, [&] { return pred() || game_clock::shifted(); });
            } else cv.wait_until(lk, *deadline, pred);
        } else cv.wait(lk, pred);
        lk.unlock();
        if (t) park_gate(t);
        threads::block_end();
        lk.lock();
    }
    return true;
}

// Return addresses on a host stack: 1 = thread/dispatch glue, >1 = recompiled guest function
// (its address), 0 = any other host code.
static std::mutex g_ra_m;
static std::unordered_map<uintptr_t, uint32_t> g_ra_cache;
static uint32_t classify_ra(uintptr_t ra) {
    std::lock_guard<std::mutex> lk(g_ra_m);
    auto it = g_ra_cache.find(ra);
    if (it != g_ra_cache.end()) return it->second;
    uint32_t v = 0;
 #ifndef _WIN32
    Dl_info di;
    if (dladdr((void*)ra, &di) && di.dli_sname) {
        const char* n = di.dli_sname;
        if (n[0] == '_') n++;
        if (n[0] == 'f' && n[1] == '_' && isxdigit((unsigned char)n[2])) {
            v = (uint32_t)strtoul(n + 2, nullptr, 16);
            if (v < 2) v = 0;
        } else if (!strcmp(n, "ppc_dispatch") || !strcmp(n, "ppc_preempt") || strstr(n, "guest_call") || strstr(n, "thread_main") ||
                   strstr(n, "try_entry_park") || strstr(n, "thread_start")) {
            v = 1;
        }
    }
 #endif
    g_ra_cache[ra] = v;
    return v;
}

// Park at the entry of the guest function being entered, if only recompiled guest code is on the
// host stack (no hook or HLE function with host state of its own): the thread's whole state is then
// its Cpu, guest memory and the call chain.
__attribute__((noinline)) static void try_entry_park(HostThread* t, Cpu* c) {
    int mode = g_entry_parks.load();
    if (!mode || t->service || t->irq_off || t->wst.load() != kRunning) return;
    {
        std::lock_guard<std::mutex> l(g_frz_m);
        if (!g_frozen || t == g_frz_owner) return;
    }
    if (mode == 2 && (!t->has_target || c->r[1] != t->tgt_r1 || c->lr != t->tgt_lr)) return;
#ifdef _WIN32
    // Entry parking requires host-frame symbol classification; Windows stack unwinding needs
    // a dedicated implementation. Ordinary waits remain saveable; never guess a safe frame.
    return;
    uintptr_t hi=0,lo=0;
#elif defined(__APPLE__)
    pthread_t self = pthread_self();
    uintptr_t hi = (uintptr_t)pthread_get_stackaddr_np(self), lo = hi - pthread_get_stacksize_np(self);
#else
    pthread_attr_t attr; pthread_getattr_np(pthread_self(),&attr);
    void* stack; size_t size; pthread_attr_getstack(&attr,&stack,&size);pthread_attr_destroy(&attr);
    uintptr_t lo=(uintptr_t)stack, hi=lo+size;
#endif
    uintptr_t fp = (uintptr_t)__builtin_frame_address(0);
    uint32_t fn = 0;
    for (int depth = 0; fp >= lo && fp < hi; depth++) {
        uintptr_t ra = ((uintptr_t*)fp)[1];
        if (!ra || depth > 8192) break;
        uint32_t k = classify_ra(ra);
        if (k == 0) {
            static const bool dbg = getenv("WWHD_STATE_DEBUG") != nullptr;
            static std::atomic<int> logged{0};
            if (dbg && logged++ < 20) {
#ifdef _WIN32
                const char* n = "?";
#else
                Dl_info di;
                const char* n = dladdr((void*)ra, &di) && di.dli_sname ? di.dli_sname : "?";
#endif
                LOG("[savestate] %s: no entry park, host frame %s (depth %d)", threads::thread_name(t).c_str(), n, depth);
            }
            return;
        }
        if (k > 1 && !fn) fn = k;  // innermost guest function: the one being entered
        uintptr_t next = ((uintptr_t*)fp)[0];
        if (next <= fp) break;
        fp = next;
    }
    if (!fn || (mode == 2 && fn != t->tgt_fn)) return;
    t->wait_kind = W_ENTRY;
    t->wait_obj = fn;
    bool held = t->holds_core;
    if (held) core_release(t);
    t->wst.store(kParked);
    park_gate(t);
    if (held) core_acquire(t);
}

namespace threads {
void park_sleep_until(std::chrono::steady_clock::time_point tp, bool precise,
                      void (*before_resume)()) {
    HostThread* t = t_self;
    if (t) {
        t->wait_kind = W_SLEEP;
        t->wait_obj = 0;
        t->wst.store(kParked);
    }
    block_begin();
    {
        SchedulerTick::TimedWait timed(g_tick);
        if (precise) {
            // macOS sleep timers can resume about 1 ms after the requested vsync, so the last part is
            // spun with the guest core released. The spin window follows the measured lateness: the
            // largest of the last 120 wakes plus a margin, 0.5..2 ms; a wake past the deadline goes
            // straight back to 2 ms. (A fixed 2 ms window spun ~1.5 ms per vsync, 15% of Vulkan's CPU.)
            // WWHD_VSYNC_SPIN_US=n fixes the window at n microseconds.
            using us = std::chrono::microseconds;
            static const long fixedUs = getenv("WWHD_VSYNC_SPIN_US") ? atol(getenv("WWHD_VSYNC_SPIN_US")) : -1;
            static thread_local us window{fixedUs >= 0 ? fixedUs : 2000}, peak{0};
            static thread_local int wakes = 0;
            const auto sleepDeadline = tp - window;
            if (std::chrono::steady_clock::now() < sleepDeadline) {
                host::sleep_until(sleepDeadline);
                const auto woke = std::chrono::steady_clock::now();
                peak = std::max(peak, std::chrono::duration_cast<us>(woke - sleepDeadline));
                if (fixedUs < 0 && (woke >= tp || ++wakes == 120)) {
                    window = woke >= tp ? us{2000} : std::clamp(peak + us{250}, us{500}, us{2000});
                    peak = us{0};
                    wakes = 0;
                }
            }
            while (std::chrono::steady_clock::now() < tp) {}
        } else {
            host::sleep_until(tp);
        }
    }
    if (t) park_gate(t);
    // The freeze gate marks the thread busy before host-only completion work.
    // Keep its guest core released until that work finishes; never call guest code.
    if (before_resume) before_resume();
    block_end();
}
// hot_wait.h
void park_spin_until(std::chrono::steady_clock::time_point tp, void (*before_resume)()) {
    HostThread* t = t_self;
    if (t) {
        t->wait_kind = W_SLEEP;
        t->wait_obj = 0;
        t->wst.store(kParked);
    }
    block_begin();
    {
        SchedulerTick::TimedWait timed(g_tick);
        while (std::chrono::steady_clock::now() < tp) std::this_thread::yield();
    }
    if (t) park_gate(t);
    if (before_resume) before_resume();
    block_end();
}
void service_begin() {
    if (!t_self) return;
    park_gate(t_self);  // waits while frozen; marks the thread busy
}
void service_end() {
    if (!t_self) return;
    t_self->wait_kind = W_SERVICE;
    t_self->wst.store(kParked);
}
}  // namespace threads

static void* thread_main(void* p) {
    HostThread* ht = (HostThread*)p;
    t_self = ht;
    t_cpu = &ht->cpu;
    std::string name = mem::read_cstr(ld32(ht->guest + osthread::kName));
    host::set_thread_name(name.empty() ? "guest" : name.c_str());
    {
        // the game's main thread (the first, unnamed one) builds every frame's GX2 commands
        static std::atomic<bool> hinted{false};
        if (name.empty() && !hinted.exchange(true)) perf_hint::add_current_thread(), thread_sampler::add_current_thread("game");
    }
#ifdef __APPLE__
    ht->mach = pthread_mach_thread_np(pthread_self());
#endif
    if (ht->is_main) mainprof::start(&ht->cpu);
    // keep guest threads on performance cores (see host::boost_thread_priority): the default QoS
    // let macOS park them on efficiency cores, which showed up as the main thread holding its core
    // without getting CPU time
    host::boost_thread_priority();
    LOG("[thread] start \"%s\" core %d prio %d affinity %X", name.c_str(), ht->core, (int)ld32(ht->guest + osthread::kBasePrio),
        ld32(ht->guest + osthread::kAffinity));
    uint32_t rv = 0;
    // A thread resumed while another owner holds an authenticated freeze must
    // not execute its first guest instruction before passing the same gate.
    ht->wst.store(kParked);
    park_gate(ht);
    core_acquire(ht);
    try {
        rv = guest_call(&ht->cpu, ht->entry, {ht->argc, ht->argv});
    } catch (const GuestExit& e) {
        rv = e.value;
    }
    core_release(ht);
    {
        std::lock_guard<std::mutex> lk(ht->m);
        ht->exit_value = rv;
        st32(ht->guest + osthread::kExitValue, rv);
        st8(ht->guest + osthread::kState, osthread::MORIBUND);
        // Publish quiescence only after the final guest-memory writes.
        ht->exited.store(true, std::memory_order_release);
    }
    ht->cv.notify_all();
    TRACE("[thread] %s exited with %08X", name.c_str(), rv);
    return nullptr;
}

#ifdef _WIN32
static DWORD WINAPI windows_thread_main(void* p) { thread_main(p); return 0; }
#endif
static void start_host_thread(HostThread* ht) {
#ifdef _WIN32
    ht->pt=CreateThread(nullptr,64<<20,windows_thread_main,ht,STACK_SIZE_PARAM_IS_A_RESERVATION,nullptr);
    if(!ht->pt)fatal("cannot create guest thread (error=%lu)",GetLastError());
#else
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 64 << 20);  // deep guest call chains recurse on the host stack
    pthread_create(&ht->pt, &attr, thread_main, ht);
    pthread_attr_destroy(&attr);
#endif
}

static void init_cpu(Cpu& c, uint32_t stack_top) {
    memset(&c, 0, sizeof(c));
    c.r[1] = (stack_top - 0x20) & ~0xFu;
    c.r[2] = g_sda2_base;
    c.r[13] = g_sda_base;
    // coreinit defaults for new threads: GQR2-5 quantize as u8, u16, s8, s16; FPSCR.NI set
    c.gqr[2] = 0x40004;
    c.gqr[3] = 0x50005;
    c.gqr[4] = 0x60006;
    c.gqr[5] = 0x70007;
    c.fpscr = 4;
}

static HostThread* create_thread(uint32_t t, uint32_t entry, uint32_t argc, uint32_t argv, uint32_t stack_top,
                                 uint32_t stack_size, int prio, uint32_t attr, bool service = false) {
    auto* ht = new HostThread();
    ht->guest = t;ht->service=service;
    const uint64_t bottom=uint64_t(stack_top)-stack_size;
    const bool mem2=stack_size&&bottom>=mem::kMem2Start&&stack_top<=mem::kMem2End;
    const bool runtime=stack_size&&bottom>=mem::kRuntimeStart&&stack_top<=mem::kHostStart;
    if((mem2||runtime)&&bottom<stack_top){
        ht->stack_bottom=uint32_t(bottom);
        ht->stack_top=stack_top;
        ht->stack_bounds_valid=true;
    }
    ht->entry = entry;
    ht->argc = argc;
    ht->argv = argv;
    memset(mem::ptr(t), 0, osthread::kSize);
    st32(t + 0, 0x4F53436F);  // "OSContxt" tag
    st32(t + 4, 0x6E747874);
    st8(t + osthread::kState, osthread::READY);
    st8(t + osthread::kAttr, attr);
    st16(t + osthread::kId, g_next_id++);
    st32(t + osthread::kSuspend, 1);
    st32(t + osthread::kEffPrio, prio);
    st32(t + osthread::kBasePrio, prio);
    st32(t + osthread::kStackBase, stack_top);
    st32(t + osthread::kStackEnd, stack_top - stack_size);
    st32(t + osthread::kEntry, entry);
    st32(t + osthread::kAffinity, attr & 7);
    init_cpu(ht->cpu, stack_top);
    ht->cpu.thread = ht;
    ht->core = core_from_affinity(attr, t_self ? t_self->core : 1);
    ht->cpu.core = ht->core;
    ht->prio = prio;
    // Publish normal construction before insertion. Service initialization
    // continues in make_service_cpu and remains visibly incomplete meanwhile.
    ht->initialized.store(!service, std::memory_order_release);
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    g_threads[t] = ht;
    return ht;
}

static void thread_dump_loop(int secs);
namespace threads {
void init(const LoadedModule& m) {
    g_sda_base = m.sda_base;
    g_sda2_base = m.sda2_base;
    // debug: WWHD_THREAD_DUMP=s logs every guest thread's state (running/parked, wait object, lr) every s seconds
    if (const char* e = getenv("WWHD_THREAD_DUMP")) {
        int s = atoi(e);
        std::thread([s] { thread_dump_loop(s); }).detach();
    }
}

void run_main(const LoadedModule& m, int argc, uint32_t argv) {
    uint32_t stack_size = std::max<uint32_t>(m.stack_size, 0x100000);
    uint32_t stack = mem::runtime_alloc(stack_size, 0x100);
    uint32_t t = mem::runtime_alloc(osthread::kSize, 8);
    HostThread* ht = create_thread(t, m.entry, argc, argv, stack + stack_size, stack_size, 16, 0x2 /* core 1 */);
    ht->is_main = true;
    mem::write_cstr(mem::runtime_alloc(16), "{ Main thread }", 16);
    ht->suspend = 0;
    ht->started = true;
    start_host_thread(ht);
#ifdef _WIN32
    WaitForSingleObject(ht->pt,INFINITE); CloseHandle(ht->pt); ht->pt=nullptr;
#else
    pthread_join(ht->pt, nullptr);
#endif
}

Cpu* make_service_cpu(const char* name, uint32_t stack_size) {
    // host-only memory: service threads start at different times in different sessions
    uint32_t stack = mem::host_alloc(stack_size, 0x100);
    uint32_t t = mem::host_alloc(osthread::kSize, 8);
    HostThread* ht = create_thread(t, 0, 0, 0, stack + stack_size, stack_size, 0, 0x7, true);
    ht->prio = -1;  // interrupt-like: preempts guest threads
    uint32_t nm = mem::host_alloc((uint32_t)strlen(name) + 1);
    mem::write_cstr(nm, name, (uint32_t)strlen(name) + 1);
    st32(t + osthread::kName, nm);
    t_self = ht;
    t_cpu = &ht->cpu;
    ht->wait_kind = W_SERVICE;
    ht->wst.store(kParked);  // idle until service_begin
    ht->started.store(true, std::memory_order_relaxed);
    ht->initialized.store(true, std::memory_order_release);
    host::boost_thread_priority();
    return &ht->cpu;
}
}  // namespace threads

// ---------------------------------------------------------------- thread API
HLE(coreinit, OSCreateThread) {
    uint32_t t = arg(c, 0), entry = arg(c, 1), argc = arg(c, 2), argv = arg(c, 3), stack = arg(c, 4),
             stack_size = arg(c, 5), prio = arg(c, 6), attr = arg(c, 7);
    TRACE("[thread] OSCreateThread(%08X, entry=%08X, stack=%08X+%X, prio=%d, attr=%X)", t, entry, stack, stack_size,
          prio, attr);
    create_thread(t, entry, argc, argv, stack, stack_size, (int)prio, attr);
    ret(c, 1);
}

HLE(coreinit, OSResumeThread) {
    HostThread* ht = host_thread(arg(c, 0));
    if (!ht) { ret(c, 0); return; }
    int prev;
    bool start = false;
    {
        std::lock_guard<std::mutex> lk(ht->m);
        prev = ht->suspend;
        if (ht->suspend > 0 && --ht->suspend == 0 && !ht->started) {
            ht->started = true;
            start = true;
        }
        st32(ht->guest + osthread::kSuspend, ht->suspend);
    }
    if (start) start_host_thread(ht);
    ht->cv.notify_all();
    ret(c, prev);
}

HLE(coreinit, OSExitThread) {
    throw GuestExit{arg(c, 0)};
}

HLE(coreinit, OSJoinThread) {
    HostThread* ht = host_thread(arg(c, 0));
    if (!ht) { ret(c, 0); return; }
    {
        std::unique_lock<std::mutex> lk(ht->m);
        park_wait(lk, ht->cv, [&] { return ht->exited.load(); }, W_JOIN, arg(c, 0));
    }
    if (arg(c, 1)) st32(arg(c, 1), ht->exit_value);
    ret(c, 1);
}

HLE(coreinit, OSGetCurrentThread) { ret(c, threads::current_thread()); }
HLE(coreinit, OSGetCoreId) { ret(c, t_self ? t_self->core : 1); }
HLE(coreinit, OSYieldThread) {
    // let other ready threads of the same (or higher) priority on this core run
    BlockingScope b;
    std::this_thread::yield();
}
HLE(coreinit, OSSleepTicks) {
    if (!mods::fast_forward()) {
        threads::park_sleep_until(std::chrono::steady_clock::now() + ticks_to_ns(arg64(c, 3)));
        return;
    }
    const uint64_t end = timebase::simulation_now() + arg64(c, 3);
    for (;;) {
        const auto now = timebase::simulation_now();
        if (now >= end) break;
        const auto left = ticks_to_ns(end - now) / game_clock::rate();
        threads::park_sleep_until(std::chrono::steady_clock::now() + std::min(left, std::chrono::nanoseconds(1000000)));
    }
}
HLE(coreinit, OSSetThreadName) { st32(arg(c, 0) + osthread::kName, arg(c, 1)); }
HLE(coreinit, OSSetThreadAffinity) {
    st32(arg(c, 0) + osthread::kAffinity, arg(c, 1));
    if (HostThread* ht = host_thread(arg(c, 0))) ht->core = core_from_affinity(arg(c, 1), ht->core);  // applies at next schedule
    ret(c, 1);
}
HLE(coreinit, OSGetThreadPriority) { ret(c, ld32(arg(c, 0) + osthread::kBasePrio)); }
HLE(coreinit, OSSetThreadSpecific) { st32(threads::current_thread() + osthread::kSpecific + 4 * arg(c, 0), arg(c, 1)); }
HLE(coreinit, OSGetThreadSpecific) { ret(c, ld32(threads::current_thread() + osthread::kSpecific + 4 * arg(c, 0))); }
HLE(coreinit, OSBlockThreadsOnExit) {}
HLE(coreinit, OSSetExceptionCallback) { ret(c, 0); }
// interrupts off = no rescheduling on this core
HLE(coreinit, OSDisableInterrupts) {
    int prev = t_self ? (t_self->irq_off ? 0 : 1) : 1;
    if (t_self) t_self->irq_off = 1;
    ret(c, prev);
}
HLE(coreinit, OSRestoreInterrupts) {
    int prev = t_self ? (t_self->irq_off ? 0 : 1) : 1;
    if (t_self && arg(c, 0)) {
        t_self->irq_off = 0;
        if (t_self->holds_core && g_core_preempt[t_self->held_core]) ppc_preempt(c);
    }
    ret(c, prev);
}
HLE(coreinit, OSMemoryBarrier) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }


// ---------------------------------------------------------------- host objects
template <typename T>
struct ObjTable {
    std::mutex m;
    std::unordered_map<uint32_t, T*> map;  // objects are never deleted (waiters may hold them)
    T* get(uint32_t addr) {
        std::lock_guard<std::mutex> lk(m);
        T*& p = map[addr];
        if (!p) p = new T();
        return p;
    }
    void reset(uint32_t addr) {
        std::lock_guard<std::mutex> lk(m);
        T*& p = map[addr];
        delete p;
        p = new T();
    }
};

// OSMutex: recursive, owned by a thread
struct HMutex {
    std::mutex m;
    std::condition_variable cv;
    const void* owner = nullptr;
    int count = 0;
#ifdef WWHD_DECOMP_FAST
    uint32_t unsignaled = 0;
#endif
};
#ifdef WWHD_DECOMP_FAST_MUTEX
// decomp build fast mode (WWHD_DECOMP_FAST_MUTEX): the same table, its lookups first through a cache read without a
// lock (addr_cache.h; a host mutex is never deleted or replaced, so a cached pair stays right), the locked map only on
// a miss. Same objects, same per-mutex locking and wait order: only the process-wide table lock per call is gone.
struct MutexTable : ObjTable<HMutex> {
    AddrCache<HMutex> cache;
    HMutex* get(uint32_t addr) {
        if (HMutex* p = cache.find(addr)) return p;
        std::lock_guard<std::mutex> lk(m);
        HMutex*& p = map[addr];
        if (!p) p = new HMutex();
        cache.insert(addr, p);
        return p;
    }
    void reset(uint32_t) = delete;  // would replace an object the cache may hold
};
static MutexTable g_mutexes;
#else
static ObjTable<HMutex> g_mutexes;
#endif

static void mutex_lock(uint32_t addr) {
    HMutex* mx = g_mutexes.get(addr);
    const void* self = t_self ? (const void*)t_self : (const void*)&t_cpu;
    std::unique_lock<std::mutex> lk(mx->m);
    if (mx->owner == self) { mx->count++; return; }
#ifdef WWHD_DECOMP_FAST
    park_wait(lk, mx->cv, counted_pred(mx, [&] { return mx->owner == nullptr; }), W_MUTEX, addr);
#else
    park_wait(lk, mx->cv, [&] { return mx->owner == nullptr; }, W_MUTEX, addr);
#endif
    mx->owner = self;
    mx->count = 1;
}
static bool mutex_trylock(uint32_t addr) {
    HMutex* mx = g_mutexes.get(addr);
    const void* self = t_self ? (const void*)t_self : (const void*)&t_cpu;
    std::lock_guard<std::mutex> lk(mx->m);
    if (mx->owner == self) { mx->count++; return true; }
    if (mx->owner) return false;
    mx->owner = self;
    mx->count = 1;
    return true;
}
static void mutex_unlock(uint32_t addr) {
    HMutex* mx = g_mutexes.get(addr);
#ifdef WWHD_DECOMP_FAST
    bool wake;
#endif
    {
        std::lock_guard<std::mutex> lk(mx->m);
        if (--mx->count > 0) return;
        mx->owner = nullptr;
        mx->count = 0;
#ifdef WWHD_DECOMP_FAST
        wake = take_wake_one(mx);
#endif
    }
#ifdef WWHD_DECOMP_FAST
    if (wake)
#endif
    mx->cv.notify_one();
}

// Init functions reinitialize the host object in place: replacing it would strand threads already
// waiting on the old one (a waiter can get there first, or an object is re-initialized while in use)
HLE(coreinit, OSInitMutex) {
    HMutex* mx = g_mutexes.get(arg(c, 0));
    {
        std::lock_guard<std::mutex> lk(mx->m);
        mx->owner = nullptr;
        mx->count = 0;
    }
    mx->cv.notify_all();
    st32(arg(c, 0), 0x6D557458);  // "mUtX"
}
HLE(coreinit, OSLockMutex) { mutex_lock(arg(c, 0)); }
HLE(coreinit, OSTryLockMutex) { ret(c, mutex_trylock(arg(c, 0))); }
HLE(coreinit, OSUnlockMutex) { mutex_unlock(arg(c, 0)); }

#if defined(WWHD_DECOMP_FAST_MUTEX) && !defined(WWHD_WRITE_WATCH)
// gabi.h GABI_FAST_MUTEX: direct host entries of the three imports above for decompiled callers (gabi::call's HLE
// branch). Each does what the import does when ppc_host_call runs it with the argument in r3: r3 set as ArgPack sets it,
// the same profiler mark and exception boundary, the same work, the result in r3. decomp.cpp installs them only for
// imports whose dispatch entry is still the function above (not replaced by a hook).
static uint32_t direct_OSLockMutex(Cpu* c, uint32_t a) {
    c->r[3] = a;
    mainprof::Mark main_mark_(c, "OSLockMutex");
    exception_report::boundary<GuestExit>("HLE coreinit.OSLockMutex", [&] { mutex_lock(a); });
    return c->r[3];
}
static uint32_t direct_OSTryLockMutex(Cpu* c, uint32_t a) {
    c->r[3] = a;
    mainprof::Mark main_mark_(c, "OSTryLockMutex");
    exception_report::boundary<GuestExit>("HLE coreinit.OSTryLockMutex", [&] { ret(c, mutex_trylock(a)); });
    return c->r[3];
}
static uint32_t direct_OSUnlockMutex(Cpu* c, uint32_t a) {
    c->r[3] = a;
    mainprof::Mark main_mark_(c, "OSUnlockMutex");
    exception_report::boundary<GuestExit>("HLE coreinit.OSUnlockMutex", [&] { mutex_unlock(a); });
    return c->r[3];
}
namespace threads {
// (import's own host function, its direct entry) pairs for decomp.cpp's g_decomp_hle_direct
unsigned fast_mutex_entries(void (*add)(PpcFunc imp, uint32_t (*direct)(Cpu*, uint32_t))) {
    add(imp_coreinit_OSLockMutex, direct_OSLockMutex);
    add(imp_coreinit_OSTryLockMutex, direct_OSTryLockMutex);
    add(imp_coreinit_OSUnlockMutex, direct_OSUnlockMutex);
    return 3;
}
}  // namespace threads
#endif

// GHS C library locks
static uint32_t g_ghs_lock = 0xC0FFEE00;
HLE(coreinit, __ghsLock) { mutex_lock(g_ghs_lock); }
HLE(coreinit, __ghsUnlock) { mutex_unlock(g_ghs_lock); }
HLE(coreinit, __ghs_mtx_init) { /* arg: void** handle */ st32(arg(c, 0), mem::runtime_alloc(8)); }
HLE(coreinit, __ghs_mtx_dst) {}
HLE(coreinit, __ghs_mtx_lock) { mutex_lock(ld32(arg(c, 0))); }
HLE(coreinit, __ghs_mtx_unlock) { mutex_unlock(ld32(arg(c, 0))); }
HLE(coreinit, __ghs_flock_file) { mutex_lock(0xC0FFEE10); }
HLE(coreinit, __ghs_funlock_file) { mutex_unlock(0xC0FFEE10); }
HLE(coreinit, __ghs_flock_ptr) { ret(c, mem::runtime_alloc(4)); }
HLE(coreinit, __ghs_flock_destroy) {}

// OSEvent. Like Cafe OS, a signal wakes the threads waiting at that moment (a manual-reset event:
// all of them; an auto-reset event: one, without becoming signaled); they return even if the event
// is reset before they run (the game pulses events: signal, then reset at once).
struct HEvent {
    std::mutex m;
    std::condition_variable cv;
    bool signaled = false;
    bool auto_reset = false;
    std::deque<HostThread*> waiters;
};
static ObjTable<HEvent> g_events;
static void wake_timed_events() {
    std::lock_guard<std::mutex> table(g_events.m);
    for (auto& [address, event] : g_events.map) {
        std::lock_guard<std::mutex> lock(event->m);
        event->cv.notify_all();
    }
}

static bool event_wait(uint32_t addr, const std::chrono::steady_clock::time_point* deadline, const uint64_t* simulation_deadline = nullptr) {
    HEvent* ev = g_events.get(addr);
    HostThread* t = t_self;
    std::unique_lock<std::mutex> lk(ev->m);
    if (ev->signaled) {
        if (ev->auto_reset) ev->signaled = false;
        return true;
    }
    if (!t) {  // not a guest thread
        bool ok = park_wait(lk, ev->cv, [&] { return ev->signaled; }, W_EVENT, addr, deadline, simulation_deadline);
        if (ok && ev->auto_reset) ev->signaled = false;
        return ok;
    }
    t->woken = false;
    ev->waiters.push_back(t);
    if (park_wait(lk, ev->cv, [&] { return t->woken; }, W_EVENT, addr, deadline, simulation_deadline)) return true;
    for (auto it = ev->waiters.begin(); it != ev->waiters.end(); ++it)  // timed out
        if (*it == t) { ev->waiters.erase(it); break; }
    return false;
}

HLE(coreinit, OSInitEvent) {
    uint32_t e = arg(c, 0);
    if (g_trace_msg) LOG("[evt] init %08X signaled=%u auto=%u lr=%08X", e, arg(c, 1), arg(c, 2), c->lr);
    HEvent* ev = g_events.get(e);
    {
        std::lock_guard<std::mutex> lk(ev->m);
        ev->signaled = arg(c, 1) != 0;
        ev->auto_reset = arg(c, 2) != 0;  // OS_EVENT_MODE_AUTO = 1
    }
    if (ev->signaled) ev->cv.notify_all();
    st32(e, 0x65566E54);              // "eVnT"
}
HLE(coreinit, OSSignalEvent) {
    if (g_trace_msg) LOG("[evt] signal %08X lr=%08X thread=%08X", arg(c, 0), c->lr, threads::current_thread());
    HEvent* ev = g_events.get(arg(c, 0));
    {
        std::lock_guard<std::mutex> lk(ev->m);
        if (ev->auto_reset && !ev->waiters.empty()) {
            ev->waiters.front()->woken = true;
            ev->waiters.pop_front();
        } else {
            ev->signaled = true;
            for (HostThread* w : ev->waiters) w->woken = true;
            ev->waiters.clear();
        }
    }
    ev->cv.notify_all();
}
HLE(coreinit, OSResetEvent) {
    if (g_trace_msg) LOG("[evt] reset %08X lr=%08X", arg(c, 0), c->lr);
    HEvent* ev = g_events.get(arg(c, 0));
    std::lock_guard<std::mutex> lk(ev->m);
    ev->signaled = false;
}
HLE(coreinit, OSWaitEvent) {
    if (g_trace_msg) LOG("[evt] wait %08X lr=%08X thread=%08X", arg(c, 0), c->lr, threads::current_thread());
    event_wait(arg(c, 0), nullptr);
}
HLE(coreinit, OSWaitEventWithTimeout) {
    auto deadline = std::chrono::steady_clock::now() + ticks_to_ns(arg64(c, 5));
    const auto simulation_deadline = timebase::simulation_now() + arg64(c, 5);
    ret(c, event_wait(arg(c, 0), &deadline, &simulation_deadline));
}

// OSMessageQueue: messages are 16 bytes
struct HQueue {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::array<uint32_t, 4>> msgs;
    uint32_t capacity = 0;
#ifdef WWHD_DECOMP_FAST
    uint32_t unsignaled = 0;  // senders waiting for space and receivers waiting for a message share cv
    std::atomic<uint32_t> count{0};  // msgs.size() for a spinning receiver; only a hint (re-checked under m)
#elif defined(WWHD_MSGQ_FAST)
    uint32_t unsignaled = 0;  // as above
#endif
};
#ifdef WWHD_MSGQ_FAST
// WWHD_MSGQ_FAST (cmake option, any build; OFF compiles the #else branches, the code as before): a cheaper message path
// for the game thread's job queue (PipelineFrameQueue::enqueue -> sead Thread::sendMessage -> OSSendMessage, a NOBLOCK
// send, ~2.4k per logic step at the cliff, received by the "update_ubo" thread). The phone profile of 2026-11-11
// (all-decompiled fast build) put ~0.55 ms per frame into the futex syscall of the notify_all that step d's wake gate
// lets through when that receiver really sleeps (its 30 us spin ran out), and ~0.2 ms into the table and queue
// mutexes. Message order, jam to the front, BLOCK/NOBLOCK behaviour and the full and empty returns are unchanged:
//  1. lookups: the queue table is read through AddrCache without its process-wide lock (a host queue is never deleted
//     or replaced; OSInitMessageQueue re-initialises it in place), the locked map only on a miss;
//  2. step d's wake gate (unsignaled; WWHD_DECOMP_FAST_WAKES=0: notify always) for the queues of every build;
//  3. fast decomp build: a receiver that may spin (WWHD_DECOMP_FAST_SPIN_THREADS) and whose spin ran out naps before
//     it sleeps: it polls the queue every WWHD_MSGQ_NAP_US (default 50 us; the OS timer slack makes it ~50-60 us) for
//     up to WWHD_MSGQ_NAP_MAX_US (default 2000; 0 = no nap), off its core as in the spin. It is not asleep on the
//     condition, so a send meanwhile needs no wake (no futex on the sender); the message waits at most one nap.
//     Afterwards the receive goes on exactly as before (re-checked under the mutex, then park_wait, counted).
//     Holding wakes back on the sender instead would be wrong here: the game thread waits for its receivers by
//     spinning on guest memory (PipelineFrameQueue::finishFrame's lock/unlock loop, drainWorkerQueues), so a held
//     wake would stall them.
// WWHD_MSGQ_STATS=1: per-second counts every 5 s ([msgq] lines).
struct QueueTable : ObjTable<HQueue> {
    AddrCache<HQueue> cache;
    HQueue* get(uint32_t addr) {
        if (HQueue* p = cache.find(addr)) return p;
        std::lock_guard<std::mutex> lk(m);
        HQueue*& p = map[addr];
        if (!p) p = new HQueue();
        cache.insert(addr, p);
        return p;
    }
    void reset(uint32_t) = delete;  // would replace an object the cache may hold
};
static QueueTable g_queues;
// (environment read at first use: Android sets the app's variables after the library's static initialisation)
static bool msgq_stats() {
    static const bool on = [] { const char* e = getenv("WWHD_MSGQ_STATS"); return e && e[0] && e[0] != '0'; }();
    return on;
}
enum MsgqStat { MS_SENDS, MS_WAKES, MS_RECV_BLOCK, MS_RECV_SPIN, MS_RECV_NAP, MS_RECV_SLEEP,
                MS_SLEPT_50US, MS_SLEPT_200US, MS_SLEPT_1MS, MS_SLEPT_5MS, MS_SLEPT_LONG, MS_N };
static std::atomic<uint64_t> g_msgq_stat[MS_N];
static inline void msgq_count(MsgqStat s) {
    if (__builtin_expect(msgq_stats(), 0)) g_msgq_stat[s].fetch_add(1, std::memory_order_relaxed);
}
static void msgq_stats_report() {  // the scheduler tick
    if (!msgq_stats()) return;
    static auto last = std::chrono::steady_clock::now();
    static uint64_t prev[MS_N];
    const auto now = std::chrono::steady_clock::now();
    const double sec = std::chrono::duration<double>(now - last).count();
    if (sec < 5) return;
    double d[MS_N];
    for (int i = 0; i < MS_N; i++) { const uint64_t v = g_msgq_stat[i].load(); d[i] = (v - prev[i]) / sec; prev[i] = v; }
    LOG("[msgq] per s: sends %.0f (waking a sleeper %.0f); blocking receives on an empty queue %.0f: served by the spin %.0f, "
        "by the nap %.0f, slept %.0f (woken after <50 us %.0f, <200 us %.0f, <1 ms %.0f, <5 ms %.0f, longer %.0f)",
        d[MS_SENDS], d[MS_WAKES], d[MS_RECV_BLOCK], d[MS_RECV_SPIN], d[MS_RECV_NAP], d[MS_RECV_SLEEP], d[MS_SLEPT_50US],
        d[MS_SLEPT_200US], d[MS_SLEPT_1MS], d[MS_SLEPT_5MS], d[MS_SLEPT_LONG]);
    last = now;
}
#else
static ObjTable<HQueue> g_queues;
#endif

#ifdef WWHD_DECOMP_FAST
// Fast decomp build only (step d, WWHD_DECOMP_FAST_SPIN_US, default WWHD_DECOMP_FAST_SPIN_US_DEFAULT = 30 us since the
// phone pairs of 2026-11-07/08: logic -1.07 ms with every thread spinning, the default scope as fast with better frame
// pacing and less CPU; 0 = off; a build may set another default with -DWWHD_DECOMP_FAST_SPIN_US_DEFAULT=N): a guest thread about to block in
// OSReceiveMessage on an empty queue first gives up its core and polls the queue for up to that many microseconds;
// a message sent meanwhile needs no futex wake (nobody is counted asleep) and is taken without a sleep/wake round
// trip. Afterwards the receive goes on exactly as before (the queue is re-checked under its mutex, then park_wait).
#ifndef WWHD_DECOMP_FAST_SPIN_US_DEFAULT
#define WWHD_DECOMP_FAST_SPIN_US_DEFAULT 30
#endif
static uint64_t fast_spin_ns() {
    static const uint64_t ns = [] {
        const char* e = getenv("WWHD_DECOMP_FAST_SPIN_US");
        return (e ? strtoull(e, nullptr, 10) : (uint64_t)WWHD_DECOMP_FAST_SPIN_US_DEFAULT) * 1000;
    }();
    return ns;
}
// WWHD_DECOMP_FAST_SPIN_THREADS (env): which guest threads spin, as comma-separated name prefixes; default the ones
// that receive per-frame work the game thread then waits for: the sead workers (drainWorkerQueues spins until they are
// done) and the PipelineFrameQueue receiver (the game thread's ~2.4k OSSendMessage per logic step at the cliff wake it).
// "*": every guest thread. Audio and other receivers keep sleeping. Decided once per thread, when it has a name.
static bool spin_thread_ok(HostThread* t) {
    if (t->spin_ok >= 0) return t->spin_ok != 0;
    static const std::vector<std::string> prefixes = [] {
        std::vector<std::string> v;
        const char* e = getenv("WWHD_DECOMP_FAST_SPIN_THREADS");
        std::string list = e ? e : "WorkerMgr/Worker,update_ubo";
        for (size_t a = 0; a <= list.size();) {
            size_t b = list.find(',', a);
            if (b == std::string::npos) b = list.size();
            if (b > a) v.push_back(list.substr(a, b - a));
            a = b + 1;
        }
        return v;
    }();
    const uint32_t n = ld32(t->guest + osthread::kName);
    if (n < 0x10000) return false;  // no name yet: decided later
    const std::string name = mem::read_cstr(n);
    bool ok = false;
    for (const std::string& p : prefixes) ok = ok || p == "*" || name.compare(0, p.size(), p) == 0;
    t->spin_ok = ok ? 1 : 0;
    return ok;
}
#ifndef WWHD_MSGQ_FAST  // (WWHD_MSGQ_FAST: msgq_spin_nap below)
static void spin_for_message(HQueue* q, uint64_t ns) {
    threads::block_begin();
    const auto end = std::chrono::steady_clock::now() + std::chrono::nanoseconds(ns);
    for (unsigned i = 1; q->count.load(std::memory_order_acquire) == 0; i++) {
#if defined(__aarch64__)
        __asm__ __volatile__("yield");
#elif defined(__x86_64__)
        __builtin_ia32_pause();
#endif
        if ((i & 31) == 0 && std::chrono::steady_clock::now() >= end) break;
    }
    threads::block_end();
}
#endif
#ifdef WWHD_MSGQ_FAST
static uint64_t msgq_nap_ns() {
    static const uint64_t ns = [] { const char* e = getenv("WWHD_MSGQ_NAP_US"); return (e ? strtoull(e, nullptr, 10) : 50) * 1000; }();
    return ns;
}
static uint64_t msgq_nap_max_ns() {
    static const uint64_t ns = [] { const char* e = getenv("WWHD_MSGQ_NAP_MAX_US"); return (e ? strtoull(e, nullptr, 10) : 2000) * 1000; }();
    return ns;
}
// spin_for_message, then the nap (WWHD_MSGQ_FAST 3.); 1 = a message came during the spin, 2 = during the nap, 0 = none
static int msgq_spin_nap(HQueue* q, uint64_t spin_ns) {
    threads::block_begin();
    const auto end = std::chrono::steady_clock::now() + std::chrono::nanoseconds(spin_ns);
    int got = 1;
    for (unsigned i = 1; q->count.load(std::memory_order_acquire) == 0; i++) {
#if defined(__aarch64__)
        __asm__ __volatile__("yield");
#elif defined(__x86_64__)
        __builtin_ia32_pause();
#endif
        if ((i & 31) == 0 && std::chrono::steady_clock::now() >= end) { got = 0; break; }
    }
    if (!got && msgq_nap_ns() && msgq_nap_max_ns()) {
        const auto nap_end = std::chrono::steady_clock::now() + std::chrono::nanoseconds(msgq_nap_max_ns());
        do {
            std::this_thread::sleep_for(std::chrono::nanoseconds(msgq_nap_ns()));
            if (q->count.load(std::memory_order_acquire)) { got = 2; break; }
        } while (std::chrono::steady_clock::now() < nap_end);
    }
    threads::block_end();
    return got;
}
#endif
#endif

HLE(coreinit, OSInitMessageQueue) {
    uint32_t q = arg(c, 0);
    if (g_trace_msg) LOG("[msg] init q=%08X count=%u", q, arg(c, 2));
    HQueue* hq = g_queues.get(q);
    {
        std::lock_guard<std::mutex> lk(hq->m);
        hq->msgs.clear();
        hq->capacity = arg(c, 2);
    }
    hq->cv.notify_all();
    st32(q, 0x6D536751);  // "mSgQ"
}
namespace threads { void sync_loads_after_send(uint32_t queue); }  // (test aid WWHD_TEST_SYNC_LOADS, end of this file)
HLE(coreinit, OSSendMessage) {
    const uint32_t queue_ea = arg(c, 0);  // (r3 is the result after ret())
    HQueue* q = g_queues.get(arg(c, 0));
    uint32_t m = arg(c, 1), flags = arg(c, 2);
    std::array<uint32_t, 4> msg{ld32(m), ld32(m + 4), ld32(m + 8), ld32(m + 12)};
    if (g_trace_msg) LOG("[msg] send q=%08X msg=%08X %08X flags=%X lr=%08X", arg(c, 0), msg[0], msg[1], flags, c->lr);
#if defined(WWHD_DECOMP_FAST) || defined(WWHD_MSGQ_FAST)
    bool wake;
#endif
    {
        std::unique_lock<std::mutex> lk(q->m);
        const bool profiled = mainprof::on(c);
        if (profiled) mainprof::bump(mainprof::g_sends);
        if (q->msgs.size() >= q->capacity) {
            if (!(flags & 1)) { ret(c, 0); return; }
            const auto full_since = profiled ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
#if defined(WWHD_DECOMP_FAST) || defined(WWHD_MSGQ_FAST)
            park_wait(lk, q->cv, counted_pred(q, [&] { return q->msgs.size() < q->capacity; }), W_MSG_SEND, arg(c, 0));
#else
            park_wait(lk, q->cv, [&] { return q->msgs.size() < q->capacity; }, W_MSG_SEND, arg(c, 0));
#endif
            if (profiled) {
                mainprof::bump(mainprof::g_send_full);
                mainprof::bump(mainprof::g_send_full_ns, (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                             std::chrono::steady_clock::now() - full_since).count());
            }
        }
        if (flags & 2) q->msgs.push_front(msg); else q->msgs.push_back(msg);  // OS_MESSAGE_FLAG_HIGH_PRIORITY
#ifdef WWHD_DECOMP_FAST
        q->count.store((uint32_t)q->msgs.size(), std::memory_order_release);
#endif
#if defined(WWHD_DECOMP_FAST) || defined(WWHD_MSGQ_FAST)
        wake = take_wake_all(q);
#endif
#ifdef WWHD_MSGQ_FAST
        msgq_count(MS_SENDS);
        if (wake) msgq_count(MS_WAKES);
#endif
    }
#if defined(WWHD_DECOMP_FAST) || defined(WWHD_MSGQ_FAST)
    if (wake)
#endif
    q->cv.notify_all();
    ret(c, 1);
    threads::sync_loads_after_send(queue_ea);
}
HLE(coreinit, OSReceiveMessage) {
    HQueue* q = g_queues.get(arg(c, 0));
    uint32_t m = arg(c, 1), flags = arg(c, 2);
    std::array<uint32_t, 4> msg;
    if (g_trace_msg) LOG("[msg] recv q=%08X flags=%X lr=%08X thread=%08X", arg(c, 0), flags, c->lr, threads::current_thread());
#if defined(WWHD_DECOMP_FAST) || defined(WWHD_MSGQ_FAST)
    bool wake;
#endif
    {
        std::unique_lock<std::mutex> lk(q->m);
        if (q->msgs.empty()) {
            if (!(flags & 1)) { ret(c, 0); return; }
#ifdef WWHD_MSGQ_FAST
            msgq_count(MS_RECV_BLOCK);
#ifdef WWHD_DECOMP_FAST
            if (const uint64_t spin = fast_spin_ns(); spin && t_self && spin_thread_ok(t_self)) {
                lk.unlock();
                const int got = msgq_spin_nap(q, spin);
                if (got) msgq_count(got == 1 ? MS_RECV_SPIN : MS_RECV_NAP);
                lk.lock();
            }
#endif
            if (q->msgs.empty()) {
                msgq_count(MS_RECV_SLEEP);
                const auto since = msgq_stats() ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
                park_wait(lk, q->cv, counted_pred(q, [&] { return !q->msgs.empty(); }), W_MSG_RECV, arg(c, 0));
                if (msgq_stats()) {
                    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - since).count();
                    msgq_count(us < 50 ? MS_SLEPT_50US : us < 200 ? MS_SLEPT_200US : us < 1000 ? MS_SLEPT_1MS : us < 5000 ? MS_SLEPT_5MS : MS_SLEPT_LONG);
                }
            }
#elif defined(WWHD_DECOMP_FAST)
            if (const uint64_t spin = fast_spin_ns(); spin && t_self && spin_thread_ok(t_self)) {
                lk.unlock();
                spin_for_message(q, spin);
                lk.lock();
            }
            if (q->msgs.empty())
                park_wait(lk, q->cv, counted_pred(q, [&] { return !q->msgs.empty(); }), W_MSG_RECV, arg(c, 0));
#else
            park_wait(lk, q->cv, [&] { return !q->msgs.empty(); }, W_MSG_RECV, arg(c, 0));
#endif
        }
        msg = q->msgs.front();
        q->msgs.pop_front();
#ifdef WWHD_DECOMP_FAST
        q->count.store((uint32_t)q->msgs.size(), std::memory_order_release);
#endif
#if defined(WWHD_DECOMP_FAST) || defined(WWHD_MSGQ_FAST)
        wake = take_wake_all(q);
#endif
    }
#if defined(WWHD_DECOMP_FAST) || defined(WWHD_MSGQ_FAST)
    if (wake)
#endif
    q->cv.notify_all();
    for (int i = 0; i < 4; i++) st32(m + 4 * i, msg[i]);
    ret(c, 1);
}

// OSThreadQueue / OSSleepThread: sleepers wait on a condition keyed by the queue; a wakeup sets the
// token of every thread sleeping at that moment
struct HSleep {
    std::mutex m;
    std::condition_variable cv;
    std::vector<HostThread*> waiters;
    uint64_t gen = 0;  // for sleepers that are not guest threads
};
static ObjTable<HSleep> g_sleepq;
HLE(coreinit, OSInitThreadQueue) { g_sleepq.get(arg(c, 0)); }  // sleepers (if any) keep waiting for a wakeup
HLE(coreinit, OSSleepThread) {
    HSleep* q = g_sleepq.get(arg(c, 0));
    std::unique_lock<std::mutex> lk(q->m);
    HostThread* t = t_self;
    if (!t) {
        uint64_t g = q->gen;
        park_wait(lk, q->cv, [&] { return q->gen != g; }, W_SLEEPQ, arg(c, 0));
        return;
    }
    t->woken = false;
    q->waiters.push_back(t);
    park_wait(lk, q->cv, [&] { return t->woken; }, W_SLEEPQ, arg(c, 0));
}

// OSRendezvous: one arrival flag per core (rendezvous.h). A waiter marks the core it runs on (the
// core OSGetCoreId reports) and waits until every core in its mask has arrived. WWHD's sound
// start-up depends on it: the main thread (core 1) starts a thread on core 0 and waits with mask 1
// until that thread has finished its set-up; the started thread waits with mask 3.
// WWHD_TRACE_RDV=1 logs every wait (caller core, mask, arrived cores, time waited).
struct HRendezvous {
    std::mutex m;
    std::condition_variable cv;
    threads::RendezvousCores cores;
};
static ObjTable<HRendezvous> g_rdv;
static const bool g_trace_rdv = getenv("WWHD_TRACE_RDV") != nullptr;
HLE(coreinit, OSInitRendezvous) {
    HRendezvous* r = g_rdv.get(arg(c, 0));
    std::lock_guard<std::mutex> lk(r->m);
    r->cores.reset();
}
// timeout_ns < 0: no timeout. False on timeout (the caller's core stays marked, as on Cafe OS).
static bool rendezvous_wait(Cpu* c, uint32_t addr, uint32_t mask, int64_t timeout_ns) {
    HRendezvous* r = g_rdv.get(addr);
    const uint32_t core = t_self ? t_self->core : 1u;  // as OSGetCoreId
    const auto t0 = std::chrono::steady_clock::now();
    std::unique_lock<std::mutex> lk(r->m);
    if (g_trace_rdv) LOG("[rdv] wait %08X core %u mask %X arrived %X lr %08X", addr, core, mask, r->cores.arrived, c->lr);
    r->cores.arrive(core);
    r->cv.notify_all();
    auto done = [&] { return r->cores.complete(mask); };
    bool ok;
    if (timeout_ns < 0) ok = park_wait(lk, r->cv, done, W_RDV, addr);
    else {
        const auto deadline = t0 + std::chrono::nanoseconds(timeout_ns);
        const uint64_t simulation_deadline =
            timebase::simulation_now() + (uint64_t)((unsigned __int128)timeout_ns * timebase::kTicksPerSec / 1000000000ull);
        ok = park_wait(lk, r->cv, done, W_RDV, addr, &deadline, &simulation_deadline);
    }
    if (g_trace_rdv)
        LOG("[rdv] %s %08X core %u mask %X arrived %X after %.3f ms lr %08X", ok ? "pass" : "timeout", addr, core, mask, r->cores.arrived,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), c->lr);
    return ok;
}
HLE(coreinit, OSWaitRendezvous) {
    rendezvous_wait(c, arg(c, 0), arg(c, 1), -1);
    ret(c, 1);
}
// OSWaitRendezvousWithTimeout(rendezvous, coreMask, OSTimeNanoseconds timeout); -1 waits forever
HLE(coreinit, OSWaitRendezvousWithTimeout) {
    const int64_t timeout = (int64_t)arg64(c, 5);
    ret(c, rendezvous_wait(c, arg(c, 0), arg(c, 1), timeout == -1 ? -1 : std::max<int64_t>(timeout, 0)) ? 1 : 0);
}

// ---------------------------------------------------------------- alarms
// One host thread fires all alarms and runs their guest callbacks.
struct Alarm {
    uint32_t core;
    uint32_t guest;
    uint64_t when;
    uint64_t period;
    uint32_t callback;
    uint64_t serial;
};
// never destroyed (no_destroy.h): the detached alarm thread waits on g_alarm_cv (with no timeout while no alarm is set)
// and reads the queue until the process ends
static NoDestroy<std::mutex> g_alarm_mutex_store;
static std::mutex& g_alarm_mutex = g_alarm_mutex_store.value;
static NoDestroy<std::condition_variable> g_alarm_cv_store;
static std::condition_variable& g_alarm_cv = g_alarm_cv_store.value;
static NoDestroy<std::multimap<uint64_t, Alarm>> g_alarm_queue_store;
static std::multimap<uint64_t, Alarm>& g_alarm_queue = g_alarm_queue_store.value;
static NoDestroy<std::unordered_map<uint32_t, uint64_t>> g_alarm_serial_store;
static std::unordered_map<uint32_t, uint64_t>& g_alarm_serial = g_alarm_serial_store.value;  // alarm -> active serial (0 = cancelled)
static uint64_t g_next_serial = 1;
static bool g_alarm_thread_started = false;

void timebase::set_clock_rate(unsigned rate) {
    if (game_clock::rate() == rate) return;
    game_clock::set_rate(rate);
    // Wake existing alarms so their real deadlines follow the new rate.
    {
        std::lock_guard<std::mutex> lock(g_alarm_mutex);
        g_alarm_cv.notify_all();
    }
    wake_timed_events();
    g_tick.notify();
}


static void alarm_thread() {
    Cpu* c = threads::make_service_cpu("alarm", 0x20000);
    host::set_thread_name("alarm");
    std::unique_lock<std::mutex> lk(g_alarm_mutex);
    for (;;) {
        if (g_alarm_queue.empty()) { g_alarm_cv.wait(lk); continue; }
        auto it = g_alarm_queue.begin();
        // Cancelled/replaced deadlines are not pending guest waits. Do not keep
        // the scheduler polling until a stale deadline that can never fire.
        if (g_alarm_serial[it->second.guest] != it->second.serial) {
            g_alarm_queue.erase(it);
            continue;
        }
        uint64_t now = timebase::simulation_now();
        if (it->first > now) {
            threads::SchedulerTick::TimedWait timed(g_tick);
            g_alarm_cv.wait_for(lk, ticks_to_ns(it->first - now) / game_clock::rate());
            continue;
        }
        // busy from here: the alarm queue changes and the callback runs (a save state waits for it)
        lk.unlock();
        threads::service_begin();
        lk.lock();
        it = g_alarm_queue.begin();
        if (it == g_alarm_queue.end() || it->first > timebase::simulation_now()) {  // changed meanwhile (save state loaded)
            threads::service_end();
            continue;
        }
        Alarm a = it->second;
        g_alarm_queue.erase(it);
        if (g_alarm_serial[a.guest] != a.serial) { threads::service_end(); continue; }  // cancelled or re-armed
        if (a.period) {
            a.when += a.period;
            if (a.when < now) a.when = now + a.period;
            g_alarm_queue.emplace(a.when, a);
        } else {
            g_alarm_serial[a.guest] = 0;
        }
        lk.unlock();
        threads::set_service_core(a.core);
        bool took = threads::ensure_core();
        guest_call(c, a.callback, {a.guest, 0});
        if (took) threads::release_core();
        threads::service_end();
        lk.lock();
    }
}

static void arm_alarm(uint32_t alarm, uint64_t when, uint64_t period, uint32_t cb) {
    std::lock_guard<std::mutex> lk(g_alarm_mutex);
    if (!g_alarm_thread_started) {
        g_alarm_thread_started = true;
        std::thread(alarm_thread).detach();
    }
    uint64_t s = g_next_serial++;
    g_alarm_serial[alarm] = s;
    g_alarm_queue.emplace(when, Alarm{t_self ? t_self->core : 1u, alarm, when, period, cb, s});
    g_alarm_cv.notify_all();
    g_tick.notify();
}

// OSAlarm layout (Cemu): +0x04 name, +0x0C callback, +0x10 tag, +0x18 nextFire, +0x28 period, +0x30 tick, +0x38 userData
HLE(coreinit, OSCreateAlarm) {
    memset(mem::ptr(arg(c, 0)), 0, 0x58);
    st32(arg(c, 0), 0x614C724D);  // "aLrM"
}
HLE(coreinit, OSSetAlarm) {
    uint32_t alarm = arg(c, 0), cb = c->r[7];
    uint64_t delay = arg64(c, 5);
    st32(alarm + 0x0C, cb);
    arm_alarm(alarm, timebase::simulation_now() + delay, 0, cb);
    ret(c, 1);
}
HLE(coreinit, OSSetPeriodicAlarm) {
    uint32_t alarm = arg(c, 0), cb = c->r[9];
    // the start is an OSTime (the game passes OSGetTime() + ..., JUTXfb 028A22D8)
    uint64_t start = timebase::to_host(os_time::to_guest(arg64(c, 5))), period = arg64(c, 7);
    st32(alarm + 0x0C, cb);
    uint64_t now = timebase::simulation_now();
    uint64_t when = start;
    if (when < now && period) when += ((now - start) / period + 1) * period;
    arm_alarm(alarm, when, period, cb);
    ret(c, 1);
}
HLE(coreinit, OSCancelAlarm) {
    std::lock_guard<std::mutex> lk(g_alarm_mutex);
    g_alarm_serial[arg(c, 0)] = 0;
    g_alarm_cv.notify_all();
    g_tick.notify();
    ret(c, 1);
}
HLE(coreinit, OSSetAlarmUserData) { st32(arg(c, 0) + 0x38, arg(c, 1)); }
HLE(coreinit, OSGetAlarmUserData) { ret(c, ld32(arg(c, 0) + 0x38)); }

// ---------------------------------------------------------------- time API
// OSGetTime is the calendar clock (os_time.h): the guest timebase plus a bias (os_time::start_bias), as on the
// console (and Cemu), where OSGetSystemTime/OSGetTick/mftb count from the start. Earlier builds
// returned the time since the start here and showed the host's current date for every
// OSTicksToCalendarTime, so every Quest Log showed "now" (#322).
namespace os_time {
static std::atomic<int64_t> g_bias{0};
static std::once_flag g_bias_once;
static void init_bias() {
    std::call_once(g_bias_once, [] {
        const char* why = nullptr;
        g_bias = start_bias(getenv("WWHD_OS_TIME"), fixed_seed::enabled(), host_now(), timebase::guest_now(), &why);
        if (why) LOG("[time] %s", why);
        const Calendar t = to_calendar(g_bias.load() + (int64_t)timebase::guest_now());
        LOG("[time] calendar clock (OSGetTime): %04d-%02d-%02d %02d:%02d:%02d (%s)", t.year, t.mon + 1, t.mday, t.hour, t.min,
            t.sec, getenv("WWHD_OS_TIME") && *getenv("WWHD_OS_TIME") ? "WWHD_OS_TIME" : fixed_seed::enabled() ? "fixed: WWHD_TEST_FIXED_SEED" : "host clock");
    });
}
int64_t bias() {
    init_bias();
    return g_bias.load(std::memory_order_relaxed);
}
void set_bias(int64_t b) {
    init_bias();
    const int64_t before = g_bias.exchange(b, std::memory_order_relaxed);
    if (b != before) LOG("[time] save state: the calendar clock continues %+.0f s from this run's", double(b - before) / kTicksPerSec);
}
uint64_t now() { return timebase::guest_now() + (uint64_t)bias(); }
uint64_t to_guest(uint64_t os_ticks) {
    // a time from OSGetSystemTime (far below the bias) is already guest time
    return os_ticks >= (uint64_t)bias() ? os_ticks - (uint64_t)bias() : os_ticks;
}
}  // namespace os_time

HLE(coreinit, OSGetTime) { ret64(c, os_time::now()); }
HLE(coreinit, OSGetSystemTime) { ret64(c, timebase::guest_now()); }
HLE(coreinit, OSGetTick) { ret(c, (uint32_t)timebase::guest_now()); }

HLE(coreinit, OSTicksToCalendarTime) {
    // OSCalendarTime: sec, min, hour, mday, mon, year, wday, yday, msec, usec (int32 each)
    const int64_t ticks = (int64_t)arg64(c, 3);
    const uint32_t out = arg(c, 2);
    const os_time::Calendar t = os_time::to_calendar(ticks);
    const int32_t v[10] = {t.sec, t.min, t.hour, t.mday, t.mon, t.year, t.wday, t.yday, t.msec, t.usec};
    for (int i = 0; i < 10; i++) st32(out + 4 * i, (uint32_t)v[i]);
}

// ---------------------------------------------------------------- save states

namespace threads {
uint32_t diagnostic_count() {
    std::lock_guard<std::mutex> lock(g_threads_mutex);
    return uint32_t(g_threads.size());
}
static std::string thread_name(HostThread* t) {
    uint32_t n = ld32(t->guest + osthread::kName);
    std::string s = n >= 0x10000 ? mem::read_cstr(n) : "";
    char buf[32];
    snprintf(buf, sizeof buf, "%08X", t->guest);
    return (s.empty() ? std::string("?") : s) + "@" + buf;
}

bool request_freeze() {
    HostThread* me = t_self;
    legacy_freeze_attempts.emplace_back();
    {
        std::lock_guard<std::mutex> l(g_frz_m);
        auto&claim=legacy_freeze_attempts.back();
        if(g_frozen||!g_freeze_ownership.claim(detail::FreezeKind::Legacy,freeze_owner_tag(),claim)){
            return false;
        }
        g_frozen = true;g_freeze_success=false;
        g_frz_owner = me;
    }
    if (me) me->wst.store(kRequester);
    block_begin();  // the other threads on our core can run to their waits
    return true;
}

bool quiesce(int timeout_ms, std::string& busy, int entry_mode, int entry_after_ms) {
    if (!request_freeze()) {
        busy = "another freeze already owns the requester";
        return false;
    }
    HostThread* me = t_self;
    auto start = std::chrono::steady_clock::now();
    auto end = start + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        if (entry_mode && std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(entry_after_ms)) {
            g_entry_parks = entry_mode;
            for (int k = 0; k < 3; k++) g_core_preempt[k] = 1;  // running threads look at their next function entry
        }
        busy.clear();
        {
            std::lock_guard<std::mutex> lk(g_threads_mutex);
            for (auto& [g, t] : g_threads) {
                if (t == me || !t->started || t->exited) continue;
                if (t->wst.load() != kParked) {
                    char buf[64];
                    snprintf(buf, sizeof buf, "(lr %08X)", t->cpu.lr);
                    busy += " " + thread_name(t) + buf;
                }
            }
        }
        if (busy.empty()) { g_entry_parks = 0;std::lock_guard lock(g_frz_m);g_freeze_success=g_freeze_ownership.current(legacy_freeze_attempts.back());return g_freeze_success; }
        if (std::chrono::steady_clock::now() > end) { g_entry_parks = 0; return false; }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
}

void thaw() {
    if(legacy_freeze_attempts.empty())return;
    const auto claim=legacy_freeze_attempts.back();legacy_freeze_attempts.pop_back();
    if(!claim.epoch)return; // a rejected nested/conflicting attempt owns nothing
    {
        std::lock_guard<std::mutex> l(g_frz_m);
        if(!g_freeze_ownership.release(claim))return;
        g_entry_parks = 0;g_frozen = false;g_freeze_success=false;
        g_frz_owner = nullptr;
    }
    g_frz_cv.notify_all();
    HostThread* me = t_self;
    block_end();
    if (me) me->wst.store(kRunning);
}

namespace {
struct ParkedThread {
 uint32_t guest;HostThread*thread;bool initialized,started,exited;int state;
 bool operator==(const ParkedThread&)const=default;
};
std::vector<ParkedThread> parked_set(HostThread*owner,bool&parked){
 std::vector<ParkedThread>result;parked=true;
 for(const auto&[guest,t]:g_threads){
  const bool initialized=t->initialized.load(std::memory_order_acquire),started=t->started.load(),exited=t->exited.load();const int state=t->wst.load();
  if(!initialized)parked=false;
  if(t!=owner&&started&&!exited&&state!=kParked)parked=false;
  result.push_back({guest,t,initialized,started,exited,t==owner?kRequester:state});
 }
 std::sort(result.begin(),result.end(),[](const auto&a,const auto&b){return a.guest<b.guest;});return result;
}
bool owns_core(HostThread*t,uint32_t core){
 if(!g_sched_on||core>=3||!t->holds_core||t->held_core!=core||t->core!=core||t->cpu.core!=core)return false;
 std::lock_guard lock(g_sched[core].m);return g_sched[core].owner==t;
}
// True only while this host owns the real registry lock in a borrowed read window.
thread_local bool borrowed_registry_held=false;
struct NativeFreezeState {
 HostThread*owner=nullptr;Cpu*cpu=nullptr;story_native_event_game_thread::Ticket ticket{};
 detail::FreezeClaim claim{};uint32_t core=0;int previous_state=kRunning;bool active=false;
 std::thread::id host=std::this_thread::get_id();
 std::unique_lock<std::mutex>registry;
 std::vector<ParkedThread>set;
 bool current(const Cpu*c)const{
  if(!active||host!=std::this_thread::get_id()||t_self!=owner||t_cpu!=cpu||c!=cpu||cpu->thread!=owner||!registry.owns_lock()||owner->wst.load()!=kRequester||!story_native_event_game_thread::verify(cpu,ticket)||!owns_core(owner,core))return false;
  std::lock_guard freeze(g_frz_m);
  if(!g_frozen||g_frz_owner!=owner||!g_freeze_success||!g_freeze_ownership.current(claim)||g_entry_parks.load())return false;
  bool parked=false;return parked_set(owner,parked)==set&&parked;
 }
 void release(){
  if(!active)return;if(host!=std::this_thread::get_id()||t_self!=owner||t_cpu!=cpu)std::terminate();
  // Regain the original core before opening gates, including every timeout.
  core_acquire(owner);
  if(registry.owns_lock())registry.unlock();
  {std::lock_guard freeze(g_frz_m);if(!g_freeze_ownership.release(claim))std::terminate();g_frozen=false;g_frz_owner=nullptr;g_freeze_success=false;g_entry_parks=0;}
  active=false;owner->wst.store(previous_state);g_frz_cv.notify_all();
 }
 ~NativeFreezeState(){release();}
};
}
struct BorrowedNativeReadState {
 HostThread*owner;Cpu*cpu;story_native_event_game_thread::Ticket ticket;detail::FreezeClaim claim;
 std::thread::id host=std::this_thread::get_id();std::unique_lock<std::mutex>registry;
 std::vector<ParkedThread>set;bool active=false;
 bool current(const Cpu*c)const{
  if(!active||host!=std::this_thread::get_id()||!borrowed_registry_held||!registry.owns_lock()||t_self!=owner||t_cpu!=cpu||c!=cpu||cpu->thread!=owner||!story_native_event_game_thread::verify(cpu,ticket)||legacy_freeze_attempts.empty()||legacy_freeze_attempts.back()!=claim)return false;
  std::lock_guard freeze(g_frz_m);bool parked=false;return g_frozen&&g_frz_owner==owner&&g_freeze_success&&g_freeze_ownership.current(claim)&&owner->wst.load()==kRequester&&!g_entry_parks.load()&&parked_set(owner,parked)==set&&parked;
 }
 void release(){if(!active)return;if(host!=std::this_thread::get_id())std::terminate();active=false;borrowed_registry_held=false;registry.unlock();}
 ~BorrowedNativeReadState(){release();}
};
class NativeQuiescenceIssuer {
public:
 static std::optional<NativeQuiescence>borrow(Cpu*c,story_native_event_game_thread::Ticket ticket,const QuiescenceWitness&w,std::string&why){
  why.clear();HostThread*me=t_self;uint32_t bottom=0,top=0;
  if(borrowed_registry_held||current_thread_holds_native_quiescence()||!c||!me||t_cpu!=c||c!=&me->cpu||c->thread!=me||me->service||!me->initialized.load(std::memory_order_acquire)||!me->started.load()||me->exited.load()||me->wst.load()!=kRequester||me->irq_off||!story_native_event_game_thread::verify(c,ticket)||!current_stack_bounds(c,bottom,top)){why="borrowed legacy requester";return {};}
  if(story_native_stage_owner::current_thread_holds_lifetime_pin()){why="Stage lifetime pin held before borrowed read";return {};}
  if(!w.current(c)){why="not current legacy park";return {};}
  try{
   auto state=std::make_shared<BorrowedNativeReadState>();state->owner=me;state->cpu=c;state->ticket=ticket;state->claim=legacy_freeze_attempts.back();state->registry=std::unique_lock<std::mutex>(g_threads_mutex);bool parked=false;state->set=parked_set(me,parked);if(!parked){why="legacy registry not parked";return {};}
   borrowed_registry_held=true;state->active=true;if(!w.current(c)||!state->current(c)){why="legacy park changed";return {};}
   return NativeQuiescence([state](const Cpu*p){return state->current(p);},[state]{state->release();},true);
  }catch(...){why="borrowed legacy capture failed";return {};}
 }

 static std::optional<NativeQuiescence> acquire(Cpu*c,story_native_event_game_thread::Ticket ticket,int timeout_ms,std::string&why){
  why.clear();HostThread*me=t_self;uint32_t bottom=0,top=0;
  if(timeout_ms<1||timeout_ms>250||!c||!me||t_cpu!=c||c!=&me->cpu||c->thread!=me||me->service||!me->initialized.load(std::memory_order_acquire)||!me->started.load()||me->exited.load()||me->wst.load()!=kRunning||me->irq_off||!story_native_event_game_thread::verify(c,ticket)||!current_stack_bounds(c,bottom,top)||!owns_core(me,me->core)){why="native requester";return {};}
  if(story_native_stage_owner::current_thread_holds_lifetime_pin()){why="Stage lifetime pin held before native freeze";return {};}
  const Cpu saved=*c;auto state=std::make_shared<NativeFreezeState>();state->owner=me;state->cpu=c;state->ticket=ticket;state->core=me->core;state->previous_state=me->wst.load();
  {std::lock_guard freeze(g_frz_m);if(g_frozen||g_entry_parks.load()||!g_freeze_ownership.claim(detail::FreezeKind::Native,me,state->claim)){why="freeze already owned";return {};}g_frozen=true;g_frz_owner=me;g_freeze_success=false;state->active=true;}
  me->wst.store(kRequester);core_release(me);
  const auto start=std::chrono::steady_clock::now();const auto deadline=start+std::chrono::milliseconds(timeout_ms);
  try{for(;;){
   std::unique_lock registry(g_threads_mutex);bool parked=false;auto set=parked_set(me,parked);
   if(parked){
    state->registry=std::move(registry);state->set=std::move(set);
    {std::lock_guard freeze(g_frz_m);if(!g_freeze_ownership.current(state->claim)){why="freeze revoked";break;}g_freeze_success=true;g_entry_parks=0;}
    core_acquire(me);
    if(std::memcmp(c,&saved,sizeof(Cpu))||!state->current(c)){why="requester changed";break;}
    return NativeQuiescence([state](const Cpu*cpu){return state->current(cpu);},[state]{state->release();});
   }
   registry.unlock();const auto now=std::chrono::steady_clock::now();
   if(now>=deadline){why="guest threads not parked";break;}
   if(now-start>=std::chrono::milliseconds(std::min(10,timeout_ms/2))){g_entry_parks=1;for(unsigned core=0;core<3;++core)g_core_preempt[core]=1;}
   std::this_thread::sleep_for(std::chrono::microseconds(200));
  }}catch(...){why="quiescence capture failed";}
  state->release();std::memcpy(c,&saved,sizeof(Cpu));return {};
 }
 static std::optional<QuiescenceWitness> legacy(Cpu*c){
  HostThread*me=t_self;const auto host=std::this_thread::get_id();if(!c||!me||t_cpu!=c||c!=&me->cpu||c->thread!=me||legacy_freeze_attempts.empty())return {};
  const auto claim=legacy_freeze_attempts.back();
  const auto owns=[me,claim]{return claim.kind==detail::FreezeKind::Legacy&&g_frozen&&g_frz_owner==me&&g_freeze_success&&g_freeze_ownership.current(claim)&&me->wst.load()==kRequester;};
  {std::lock_guard freeze(g_frz_m);if(!owns())return {};}
  std::unique_lock registry(g_threads_mutex,std::defer_lock);if(!borrowed_registry_held)registry.lock();bool parked=false;const auto set=parked_set(me,parked);if(!parked)return {};
  return QuiescenceWitness([c,me,host,claim,set](const Cpu*cpu){
   if(host!=std::this_thread::get_id()||cpu!=c||t_cpu!=c||t_self!=me||c->thread!=me||legacy_freeze_attempts.empty()||legacy_freeze_attempts.back()!=claim)return false;
   {std::lock_guard freeze(g_frz_m);if(!g_frozen||g_frz_owner!=me||!g_freeze_success||!g_freeze_ownership.current(claim)||me->wst.load()!=kRequester)return false;}
   std::unique_lock registry(g_threads_mutex,std::defer_lock);if(!borrowed_registry_held)registry.lock();std::lock_guard freeze(g_frz_m);bool parked=false;
   return g_frozen&&g_frz_owner==me&&g_freeze_success&&g_freeze_ownership.current(claim)&&parked_set(me,parked)==set&&parked;
  });
 }
};
std::optional<NativeQuiescence>try_native_quiescence(Cpu*c,story_native_event_game_thread::Ticket ticket,int timeout_ms,std::string&why){return NativeQuiescenceIssuer::acquire(c,ticket,timeout_ms,why);}
std::optional<NativeQuiescence>borrow_native_read_quiescence(Cpu*c,story_native_event_game_thread::Ticket t,const QuiescenceWitness&w,std::string&why){return NativeQuiescenceIssuer::borrow(c,t,w,why);}
std::optional<QuiescenceWitness>current_quiescence(Cpu*c){return NativeQuiescenceIssuer::legacy(c);}

}  // namespace threads

namespace {
struct ThreadRec {
    uint32_t guest;
    uint8_t started, exited, wst, wait_kind, woken, pad[3];
    int32_t suspend, prio, irq_off;
    uint32_t core, exit_value, entry, argc, argv, wait_obj;
    Cpu cpu;
};

// Equivalent continuations (thread_chain.h): pairs of return addresses after two calls of the same
// callee in one function whose following code is the same up to dead scratch registers.
// - sead::Thread::run (0275FFCC): every sead worker thread (JpegEncodeMgrThread, ...) waits for its
//   next message in MessageQueue::pop (02760374), called once before the message loop (returns to
//   0275FFEC: lwz r10,0x78(r31); cmplw r3,r10; bne 0275FFFC; b 0276002C) and once at its end (returns to
//   02760020: lwz r0,0x78(r31); cmplw r3,r0; bne 0275FFFC; fall through to 0276002C). Both compare the
//   message with mQuitMessage and branch to the same two places, which write r0 before reading it and
//   never read r10. A thread waits in the first pop until its first message (for JpegEncodeMgrThread:
//   until a picto is taken or the pictograph list decodes one) and in the loop pop ever after, so
//   without this pair a full state saved before the first message could not be loaded after it, or
//   the other way round, although both resume the same way.
bool equivalent_return(uint32_t a, uint32_t b) {
    static const std::array<std::array<uint32_t, 2>, 1> pairs = [] {
        std::array<std::array<uint32_t, 2>, 1> v{};
        // only when the whole function keeps its layout in this build
        const uint32_t lo = GC_OPTIONAL(0x0275FFCC), hi = GC_OPTIONAL(0x0276003C);
        if (lo && hi && hi - lo == 0x70) v[0] = {GC(0x0275FFEC), GC(0x02760020)};
        return v;
    }();
    for (auto& p : pairs)
        if (p[0] && p[1] && ((a == p[0] && b == p[1]) || (a == p[1] && b == p[0]))) return true;
    return false;
}

// guest call chain of a parked thread: stack pointer, return address and the back chain of saved
// return addresses must be identical (or equivalent continuations), so its host call stack is the same
// as the saved one
thread_chain::Diff same_chain(const Cpu& cur, const Cpu& saved) {
    return thread_chain::compare(cur.r[1], cur.lr, saved.r[1], saved.lr, [](uint32_t a) { return ld32(a); },
                                 [](uint32_t a) { return ss::snap_ld32(a); }, equivalent_return);
}

uint32_t owner_guest(const void* o, bool& ok) {
    if (!o) return 0;
    for (auto& [g, t] : g_threads)
        if (t == o) return g;
    ok = false;  // held by a host thread that is not a guest thread
    return 0;
}
HostThread* owner_host(uint32_t g) {
    if (!g) return nullptr;
    auto it = g_threads.find(g);
    return it == g_threads.end() ? nullptr : it->second;
}

template <class T>
std::vector<std::pair<uint32_t, T*>> sorted(ObjTable<T>& t) {
    std::vector<std::pair<uint32_t, T*>> v;
    std::lock_guard<std::mutex> lk(t.m);
    for (auto& [a, p] : t.map)
        if (p) v.push_back({a, p});
    std::sort(v.begin(), v.end(), [](auto& x, auto& y) { return x.first < y.first; });
    return v;
}
}  // namespace

// all threads are parked (or this is a check without side effects)
bool threads_ss_save(ss::Writer& w, std::string& why) {
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    std::vector<ThreadRec> recs;
    for (auto& [g, t] : g_threads) {
        if (t->service) continue;
        ThreadRec r{};
        r.guest = g;
        r.started = t->started;
        r.exited = t->exited;
        r.wst = (uint8_t)t->wst.load();
        r.wait_kind = t->wait_kind;
        r.woken = t->woken;
        r.suspend = t->suspend;
        r.prio = t->prio;
        r.irq_off = t->irq_off;
        r.core = t->core;
        r.exit_value = t->exit_value;
        r.entry = t->entry;
        r.argc = t->argc;
        r.argv = t->argv;
        r.wait_obj = t->wait_obj;
        r.cpu = t->cpu;
        r.cpu.thread = nullptr;
#ifdef WWHD_DECOMP
        // host-side (they describe this thread's host stack, not guest state): saved as 0, as the normal build has them
        r.cpu.native_depth = 0;
        r.cpu.decomp_running = 0;
        // the decomp build's native calls: which waits a state holds, and how many native calls each thread is in
        // (cross-build state tests)
        if (r.started && !r.exited && r.wst == kParked && r.wait_kind >= 1 && r.wait_kind <= 7)
            LOG("[decomp] state: thread \"%s\" parked (wait kind %u, object %08X, lr %08X) inside %u native call(s)",
                threads::thread_name(t).c_str(), r.wait_kind, r.wait_obj, t->cpu.lr, t->cpu.native_depth);
#endif
        if (r.started && !r.exited && r.irq_off) {
            why = "thread " + threads::thread_name(t) + " has interrupts disabled";
            return false;
        }
        recs.push_back(r);
    }
    std::sort(recs.begin(), recs.end(), [](auto& a, auto& b) { return a.guest < b.guest; });
    w.u32((uint32_t)recs.size());
    for (auto& r : recs) w.pod(r);
    w.u32(g_next_id);

    bool ok = true;
    auto mx = sorted<HMutex>(g_mutexes);
    w.u32((uint32_t)mx.size());
    for (auto& [a, m] : mx) {
        std::lock_guard<std::mutex> l(m->m);
        w.u32(a);
        w.u32(owner_guest(m->owner, ok));
        w.u32((uint32_t)m->count);
        if (!ok) { why = "a guest mutex is held by a host thread"; return false; }
    }
    auto ev = sorted<HEvent>(g_events);
    w.u32((uint32_t)ev.size());
    for (auto& [a, e] : ev) {
        std::lock_guard<std::mutex> l(e->m);
        w.u32(a);
        w.u8(e->signaled);
        w.u8(e->auto_reset);
        w.u32((uint32_t)e->waiters.size());
        for (HostThread* t : e->waiters) w.u32(owner_guest(t, ok));
    }
    auto qs = sorted<HQueue>(g_queues);
    w.u32((uint32_t)qs.size());
    for (auto& [a, q] : qs) {
        std::lock_guard<std::mutex> l(q->m);
        w.u32(a);
        w.u32(q->capacity);
        w.u32((uint32_t)q->msgs.size());
        for (auto& m : q->msgs) w.pod(m);
    }
    auto sq = sorted<HSleep>(g_sleepq);
    w.u32((uint32_t)sq.size());
    for (auto& [a, q] : sq) {
        std::lock_guard<std::mutex> l(q->m);
        w.u32(a);
        w.u32((uint32_t)q->waiters.size());
        for (HostThread* t : q->waiters) w.u32(owner_guest(t, ok));
    }
    auto rv = sorted<HRendezvous>(g_rdv);
    w.u32((uint32_t)rv.size());
    for (auto& [a, r] : rv) {
        std::lock_guard<std::mutex> l(r->m);
        w.u32(a);
        w.u32(r->cores.arrived);  // core mask (bit n = core n arrived)
    }
    {
        std::lock_guard<std::mutex> l(g_alarm_mutex);
        w.u32((uint32_t)g_alarm_queue.size());
        for (auto& [when, a] : g_alarm_queue) {
            w.u32(a.core);
            w.u32(a.guest);
            w.u64(timebase::to_guest(a.when));
            w.u64(a.period);
            w.u32(a.callback);
            w.u64(a.serial);
        }
        w.u32((uint32_t)g_alarm_serial.size());
        for (auto& [g, s] : g_alarm_serial) {
            w.u32(g);
            w.u64(s);
        }
        w.u64(g_next_serial);
    }
    w.u64(timebase::guest_now());
    return true;
}

// can the threads of this snapshot be put back into the current process? (all threads parked)
bool threads_ss_validate(ss::Reader r, std::string& why) {
    if (!ss::metadata::threads<ThreadRec>(r)) { why = "corrupt threads section"; return false; }
    return true;
}

bool threads_ss_check(ss::Reader r, std::string& why) {
    if (!threads_ss_validate(r,why)) return false;
    uint32_t n = r.u32();
    std::vector<ThreadRec> recs(n);
    for (auto& t : recs) r.bytes(&t, sizeof t);
    if (!r.ok) { why = "corrupt thread section"; return false; }
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    std::unordered_map<uint32_t, const ThreadRec*> by;
    for (auto& t : recs) by[t.guest] = &t;
    char buf[200];
    for (auto& s : recs) {
        auto it = g_threads.find(s.guest);
        HostThread* t = it == g_threads.end() ? nullptr : it->second;
        if (t && t->service) { snprintf(buf, sizeof buf, "thread %08X is a service thread here", s.guest); why = buf; return false; }
        bool live_s = s.started && !s.exited;
        if (!t) {
            if (!live_s && !s.exited) continue;  // created but not started: recreated on load
            snprintf(buf, sizeof buf, "thread %08X (running in the save) does not exist yet", s.guest);
            why = buf;
            return false;
        }
        bool live_t = t->started && !t->exited;
        if (s.started != t->started || (live_s != live_t)) {
            snprintf(buf, sizeof buf, "thread %s: %s in the save, %s now", threads::thread_name(t).c_str(),
                     !s.started ? "not started" : s.exited ? "exited" : "running", !t->started ? "not started" : t->exited ? "exited" : "running");
            why = buf;
            return false;
        }
        if (!live_s) continue;
        int wst = t->wst.load();
        if (s.wst != wst) {
            snprintf(buf, sizeof buf, "thread %s: %s in the save, %s now", threads::thread_name(t).c_str(),
                     s.wst == kRequester ? "main loop" : "waiting", wst == kRequester ? "main loop" : "waiting");
            why = buf;
            return false;
        }
        if (s.wst == kParked && (s.wait_kind != t->wait_kind || s.wait_obj != t->wait_obj)) {
            snprintf(buf, sizeof buf, "thread %s waits on %u:%08X in the save, %u:%08X now", threads::thread_name(t).c_str(),
                     s.wait_kind, s.wait_obj, t->wait_kind, t->wait_obj);
            why = buf;
            return false;
        }
        if (const auto d = same_chain(t->cpu, s.cpu); !d.same()) {
            why = thread_chain::describe(threads::thread_name(t), d);
            return false;
        }
    }
    for (auto& [g, t] : g_threads) {
        if (t->service || !t->started || t->exited || by.count(g)) continue;
        why = "thread " + threads::thread_name(t) + " was created after the save and is running";
        return false;
    }
    return true;
}

// put the threads and HLE objects back (all threads parked, guest memory already restored)
void threads_ss_load(ss::Reader& r) {
    uint32_t n = r.u32();
    std::vector<ThreadRec> recs(n);
    for (auto& t : recs) r.bytes(&t, sizeof t);
    uint16_t next_id = (uint16_t)r.u32();
    {
        std::lock_guard<std::mutex> lk(g_threads_mutex);
        g_next_id = std::max(g_next_id, next_id);
        for (auto& s : recs) {
            auto it = g_threads.find(s.guest);
            HostThread* t;
            if (it == g_threads.end()) {  // created but not started in the save
                t = new HostThread();
                t->guest = s.guest;
                g_threads[s.guest] = t;
            } else {
                t = it->second;
            }
            if (!t->started) {
                t->entry = s.entry;
                t->argc = s.argc;
                t->argv = s.argv;
            }
            std::lock_guard<std::mutex> l(t->m);
            void* self = t->cpu.thread;
#ifdef WWHD_DECOMP
            // host-side: a parked thread's host stack keeps its native calls and running decompiled function
            const uint8_t native_depth = t->cpu.native_depth;
            const uint16_t decomp_running = t->cpu.decomp_running;
#endif
            t->cpu = s.cpu;
            t->cpu.thread = t;
#ifdef WWHD_DECOMP
            t->cpu.native_depth = native_depth;
            t->cpu.decomp_running = decomp_running;
#endif
            t->cpu.main_thread = t->is_main ? 1 : 0;  // (not the saved byte)
            t->cpu.core = t->holds_core ? t->held_core : s.core;
            t->suspend = s.suspend;
            t->prio = s.prio;
            t->core = s.core;
            t->exit_value = s.exit_value;
            t->woken = s.woken;
            t->initialized.store(true, std::memory_order_release);
            (void)self;
        }
    }
    uint32_t cnt = r.u32();
    std::unordered_map<uint32_t, std::pair<uint32_t, int>> mxs;
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t a = r.u32(), o = r.u32(), c = r.u32();
        mxs[a] = {o, (int)c};
    }
    for (auto& [a, m] : sorted<HMutex>(g_mutexes)) {
        std::lock_guard<std::mutex> l(m->m);
        m->owner = nullptr;
        m->count = 0;
    }
    for (auto& [a, v] : mxs) {
        HMutex* m = g_mutexes.get(a);
        std::lock_guard<std::mutex> l(m->m);
        std::lock_guard<std::mutex> lk(g_threads_mutex);
        m->owner = owner_host(v.first);
        m->count = m->owner ? v.second : 0;
    }
    cnt = r.u32();
    for (auto& [a, e] : sorted<HEvent>(g_events)) {
        std::lock_guard<std::mutex> l(e->m);
        e->signaled = false;
        e->waiters.clear();
    }
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t a = r.u32();
        uint8_t sig = r.u8(), ar = r.u8();
        HEvent* e = g_events.get(a);
        std::lock_guard<std::mutex> l(e->m);
        e->signaled = sig;
        e->auto_reset = ar;
        uint32_t nw = r.u32();
        for (uint32_t k = 0; k < nw && r.ok; k++) {
            uint32_t g = r.u32();
            std::lock_guard<std::mutex> lk(g_threads_mutex);
            if (HostThread* t = owner_host(g)) e->waiters.push_back(t);
        }
    }
    cnt = r.u32();
    for (auto& [a, q] : sorted<HQueue>(g_queues)) {
        std::lock_guard<std::mutex> l(q->m);
        q->msgs.clear();
    }
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t a = r.u32(), cap = r.u32(), nm = r.u32();
        HQueue* q = g_queues.get(a);
        std::lock_guard<std::mutex> l(q->m);
        q->capacity = cap;
        for (uint32_t k = 0; k < nm && r.ok; k++) q->msgs.push_back(r.pod<std::array<uint32_t, 4>>());
    }
    cnt = r.u32();
    for (auto& [a, q] : sorted<HSleep>(g_sleepq)) {
        std::lock_guard<std::mutex> l(q->m);
        q->waiters.clear();
    }
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t a = r.u32(), nw = r.u32();
        HSleep* q = g_sleepq.get(a);
        std::lock_guard<std::mutex> l(q->m);
        for (uint32_t k = 0; k < nw && r.ok; k++) {
            uint32_t g = r.u32();
            std::lock_guard<std::mutex> lk(g_threads_mutex);
            if (HostThread* t = owner_host(g)) q->waiters.push_back(t);
        }
    }
    cnt = r.u32();
    for (auto& [a, x] : sorted<HRendezvous>(g_rdv)) {
        std::lock_guard<std::mutex> l(x->m);
        x->cores.reset();
    }
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t a = r.u32(), arrived = r.u32();
        HRendezvous* x = g_rdv.get(a);
        std::lock_guard<std::mutex> l(x->m);
        x->cores.arrived = arrived & threads::RendezvousCores::kCoreMask;
    }
    // alarms; the guest clock continues from the saved time
    uint64_t saved_now;
    {
        std::lock_guard<std::mutex> l(g_alarm_mutex);
        std::vector<Alarm> alarms(r.u32());
        for (auto& a : alarms) {
            a.core = r.u32();
            a.guest = r.u32();
            a.when = r.u64();  // guest time (converted below)
            a.period = r.u64();
            a.callback = r.u32();
            a.serial = r.u64();
        }
        g_alarm_serial.clear();
        uint32_t ns = r.u32();
        for (uint32_t i = 0; i < ns && r.ok; i++) {
            uint32_t g = r.u32();
            g_alarm_serial[g] = r.u64();
        }
        g_next_serial = std::max(g_next_serial, r.u64());
        saved_now = r.u64();
        timebase::set_guest_now(saved_now);
        g_alarm_queue.clear();
        for (auto& a : alarms) {
            a.when = timebase::to_host(a.when);
            g_alarm_queue.emplace(a.when, a);
        }
        if (!g_alarm_queue.empty() && !g_alarm_thread_started) {
            g_alarm_thread_started = true;
            std::thread(alarm_thread).detach();
        }
    }
    g_alarm_cv.notify_all();
    g_tick.notify();
    // parked threads re-check their conditions against the restored objects
    auto wake = [](auto& table) {
        std::lock_guard<std::mutex> lk(table.m);
        for (auto& [a, o] : table.map)
            if (o) {
                { std::lock_guard<std::mutex> l(o->m); }
                o->cv.notify_all();
            }
    };
    wake(g_mutexes);
    wake(g_events);
    wake(g_queues);
    wake(g_sleepq);
    wake(g_rdv);
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    for (auto& [g, t] : g_threads) {
        { std::lock_guard<std::mutex> l(t->m); }
        t->cv.notify_all();
    }
}

namespace threads {
void dump_state() {
    static const char* kinds[] = {"running", "mutex", "event", "message send", "message receive", "sleep queue",
                                  "join", "rendezvous", "sleep", "service", "entry"};
    std::unique_lock<std::mutex> lk(g_threads_mutex, std::defer_lock);
    for (int i = 0; i < 50 && !lk.try_lock(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    LOG("[watchdog] guest threads%s:", lk.owns_lock() ? "" : " (thread list locked: read anyway)");
    auto guest_ok = [](uint32_t a) { return a >= 0x01000000u && a < 0xF0000000u && !(a & 3); };
    for (auto& [g, t] : g_threads) {
        if (!t->started || t->exited) continue;
        const Cpu& c = t->cpu;
        char buf[512];
        const int w = t->wst.load();
        int n = snprintf(buf, sizeof buf, "[watchdog]   \"%s\"%s core %u prio %d %s, %s", thread_name(t).c_str(),
                         t->is_main ? " (main)" : "", t->core, t->prio,
                         t->holds_core ? "holds its core" : "no core",
                         w == kParked ? (t->wait_kind < 11 ? kinds[t->wait_kind] : "parked") : w == kRunning ? "running" : "requesting");
        if (w == kParked && t->wait_obj) n += snprintf(buf + n, sizeof buf - n, " %08X", t->wait_obj);
        n += snprintf(buf + n, sizeof buf - n, "; lr %08X r1 %08X r3 %08X; stack", c.lr, c.r[1], c.r[3]);
        uint32_t sp = c.r[1];
        for (int f = 0; f < 10 && guest_ok(sp) && n < (int)sizeof buf - 12; f++) {
            uint32_t prev = ld32(sp);
            if (!guest_ok(prev) || prev <= sp) break;
            n += snprintf(buf + n, sizeof buf - n, " %08X", ld32(prev + 4));
            sp = prev;
        }
        LOG("%s", buf);
    }
    for (int core = 0; core < 3; core++) {
        CoreSched& k = g_sched[core];
        std::unique_lock<std::mutex> kl(k.m, std::defer_lock);
        const bool locked = kl.try_lock();
        std::string ready;
        for (HostThread* t : k.ready) ready += " \"" + thread_name(t) + "\"";
        LOG("[watchdog]   core %d: owner %s, waiting:%s%s", core, k.owner ? ("\"" + thread_name(k.owner) + "\"").c_str() : "none",
            ready.empty() ? " none" : ready.c_str(), locked ? "" : " (core locked: read anyway)");
    }
}
}  // namespace threads

static void thread_dump_loop(int secs) {
    host::set_thread_name("thread dump");
    static const char* kinds[] = {"-", "mutex", "event", "msg-send", "msg-recv", "sleepq", "join", "rdv", "sleep", "service", "entry"};
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(secs));
        std::lock_guard<std::mutex> lk(g_threads_mutex);
        std::string out;
        for (auto& [g, t] : g_threads) {
            if (!t->started || t->exited) continue;
            char buf[200];
            int w = t->wst.load();
            snprintf(buf, sizeof buf, "\n   %-32s %s %s %08X lr %08X sp %08X core %u%s", threads::thread_name(t).c_str(),
                     w == kRunning ? "RUN " : w == kParked ? "park" : "REQ ", t->wait_kind < 11 ? kinds[t->wait_kind] : "?", t->wait_obj,
                     t->cpu.lr, t->cpu.r[1], t->core, t->holds_core ? " (holds core)" : "");
            out += buf;
        }
        LOG("[threads]%s", out.c_str());
    }
}

// loading: threads saved at a function entry park when they get there again
void threads_ss_targets(ss::Reader r) {
    uint32_t n = r.u32();
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    for (auto& [g, t] : g_threads) t->has_target = false;
    for (uint32_t i = 0; i < n && r.ok; i++) {
        ThreadRec s = r.pod<ThreadRec>();
        if (s.wst != kParked || s.wait_kind != W_ENTRY) continue;
        auto it = g_threads.find(s.guest);
        if (it == g_threads.end()) continue;
        HostThread* t = it->second;
        t->tgt_fn = s.wait_obj;
        t->tgt_r1 = s.cpu.r[1];
        t->tgt_lr = s.cpu.lr;
        t->has_target = true;
    }
}

// ---------------------------------------------------------------- test aid: loads complete between frames
// WWHD_TEST_SYNC_LOADS=1 (scripted comparison runs): the game's loader threads serve the main thread's requests
// before the game goes on. A message the main thread sends to a loader's queue (a load request) makes it wait until
// the loaders are idle again: parked receiving on an empty message queue (or on an event / sleep queue), never
// running, ready, sleeping (a loader's retry wait) or waiting for a mutex; the same check runs before each full logic
// step. The game's own poll of a request (often later in the same frame) then always finds it done, so stage loads,
// actor creation and the random numbers drawn on the way take the same frames in every run. Without it the loaders are host threads racing the game: after a
// portable state load (true 60 pairs, 2026-11-15) about one run in three created the stage's actors with another
// random sequence (seagulls, the grass-cutting NPC's idle timing 18 frames apart). The main thread parks meanwhile
// (its core released); WWHD_TEST_SYNC_LOADS_NAMES=a|b|... replaces the thread list; a wait longer than 2 s gives up
// and logs the busy threads (that step then keeps the race).
namespace threads {
static bool sync_loads_on() {
    static const bool on = [] { const char* e = getenv("WWHD_TEST_SYNC_LOADS"); return e && e[0] && e[0] != '0'; }();
    return on;
}
static const std::vector<std::string>& sync_loads_names() {
    static const std::vector<std::string> v = [] {
        std::vector<std::string> r;
        const char* e = getenv("WWHD_TEST_SYNC_LOADS_NAMES");
        std::string s = e && *e ? e : "DVDThread A|ResMgrThread|ResMgrPackLoadThread|LayoutResMgr|WorkerMgr/Worker1()|WorkerMgr/Worker2()";
        for (size_t p = 0; p <= s.size();) {
            size_t q = s.find('|', p);
            if (q == std::string::npos) q = s.size();
            if (q > p) r.push_back(s.substr(p, q - p));
            p = q + 1;
        }
        return r;
    }();
    return v;
}
// the message queues the loader threads were seen receiving on (guarded by g_threads_mutex)
static std::set<uint32_t>& sync_loads_queues() {
    static std::set<uint32_t> q;
    return q;
}
// true when every listed loader thread is idle; otherwise `busy` names the others and their state
static bool loaders_idle(std::string& busy) {
    busy.clear();
    int matched = 0;
    struct Report { int last = -1; } static report;
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    for (auto& [g, t] : g_threads) {
        if (!t->started || t->exited || t->service) continue;
        std::string name = thread_name(t);  // ("name@OSThread")
        name = name.substr(0, name.rfind('@'));
        const auto& names = sync_loads_names();
        if (std::find(names.begin(), names.end(), name) == names.end()) continue;
        ++matched;
        bool idle = false;
        const int w = t->wst.load();
        if (w == kParked) {
            if (t->wait_kind == W_MSG_RECV) {
                sync_loads_queues().insert(t->wait_obj);  // (a queue a loader waits on: requests to it are waited for)
                HQueue* q = g_queues.get(t->wait_obj);
                std::lock_guard<std::mutex> ql(q->m);
                idle = q->msgs.empty();
            } else {
                idle = t->wait_kind == W_EVENT || t->wait_kind == W_SLEEPQ;
            }
        }
        if (!idle) {
            char buf[96];
            snprintf(buf, sizeof buf, " \"%s\" %s/%u", name.c_str(), w == kRunning ? "run" : w == kParked ? "park" : "req",
                     (unsigned)t->wait_kind);
            busy += buf;
        }
    }
    if (matched != report.last) {  // (the loader threads found, logged when the count changes)
        report.last = matched;
        LOG("[loads] %d loader thread(s) of %zu names found", matched, sync_loads_names().size());
    }
    return busy.empty();
}
// the game thread (the one running the logic steps) just sent a message to a loader's queue (a load request): it waits until the loaders are idle
// again, so the request is served before the game goes on and the game's own poll of it (often in the same frame)
// always finds it done; bounded (200 ms, then logged), skipped while the loaders are idle
static bool is_sync_loads_thread(HostThread* t) {  // a listed loader / worker thread (g_threads_mutex held or not needed)
    std::string name = thread_name(t);
    name = name.substr(0, name.rfind('@'));
    const auto& names = sync_loads_names();
    return std::find(names.begin(), names.end(), name) != names.end();
}
void sync_loads_after_send(uint32_t queue) {
    // any thread other than the loaders themselves (the game thread, a preparing thread): a loader handing work to
    // another loader or a worker must not wait for itself
    if (!sync_loads_on() || !t_self || t_self->service) return;
    {
        std::lock_guard<std::mutex> lk(g_threads_mutex);
        if (!sync_loads_queues().count(queue)) return;
    }
    if (is_sync_loads_thread(t_self)) return;
    static std::atomic<int> logged{0};
    if (logged.fetch_add(1) < 10) LOG("[test] WWHD_TEST_SYNC_LOADS: request from \"%s\" to queue %08X", thread_name(t_self).c_str(), queue);
    static uint64_t waits = 0, timeouts = 0;
    std::string busy;
    // (the receiver may not have woken yet: give it a moment to take the message before calling the loaders idle)
    if (loaders_idle(busy)) {
        park_sleep_until(std::chrono::steady_clock::now() + std::chrono::microseconds(50));
        if (loaders_idle(busy)) return;
    }
    const auto t0 = std::chrono::steady_clock::now();
    while (!loaders_idle(busy)) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(200)) {
            if (++timeouts <= 10) LOG("[test] WWHD_TEST_SYNC_LOADS: a request still busy after 200 ms:%s", busy.c_str());
            break;
        }
        park_sleep_until(std::chrono::steady_clock::now() + std::chrono::microseconds(100));
    }
    if (++waits <= 3 || waits % 100 == 0) LOG("[test] WWHD_TEST_SYNC_LOADS: %llu request(s) waited for", (unsigned long long)waits);
}
// debug WWHD_TEST_SYNC_LOADS_TRACE=from:to: at each full logic step in [from, to], before and
// after the loaders' wait, one line with every guest thread not parked on a message queue / event / sleep queue (state,
// wait kind, wait object, lr), the parked ones counted
static void sync_loads_trace(uint64_t step, const char* when) {
    static const std::pair<uint64_t, uint64_t> range = [] {
        const char* e = getenv("WWHD_TEST_SYNC_LOADS_TRACE");
        uint64_t a = 0, b = 0;
        if (e && *e) { a = strtoull(e, nullptr, 10); const char* c = strchr(e, ':'); b = c ? strtoull(c + 1, nullptr, 10) : a; }
        return std::make_pair(a, b);
    }();
    if (!range.first || step < range.first || step > range.second) return;
    static const char* kinds[] = {"-", "mutex", "event", "msg-send", "msg-recv", "sleepq", "join", "rdv", "sleep", "service", "entry"};
    std::string out;
    int parked = 0;
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    for (auto& [g, t] : g_threads) {
        if (!t->started || t->exited || t->is_main) continue;
        const int w = t->wst.load();
        const int k = t->wait_kind;
        if (w == kParked && (k == W_MSG_RECV || k == W_EVENT || k == W_SLEEPQ || k == W_SERVICE)) { ++parked; continue; }
        char buf[160];
        snprintf(buf, sizeof buf, " [%s %s %s %08X lr %08X]", thread_name(t).c_str(), w == kRunning ? "run" : w == kParked ? "park" : "req",
                 k < 11 ? kinds[k] : "?", t->wait_obj, t->cpu.lr);
        out += buf;
    }
    LOG("[synctrace] step %llu %s: %d parked idle;%s", (unsigned long long)step, when, parked, out.empty() ? " all idle" : out.c_str());
}
// the game's audio threads: idle when parked on an empty message queue, an event, a sleep queue or a sleep
static bool audio_threads_idle() {
    static const char* const kNames[] = {"JASThread", "nw::snd::SoundThread", "nw::snd::TaskThread", "AudioDrcVsCtrlSubCoreThread", "DVDThread A"};
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    for (auto& [g, t] : g_threads) {
        if (!t->started || t->exited || t->service) continue;
        std::string name = thread_name(t);
        name = name.substr(0, name.rfind('@'));
        if (std::find(std::begin(kNames), std::end(kNames), name) == std::end(kNames)) continue;
        if (t->wst.load() != kParked) return false;
        if (t->wait_kind == W_MSG_RECV) {
            HQueue* q = g_queues.get(t->wait_obj);
            std::lock_guard<std::mutex> ql(q->m);
            if (!q->msgs.empty()) return false;
        } else if (t->wait_kind != W_EVENT && t->wait_kind != W_SLEEPQ && t->wait_kind != W_SLEEP) {
            return false;
        }
    }
    return true;
}
// The two threads that render the game's audio buffers, both "JASThread": JAudio's audio thread (priority 2) and its
// virtual DSP renderer (priority 11). The third one (priority 3) and the DVD thread may be busy during loads.
static bool audio_mix_idle() {
    std::lock_guard<std::mutex> lk(g_threads_mutex);
    for (auto& [g, t] : g_threads) {
        if (!t->started || t->exited || t->service || (t->prio != 2 && t->prio != 11)) continue;
        std::string name = thread_name(t);
        if (name.compare(0, 9, "JASThread") != 0) continue;
        if (t->wst.load() != kParked) return false;
        if (t->wait_kind == W_MSG_RECV) {
            HQueue* q = g_queues.get(t->wait_obj);
            std::lock_guard<std::mutex> ql(q->m);
            if (!q->msgs.empty()) return false;
        } else if (t->wait_kind != W_EVENT && t->wait_kind != W_SLEEPQ && t->wait_kind != W_SLEEP) {
            return false;
        }
    }
    return true;
}
bool audio_idle_wait(int max_us) {
    const auto t0 = std::chrono::steady_clock::now();
    // (one short park first: a callback's message is taken by its thread only once that thread has run)
    // (host sleeps: the caller is a service thread outside guest code, it holds no core)
    std::this_thread::sleep_for(std::chrono::microseconds(20));
    while (!audio_threads_idle()) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::microseconds(max_us)) return false;
        std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
    return true;
}
bool audio_mix_wait(int max_us) {
    const auto t0 = std::chrono::steady_clock::now();
    while (!audio_mix_idle()) {
        if (std::chrono::steady_clock::now() - t0 >= std::chrono::microseconds(max_us)) return false;
        std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
    return true;
}
void loads_wait(int max_ms) {
    std::string busy;
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(max_ms);
    while (!loaders_idle(busy) && std::chrono::steady_clock::now() < end)
        park_sleep_until(std::chrono::steady_clock::now() + std::chrono::microseconds(200));
}
static void sync_loads_wait_inner(uint64_t step);
void sync_loads_wait(uint64_t step) {
    sync_loads_trace(step, "before");
    sync_loads_wait_inner(step);
    sync_loads_trace(step, "after");
}
static void sync_loads_wait_inner(uint64_t step) {
    if (!sync_loads_on()) return;
    static uint64_t waited_steps = 0, timeouts = 0;
    std::string busy;
    if (loaders_idle(busy)) return;
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t polls = 0;
    while (!loaders_idle(busy)) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(2)) {
            ++timeouts;
            LOG("[test] WWHD_TEST_SYNC_LOADS: step %llu: loaders still busy after 2 s:%s (timeout %llu)", (unsigned long long)step,
                busy.c_str(), (unsigned long long)timeouts);
            break;
        }
        park_sleep_until(std::chrono::steady_clock::now() + std::chrono::microseconds(200));
        ++polls;
    }
    ++waited_steps;
    if (waited_steps <= 3 || waited_steps % 50 == 0)
        LOG("[test] WWHD_TEST_SYNC_LOADS: step %llu waited for the loaders (%llu polls); %llu steps waited so far",
            (unsigned long long)step, (unsigned long long)polls, (unsigned long long)waited_steps);
}
}  // namespace threads
