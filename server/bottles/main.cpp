// SPDX-License-Identifier: MPL-2.0
// wwhd-bottle-server [--config FILE] [command]
#include <atomic>
#include <csignal>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "server.h"

using namespace bottles;
using namespace bottles::server;

namespace {
std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }

const char kUsage[] =
    "wwhd-bottle-server [--config bottle-server.conf] COMMAND\n"
    "  init              write an example config\n"
    "  run               serve (the default)\n"
    "  add NAME TEXT [PICTURE.jpg] [PLACE]   put a bottle of your own on the server\n"
    "  list [pending|reported]\n"
    "  show ID           one bottle; its picture is written to ID.jpg in the current folder\n"
    "  approve ID|all    let others see a waiting bottle\n"
    "  delete ID\n"
    "  ban ID            ban the sender of a bottle (key and address) and delete their bottles\n"
    "  bans\n"
    "  unban KEY|ADDRESS\n";

void print(const Stored& s) {
    char when[32];
    const time_t t = (time_t)s.post.date;
    std::strftime(when, sizeof when, "%Y-%m-%d %H:%M", std::localtime(&t));
    std::printf("%s  %s  %s  reports:%zu yeah:%u  %s (%s)%s  %s\n", s.post.id.c_str(), when,
                s.approved ? "shown  " : "waiting", s.reports.size(), s.post.yeahs, s.post.name.c_str(), s.ip.c_str(),
                s.image_size ? " [picture]" : "", s.post.text.c_str());
}
}  // namespace

int main(int argc, char** argv) {
    std::string config = "bottle-server.conf";
    std::vector<std::string> a(argv + 1, argv + argc);
    if (a.size() >= 2 && a[0] == "--config") config = a[1], a.erase(a.begin(), a.begin() + 2);
    const std::string cmd = a.empty() ? "run" : a[0], arg = a.size() > 1 ? a[1] : "";
    if (cmd == "init") {
        if (std::filesystem::exists(config)) return std::fprintf(stderr, "%s exists\n", config.c_str()), 1;
        std::ofstream(config) << kExampleConfig;
        std::printf("wrote %s: set the name, contact, rules and secret\n", config.c_str());
        return 0;
    }
    std::ifstream f(config);
    if (!f) return std::fprintf(stderr, "can't read %s (make one with: init)\n%s", config.c_str(), kUsage), 1;
    Config c;
    std::string why;
    if (!parse_config(std::string(std::istreambuf_iterator<char>(f), {}), c, why))
        return std::fprintf(stderr, "%s: %s\n", config.c_str(), why.c_str()), 1;
    // a relative data folder is next to the config file, wherever the program is started from
    if (std::filesystem::path(c.data).is_relative())
        c.data = (std::filesystem::path(config).parent_path() / c.data).string();
    if (cmd == "run") {
        Server s;
        if (!s.start(c, why)) return std::fprintf(stderr, "%s\n", why.c_str()), 1;
        std::signal(SIGINT, on_signal);
        std::signal(SIGTERM, on_signal);
        std::printf("serving on port %u (%s%s), server key %.16s...\n", s.port(), c.open ? "public" : "private",
                    c.needs_approval() ? ", new bottles wait for approval" : "", s.key_hex().c_str());
        std::fflush(stdout);
        s.run(g_stop);
        return 0;
    }
    Store store;
    if (!store.open(c, why)) return std::fprintf(stderr, "%s\n", why.c_str()), 1;
    Store::Lock lock(store);
    Stored s;
    if (cmd == "list") {
        for (const Stored& p : store.heads()) {
            if ((arg == "pending" && p.approved) || (arg == "reported" && p.reports.empty())) continue;
            print(p);
        }
        return 0;
    }
    if (cmd == "add") {
        if (a.size() < 3) return std::fprintf(stderr, "%s", kUsage), 1;
        s.post.name = a[1];
        s.post.text = a[2];
        if (a.size() > 4) s.post.topic = a[4];
        if (a.size() > 3 && !a[3].empty()) {
            std::ifstream in(a[3], std::ios::binary);
            const Bytes raw((std::istreambuf_iterator<char>(in)), {});
            if (!sanitize_jpeg(raw.data(), raw.size(), s.post.image))
                return std::fprintf(stderr, "the picture must be a baseline (not progressive) JPEG of at most %dx%d\n", kImageWidthMax, kImageHeightMax), 1;
        }
        Bytes wire;
        encode_submission(s.post, wire);
        online::proto::Reader r(wire);
        Post check;
        if (!decode_submission(r, check))
            return std::fprintf(stderr, "name: 1-%d characters; text: at most %d\n", kNameChars, kTextChars), 1;
        uint8_t rnd[8];
        online::proto::crypto::random_bytes(rnd, sizeof rnd);
        s.post.id = to_hex(rnd, sizeof rnd);
        s.post.date = (uint64_t)std::time(nullptr);
        s.post.author = author_of(s.key);  // the host's own: no player's key
        s.approved = true;
        s.ip = "host";
        if (!store.save(s)) return std::fprintf(stderr, "can't store it\n"), 1;
        std::printf("added %s\n", s.post.id.c_str());
        return 0;
    }
    if (cmd == "bans") {
        for (const auto& l : store.bans()) std::printf("%s\n", l.c_str());
        return 0;
    }
    if (cmd == "unban") return store.unban(arg) ? 0 : (std::fprintf(stderr, "not banned\n"), 1);
    if (cmd == "approve" && arg == "all") {
        for (const Stored& h : store.heads()) {
            Stored p;
            if (!h.approved && store.load(h.post.id, p)) p.approved = true, store.save(p), print(p);
        }
        return 0;
    }
    if (cmd == "show" || cmd == "approve" || cmd == "delete" || cmd == "ban") {
        if (!store.load(arg, s)) return std::fprintf(stderr, "no such bottle\n"), 1;
        if (cmd == "show") {
            print(s);
            std::printf("place: %s\nsender key: %s\n", s.post.topic.c_str(), to_hex(s.key, 32).c_str());
            for (const auto& r : s.reports) std::printf("report: %s\n", r.reason.c_str());
            if (!s.post.image.empty())
                std::ofstream(s.post.id + ".jpg", std::ios::binary)
                    .write((const char*)s.post.image.data(), (std::streamsize)s.post.image.size());
        } else if (cmd == "approve") {
            s.approved = true;
            store.save(s);
        } else if (cmd == "delete") {
            store.remove(arg);
        } else if (s.ip == "host") {
            return std::fprintf(stderr, "that is a bottle you added yourself; use delete\n"), 1;
        } else {
            store.ban("key", to_hex(s.key, 32));
            store.ban("ip", s.ip);
            int n = 0;
            for (const Stored& p : store.heads())
                if (to_hex(p.key, 32) == to_hex(s.key, 32)) n += store.remove(p.post.id);
            std::printf("banned %s and %s; deleted %d bottle(s)\n", to_hex(s.key, 32).c_str(), s.ip.c_str(), n);
        }
        return 0;
    }
    std::fprintf(stderr, "%s", kUsage);
    return 1;
}
