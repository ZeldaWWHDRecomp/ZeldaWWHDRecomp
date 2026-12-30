// SPDX-License-Identifier: MPL-2.0
#include "server.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

namespace bottles::server {
namespace fs = std::filesystem;
namespace crypto = online::proto::crypto;
using online::proto::Reader;
using online::proto::Writer;

const char kExampleConfig[] =
    "# wwhd-bottle-server (docs/tingle-bottles-hosting.md)\n"
    "name = My Tingle Bottles\n"
    "contact = how players reach you (shown before they join)\n"
    "rules = Be kind. No personal details.\n"
    "port = 7790\n"
    "data = bottle-data\n"
    "# private server (the default): players need this secret. Use 12 characters or more.\n"
    "secret = change-me-please\n"
    "# public server: remove the secret and set open = true. New posts then wait for your approval.\n"
    "open = false\n"
    "# approval = true\n"
    "expire_days = 30\n"
    "max_posts = 500\n"
    "max_pending = 100\n"
    "posts_per_hour = 6\n"
    "requests_per_minute = 120\n"
    "new_keys_per_ip_per_day = 5\n";

bool parse_config(const std::string& text, Config& c, std::string& why) {
    // Notepad may start the file with a UTF-8 byte order mark
    std::istringstream in(text.rfind("\xEF\xBB\xBF", 0) == 0 ? text.substr(3) : text);
    std::string line;
    auto trim = [](std::string s) {
        const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) return why = "not a \"key = value\" line: " + line, false;
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        auto num = [&](int& out, int lo, int hi) {
            if (v.empty() || v.size() > 7 || v.find_first_not_of("0123456789") != std::string::npos) return false;
            out = std::stoi(v);
            return out >= lo && out <= hi;
        };
        auto flag = [&](bool& out) { return out = v == "true", v == "true" || v == "false"; };
        auto str = [&](std::string& out, int chars) { return out = v, valid_text(v, chars); };
        bool ok, b = false;
        if (k == "name") ok = str(c.name, 48);
        else if (k == "contact") ok = str(c.contact, 96);
        else if (k == "rules") ok = str(c.rules, 600);
        else if (k == "listen") c.listen = v, ok = true;
        else if (k == "data") c.data = v, ok = !v.empty();
        else if (k == "secret") c.secret = v, ok = v.size() <= 200;
        else if (k == "port") ok = num(c.port, 0, 65535);
        else if (k == "open") ok = flag(c.open);
        else if (k == "approval") ok = flag(b), c.approval = b;
        else if (k == "expire_days") ok = num(c.expire_days, 1, 3650);
        else if (k == "max_posts") ok = num(c.max_posts, 1, 5000);
        else if (k == "max_pending") ok = num(c.max_pending, 1, 5000);
        else if (k == "posts_per_hour") ok = num(c.posts_per_hour, 1, 1000);
        else if (k == "requests_per_minute") ok = num(c.requests_per_minute, 10, 100000);
        else if (k == "new_keys_per_ip_per_day") ok = num(c.new_keys_per_ip_per_day, 1, 1000);
        else return why = "unknown setting: " + k, false;
        if (!ok) return why = "bad value for " + k, false;
    }
    if (c.open && !c.secret.empty()) return why = "open = true and a secret: choose one", false;
    if (!c.open && (c.secret.size() < 12 || c.secret == "change-me-please"))
        return why = "a private server needs its own secret of 12 characters or more (or set open = true)", false;
    if (c.open && c.contact.empty()) return why = "a public server needs a contact for reports", false;
    return true;
}

// ---- the data folder -------------------------------------------------------------------------------------------

Store::Lock::Lock(Store& s) {
    const std::string p = s.dir + "/lock";
#ifdef _WIN32
    // LockFileEx waits for the other holder; _locking would only retry once a second
    const HANDLE h = CreateFileW(fs::path(p).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    fd = (intptr_t)h;  // INVALID_HANDLE_VALUE is -1
    OVERLAPPED at{};
    if (h != INVALID_HANDLE_VALUE) LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &at);
#else
    fd = ::open(p.c_str(), O_RDWR | O_CREAT, 0600);
    if (fd >= 0) flock((int)fd, LOCK_EX);
#endif
}
Store::Lock::~Lock() {
#ifdef _WIN32
    if (fd == -1) return;
    OVERLAPPED at{};
    UnlockFileEx((HANDLE)fd, 0, 1, 0, &at);
    CloseHandle((HANDLE)fd);
#else
    if (fd < 0) return;
    ::close((int)fd);
#endif
}

bool Store::open(const Config& c, std::string& why) {
    dir = c.data;
    expire_days_ = c.expire_days;
    std::error_code e;
    fs::create_directories(dir + "/posts", e);
    if (e) return why = "can't make " + dir + ": " + e.message(), false;
    fs::permissions(dir, fs::perms::owner_all, e);
    return true;
}

std::string Store::path(const std::string& id) const { return dir + "/posts/" + id; }

bool Store::load(const std::string& id, Stored& s, bool picture) {
    if (!valid_id(id)) return false;
    std::ifstream f(path(id), std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    const std::streamoff size = f.tellg();
    f.seekg(0);
    if (size < 0) return false;
    // without the picture only the start is read: all before it (yeahs, 50 reports, the text) fits
    constexpr std::streamoff kHeadMax = 0x10000;
    Bytes b((size_t)(picture ? size : std::min(size, kHeadMax)));
    if (!f.read((char*)b.data(), (std::streamsize)b.size())) return false;
    Reader r(b);
    if (r.u8() != 1) return false;
    s.approved = r.u8() != 0;
    r.bytes(s.key, 32);
    s.ip = read_str16(r, 64);
    s.yeah_by.clear();
    s.reports.clear();
    for (size_t i = 0, n = r.u16(); i < n && r.ok(); i++) s.yeah_by.push_back(r.u32());
    for (size_t i = 0, n = r.u16(); i < n && r.ok(); i++) {
        const uint32_t by = r.u32();
        s.reports.push_back({by, read_str16(r, kReasonChars * 3)});
    }
    if (picture) {
        if (!decode_post(r, s.post) || !r.done()) return false;
        s.image_size = (uint32_t)s.post.image.size();
    } else if (!decode_post_head(r, s.post, s.image_size) || (std::streamoff)(r.pos() + s.image_size) != size) {
        return false;
    }
    return s.post.id == id;
}

bool Store::save(const Stored& s) {
    if (s.image_size && s.post.image.empty()) return false;  // loaded without its picture
    Bytes b;
    Writer w(b);
    w.u8(1);
    w.u8(s.approved);
    w.bytes(s.key, 32);
    str16(w, s.ip);
    w.u16((uint16_t)s.yeah_by.size());
    for (uint32_t v : s.yeah_by) w.u32(v);
    w.u16((uint16_t)s.reports.size());
    for (const auto& rep : s.reports) w.u32(rep.by), str16(w, rep.reason);
    encode_post(s.post, b);
    const std::string tmp = path(s.post.id) + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write((const char*)b.data(), (std::streamsize)b.size());
        if (!f) return false;
    }
    std::error_code e;
    fs::rename(tmp, path(s.post.id), e);
    return !e;
}

bool Store::remove(const std::string& id) {
    std::error_code e;
    return valid_id(id) && fs::remove(path(id), e);
}

std::vector<Stored> Store::all() { return scan(true); }
std::vector<Stored> Store::heads() { return scan(false); }

std::vector<Stored> Store::scan(bool pictures) {
    std::vector<Stored> out;
    std::error_code e;
    const uint64_t now = (uint64_t)std::time(nullptr);
    std::vector<std::string> ids;
    for (const auto& d : fs::directory_iterator(dir + "/posts", e)) ids.push_back(d.path().filename().string());
    for (const std::string& id : ids) {
        Stored s;
        if (!load(id, s, pictures)) continue;
        if (now > s.post.date + (uint64_t)expire_days_ * 86400) {
            remove(id);
            continue;
        }
        out.push_back(std::move(s));
    }
    std::sort(out.begin(), out.end(), [](const Stored& a, const Stored& b) {
        return a.post.date != b.post.date ? a.post.date > b.post.date : a.post.id > b.post.id;
    });
    return out;
}

std::vector<std::string> Store::bans() {
    std::ifstream f(dir + "/bans.txt");
    std::vector<std::string> out;
    for (std::string l; std::getline(f, l);)
        if (!l.empty()) out.push_back(l);
    return out;
}
bool Store::banned(const uint8_t key[32], const std::string& ip) {
    const std::string k = "key " + to_hex(key, 32), a = "ip " + ip;
    for (const std::string& l : bans())
        if (l == k || l == a) return true;
    return false;
}
void Store::ban(const std::string& kind, const std::string& value) {
    std::ofstream(dir + "/bans.txt", std::ios::app) << kind << ' ' << value << '\n';
}
bool Store::unban(const std::string& value) {
    const auto list = bans();
    std::ofstream f(dir + "/bans.txt", std::ios::trunc);
    bool found = false;
    for (const std::string& l : list)
        if (l == "key " + value || l == "ip " + value) found = true;
        else f << l << '\n';
    return found;
}

// ---- the server ------------------------------------------------------------------------------------------------

struct Peer {
    std::string ip;
    bool authed = false;
    uint8_t key[32]{};
    uint32_t author = 0;
};

namespace {
constexpr int kConnections = 64, kConnectionsPerIp = 4, kRequestsPerConnection = 200, kReportsPerPost = 50;

void close_fd(intptr_t fd) {
#ifdef _WIN32
    closesocket((SOCKET)fd);
#else
    ::close((int)fd);
#endif
}
bool fail(Bytes& out, const std::string& why) {
    out = {1};
    Writer w(out);
    str16(w, why);
    return true;
}
bool same_secret(const std::string& a, const std::string& b) {
    uint8_t x[32], y[32], diff = 0;
    crypto::hash(a.data(), a.size(), x);
    crypto::hash(b.data(), b.size(), y);
    for (int i = 0; i < 32; i++) diff |= x[i] ^ y[i];
    return diff == 0;
}
}  // namespace

Server::~Server() {
    if (listen_ >= 0) close_fd(listen_);
}
std::string Server::key_hex() const { return to_hex(id_.pub, 32); }

bool Server::start(const Config& c, std::string& why) {
    cfg_ = c;
#ifdef _WIN32
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
#else
    std::signal(SIGPIPE, SIG_IGN);
#endif
    if (!store_.open(c, why)) return false;
    if (!crypto::Identity::load_or_create(store_.dir + "/server.key", id_, why)) return false;
    addrinfo hints{}, *list = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    if (getaddrinfo(c.listen.c_str(), std::to_string(c.port).c_str(), &hints, &list) != 0 || !list)
        return why = "bad listen address " + c.listen, false;
    listen_ = (intptr_t)::socket(list->ai_family, list->ai_socktype, list->ai_protocol);
    int on = 1;
    setsockopt((int)listen_, SOL_SOCKET, SO_REUSEADDR, (const char*)&on, sizeof on);
    const bool ok = listen_ >= 0 && ::bind((int)listen_, list->ai_addr, (int)list->ai_addrlen) == 0 &&
                    ::listen((int)listen_, 32) == 0;
    freeaddrinfo(list);
    if (!ok) return why = "can't listen on port " + std::to_string(c.port), false;
    sockaddr_storage a{};
    socklen_t len = sizeof a;
    getsockname((int)listen_, (sockaddr*)&a, &len);
    port_ = ntohs(a.ss_family == AF_INET6 ? ((sockaddr_in6*)&a)->sin6_port : ((sockaddr_in*)&a)->sin_port);
    return true;
}

void Server::run(const std::atomic<bool>& stop) {
    while (!stop) {
        pollfd p{};
#ifdef _WIN32
        p.fd = (SOCKET)listen_;
        p.events = POLLIN;
        if (WSAPoll(&p, 1, 200) <= 0) continue;
#else
        p.fd = (int)listen_;
        p.events = POLLIN;
        if (::poll(&p, 1, 200) <= 0) continue;
#endif
        sockaddr_storage a{};
        socklen_t len = sizeof a;
        const intptr_t fd = (intptr_t)::accept((int)listen_, (sockaddr*)&a, &len);
        if (fd < 0) continue;
        char host[64] = "?";
        getnameinfo((sockaddr*)&a, len, host, sizeof host, nullptr, 0, NI_NUMERICHOST);
        const std::string ip = host;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (active_ >= kConnections || per_ip_[ip] >= kConnectionsPerIp) {
                close_fd(fd);
                continue;
            }
            per_ip_[ip]++;
            active_++;
        }
        std::thread([this, fd, ip] {
            serve(fd, ip);
            std::lock_guard<std::mutex> lk(mu_);
            if (--per_ip_[ip] <= 0) per_ip_.erase(ip);
            active_--;
        }).detach();
    }
    while (active_) std::this_thread::sleep_for(std::chrono::milliseconds(20));
}

bool Server::recent(const std::string& what, int seconds) {
    std::lock_guard<std::mutex> lk(mu_);
    const auto it = rate_.find(what);
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::steady_clock::now().time_since_epoch()).count();
    return it != rate_.end() && !it->second.empty() && now - it->second.back() < seconds;
}

// at most `per` of `what` in the last `seconds`
bool Server::allow(const std::string& what, int per, int seconds) {
    std::lock_guard<std::mutex> lk(mu_);
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::steady_clock::now().time_since_epoch()).count();
    if (rate_.size() > 20000) rate_.clear();  // a flood of addresses: memory stays bounded
    auto& v = rate_[what];
    v.erase(std::remove_if(v.begin(), v.end(), [&](int64_t t) { return now - t >= seconds; }), v.end());
    if ((int)v.size() >= per) return false;
    v.push_back(now);
    return true;
}

// 10 wrong join secrets from an address within cfg_.wrong_secret_seconds; then right and wrong get one answer
Server::Guess Server::guess(const std::string& ip, bool right) {
    std::lock_guard<std::mutex> lk(mu_);
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::steady_clock::now().time_since_epoch()).count();
    const auto expired = [&](int64_t t) { return now - t >= cfg_.wrong_secret_seconds; };
    if (wrong_.size() > 20000) {  // a flood of addresses: forget expired ones, then those not locked out
        for (auto it = wrong_.begin(); it != wrong_.end();) {
            auto& t = it->second;
            t.erase(std::remove_if(t.begin(), t.end(), expired), t.end());
            it = t.empty() || (wrong_.size() > 15000 && t.size() < 10) ? wrong_.erase(it) : std::next(it);
        }
    }
    if (const auto it = wrong_.find(ip); it != wrong_.end()) {
        it->second.erase(std::remove_if(it->second.begin(), it->second.end(), expired), it->second.end());
        if (it->second.size() >= 10) return Guess::kLocked;
    }
    if (right) return Guess::kRight;
    wrong_[ip].push_back(now);
    return Guess::kWrong;
}

void Server::serve(intptr_t fd, std::string ip) {
    Link link;
    link.adopt(fd);
    link.deadline(10);
    if (!allow("conn " + ip, cfg_.requests_per_minute, 60) || !link.handshake_server(id_)) return;
    Peer peer;
    peer.ip = ip;
    for (int i = 0; i < kRequestsPerConnection; i++) {
        Bytes in, out;
        link.deadline(20);
        // before the player's key and the secret are checked only small messages are taken
        if (!link.recv(in, peer.authed ? kMessageMax : 1024) || in.empty()) return;
        const bool go_on = handle(link, in, out, peer);
        link.deadline(20);
        if (!link.send(out) || !go_on) return;
    }
}

// false: answer, then close
bool Server::handle(Link& link, const Bytes& in, Bytes& out, Peer& peer) {
    const Msg type = (Msg)in[0];
    Reader r(in.data() + 1, in.size() - 1);
    out = {0};
    Writer w(out);
    if (!allow("req " + peer.ip, cfg_.requests_per_minute, 60)) return fail(out, "too many requests"), false;
    if (type == Msg::kInfo) {
        str16(w, cfg_.name);
        str16(w, cfg_.contact);
        str16(w, cfg_.rules);
        w.u8((cfg_.open ? 1 : 0) | (cfg_.needs_approval() ? 2 : 0));
        return true;
    }
    if (type == Msg::kAuth) {
        uint8_t key[32], sig[crypto::kSigBytes];
        r.bytes(key, 32);
        r.bytes(sig, sizeof sig);
        const std::string secret = read_str16(r, 200);
        const Bytes m = link.auth_bytes();
        if (!r.done() || !crypto::verify(key, m.data(), m.size(), sig)) return fail(out, "bad sign-in"), false;
        if (!cfg_.open) {
            const Guess g = guess(peer.ip, same_secret(secret, cfg_.secret));
            if (g == Guess::kLocked) return fail(out, "too many wrong secrets; try later"), false;
            if (g == Guess::kWrong) return fail(out, "wrong join secret"), false;
        }
        Store::Lock lock(store_);
        if (store_.banned(key, peer.ip)) return fail(out, "you are banned from this server"), false;
        // a public server takes only so many new keys from one address a day (a private one has its secret)
        const std::string seen = "seen " + peer.ip + " " + to_hex(key, 32);
        if (cfg_.open && !recent(seen, 86400)) {
            if (!allow("keys " + peer.ip, cfg_.new_keys_per_ip_per_day, 86400))
                return fail(out, "too many new players from your address today"), false;
            allow(seen, 1, 86400);
        }
        std::memcpy(peer.key, key, 32);
        peer.author = author_of(key);
        peer.authed = true;
        return true;
    }
    if (!peer.authed) return fail(out, "sign in first"), false;
    const std::string who = to_hex(peer.key, 32);
    Post sent;  // kPut: prepared before the lock, the rate limit before the costly picture work
    if (type == Msg::kPut) {
        if (!decode_submission(r, sent) || !r.done()) return fail(out, "the bottle can't be read");
        if (!allow("post " + who, cfg_.posts_per_hour, 3600) || !allow("postip " + peer.ip, cfg_.posts_per_hour * 3, 3600))
            return fail(out, "too many bottles this hour");
        Bytes clean;
        if (!sent.image.empty() && !sanitize_jpeg(sent.image.data(), sent.image.size(), clean))
            return fail(out, "the picture can't be read or is too large");
        sent.image.swap(clean);
    }
    Store::Lock lock(store_);
    if (store_.banned(peer.key, peer.ip)) return fail(out, "you are banned from this server"), false;
    switch (type) {
        case Msg::kList: {
            std::vector<ListEntry> list;
            for (const Stored& s : store_.heads()) {
                if (!s.approved || std::memcmp(s.key, peer.key, 32) == 0) continue;
                list.push_back({s.post.id, s.post.author, s.post.yeahs});
                if (list.size() == kListMax) break;
            }
            encode_list(list, out);
            return true;
        }
        case Msg::kGet: {
            Stored s;
            const std::string id = read_str16(r, kIdChars);
            if (!r.done() || !store_.load(id, s) || !s.approved) return fail(out, "no such bottle");
            encode_post(s.post, out);
            return true;
        }
        case Msg::kPut: {
            auto all = store_.heads();
            const bool approved = !cfg_.needs_approval();
            const int pending = (int)std::count_if(all.begin(), all.end(), [](const Stored& s) { return !s.approved; });
            if (!approved && pending >= cfg_.max_pending) return fail(out, "the host has too many bottles to check");
            // the oldest approved posts make room
            for (size_t i = all.size(); i-- > 0 && (int)all.size() >= cfg_.max_posts;)
                if (all[i].approved) store_.remove(all[i].post.id), all.erase(all.begin() + i);
            if ((int)all.size() >= cfg_.max_posts) return fail(out, "the server is full");
            uint8_t rnd[8];
            crypto::random_bytes(rnd, sizeof rnd);
            Stored s;
            s.post = std::move(sent);
            s.post.id = to_hex(rnd, sizeof rnd);
            s.post.date = (uint64_t)std::time(nullptr);
            s.post.author = peer.author;
            s.approved = approved;
            std::memcpy(s.key, peer.key, 32);
            s.ip = peer.ip;
            if (!store_.save(s)) return fail(out, "the server can't store it");
            str16(w, s.post.id);
            return true;
        }
        case Msg::kYeah:
        case Msg::kReport: {
            const std::string id = read_str16(r, kIdChars);
            const std::string reason = type == Msg::kReport ? read_str16(r, kReasonChars * 3) : std::string();
            Stored s;
            if (!r.done() || !valid_text(reason, kReasonChars) || !store_.load(id, s) || !s.approved)
                return fail(out, "no such bottle");
            if (type == Msg::kYeah) {
                if (std::find(s.yeah_by.begin(), s.yeah_by.end(), peer.author) == s.yeah_by.end() &&
                    s.yeah_by.size() < 1000) {
                    s.yeah_by.push_back(peer.author);
                    s.post.yeahs = (uint32_t)s.yeah_by.size();
                    store_.save(s);
                }
                return true;
            }
            if (!allow("report " + who, 20, 3600)) return fail(out, "too many reports this hour");
            const bool again = std::any_of(s.reports.begin(), s.reports.end(),
                                           [&](const Stored::Report& x) { return x.by == peer.author; });
            if (!again && (int)s.reports.size() < kReportsPerPost) {
                s.reports.push_back({peer.author, reason});
                store_.save(s);
            }
            return true;
        }
        default: return fail(out, "unknown request"), false;
    }
}

}  // namespace bottles::server
