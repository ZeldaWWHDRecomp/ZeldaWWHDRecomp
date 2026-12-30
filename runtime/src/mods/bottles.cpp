// SPDX-License-Identifier: MPL-2.0
// Tingle Bottles through a server: settings and the background thread (bottles.h).
#include "mods/bottles.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#include "mods/packages.h"
#include "no_destroy.h"
#include "overlay/hostui.h"
#include "platform/host.h"
#include "runtime.h"

extern "C" const unsigned g_recomp_bottle_hooks;  // the recompiled game's table.c

namespace mods::bottles {
namespace {
using namespace ::bottles;
namespace crypto = online::proto::crypto;

struct State {
    std::mutex mu;
    bool loaded = false, on = false;
    std::string server, secret, name = "Sailor", message;
    std::map<std::string, std::string> known;  // address -> the server's key (hex)
    std::set<uint32_t> hidden;
    std::set<std::string> reported;
    std::vector<Post> cache;  // newest first
    Query query;
    std::deque<std::function<void()>> tasks;
    std::condition_variable wake;
    bool running = false, sync_now = false;
    bool sent_ready = false, sent_ok = false;
    unsigned generation = 0;  // the server or the switch changed
};
// never destroyed: the detached worker still waits on it when the game exits (no_destroy.h)
NoDestroy<State> g_state;
State& S = g_state.value;

// (locked) the settings once; tests give theirs in the environment (the host's settings are not read there)
void load_locked() {
    if (S.loaded) return;
    S.loaded = true;
    std::string v;
    if (hostui::get("bottles_on", v)) S.on = v == "1";
    if (hostui::get("bottles_server", v)) S.server = v;
    if (hostui::get("bottles_secret", v)) S.secret = v;
    if (hostui::get("bottles_name", v) && valid_text(v, kNameChars) && !v.empty()) S.name = v;
    if (hostui::get("bottles_known", v)) {
        std::istringstream in(v);
        for (std::string e; std::getline(in, e, ';');)
            if (const size_t bar = e.find('|'); bar != std::string::npos) S.known[e.substr(0, bar)] = e.substr(bar + 1);
    }
    if (hostui::get("bottles_hidden", v)) {
        std::istringstream in(v);
        for (std::string e; std::getline(in, e, ';');)
            if (const unsigned long n = std::strtoul(e.c_str(), nullptr, 10)) S.hidden.insert((uint32_t)n);
    }
#if WWHD_BOTTLES_TEST_ENV  // never in a player's build: it contacts a server with no warning and no pinned key
    if (const char* e = getenv("WWHD_BOTTLES_SERVER")) {  // tests: joined, the server's key taken as it comes
        S.server = e, S.on = true, S.known[S.server] = "";
        if (const char* s = getenv("WWHD_BOTTLES_SECRET")) S.secret = s;
        if (const char* s = getenv("WWHD_BOTTLES_NAME")) S.name = clean_text(s, kNameChars);
    }
#endif
}
// (locked)
void save_locked() {
#if WWHD_BOTTLES_TEST_ENV
    if (getenv("WWHD_BOTTLES_SERVER")) return;
#endif
    std::string known, hidden;
    for (const auto& [a, k] : S.known) known += a + "|" + k + ";";
    for (uint32_t h : S.hidden) hidden += std::to_string(h) + ";";
    const std::string on = S.on ? "1" : "0", server = S.server, secret = S.secret, name = S.name;
    hostui::post([=] {
        hostui::set("bottles_on", on);
        hostui::set("bottles_server", server);
        hostui::set("bottles_secret", secret);
        hostui::set("bottles_name", name);
        hostui::set("bottles_known", known);
        hostui::set("bottles_hidden", hidden);
    });
}
bool active_locked() { return S.on && !S.server.empty() && S.known.count(S.server); }

std::string key_path() {
#if WWHD_BOTTLES_TEST_ENV
    if (const char* e = getenv("WWHD_BOTTLES_IDENTITY")) return e;
#endif
    return host::config_dir() + "/bottles-identity.key";
}

// signs in on an open session. Each server sees another key of this install, so two hosts can't tell that
// their players are the same one.
bool auth_install(Session& s, const uint8_t pin[32], const std::string& secret, std::string& why) {
    crypto::Identity install;
    if (!crypto::Identity::load_or_create(key_path(), install, why)) return false;
    Bytes mix(install.secret, install.secret + 32);
    mix.insert(mix.end(), pin, pin + 32);
    uint8_t derived[32];
    crypto::hash(mix.data(), mix.size(), derived);
    return s.auth(crypto::Identity::from_secret(derived), secret, why);
}

// the server said no to this player: its bottles are no longer the player's to see
void drop_if_refused(const Session& s) {
    if (!s.refused()) return;
    std::lock_guard<std::mutex> lk(S.mu);
    S.cache.clear();
}

// a signed-in session with the joined server
bool sign_in(Session& s, std::string& why) {
    std::string server, secret, key;
    {
        std::lock_guard<std::mutex> lk(S.mu);
        if (!active_locked()) return why = "no server joined", false;
        server = S.server, secret = S.secret, key = S.known[server];
    }
    uint8_t pin[32] = {};
    from_hex(key, pin, 32);
    if (!s.open(server, pin, why)) return drop_if_refused(s), false;
    if (key.empty()) {
        std::lock_guard<std::mutex> lk(S.mu);
        S.known[server] = to_hex(pin, 32);
    }
    if (!auth_install(s, pin, secret, why)) return drop_if_refused(s), false;
    return true;
}

void say(const std::string& m) {
    LOG("[bottles] %s", m.c_str());
    std::lock_guard<std::mutex> lk(S.mu);
    S.message = m;
}

void sync() {
    unsigned generation;
    {
        std::lock_guard<std::mutex> lk(S.mu);
        if (!active_locked()) return;
        generation = S.generation;
    }
    Session s;
    std::string why;
    std::vector<ListEntry> list;
    if (!sign_in(s, why)) return say("can't get bottles: " + why);
    if (!s.list(list, why)) return drop_if_refused(s), say("can't get bottles: " + why);
    std::vector<Post> next;
    int fetched = 0;
    for (const ListEntry& e : list) {
        if (next.size() >= 20) break;  // what the game can hold, with room for hidden senders
        Post p;
        bool have = false;
        {
            std::lock_guard<std::mutex> lk(S.mu);
            if (S.hidden.count(e.author)) continue;
            for (const Post& c : S.cache)
                if (c.id == e.id) p = c, have = true;
        }
        if (!have) {
            if (!s.get(e.id, p, why)) {
                say("a bottle was left out: " + why);
                continue;
            }
            fetched++;
        }
        p.yeahs = e.yeahs;
        next.push_back(std::move(p));
    }
    const size_t n = next.size();
    {
        std::lock_guard<std::mutex> lk(S.mu);
        if (generation != S.generation) return;
        S.cache = std::move(next);
    }
    say(std::to_string(n) + " bottle(s) from the server, " + std::to_string(fetched) + " new");
}

void worker() {
    auto next = std::chrono::steady_clock::now();
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lk(S.mu);
            S.wake.wait_until(lk, next, [] { return !S.tasks.empty() || S.sync_now; });
            if (!S.tasks.empty()) task = std::move(S.tasks.front()), S.tasks.pop_front();
        }
        if (task) {
            task();
            continue;
        }
        {
            std::lock_guard<std::mutex> lk(S.mu);
            S.sync_now = false;
        }
        sync();
        next = std::chrono::steady_clock::now() + std::chrono::seconds(120);
    }
}
// (locked)
void start_locked() {
    if (S.running) return;
    S.running = true;
    std::thread(worker).detach();
}
void queue(std::function<void()> task) {
    std::lock_guard<std::mutex> lk(S.mu);
    start_locked();
    if (S.tasks.size() < 32) S.tasks.push_back(std::move(task));
    S.wake.notify_one();
}
}  // namespace

bool available() {
    return g_recomp_bottle_hooks != 0;  // 0: a randomized game whose hooked functions differ
}

static std::atomic<const Cpu*> g_download_thread{nullptr};
void game_downloads_here() { g_download_thread = threads::current(); }
bool on_download_thread() {
    const Cpu* c = threads::current();
    return c && c == g_download_thread.load();
}

bool active_at_launch() {
    static const bool a = active();
    return a;
}

bool active() {
    if (!available()) return false;
    std::lock_guard<std::mutex> lk(S.mu);
    load_locked();
    const bool a = active_locked();
    if (a && !S.running) start_locked(), S.sync_now = true;
    return a;
}

Status status() {
    std::lock_guard<std::mutex> lk(S.mu);
    load_locked();
    return {S.on, S.server, S.secret, S.name, S.message};
}
void set_on(bool on) {
    std::lock_guard<std::mutex> lk(S.mu);
    load_locked();
    S.on = on, S.generation++;
    if (!on) S.cache.clear();
    else S.sync_now = true;
    S.wake.notify_one();
    save_locked();
}
void set_name(const std::string& name) {
    std::lock_guard<std::mutex> lk(S.mu);
    load_locked();
    const std::string n = clean_text(name, kNameChars);
    if (!n.empty()) S.name = n;
    save_locked();
}
bool joined_before(const std::string& address) {
    std::lock_guard<std::mutex> lk(S.mu);
    load_locked();
    return S.known.count(address) != 0;
}

void ask_server(const std::string& address) {
    {
        std::lock_guard<std::mutex> lk(S.mu);
        load_locked();
        S.query = {};
        S.query.busy = true;
        S.query.address = address;
    }
    queue([address] {
        uint8_t pin[32] = {};
        {
            std::lock_guard<std::mutex> lk(S.mu);
            if (auto it = S.known.find(address); it != S.known.end()) from_hex(it->second, pin, 32);
        }
        Session s;
        Query q;
        q.done = true;
        q.address = address;
        q.ok = s.open(address, pin, q.why) && s.info(q.info, q.why);
        if (q.ok) q.fingerprint = to_hex(pin, 32);
        std::lock_guard<std::mutex> lk(S.mu);
        if (S.query.address == address) S.query = q;
    });
}
Query query() {
    std::lock_guard<std::mutex> lk(S.mu);
    return S.query;
}
void join(const std::string& typed) {
    std::string address, fingerprint, secret;
    {
        std::lock_guard<std::mutex> lk(S.mu);
        load_locked();
        if (!S.query.ok || S.query.joining) return;
        address = S.query.address, fingerprint = S.query.fingerprint;
        if (!S.query.info.open) secret = typed;  // a public server gets no secret
        S.query.joining = true;
        S.query.join_why.clear();
    }
    queue([address, fingerprint, secret] {  // nothing is kept unless the server lets us in
        uint8_t pin[32] = {};
        from_hex(fingerprint, pin, 32);
        Session s;
        std::string why;
        const bool ok = s.open(address, pin, why) && auth_install(s, pin, secret, why);
        LOG("[bottles] %s %s%s%s", ok ? "joined" : "can't join", address.c_str(), ok ? "" : ": ", ok ? "" : why.c_str());
        std::lock_guard<std::mutex> lk(S.mu);
        if (!S.query.joining || S.query.address != address) return;  // cancelled meanwhile
        S.query.joining = false;
        if (!ok) {
            S.query.join_why = why;
            return;
        }
        S.query.joined = true;
        S.server = address;
        S.known[address] = fingerprint;
        S.secret = secret;
        S.on = true, S.generation++, S.sync_now = true;
        S.cache.clear();
        S.message.clear();
        save_locked();
    });
}
void cancel_query() {
    std::lock_guard<std::mutex> lk(S.mu);
    S.query = {};
}
void forget(const std::string& address) {
    std::lock_guard<std::mutex> lk(S.mu);
    load_locked();
    S.known.erase(address);
    if (S.server == address) S.server.clear(), S.secret.clear(), S.on = false, S.generation++, S.cache.clear();
    S.query = {};
    S.message.clear();
    save_locked();
}

std::vector<Post> received() {
    std::lock_guard<std::mutex> lk(S.mu);
    std::vector<Post> out;
    if (!active_locked()) return out;
    for (const Post& p : S.cache)
        if (!S.hidden.count(p.author)) out.push_back(p);
    return out;
}
bool image_of(const std::string& id, Bytes& out) {
    std::lock_guard<std::mutex> lk(S.mu);
    for (const Post& p : S.cache)
        if (p.id == id && !p.image.empty()) return out = p.image, true;
    return false;
}
void report(const std::string& id, const std::string& reason) {
    queue([id, reason] {
        Session s;
        std::string why;
        const bool ok = sign_in(s, why) && s.report(id, clean_text(reason, kReasonChars), why);
        if (ok) {
            std::lock_guard<std::mutex> lk(S.mu);
            S.reported.insert(id);
        }
        // (a refused report, e.g. "no such bottle", leaves the list; sign_in drops it if the player is refused)
        say(ok ? "reported to the server's host" : "the report was not sent: " + why);
    });
}
bool reported(const std::string& id) {
    std::lock_guard<std::mutex> lk(S.mu);
    return S.reported.count(id) != 0;
}
void hide_sender(uint32_t author) {
    std::lock_guard<std::mutex> lk(S.mu);
    load_locked();
    S.hidden.insert(author);
    save_locked();
}
int hidden_count() {
    std::lock_guard<std::mutex> lk(S.mu);
    return (int)S.hidden.size();
}
void unhide_all() {
    std::lock_guard<std::mutex> lk(S.mu);
    S.hidden.clear();
    S.sync_now = true;
    S.wake.notify_one();
    save_locked();
}
void yeah(const std::string& id) {
    queue([id] {
        Session s;
        std::string why;
        const bool ok = sign_in(s, why) && s.yeah(id, why);
        say(ok ? "Yeah sent" : "the Yeah was not sent: " + why);
    });
}
void refresh() {
    std::lock_guard<std::mutex> lk(S.mu);
    S.sync_now = true;
    S.wake.notify_one();
}

void send(Post post) {
    queue([post]() mutable {
        {
            std::lock_guard<std::mutex> lk(S.mu);
            post.name = S.name;
        }
        Bytes clean;
        std::string why, id;
        if (!post.image.empty() && sanitize_jpeg(post.image.data(), post.image.size(), clean)) post.image = clean;
        else if (!post.image.empty()) why = "the pictograph can't be read";
        Session s;
        const bool ok = why.empty() && sign_in(s, why) && s.put(post, id, why);
        say(ok ? "bottle sent" : "the bottle was not sent: " + why);
        mods::packages::post_toast(ok ? "Your bottle is on its way." : "The bottle was not sent: " + why);
        std::lock_guard<std::mutex> lk(S.mu);
        S.sent_ready = true, S.sent_ok = ok;
    });
}
bool take_sent(bool& ok) {
    std::lock_guard<std::mutex> lk(S.mu);
    if (!S.sent_ready) return false;
    S.sent_ready = false;
    ok = S.sent_ok;
    return true;
}

}  // namespace mods::bottles
