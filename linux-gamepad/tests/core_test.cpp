// The pieces of wwhd-gamepad that need no network: addresses, text from the network, the pairing file.
#include "deck_hid.h"
#include "layout.h"
#include "link.h"
#include "pad_state.h"
#include "pairing_store.h"
#include "samples.h"
#include "text.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

using namespace gamepad;

static void test_address() {
    Address a;
    assert(parse_address("192.168.1.20", a) && a == (Address{"192.168.1.20", 26770}));
    assert(parse_address(" pc.local:4000 ", a) && a == (Address{"pc.local", 4000}));
    assert(parse_address("[fe80::1%wlan0]:5000", a) && a == (Address{"fe80::1%wlan0", 5000}));
    assert(parse_address("fe80::1", a) && a == (Address{"fe80::1", 26770}));  // a bare IPv6 address keeps its colons
    assert(parse_address("[::1]", a) && a == (Address{"::1", 26770}));
    assert(!parse_address("", a) && !parse_address("  ", a) && !parse_address(":26770", a));
    assert(!parse_address("pc:0", a) && !parse_address("pc:65536", a) && !parse_address("pc:abc", a));
}

static void test_printable() {
    assert(printable("Kan's Mac") == "Kan's Mac");
    assert(printable("caf\xC3\xA9") == "caf\xC3\xA9");                       // UTF-8 kept
    assert(printable("a\x1b[2Jb\n\x7f") == "a[2Jb");                         // escapes and controls dropped
    assert(printable("a\xC2\x9B" "b") == "ab");                              // C1 (CSI) dropped
    assert(printable("x\xE2\x80\xAEy") == "xy");                             // right-to-left override dropped
    assert(printable("\xC0\xAF\xED\xA0\x80\xFF") == "??????");               // overlong, surrogate, bad byte
    assert(printable("\xF0\x9F\x8E\xAE") == "\xF0\x9F\x8E\xAE");             // 4-byte character
    assert(printable("ab\xC3\xA9", 3) == "ab");                              // never cut inside a character
    assert(printable("abc\xE2\x82", 10) == "abc??");                         // truncated sequence
}

static std::string scratch() {
    char t[] = "/tmp/wwhd-gamepad-test.XXXXXX";
    assert(mkdtemp(t));
    return t;
}

static void write_file(const std::string& p, const std::string& text, mode_t mode) {
    std::ofstream(p) << text;
    chmod(p.c_str(), mode);
}

static void test_pairing_store() {
    const std::string base = scratch(), dir = base + "/wwhd-gamepad";
    std::string error;
    remote_pad::Bytes16 id{}, again{}, tok{};
    tok[0] = 0xAB;
    {
        PairingStore s(dir);
        assert(s.load(&error));  // nothing there yet: empty
        assert(s.id(&id, &error) && id != remote_pad::Bytes16{});
        assert(s.set_token("192.168.1.20", tok, &error));
        assert(!s.set_token("bad label/../x", tok, &error));  // not an address: not kept
    }
    struct stat st{};
    assert(stat(dir.c_str(), &st) == 0 && (st.st_mode & 0777) == 0700);
    assert(stat((dir + "/pairing").c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
    {
        PairingStore s(dir);
        assert(s.load(&error) && s.id(&again, &error) && again == id);
        assert(s.token("192.168.1.20") == tok && !s.token("pc.local"));
    }
    // malformed lines are skipped, the rest kept
    write_file(dir + "/pairing", "id nothex\ntoken pc.local 00112233445566778899aabbccddeeff\ntoken a b c d\ngarbage\n", 0600);
    {
        PairingStore s(dir);
        assert(s.load(&error) && s.token("pc.local") && !s.token("a"));
        remote_pad::Bytes16 fresh{};
        assert(s.id(&fresh, &error) && fresh != id);  // the bad id is not used: a new one is made
    }
    // readable by others: refused, not read
    chmod((dir + "/pairing").c_str(), 0644);
    {
        PairingStore s(dir);
        assert(!s.load(&error) && error.find("0600") != std::string::npos && !s.token("pc.local"));
    }
    chmod((dir + "/pairing").c_str(), 0600);
    // a symlink: refused
    const std::string other = base + "/elsewhere";
    write_file(other, "token pc.local 00112233445566778899aabbccddeeff\n", 0600);
    unlink((dir + "/pairing").c_str());
    assert(symlink(other.c_str(), (dir + "/pairing").c_str()) == 0);
    {
        PairingStore s(dir);
        assert(!s.load(&error) && error.find("symbolic link") != std::string::npos && !s.token("pc.local"));
    }
    unlink((dir + "/pairing").c_str());
    // too large: refused
    write_file(dir + "/pairing", std::string(PairingStore::kMaxBytes + 1, '#'), 0600);
    {
        PairingStore s(dir);
        assert(!s.load(&error) && error.find("too large") != std::string::npos);
    }
    // a write that fails keeps the old file as it was (made to fail by the folder's mode, which root writes through)
    write_file(dir + "/pairing", "token pc.local 00112233445566778899aabbccddeeff\n", 0600);
    if (geteuid() != 0) {
        PairingStore s(dir);
        assert(s.load(&error));
        chmod(dir.c_str(), 0500);  // no new file can be made in it
        assert(!s.set_token("pc.local", tok, &error));
        chmod(dir.c_str(), 0700);
        PairingStore t(dir);
        assert(t.load(&error) && t.token("pc.local") != tok && t.token("pc.local"));
    }
    // a write that fails after its temporary file is made leaves no temporary file behind
    unlink((dir + "/pairing").c_str());
    assert(mkdir((dir + "/pairing").c_str(), 0700) == 0);  // the rename onto it fails
    {
        PairingStore s(dir);
        assert(!s.set_token("pc.local", tok, &error));
        const std::string ls = "ls -A '" + dir + "' | grep -c '^.pairing.' > '" + base + "/count'";
        (void)!system(ls.c_str());
        std::ifstream c(base + "/count");
        int n = -1;
        c >> n;
        assert(n == 0);
    }
    rmdir((dir + "/pairing").c_str());
    write_file(dir + "/pairing", "token pc.local 00112233445566778899aabbccddeeff\n", 0600);
    // a directory others can write: refused for saving and for reading
    chmod(dir.c_str(), 0777);
    {
        PairingStore s(dir);
        assert(!s.set_token("pc.local", tok, &error) && error.find("alone") != std::string::npos);
        PairingStore r(dir);
        error.clear();
        assert(!r.load(&error) && error.find("alone") != std::string::npos && !r.token("pc.local"));
    }
    chmod(dir.c_str(), 0700);
    // the folder it is in may be group-writable or a link (umask 002, a dotfile manager's ~/.config)
    {
        const std::string real = base + "/real-config", link = base + "/config-link";
        assert(mkdir(real.c_str(), 0775) == 0 && chmod(real.c_str(), 0775) == 0);
        assert(symlink(real.c_str(), link.c_str()) == 0);
        PairingStore g(real + "/wwhd-gamepad"), l(link + "/wwhd-gamepad-2");
        assert(g.set_token("pc.local", tok, &error) && l.set_token("pc.local", tok, &error));
        PairingStore missing(base + "/not-yet/deeper/wwhd-gamepad");  // and they are made when missing
        assert(missing.set_token("pc.local", tok, &error));
        write_file(base + "/a-file", "", 0600);  // one that is not a folder: refused, with the reason
        PairingStore blocked(base + "/a-file/wwhd-gamepad");
        assert(!blocked.set_token("pc.local", tok, &error) && error.find(base + "/a-file") != std::string::npos);
    }
    // at most kMaxTokens, the oldest forgotten
    {
        PairingStore s(dir);
        assert(s.load(&error));
        for (size_t i = 0; i <= PairingStore::kMaxTokens; i++) assert(s.set_token("h" + std::to_string(i), tok, &error));
        assert(!s.token("pc.local") && !s.token("h0") && s.token("h64"));  // in memory too, not only on reading back
        PairingStore t(dir);
        assert(t.load(&error) && !t.token("pc.local") && !t.token("h0") && t.token("h1") && t.token("h64"));
    }
    // where it lives: XDG_CONFIG_HOME only when absolute, else HOME's .config
    setenv("XDG_CONFIG_HOME", "/x/cfg", 1);
    setenv("HOME", "/home/u", 1);
    assert(PairingStore::default_dir() == "/x/cfg/wwhd-gamepad");
    setenv("XDG_CONFIG_HOME", "relative/cfg", 1);
    assert(PairingStore::default_dir() == "/home/u/.config/wwhd-gamepad");
    setenv("HOME", "relative", 1);
    assert(!PairingStore::default_dir());
    std::string cmd = "rm -rf '" + base + "'";
    assert(system(cmd.c_str()) == 0);
}

// a Steam Deck state report (deck_hid.h), as recorded on an Ally X
struct Report {
    uint8_t b[64] = {1, 0, 9, 64};
    Report& packet(uint32_t p) { memcpy(b + 4, &p, 4); return *this; }
    Report& button(int bit) { b[8 + bit / 8] |= uint8_t(1 << (bit % 8)); return *this; }
    Report& i16(int off, int16_t v) { memcpy(b + off, &v, 2); return *this; }
    DeckReport parse() const { return *parse_deck_report(b, sizeof b); }
};

static bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

static void test_deck_report() {
    Report r;
    assert(parse_deck_report(r.b, 64));
    uint8_t longer[65] = {};
    memcpy(longer, r.b, 64);
    assert(!parse_deck_report(r.b, 63) && !parse_deck_report(longer, 65));
    uint8_t bad[64];
    memcpy(bad, r.b, 64);
    bad[2] = 1;  // another report type
    assert(!parse_deck_report(bad, 64));
    memcpy(bad, r.b, 64);
    bad[0] = 2;  // another report version
    assert(!parse_deck_report(bad, 64));
    // the buttons by the bits recorded on the Ally (STEAMDECK_*)
    const std::pair<int, uint32_t> map[] = {{7, remote_pad::kA}, {5, remote_pad::kB}, {6, remote_pad::kX}, {4, remote_pad::kY},
        {3, remote_pad::kLB}, {2, remote_pad::kRB}, {22, remote_pad::kL3}, {26, remote_pad::kR3}, {14, remote_pad::kMenu},
        {12, remote_pad::kOptions}, {13, remote_pad::kHome}, {8, remote_pad::kDUp}, {11, remote_pad::kDDown},
        {10, remote_pad::kDLeft}, {9, remote_pad::kDRight}};
    for (const auto& [bit, b] : map) {
        remote_pad::Input in;
        deck_controls(Report().button(bit).parse(), in);
        assert(in.controller && in.buttons == b);
    }
    // Steam's own (Quick Access 50), the back buttons (41, 42), the digital triggers (0, 1): not sent
    remote_pad::Input in;
    deck_controls(Report().button(50).button(41).button(42).button(0).button(1).parse(), in);
    assert(in.buttons == 0);
    // sticks +y up as the protocol, -32768 within -1; triggers 0..32767
    deck_controls(Report().i16(48, 32767).i16(50, -32768).i16(52, -16384).i16(54, 16384).i16(44, 32767).i16(46, -1).parse(), in);
    assert(near(in.lx, 1) && near(in.ly, -1) && near(in.rx, -0.5f) && near(in.ry, 0.5f));
    assert(near(in.lt, 1) && near(in.rt, 1));  // (an out-of-range raw value is held at full)
    assert(in.ly >= -1.0f && in.ly <= -0.999f);  // never past -1
    deck_controls(Report().i16(44, -20000).parse(), in);
    assert(in.lt <= 1.0f && in.lt > 0.999f);
    // motion: 16384 = 1 g, 16.384 = 1 deg/s; the Ally's y axis turned, for both sensors
    float g[3], a[3];
    const float deg = 3.14159265f / 180;
    const DeckReport m = Report().i16(24, 0).i16(26, -16384).i16(28, 16384).i16(30, 1638).i16(32, 819).i16(34, -1638).parse();
    deck_motion(m, false, g, a);
    assert(near(a[0], 0) && near(a[1], -9.80665f, 1e-2f) && near(a[2], 9.80665f, 1e-2f));
    assert(near(g[0], 100 * deg) && near(g[1], 50 * deg) && near(g[2], -100 * deg));
    deck_motion(m, true, g, a);
    assert(near(a[0], 0) && near(a[1], 9.80665f, 1e-2f) && near(a[2], 9.80665f, 1e-2f));
    assert(near(g[0], 100 * deg) && near(g[1], -50 * deg) && near(g[2], -100 * deg));
}

static void test_pad_state() {
    PadState pad;
    pad.set_deck_device("ROG Ally X Controller", true);
    remote_pad::Input in;
    pad.read(in);
    assert(!in.controller && !in.motion && pad.info().name.empty());
    assert(pad.deck(Report().packet(7).button(7).i16(48, 16384).i16(26, 16384).parse(), 1000));  // first: changed
    pad.read(in);
    assert(in.controller && in.buttons == remote_pad::kA && near(in.lx, 0.5f));
    assert(in.motion && in.motion_ns == 1000 && in.quarter_turns == 0 && near(in.accel[1], -9.80665f, 1e-2f));  // flipped
    assert(pad.info().name == "ROG Ally X Controller" && pad.info().faces[0] == "Button A");
    // the same report again: its motion went out already
    pad.read(in);
    assert(!in.motion && in.buttons == remote_pad::kA);
    assert(!pad.deck(Report().packet(8).button(7).i16(48, 16384).i16(24, 999).parse(), 1500));  // motion only: no change
    pad.read(in);
    assert(in.motion && in.motion_ns == 1500);
    assert(pad.deck(Report().packet(9).parse(), 2000));  // A let go, stick back: changed
    // any one control moving is a change
    for (const int off : {48, 50, 52, 54, 44, 46}) {
        PadState p;
        p.deck(Report().packet(1).parse(), 1);
        assert(p.deck(Report().packet(2).i16(off, 1000).parse(), 2));
    }
    pad.read(in);
    assert(in.motion && in.motion_ns == 2000);
    // an attached gamepad too: buttons together, each stick from the one pushed further; its name shown
    remote_pad::Input ext;
    ext.controller = true;
    ext.buttons = remote_pad::kB;
    ext.lx = -0.2f;
    ext.rx = 0.9f;
    pad.deck(Report().packet(10).button(7).i16(48, 16384).parse(), 3000);
    pad.sdl(ext, "Xbox pad");
    pad.read(in);
    assert(in.buttons == (remote_pad::kA | remote_pad::kB) && near(in.lx, 0.5f) && near(in.rx, 0.9f));
    assert(pad.info().name == "Xbox pad");
    pad.sdl(std::nullopt, "");
    assert(pad.info().name == "ROG Ally X Controller");
    // the finger on the screen, held within 0..1
    pad.touch(true, 1.4f, -0.1f);
    pad.read(in);
    assert(in.touch && in.tx == 1.0f && in.ty == 0.0f);
    pad.touch(false, 0.5f, 0.5f);
    pad.read(in);
    assert(!in.touch && in.tx == 0 && in.ty == 0);
    // the handheld's device goes away with A held: A is let go, and a report after it is taken again
    pad.read(in);
    assert(in.buttons == remote_pad::kA && in.controller);
    pad.deck_lost();
    pad.read(in);
    assert(in.buttons == 0 && !in.controller && in.lx == 0 && !in.motion);
    assert(pad.deck(Report().packet(10).button(7).parse(), 4000));  // the same packet number: changed, sent
    pad.read(in);
    assert(in.buttons == remote_pad::kA && in.motion && in.motion_ns == 4000);
}

static void test_layout() {
    // a 16:10 handheld (1920 x 1200) with a 40 px bar: as wide as the screen, GamePad-shaped, centred below the bar
    Rect a = fit_gamepad(1920, 1200, 40);
    assert(near(a.w, 1920) && near(a.h, 1920 / kGamePadAspect) && a.y >= 40 && near(a.x, 0));
    assert(near(a.y + a.h / 2, 40 + (1200 - 40) / 2.0f));
    // a wide window: as high as the room below the bar
    a = fit_gamepad(3000, 840, 40);
    assert(near(a.h, 800) && near(a.w, 800 * kGamePadAspect) && near(a.y, 40) && near(a.x + a.w / 2, 1500));
    // touches as the GamePad's, held at the edges
    float tx, ty;
    to_gamepad({100, 50, 854, 480}, 100 + 427, 50 + 120, &tx, &ty);
    assert(near(tx, 0.5f) && near(ty, 0.25f));
    to_gamepad({100, 50, 854, 480}, 0, 9999, &tx, &ty);
    assert(tx == 0 && ty == 1);
    // a click is a touch off a handheld, and on one only under gamescope (Game Mode turns fingers into clicks)
    assert(mouse_touches(false, false) && mouse_touches(false, true) && mouse_touches(true, true));
    assert(!mouse_touches(true, false));
    // the keypad: 1-9, Delete, 0, New code in four rows of three
    Keypad k{{0, 0, 300, 400}};
    assert(k.hit(50, 50) == 0 && k.hit(250, 50) == 2 && k.hit(150, 350) == Keypad::kZero && k.hit(250, 350) == Keypad::kNewCode);
    assert(k.hit(-1, 50) == -1 && k.hit(150, 401) == -1);
    assert(std::string(Keypad::label(Keypad::kZero)) == "0" && std::string(Keypad::label(4)) == "5");
    // the code goes out with its sixth digit; Delete takes one back until then; nothing more after it
    CodeEntry c;
    for (int key : {0, 1, 2, 3, 4}) assert(!c.press(key));
    assert(c.digits == "12345");
    assert(!c.press(Keypad::kDelete) && c.digits == "1234");
    assert(!c.press(Keypad::kNewCode) && c.digits == "1234");
    assert(!c.press(Keypad::kZero) && c.press(8) && c.digits == "123409");
    assert(!c.press(0) && !c.press(Keypad::kDelete) && c.digits == "123409");  // sent: held until the answer
    c.clear();
    assert(c.digits.empty());
}

static void test_samples() {
    Samples s;
    assert(s.drain({50}) == "none");
    for (int i = 1; i <= 100; i++) s.add(int64_t(i) * 1'000'000);  // 1..100 ms
    assert(s.drain({50, 95}) == "p50 50.00 p95 95.00 max 100.00 ms (n 100)");
    assert(s.drain({50}) == "none");  // drained
    s.add(1'500'000);
    assert(s.drain({50, 99}) == "p50 1.50 p99 1.50 max 1.50 ms (n 1)");
}

int main() {
    test_address();
    test_printable();
    test_pairing_store();
    test_deck_report();
    test_pad_state();
    test_layout();
    test_samples();
    puts("gamepad_core_test: ok");
    return 0;
}
