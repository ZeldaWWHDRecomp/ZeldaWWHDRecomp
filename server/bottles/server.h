// SPDX-License-Identifier: MPL-2.0
// wwhd-bottle-server: the Tingle Bottle server a group or a host runs (docs/tingle-bottles-hosting.md).
#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../../runtime/src/bottles/link.h"

namespace bottles::server {

struct Config {
    std::string name = "Tingle Bottles", contact, rules;
    std::string listen = "0.0.0.0", data = "bottle-data", secret;
    int port = kDefaultPort;
    bool open = false;
    int approval = -1;  // -1: on for an open server, off for a private one
    int expire_days = 30, max_posts = 500, max_pending = 100;
    int posts_per_hour = 6, requests_per_minute = 120, new_keys_per_ip_per_day = 5;
    int wrong_secret_seconds = 600;  // how long a wrong join secret counts (not in the file; tests shorten it)
    bool needs_approval() const { return approval < 0 ? open : approval != 0; }
};
// "key = value" lines, '#' comments; false with `why` for an unknown key, a bad value or an unsafe combination
bool parse_config(const std::string& text, Config& c, std::string& why);
extern const char kExampleConfig[];

// a post as it is kept: who sent it, and who liked or reported it
struct Stored {
    Post post;
    bool approved = false;
    uint8_t key[32]{};
    std::string ip;
    std::vector<uint32_t> yeah_by;
    struct Report {
        uint32_t by;
        std::string reason;
    };
    std::vector<Report> reports;
    uint32_t image_size = 0;  // of the stored picture, also when `post.image` was not loaded
};

// The data folder. Every change is made under a file lock, so the host's commands work while the server runs.
class Store {
public:
    bool open(const Config& c, std::string& why);
    std::vector<Stored> all();    // expired posts removed, newest first
    std::vector<Stored> heads();  // the same without the pictures (can't be saved)
    bool load(const std::string& id, Stored& s, bool picture = true);
    bool save(const Stored& s);
    bool remove(const std::string& id);
    bool banned(const uint8_t key[32], const std::string& ip);
    void ban(const std::string& kind, const std::string& value);  // kind: "key" or "ip"
    bool unban(const std::string& value);
    std::vector<std::string> bans();
    std::string dir;

    struct Lock {
        explicit Lock(Store& s);
        ~Lock();
        intptr_t fd;
    };

private:
    int expire_days_ = 30;
    std::string path(const std::string& id) const;
    std::vector<Stored> scan(bool pictures);
};

class Server {
public:
    bool start(const Config& c, std::string& why);  // binds and loads the server's key
    void run(const std::atomic<bool>& stop);
    uint16_t port() const { return port_; }
    std::string key_hex() const;
    ~Server();

private:
    void serve(intptr_t fd, std::string ip);
    bool handle(Link& link, const Bytes& in, Bytes& out, struct Peer& peer);
    bool allow(const std::string& what, int per, int seconds);
    bool recent(const std::string& what, int seconds);
    enum class Guess { kRight, kWrong, kLocked };
    Guess guess(const std::string& ip, bool right);

    Config cfg_;
    Store store_;
    online::proto::crypto::Identity id_;
    intptr_t listen_ = -1;
    uint16_t port_ = 0;
    std::mutex mu_;
    std::map<std::string, std::vector<int64_t>> rate_;
    std::map<std::string, std::vector<int64_t>> wrong_;  // wrong join secrets by address; rate_.clear() keeps them
    std::map<std::string, int> per_ip_;
    std::atomic<int> active_{0};
};

}  // namespace bottles::server
