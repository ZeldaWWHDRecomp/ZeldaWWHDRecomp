#include "link.h"

#include "text.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <deque>
#include <optional>
#include <climits>
#include <random>

namespace gamepad {
using namespace remote_pad;

bool parse_address(const std::string& text, Address& out) {
    std::string host = text;
    while (!host.empty() && isspace(uint8_t(host.front()))) host.erase(host.begin());
    while (!host.empty() && isspace(uint8_t(host.back()))) host.pop_back();
    uint16_t port = kDefaultPort;
    const size_t colon = host.rfind(':');
    if (colon != std::string::npos && (host.find(':') == colon || host.front() == '[')) {
        const std::string p = host.substr(colon + 1);
        const bool digits = !p.empty() && p.size() <= 5 && std::all_of(p.begin(), p.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (digits) {
            const int v = std::stoi(p);
            if (v < 1 || v > 65535) return false;
            port = uint16_t(v);
            host.resize(colon);
        } else if (host.find(':') == colon) {
            return false;  // "pc:abc"
        }
    }
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']') host = host.substr(1, host.size() - 2);
    if (host.empty()) return false;
    out = {host, port};
    return true;
}

const char* Link::state_name(State s) {
    switch (s) {
    case State::kConnecting: return "connecting";
    case State::kConnected: return "connected";
    case State::kLost: return "lost";
    case State::kEnterCode: return "enter code";
    case State::kWrongCode: return "wrong code";
    case State::kNoCode: return "no code";
    case State::kChecking: return "checking";
    case State::kUnanswered: return "unanswered";
    case State::kFailed: return "failed";
    }
    return "?";
}

std::string pairing_text(Link::State s, const std::string& host, int attempts) {
    switch (s) {
    case Link::State::kWrongCode:
        return "Wrong code: " + std::to_string(attempts) + (attempts == 1 ? " try" : " tries") + " left. Type the code " +
               host + " shows.";
    case Link::State::kNoCode:
        return "That code expired or was used up (or another device is pairing). Ask for a new code; it can take up "
               "to 30 seconds.";
    case Link::State::kChecking: return "Checking the code";
    case Link::State::kUnanswered: return "No answer to the code yet. Type it again.";
    default: return "Type the 6-digit code " + host + " shows.";
    }
}

namespace {

enum class Problem { kNotFound, kNoNetwork, kNoAnswer, kBlocked, kNewerGame, kOlderGame, kOther };

std::string failed(Problem p, const std::string& host, uint16_t port, const std::string& detail) {
    const std::string ps = std::to_string(port);
    switch (p) {
    case Problem::kNotFound:
        return "Cannot find " + host + ". Check the address; the computer's IP address (as 192.168.1.20) works too.";
    case Problem::kNoNetwork: return "This device is not on a network. Join the computer's network.";
    case Problem::kNoAnswer:
        return host + " is not answering. Is the computer awake and on the same network as this device? Is the game "
                      "running, with the Phone GamePad on (Settings > Controls)?";
    case Problem::kBlocked:
        return host + " is there, but the game does not answer on UDP port " + ps + ". Is the game running, with the "
               "Phone GamePad on (Settings > Controls)? Does the computer's firewall allow UDP port " + ps + "?";
    case Problem::kNewerGame: return "The game uses a newer GamePad protocol (version " + detail + "). Update this app.";
    case Problem::kOlderGame: return "The game uses an older GamePad protocol (version " + detail + "). Update the game.";
    case Problem::kOther: return host + ": " + detail;
    }
    return host;
}

int64_t now_ns() { return int64_t(clock_ns()); }

uint32_t random_nonce() {
    std::random_device rd;  // the system's entropy source (getrandom / arc4random)
    uint32_t n = 0;
    while (n == 0) n = rd();
    return n;
}

}  // namespace

struct Link::Conn {
    Options o;
    Callbacks cb;
    Source* source = nullptr;
    Display* display = nullptr;
    Sound* sound = nullptr;
    FrameAssembler assembler;
    std::atomic<bool> live{true};
    std::atomic<bool> changed{false};
    std::atomic<uint16_t> local_port{0};
    int sock = -1, wake_r = -1, wake_w = -1;
    std::mutex tasks_mu;
    std::deque<std::function<void(Conn&)>> tasks;

    uint32_t nonce = random_nonce();
    uint32_t session = 0, seq = 0;
    bool pairing_wait = false, checking = false, paired = false, answered = false, refused = false;
    int64_t last_pair = 0, last_welcome = 0, last_hello = 0, last_ping = 0, last_info = 0, last_input = 0;
    std::optional<ControllerInfo> sent_info;
    std::atomic<int64_t> offset{0};
    std::atomic<bool> offset_known{false};
    int64_t best_rtt = INT64_MAX;

    void state(State s, const std::string& text, int attempts) {
        if (live && cb.state) cb.state(s, text, attempts);
    }
    void wake() {
        const char c = 1;
        if (wake_w >= 0) (void)!write(wake_w, &c, 1);
    }
    void send(const std::vector<uint8_t>& p) {
        // a dropped datagram: the link's timers recover, as for one lost on the air
        if (::send(sock, p.data(), p.size(), 0) < 0 && errno == ECONNREFUSED) refused = true;
    }
    void fail(Problem p, const std::string& detail) {
        state(State::kFailed, failed(p, o.label, o.to.port, detail), 0);
        live = false;
    }
    void keyframe(int64_t now) {
        if (session != 0 && assembler.key_request_due(uint64_t(now))) send(encode_keyframe_request(session));
    }
    void hello() {
        Hello h;
        h.nonce = nonce;
        h.device = o.device;
        h.controller = o.controller;
        h.id = o.id;
        h.token = o.token;
        h.video = display != nullptr;
        h.audio = sound != nullptr;
        send(encode_hello(h));
    }
    bool input_due(int64_t now) const { return last_input == 0 || now - last_input >= int64_t(kMinInputNs); }
    void info(int64_t now) {
        ControllerInfo i = source->info();
        if (sent_info != i || now - last_info >= int64_t(kInfoNs)) {
            sent_info = i;
            last_info = now;
            send(encode_controller_info(session, i));
        }
    }
    void input(int64_t now) {
        changed = false;  // before the read: a change made meanwhile is sent again
        Input in;
        in.seq = ++seq;
        in.time_ns = uint64_t(now);
        source->read(in);
        last_input = now;
        send(encode_input(session, in));
    }
    void tick(int64_t now) {
        if (session != 0 && now - last_welcome > int64_t(o.lost_ns)) {
            session = 0;
            last_input = 0;
            state(State::kLost, o.label, 0);
        }
        if (session == 0) {
            if (pairing_wait && checking && now - last_pair >= int64_t(o.pair_ns)) {  // the Pair or its answer was lost
                checking = false;
                state(State::kUnanswered, o.label, 0);
            }
            if (!pairing_wait && now - last_hello >= int64_t(kHelloNs)) {
                last_hello = now;
                hello();
            }
            return;
        }
        info(now);
        if (now - last_ping >= int64_t(kPingNs)) {
            last_ping = now;
            send(encode_ping(session, uint64_t(now)));
        }
        if (input_due(now)) input(now);  // else one went out just now
    }
    void received(const uint8_t* b, size_t n) {
        if (n < kHeaderSize || memcmp(b, kMagic, 4) != 0) return;
        const uint16_t version = uint16_t(b[4] | (b[5] << 8));
        // the game speaks another protocol: retrying cannot help. Only while saying Hello: in a session or
        // while pairing, such a datagram is not the game.
        if (session == 0 && !pairing_wait && version != kVersion) {
            fail(version > kVersion ? Problem::kNewerGame : Problem::kOlderGame, std::to_string(version));
            return;
        }
        const auto h = parse_header(b, n);
        if (!h) return;
        const int64_t now = now_ns();
        if (h->type == kVideo) {
            const auto raw = parse_video(b, n);
            const auto p = raw ? bounded(*raw) : std::nullopt;
            if (!p || !display || session == 0 || h->session != session) return;
            auto r = assembler.add(*p);
            bool need_key = r.need_key;
            if (r.frame) r.frame->arrived_ns = uint64_t(now);
            if (r.frame && !display->show(std::move(*r.frame))) need_key = true;
            if (need_key) keyframe(now);
            return;
        }
        if (h->type == kAudio) {
            const auto p = parse_audio(b, n);
            if (!p || !sound || session == 0 || h->session != session) return;
            sound->push(*p);
            return;
        }
        if (h->type == kPong) {
            const auto p = parse_pong(b, n);
            if (!p || session == 0 || h->session != session) return;
            const int64_t rtt = now - int64_t(p->phone_ns);
            if (rtt < 0 || rtt > 1'000'000'000 || rtt > best_rtt) return;  // the shortest round trip says the most
            best_rtt = rtt;
            offset = int64_t(p->computer_ns) + rtt / 2 - now;
            offset_known = true;
            return;
        }
        if (h->type == kWelcome) {
            const auto w = parse_welcome(b, n);
            if (!w || w->nonce != nonce || h->session == 0) return;
            // in a session only its own keepalives count: a new session starts after kLost
            if (session != 0 && h->session != session) return;
            answered = true;
            paired = false;  // a later "no code" is the game's
            const bool was_connected = session != 0 && now - last_welcome < int64_t(o.lost_ns);
            if (h->session != session) {  // a new session knows no controller yet; its picture starts at a keyframe
                sent_info.reset();
                assembler = FrameAssembler();
                best_rtt = INT64_MAX;  // the computer may be another, or restarted
                offset_known = false;
                if (display) display->reset();
                if (sound) sound->reset();
            }
            session = h->session;
            last_welcome = now;
            pairing_wait = false;
            const std::string host = printable(w->host, kMaxName);
            if (!was_connected) state(State::kConnected, host.empty() ? o.label : host, 0);
        } else if (h->type == kPairing) {
            const auto p = parse_pairing(b, n);
            if (!p || p->nonce != nonce || session != 0) return;
            if (paired && p->state == kNoCode) return;  // a code sent again: the first one paired
            answered = pairing_wait = true;
            checking = false;
            const State s = p->state == kEnterCode ? State::kEnterCode : p->state == kWrongCode ? State::kWrongCode : State::kNoCode;
            state(s, o.label, p->attempts);
        } else if (h->type == kPaired) {
            const auto p = parse_paired(b, n);
            if (!p || p->nonce != nonce || session != 0) return;
            o.token = p->token;
            paired = true;
            if (live && cb.paired) cb.paired(o.label, o.token);
            pairing_wait = false;
            last_hello = now - int64_t(kHelloNs);
            state(State::kConnecting, o.label, 0);
        }
        // audio, rumble and the rest come with the speaker
    }
    bool open_socket() {
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo* res = nullptr;
        const std::string port = std::to_string(o.to.port);
        const int e = getaddrinfo(o.to.host.c_str(), port.c_str(), &hints, &res);
        if (e != 0 || !res) {
            fail(e == EAI_NONAME || e == EAI_FAIL ? Problem::kNotFound : Problem::kOther, gai_strerror(e));
            return false;
        }
        int err = 0;
        for (addrinfo* a = res; a; a = a->ai_next) {
            sock = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (sock < 0) { err = errno; continue; }
            if (::connect(sock, a->ai_addr, a->ai_addrlen) == 0) break;
            err = errno;
            close(sock);
            sock = -1;
        }
        freeaddrinfo(res);
        if (sock < 0) {
            fail(err == ENETUNREACH ? Problem::kNoNetwork : err == EHOSTUNREACH ? Problem::kNoAnswer : Problem::kOther, strerror(err));
            return false;
        }
        fcntl(sock, F_SETFL, fcntl(sock, F_GETFL) | O_NONBLOCK);
        fcntl(sock, F_SETFD, FD_CLOEXEC);
        const int rcv = 2 << 20;  // a keyframe arrives as one burst of pieces
        setsockopt(sock, SOL_SOCKET, SO_RCVBUF, &rcv, sizeof rcv);
        sockaddr_storage me{};
        socklen_t len = sizeof me;
        if (getsockname(sock, reinterpret_cast<sockaddr*>(&me), &len) == 0)
            local_port = ntohs(me.ss_family == AF_INET6 ? reinterpret_cast<sockaddr_in6*>(&me)->sin6_port
                                                        : reinterpret_cast<sockaddr_in*>(&me)->sin_port);
        return true;
    }
    void run() {
        state(State::kConnecting, o.label, 0);
        if (!open_socket()) return;
        int64_t now = now_ns(), next = now;
        const int64_t start = now;
        last_welcome = last_hello = last_ping = last_info = now - 10'000'000'000LL;
        uint8_t buf[2048];
        while (live) {
            std::deque<std::function<void(Conn&)>> todo;
            {
                std::lock_guard lk(tasks_mu);
                todo.swap(tasks);
            }
            for (auto& t : todo) t(*this);
            now = now_ns();
            if (!answered && now - start >= int64_t(o.answer_ns)) {
                fail(refused ? Problem::kBlocked : Problem::kNoAnswer, "");
                break;
            }
            if (now - next >= 0) {
                tick(now);
                next = std::max(next + int64_t(o.tick_ns), now - int64_t(o.tick_ns));
                continue;
            }
            int64_t wake_at = next;
            if (changed && session != 0) {
                if (input_due(now)) {
                    info(now);
                    input(now);
                    continue;
                }
                wake_at = std::min(next, last_input + int64_t(kMinInputNs));
            }
            const ssize_t got = recv(sock, buf, sizeof buf, 0);
            if (got > 0) {
                if (size_t(got) <= kMaxDatagram) received(buf, size_t(got));
                continue;
            }
            if (got < 0 && errno == ECONNREFUSED) refused = true;  // nothing listens there yet: keep saying Hello
            pollfd fds[2] = {{sock, POLLIN, 0}, {wake_r, POLLIN, 0}};
            poll(fds, 2, int(std::max<int64_t>(1, (wake_at - now) / 1'000'000)));
            if (fds[1].revents & POLLIN) {
                char drain[64];
                while (read(wake_r, drain, sizeof drain) > 0) {}
            }
        }
        if (session != 0) send(encode_bye(session));
    }
    ~Conn() {
        if (sock >= 0) close(sock);
        if (wake_r >= 0) close(wake_r);
        if (wake_w >= 0) close(wake_w);
    }
};

Link::Link(Callbacks cb, Source* source, Display* display, Sound* sound)
    : cb_(std::move(cb)), source_(source), display_(display), sound_(sound) {}
Link::~Link() { disconnect(); }

void Link::connect(const Options& o) {
    disconnect();
    auto c = std::make_shared<Conn>();
    c->o = o;
    c->cb = cb_;
    c->source = source_;
    c->display = display_;
    c->sound = sound_;
    int p[2];
    if (pipe(p) == 0) {
        for (int fd : p) {
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
            fcntl(fd, F_SETFD, FD_CLOEXEC);
        }
        c->wake_r = p[0];
        c->wake_w = p[1];
    }
    std::lock_guard lk(mu_);
    conn_ = c;
    thread_ = std::thread([c] { c->run(); });
}

void Link::disconnect() {
    std::shared_ptr<Conn> c;
    std::thread t;
    {
        std::lock_guard lk(mu_);
        c.swap(conn_);
        t.swap(thread_);
    }
    if (c) {
        c->live = false;
        c->wake();
    }
    if (t.joinable()) t.join();
}

void Link::post(std::function<void(Conn&)> task) {
    std::lock_guard lk(mu_);
    if (!conn_) return;
    {
        std::lock_guard tl(conn_->tasks_mu);
        conn_->tasks.push_back(std::move(task));
    }
    conn_->wake();
}

void Link::input_changed() {
    std::lock_guard lk(mu_);
    if (!conn_) return;
    conn_->changed = true;
    conn_->wake();
}

void Link::submit_code(uint32_t code) {
    post([code](Conn& c) {
        if (!c.pairing_wait || c.checking) return;  // sent already: a second submit would send it again
        c.checking = true;
        c.last_pair = now_ns();
        PairRequest r;
        r.nonce = c.nonce;
        r.id = c.o.id;
        r.code = code;
        c.send(encode_pair(r));
        c.state(State::kChecking, c.o.label, 0);
    });
}

void Link::request_new_code() {
    post([](Conn& c) {
        c.pairing_wait = false;
        c.last_hello = now_ns() - int64_t(kHelloNs);
        c.state(State::kConnecting, c.o.label, 0);
    });
}

void Link::request_keyframe() {
    post([](Conn& c) { c.keyframe(now_ns()); });
}

std::optional<int64_t> Link::computer_clock_offset() const {
    std::lock_guard lk(mu_);
    if (!conn_ || !conn_->offset_known) return std::nullopt;
    return conn_->offset.load();
}

uint16_t Link::local_port() const {
    std::lock_guard lk(mu_);
    return conn_ ? conn_->local_port.load() : 0;
}

}  // namespace gamepad
