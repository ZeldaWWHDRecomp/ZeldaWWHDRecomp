// SPDX-License-Identifier: MPL-2.0
// Online co-op's direct UDP transport (mods/coop_net.cpp) without the game, several processes on 127.0.0.1:
//   - a guest of another game data is refused with a reason;
//   - the join code: a wrong or missing one is refused, the host's is let in (typed in lower case too), and after five
//     wrong ones an address is not heard;
//   - a game that stands still (a long load: no poll for 8 s), host or guest, keeps its players; a guest joining a
//     host that is loading gets in once it has;
//   - host migration: a host and two guests; the host goes; one guest hosts, the other joins it;
//   - malformed packets: random and cut datagrams at the host do not crash it or make a player of them.
#include "mods/coop_net.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

namespace mods {
void trace(const char* fmt, ...) {
    if (!getenv("COOP_NET_TEST_VERBOSE")) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[%d] ", getpid());
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
}  // namespace mods
namespace ss { uint64_t game_data_id() { return 0x51F3510EA6EE8C1Full; } }

namespace net = mods::coop::net;

namespace {

struct Counter : net::Handler {
    int joins = 0, leaves = 0, messages = 0;
    std::string why;
    int last_from = -100;
    void message(int from, net::Msg, const uint8_t*, size_t) override { messages++, last_from = from; }
    void state(int, uint8_t, uint32_t, const uint8_t*, size_t) override {}
    void joined(int) override { joins++; }
    void left(int, const char* w) override { leaves++, why = w ? w : ""; }
};

// run the transport for `ms`, stopping early when `done` says so
template <class F> void run(Counter& c, uint32_t ms, F done, useconds_t step = 10000) {
    const uint32_t end = net::now_ms() + ms;
    while ((int32_t)(net::now_ms() - end) < 0 && !done()) {
        net::poll(c);
        usleep(step);
    }
}
int connected() {
    int n = 0;
    for (int i = 0; i < net::kMaxPlayers; i++) n += net::connected(i);
    return n;
}

int fails = 0;
void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    fflush(stdout);
    if (!ok) fails++;
}

// a child process running `f`, its exit code its result
template <class F> pid_t child(F f) {
    const pid_t p = fork();
    if (p == 0) _exit(f());
    return p;
}
int wait_ok(pid_t p) {
    int st = 0;
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 99;
}

void refused_game(int port) {
    const pid_t host = child([&] {
        Counter c;
        std::string why;
        if (!net::start(net::Role::kHost, "", port, "Host", 0, why)) return 1;
        run(c, 3000, [] { return false; });
        net::stop(nullptr);
        return c.joins ? 2 : 0;  // (nobody may have joined)
    });
    usleep(200000);
    const pid_t guest = child([&] {
        setenv("WWHD_COOP_GAME", "1234", 1);
        Counter c;
        std::string why;
        if (!net::start(net::Role::kGuest, "127.0.0.1", port, "Guest", 1, why)) return 1;
        run(c, 2500, [&] { return net::role() == net::Role::kOff; });
        return c.why.find("Different game") != std::string::npos ? 0 : 3;
    });
    check(wait_ok(guest) == 0, "a guest of another game is refused with the reason");
    check(wait_ok(host) == 0, "the host made no player of it");
}

void join_code(int port) {
    const pid_t host = child([&] {
        net::set_access("ABC234", false);
        Counter c;
        std::string why;
        if (!net::start(net::Role::kHost, "", port, "Host", 0, why)) return 1;
        // (it polls slowly, as on a busy machine: each guest's hello arrives several times and is one guess)
        run(c, 14000, [] { return false; }, 150000);
        net::stop(nullptr);
        return c.joins == 1 ? 0 : 2;  // (the right code's guest alone)
    });
    usleep(200000);
    // a guest with `code`: 0 let in, 1 refused for the code, 2 no answer
    auto guest = [&](const char* code) {
        return wait_ok(child([=] {
            net::set_access(code, false);
            Counter c;
            std::string why;
            if (!net::start(net::Role::kGuest, "127.0.0.1", port, "Guest", 1, why)) return 9;
            run(c, 3000, [] { return net::role() == net::Role::kOff || connected() == 2; });
            if (connected() == 2) return net::stop(nullptr), 0;
            return c.why.find("Wrong join code") != std::string::npos ? 1 : 2;
        }));
    };
    check(guest("") == 1, "join code: a guest without one is refused");
    check(guest("abc-234") == 0, "join code: the host's, typed in lower case with a dash, is let in");
    bool all = true;
    for (int k = 0; k < 4; k++) all &= guest("ZZZZZZ") == 1;
    check(all, "join code: wrong codes are refused");
    check(guest("ABC234") == 2, "join code: after five wrong ones the address is not heard");
    check(wait_ok(host) == 0, "join code: the host let in one guest only");
}

// host and guest connected; then `who` stops polling for 8 s (the timeout is 5 s), and both play on
void long_load(int port, bool host_stalls) {
    auto side = [&](bool is_host) {
        return child([=] {
            if (!is_host) usleep(200000);
            Counter c;
            std::string why;
            if (!net::start(is_host ? net::Role::kHost : net::Role::kGuest, "127.0.0.1", port, is_host ? "Host" : "Guest", !is_host, why))
                return 1;
            run(c, 4000, [] { return connected() == 2; });
            if (connected() != 2) return 2;
            run(c, 700, [] { return false; });
            if (is_host == host_stalls) usleep(8000000);
            run(c, is_host == host_stalls ? 2000 : 10000, [] { return false; });
            const bool ok = connected() == 2 && !c.leaves && net::role() == (is_host ? net::Role::kHost : net::Role::kGuest);
            // both look at about the same time: each stays on (and says no goodbye) until the other has looked
            run(c, 3000, [] { return false; });
            return ok ? 0 : 3;
        });
    };
    const pid_t h = side(true), g = side(false);
    const int rg = wait_ok(g), rh = wait_ok(h);
    printf("  (host %d, guest %d)\n", rh, rg);
    check(rh == 0 && rg == 0, host_stalls ? "long load: the host stands still for 8 s and keeps its guest"
                                          : "long load: the guest stands still for 8 s and stays in");
}

void join_loading_host(int port) {
    const pid_t host = child([&] {
        Counter c;
        std::string why;
        if (!net::start(net::Role::kHost, "", port, "Host", 0, why)) return 1;
        usleep(8000000);
        run(c, 3000, [] { return false; });
        return c.joins == 1 ? 0 : 2;
    });
    usleep(200000);
    const pid_t guest = child([&] {
        Counter c;
        std::string why;
        if (!net::start(net::Role::kGuest, "127.0.0.1", port, "Guest", 1, why)) return 1;
        run(c, 10000, [] { return connected() == 2; });
        return connected() == 2 ? 0 : 3;
    });
    check(wait_ok(guest) == 0 && wait_ok(host) == 0, "long load: a guest joining a host that loads for 8 s gets in");
}

void migration(int port) {
    const pid_t host = child([&] {
        net::set_access("MNP456", false);
        Counter c;
        std::string why;
        if (!net::start(net::Role::kHost, "", port, "Host", 0, why)) return 1;
        run(c, 2500, [] { return false; });
        return connected() == 3 ? 0 : 2;  // (both guests in; then gone without a word: _exit)
    });
    usleep(200000);
    auto guest = [&](const char* name, int delay_ms) {
        return child([=] {
            usleep(delay_ms * 1000);
            net::set_access("MNP456", false);  // (the new host asks it of the other)
            Counter c;
            std::string why;
            if (!net::start(net::Role::kGuest, "127.0.0.1", port, name, 1, why)) return 1;
            run(c, 2300 - delay_ms, [] { return false; });
            if (connected() != 3) return 2;
            const int was = net::my_id();
            // the host is gone: within the timeout plus the new host's start, two players again
            run(c, 12000, [] { return connected() == 2 && strncmp(net::status(), "Joining", 7) != 0; });
            if (connected() != 2) return 3;
            if (was == 1 && net::role() != net::Role::kHost) return 4;   // the lowest guest hosts
            if (was == 2 && (net::role() != net::Role::kGuest || net::my_id() == 0)) return 5;  // the other joined it
            run(c, 3000, [] { return false; });  // (both still there a while later)
            return connected() == 2 ? 0 : 6;
        });
    };
    const pid_t g1 = guest("One", 0), g2 = guest("Two", 400);
    check(wait_ok(host) == 0, "migration: the host had both guests");
    const int r1 = wait_ok(g1), r2 = wait_ok(g2);
    printf("  (guest one %d, guest two %d)\n", r1, r2);
    check(r1 == 0 && r2 == 0, "migration: after the host left, the first guest hosts and the second joined it");
}

void malformed(int port) {
    const pid_t host = child([&] {
        Counter c;
        std::string why;
        if (!net::start(net::Role::kHost, "", port, "Host", 0, why)) return 1;
        run(c, 2500, [] { return false; });
        return connected() == 1 ? 0 : 2;  // (only itself)
    });
    usleep(200000);
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET, to.sin_port = htons(port), to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::mt19937 rng(7);
    for (int k = 0; k < 4000; k++) {
        uint8_t b[1400];
        const size_t n = rng() % sizeof b;
        for (size_t i = 0; i < n; i++) b[i] = (uint8_t)rng();
        if (k % 2 && n >= 8) memcpy(b, "WWCO", 4), b[4] = net::kProto, b[5] = 0, b[6] = 0;  // (a valid head, then noise)
        sendto(s, b, n, 0, (const sockaddr*)&to, sizeof to);
        if (k % 200 == 0) usleep(5000);
    }
    close(s);
    check(wait_ok(host) == 0, "4000 malformed datagrams: the host runs on and makes no player of them");
}

// a guest or host made by hand: a packet's head (coop_net.cpp's Head) and one reliable message
std::string packet(uint32_t ack, uint32_t id, uint8_t type, uint8_t origin, const std::string& body) {
    std::string p;
    auto put = [&](const void* v, size_t n) { p.append((const char*)v, n); };
    const uint32_t magic = 0x4F435757, zero = 0;
    const uint16_t proto = net::kProto, held = 0, len = (uint16_t)body.size();
    const uint8_t control = 0;
    put(&magic, 4), put(&proto, 2), put(&control, 1), put(&origin, 1), put(&ack, 4), put(&zero, 4), put(&zero, 4), put(&held, 2), put(&zero, 4);
    put(&id, 4), put(&type, 1), put(&origin, 1), put(&len, 2);
    return p + body;
}

// a guest's reliable message that names another sender (the host's number): the host takes it as that guest's
void sender_number(int port) {
    const pid_t host = child([&] {
        Counter c;
        std::string why;
        if (!net::start(net::Role::kHost, "", port, "Host", 0, why)) return 1;
        run(c, 2500, [&] { return c.messages > 0; });
        return c.messages == 1 && c.last_from == 1 ? 0 : 2;
    });
    usleep(200000);
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET, to.sin_port = htons(port), to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string hello(10, '\0');
    const uint16_t proto = net::kProto;
    const uint64_t game = net::game_hash();
    memcpy(&hello[0], &proto, 2), memcpy(&hello[2], &game, 8);
    hello += '\0', hello += (char)1, hello += "g", hello += '\0', hello += '\0';  // (tunic, name, no join code, no mods)
    for (const std::string& p : {packet(0, 1, net::kHello, 0, hello), packet(0, 2, net::kEmote, 0, std::string(1, '\1'))}) {
        sendto(s, p.data(), p.size(), 0, (const sockaddr*)&to, sizeof to);
        usleep(200000);
    }
    check(wait_ok(host) == 0, "a guest's message naming the host as its sender is taken as the guest's own");
    close(s);
}

// a host whose welcome names a player number there is none of: the guest leaves
void bad_welcome(int port, uint8_t number) {
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in me{};
    me.sin_family = AF_INET, me.sin_port = htons(port), me.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    check(bind(s, (const sockaddr*)&me, sizeof me) == 0, "bad welcome: the made-up host's port");
    const pid_t guest = child([&] {
        Counter c;
        std::string why;
        if (!net::start(net::Role::kGuest, "127.0.0.1", port, "Guest", 1, why)) return 1;
        run(c, 3000, [] { return net::role() == net::Role::kOff; });
        return net::role() == net::Role::kOff && c.why.find("player number") != std::string::npos && !c.joins ? 0 : 2;
    });
    uint8_t b[1500];
    sockaddr_in from{};
    socklen_t fl = sizeof from;
    if (recvfrom(s, b, sizeof b, 0, (sockaddr*)&from, &fl) > 0) {
        const std::string p = packet(1, 1, net::kWelcome, 0, std::string{(char)number, 0});
        sendto(s, p.data(), p.size(), 0, (const sockaddr*)&from, fl);
    }
    check(wait_ok(guest) == 0, "a welcome with no such player number: the guest leaves");
    close(s);
}

}  // namespace

int main() {
    const int base = 40000 + getpid() % 20000;
    refused_game(base);
    migration(base + 1);
    malformed(base + 2);
    join_code(base + 3);
    long_load(base + 4, true);
    long_load(base + 5, false);
    join_loading_host(base + 6);
    sender_number(base + 7);
    bad_welcome(base + 8, 200);
    bad_welcome(base + 9, net::kMaxDirect);
    bad_welcome(base + 10, 0);
    printf("%s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
