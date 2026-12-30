// SPDX-License-Identifier: MPL-2.0
// The Tingle Bottle server's connection: TCP, encrypted and authenticated with the online protocol's cryptography
// (online/proto/crypto.h). The server proves its key, which the player's game keeps (trust on first use); the player
// then proves their own key inside the encrypted connection.
//   C->S  "WWB1", client session key
//   S->C  server key, server session key, signature over both session keys
//   then  frames: u32 length, 16-byte tag, sealed body (nonce: a counter per direction)
#pragma once
#include <chrono>
#include <cstdint>
#include <string>

#include "../online/proto/crypto.h"
#include "post.h"

namespace bottles {

// message types (the first byte of a client's frame); a reply starts with 0 (ok) or 1 (error, then its text)
enum class Msg : uint8_t { kInfo = 1, kAuth = 2, kList = 3, kGet = 4, kPut = 5, kYeah = 6, kReport = 7 };

struct ServerInfo {
    std::string name, contact, rules;
    bool open = false;      // no join secret
    bool approval = false;  // the host approves posts before others see them
};

class Link {
public:
    ~Link() { close(); }
    Link() = default;
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;

    // every read and write must finish before this many seconds from now have passed
    void deadline(int seconds) { until_ = std::chrono::steady_clock::now() + std::chrono::seconds(seconds); }

    bool connect(const std::string& host, uint16_t port, std::string& why);
    void adopt(intptr_t fd);
    void close();

    bool handshake_client(uint8_t server_key[32], std::string& why);
    bool handshake_server(const online::proto::crypto::Identity& me);
    bool send(const Bytes& body);
    bool recv(Bytes& body, size_t max);

    // what the player signs to prove their key in this session
    Bytes auth_bytes() const;

private:
    bool write_all(const uint8_t* d, size_t n);
    bool read_all(uint8_t* d, size_t n);
    bool wait(bool for_write);

    intptr_t fd_ = -1;
    uint8_t tx_[32]{}, rx_[32]{}, eph_c_[32]{}, eph_s_[32]{};
    uint64_t tx_n_ = 0, rx_n_ = 0;
    std::chrono::steady_clock::time_point until_ = std::chrono::steady_clock::now() + std::chrono::seconds(30);
};

// "host:port" or "host" (the default port); false for anything else
constexpr uint16_t kDefaultPort = 7790;
bool parse_address(const std::string& text, std::string& host, uint16_t& port);

}  // namespace bottles
