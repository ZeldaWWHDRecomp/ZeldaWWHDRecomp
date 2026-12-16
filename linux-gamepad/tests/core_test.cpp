// The pieces of wwhd-gamepad that need no network: addresses, text from the network, the pairing file.
#include "link.h"
#include "pairing_store.h"
#include "text.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cassert>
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
    // a write that fails keeps the old file as it was
    write_file(dir + "/pairing", "token pc.local 00112233445566778899aabbccddeeff\n", 0600);
    {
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
    // a directory others can write: refused for saving
    chmod(dir.c_str(), 0777);
    {
        PairingStore s(dir);
        assert(!s.set_token("pc.local", tok, &error) && error.find("alone") != std::string::npos);
    }
    chmod(dir.c_str(), 0700);
    // the folder it is in may be group-writable or a link (umask 002, a dotfile manager's ~/.config)
    {
        const std::string real = base + "/real-config", link = base + "/config-link";
        assert(mkdir(real.c_str(), 0775) == 0 && chmod(real.c_str(), 0775) == 0);
        assert(symlink(real.c_str(), link.c_str()) == 0);
        PairingStore g(real + "/wwhd-gamepad"), l(link + "/wwhd-gamepad-2");
        assert(g.set_token("pc.local", tok, &error) && l.set_token("pc.local", tok, &error));
        PairingStore missing(base + "/not-yet/wwhd-gamepad");  // and is made when missing
        assert(missing.set_token("pc.local", tok, &error));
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

int main() {
    test_address();
    test_printable();
    test_pairing_store();
    puts("gamepad_core_test: ok");
    return 0;
}
