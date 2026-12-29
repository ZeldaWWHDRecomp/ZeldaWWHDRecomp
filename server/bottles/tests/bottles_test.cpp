// SPDX-License-Identifier: MPL-2.0
// Unit, server and fuzz tests of the Tingle Bottle server and client code. Argument: a folder for scratch data.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <thread>

#include "../../../runtime/src/bottles/client.h"
#include "../server.h"

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "../../../runtime/third_party/stb/stb_image_write.h"

using namespace bottles;
using online::proto::Reader;
using online::proto::crypto::Identity;

static int g_fails;
#define CHECK(x) \
    do { if (!(x)) std::printf("FAIL line %d: %s\n", __LINE__, #x), g_fails++; } while (0)

static Bytes jpeg(int w, int h) {
    std::vector<uint8_t> px((size_t)w * h * 3);
    for (size_t i = 0; i < px.size(); i++) px[i] = (uint8_t)(i / 7);
    Bytes out;
    stbi_write_jpg_to_func([](void* to, void* d, int n) {
        auto* o = static_cast<Bytes*>(to);
        o->insert(o->end(), (uint8_t*)d, (uint8_t*)d + n);
    }, &out, w, h, 3, px.data(), 80);
    return out;
}

static void units() {
    CHECK(valid_text("Tetra \xC3\xA9", 10));
    CHECK(!valid_text("eleven char", 10));
    CHECK(!valid_text("a\nb", 10));
    CHECK(!valid_text("\xC0\xAF", 10));          // overlong
    CHECK(!valid_text("\xE2\x80\xAE", 10));      // right-to-left override
    CHECK(!valid_text("\xF0\x9F\x99\x82", 10));  // outside the basic plane
    CHECK(clean_text("a\tbcdefghijklm", 10) == "abcdefghij");
    CHECK(!valid_id("../x") && !valid_id("") && valid_id("0a9f"));
    Bytes out;
    const Bytes ok = jpeg(320, 180), wide = jpeg(1200, 200);
    CHECK(sanitize_jpeg(ok.data(), ok.size(), out) && !out.empty());
    CHECK(!sanitize_jpeg(wide.data(), wide.size(), out) && out.empty());
    const uint8_t png[] = {0x89, 'P', 'N', 'G', 0, 0, 0, 0};
    CHECK(!sanitize_jpeg(png, sizeof png, out));
    std::string h;
    uint16_t port;
    CHECK(parse_address("example.org", h, port) && port == kDefaultPort);
    CHECK(parse_address("10.0.0.2:99", h, port) && port == 99);
    CHECK(!parse_address("a b", h, port) && !parse_address("x:0", h, port) && !parse_address("x:70000", h, port));

    server::Config c;
    std::string why;
    CHECK(!server::parse_config(server::kExampleConfig, c, why));  // the example's secret must be changed
    c = {};
    CHECK(server::parse_config("secret = abcdefghijkl\n", c, why) && !c.needs_approval());
    CHECK(server::parse_config("\xEF\xBB\xBFsecret = abcdefghijkl\n", c, why));  // a byte order mark
    c = {};
    CHECK(server::parse_config("open = true\ncontact = me\n", c, why) && c.needs_approval());
    c = {};
    CHECK(!server::parse_config("open = true\n", c, why));
    c = {};
    CHECK(!server::parse_config("secret = abcdefghijkl\nbogus = 1\n", c, why));
}

// every decoder of data from the network, on random bytes and on damaged valid messages
static void fuzz() {
    std::mt19937 rng(1154);
    Post p;
    p.id = "0123abcd", p.name = "Link", p.text = "hi", p.topic = "Windfall", p.author = 7, p.date = 1000;
    p.image = jpeg(64, 48);
    Bytes post, list;
    encode_post(p, post);
    encode_list({{"ab", 1, 2}, {"cd", 3, 4}}, list);
    const Bytes seeds[] = {post, list, p.image};
    int accepted = 0;
    for (int i = 0; i < 60000; i++) {
        Bytes b = seeds[i % 3];
        if (i % 10 == 0) {
            b.assign(rng() % 600, 0);
            for (auto& v : b) v = (uint8_t)rng();
        } else {
            for (int k = 1 + rng() % 8; k; k--) b[rng() % b.size()] = (uint8_t)rng();
            if (rng() % 4 == 0) b.resize(rng() % (b.size() + 1));
        }
        Reader r1(b), r2(b), r3(b);
        Post got;
        std::vector<ListEntry> l;
        ServerInfo info;
        Bytes clean;
        if (decode_post(r1, got)) {
            accepted++;
            CHECK(valid_text(got.name, kNameChars) && valid_text(got.text, kTextChars) && got.image.size() <= kImageInMax);
        }
        if (decode_list(r2, l)) CHECK(l.size() <= kListMax);
        decode_info(r3, info);
        if (sanitize_jpeg(b.data(), b.size(), clean)) CHECK(clean.size() <= kImageMax);
    }
    std::printf("fuzz: 60000 inputs, %d posts accepted\n", accepted);
}

static void live(const std::string& scratch, bool open) {
    const std::string data = scratch + "/bottle-test-" + (open ? "open" : "private");
    std::filesystem::remove_all(data);
    server::Config c;
    c.data = data, c.port = 0, c.listen = "127.0.0.1", c.open = open, c.secret = open ? "" : "correct horse battery";
    c.contact = "host", c.rules = "be kind", c.posts_per_hour = 2, c.new_keys_per_ip_per_day = 3;
    server::Server s;
    std::string why;
    CHECK(s.start(c, why));
    std::atomic<bool> stop{false};
    std::thread t([&] { s.run(stop); });
    const std::string addr = "127.0.0.1:" + std::to_string(s.port());
    uint8_t pin[32] = {};
    const Identity alice = Identity::generate(), bob = Identity::generate();
    Post p;
    p.name = "Alice", p.text = "Hello from the sea", p.topic = "Windfall", p.image = jpeg(320, 180);
    std::string id;
    {
        Session a;
        ServerInfo info;
        CHECK(a.open(addr, pin, why));
        CHECK(a.info(info, why) && info.open == open && info.approval == open && info.rules == "be kind");
        std::vector<ListEntry> l;
        CHECK(!a.list(l, why));  // nothing before signing in
    }
    {
        Session a;
        CHECK(a.open(addr, pin, why));
        if (!open) {
            CHECK(!a.auth(alice, "wrong secret!!", why) && a.refused() && why == "wrong join secret");
            CHECK(a.open(addr, pin, why));
        }
        CHECK(a.auth(alice, c.secret, why));
        CHECK(a.put(p, id, why) && valid_id(id));
        std::vector<ListEntry> l;
        CHECK(a.list(l, why) && l.empty());  // not one's own
        Post bad = p;
        bad.image = {0xFF, 0xD8, 1, 2, 3};
        CHECK(!a.put(bad, id, why) || (std::printf("bad picture taken\n"), false));
    }
    server::Store store;
    CHECK(store.open(c, why));
    Session b;
    CHECK(b.open(addr, pin, why) && b.auth(bob, c.secret, why));
    std::vector<ListEntry> l;
    CHECK(b.list(l, why));
    if (open) {
        CHECK(l.empty());  // waits for the host
        for (auto x : store.all()) x.approved = true, store.save(x);
        CHECK(b.list(l, why));
    }
    CHECK(l.size() == 1);
    if (l.size() == 1) {
        Post got;
        CHECK(b.get(l[0].id, got, why) && got.name == "Alice" && got.text == p.text && !got.image.empty() && got.author);
        CHECK(b.yeah(got.id, why) && b.yeah(got.id, why) && b.report(got.id, "rude", why));
        server::Stored st;
        CHECK(store.load(got.id, st) && st.post.yeahs == 1 && st.reports.size() == 1 && st.reports[0].reason == "rude");
        CHECK(!b.get("../bans.txt", got, why));
        // banning
        store.ban("key", to_hex(st.key, 32));
        Session a;
        CHECK(a.open(addr, pin, why) && !a.auth(alice, c.secret, why) && a.refused());
    }
    // rate limit: two posts an hour
    {
        Session x;
        std::string i2;
        CHECK(x.open(addr, pin, why) && x.auth(bob, c.secret, why));
        CHECK(x.put(p, i2, why) && x.put(p, i2, why) && !x.put(p, i2, why));
    }
    if (open) {  // only three new keys a day from one address, and asking again doesn't help
        Session x;
        const Identity fourth = Identity::generate(), third = Identity::generate();
        CHECK(x.open(addr, pin, why) && x.auth(third, c.secret, why));
        CHECK(x.open(addr, pin, why) && !x.auth(fourth, c.secret, why));
        CHECK(x.open(addr, pin, why) && !x.auth(fourth, c.secret, why));
        CHECK(x.open(addr, pin, why) && x.auth(bob, c.secret, why));
    }
    {  // another server's key is refused
        uint8_t other[32] = {1};
        Session x;
        CHECK(!x.open(addr, other, why));
    }
    stop = true;
    t.join();
    std::filesystem::remove_all(data);
}

int main(int argc, char** argv) {
    units();
    fuzz();
    live(argc > 1 ? argv[1] : ".", false);
    live(argc > 1 ? argv[1] : ".", true);
    std::printf(g_fails ? "%d check(s) failed\n" : "all bottle tests passed\n", g_fails);
    return g_fails != 0;
}
