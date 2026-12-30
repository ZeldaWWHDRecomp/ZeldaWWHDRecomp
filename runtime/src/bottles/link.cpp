// SPDX-License-Identifier: MPL-2.0
#include "link.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif
#include <cstring>

namespace bottles {
namespace crypto = online::proto::crypto;

namespace {
#ifdef _WIN32
using Sock = SOCKET;
int poll_one(pollfd* f, int ms) { return WSAPoll(f, 1, ms); }
void close_sock(intptr_t fd) { closesocket((SOCKET)fd); }
bool would_block() { const int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
void set_nonblocking(intptr_t fd) { u_long on = 1; ioctlsocket((SOCKET)fd, FIONBIO, &on); }
void net_start() { static const bool once = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }(); (void)once; }
#else
using Sock = int;
int poll_one(pollfd* f, int ms) { return ::poll(f, 1, ms); }
void close_sock(intptr_t fd) { ::close((int)fd); }
bool would_block() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == EINTR; }
void set_nonblocking(intptr_t fd) { fcntl((int)fd, F_SETFL, fcntl((int)fd, F_GETFL, 0) | O_NONBLOCK); }
void net_start() {}
#endif
#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif
}  // namespace

void Link::adopt(intptr_t fd) {
    close();
    fd_ = fd;
    set_nonblocking(fd);
#ifdef SO_NOSIGPIPE
    int on = 1;
    setsockopt((Sock)fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    tx_n_ = rx_n_ = 0;
}

void Link::close() {
    if (fd_ >= 0) close_sock(fd_);
    fd_ = -1;
}

bool Link::wait(bool for_write) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until_ - std::chrono::steady_clock::now()).count();
    if (left <= 0 || fd_ < 0) return false;
    pollfd p{};
    p.fd = (Sock)fd_;
    p.events = for_write ? POLLOUT : POLLIN;
    return poll_one(&p, (int)left) > 0;
}

bool Link::connect(const std::string& host, uint16_t port, std::string& why) {
    net_start();
    close();
    addrinfo hints{}, *list = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &list) != 0 || !list) {
        why = "the server's name can't be found";
        return false;
    }
    bool ok = false;
    for (addrinfo* a = list; a && !ok; a = a->ai_next) {
        const Sock s = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if ((intptr_t)s < 0) continue;
        adopt((intptr_t)s);
        if (::connect(s, a->ai_addr, (int)a->ai_addrlen) == 0) ok = true;
        else if (would_block() && wait(true)) {
            int err = 0;
            socklen_t len = sizeof err;
            getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len);
            ok = err == 0;
        }
        if (!ok) close();
    }
    freeaddrinfo(list);
    if (!ok) why = "the server does not answer";
    return ok;
}

bool Link::write_all(const uint8_t* d, size_t n) {
    while (n) {
        if (!wait(true)) return false;
        const auto got = ::send((Sock)fd_, (const char*)d, (int)n, kSendFlags);
        if (got > 0) d += got, n -= (size_t)got;
        else if (!would_block()) return false;
    }
    return true;
}
bool Link::read_all(uint8_t* d, size_t n) {
    while (n) {
        if (!wait(false)) return false;
        const auto got = ::recv((Sock)fd_, (char*)d, (int)n, 0);
        if (got > 0) d += got, n -= (size_t)got;
        else if (got == 0 || !would_block()) return false;
    }
    return true;
}

namespace {
Bytes signed_keys(const uint8_t c[32], const uint8_t s[32]) {
    Bytes b = {'W', 'W', 'B', '1', 's'};
    b.insert(b.end(), c, c + 32);
    b.insert(b.end(), s, s + 32);
    return b;
}
}  // namespace

bool Link::handshake_client(uint8_t server_key[32], std::string& why) {
    why = "the server did not answer as a Tingle Bottle server";
    const auto me = crypto::Ephemeral::generate();
    std::memcpy(eph_c_, me.pub, 32);
    uint8_t hello[36] = {'W', 'W', 'B', '1'};
    std::memcpy(hello + 4, me.pub, 32);
    if (!write_all(hello, sizeof hello)) return false;
    uint8_t reply[32 + 32 + crypto::kSigBytes];
    if (!read_all(reply, sizeof reply)) return false;
    std::memcpy(server_key, reply, 32);
    std::memcpy(eph_s_, reply + 32, 32);
    const Bytes m = signed_keys(eph_c_, eph_s_);
    if (!crypto::verify(server_key, m.data(), m.size(), reply + 64)) return false;
    if (!crypto::session_keys(me, eph_s_, true, tx_, rx_)) return false;
    why.clear();
    return true;
}

bool Link::handshake_server(const crypto::Identity& id) {
    uint8_t hello[36];
    if (!read_all(hello, sizeof hello) || std::memcmp(hello, "WWB1", 4) != 0) return false;
    std::memcpy(eph_c_, hello + 4, 32);
    const auto me = crypto::Ephemeral::generate();
    std::memcpy(eph_s_, me.pub, 32);
    if (!crypto::session_keys(me, eph_c_, false, tx_, rx_)) return false;
    uint8_t reply[32 + 32 + crypto::kSigBytes];
    std::memcpy(reply, id.pub, 32);
    std::memcpy(reply + 32, me.pub, 32);
    const Bytes m = signed_keys(eph_c_, eph_s_);
    crypto::sign(id, m.data(), m.size(), reply + 64);
    return write_all(reply, sizeof reply);
}

bool Link::send(const Bytes& body) {
    if (body.size() > kMessageMax) return false;
    Bytes f(4 + crypto::kTagBytes);
    f.insert(f.end(), body.begin(), body.end());
    const uint32_t n = (uint32_t)body.size();
    for (int i = 0; i < 4; i++) f[i] = (uint8_t)(n >> (8 * i));
    crypto::seal(tx_, tx_n_++, f.data(), 4, f.data() + 4 + crypto::kTagBytes, body.size(), f.data() + 4);
    return write_all(f.data(), f.size());
}

bool Link::recv(Bytes& body, size_t max) {
    uint8_t head[4 + crypto::kTagBytes];
    if (!read_all(head, sizeof head)) return false;
    const uint32_t n = head[0] | head[1] << 8 | head[2] << 16 | (uint32_t)head[3] << 24;
    if (n > max || n > kMessageMax) return false;
    body.assign(n, 0);
    if (!read_all(body.data(), n)) return false;
    return crypto::open(rx_, rx_n_++, head, 4, body.data(), body.size(), head + 4);
}

Bytes Link::auth_bytes() const {
    Bytes b = {'W', 'W', 'B', '1', 'a'};
    b.insert(b.end(), eph_c_, eph_c_ + 32);
    b.insert(b.end(), eph_s_, eph_s_ + 32);
    return b;
}

bool parse_address(const std::string& text, std::string& host, uint16_t& port) {
    host = text;
    port = kDefaultPort;
    const size_t colon = text.rfind(':');
    if (colon != std::string::npos && text.find(':') == colon) {
        host = text.substr(0, colon);
        const std::string p = text.substr(colon + 1);
        if (p.empty() || p.size() > 5 || p.find_first_not_of("0123456789") != std::string::npos) return false;
        const long v = std::stol(p);
        if (v < 1 || v > 65535) return false;
        port = (uint16_t)v;
    }
    if (host.empty() || host.size() > 200) return false;
    for (char ch : host)
        if (!(isalnum((unsigned char)ch) || ch == '.' || ch == '-' || ch == ':')) return false;
    return true;
}

}  // namespace bottles
