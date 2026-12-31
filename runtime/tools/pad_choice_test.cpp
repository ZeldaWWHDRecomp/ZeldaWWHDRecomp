// SPDX-License-Identifier: MPL-2.0
// platform/pad_choice.h: which controller a copy of the game reads (two copies on one computer).
#include "platform/pad_choice.h"

#include <cstdio>
#include <cstdlib>

using namespace pad_choice;

#define CHECK(x) \
    do { \
        if (!(x)) { \
            fprintf(stderr, "pad_choice_test:%d: %s\n", __LINE__, #x); \
            return 1; \
        } \
    } while (0)

static Device pad(uint64_t id, const char* guid, const char* name, const char* serial = "", const char* path = "") {
    return {id, guid, name, serial, path};
}
static void set_env(const char* v) {
#ifdef _WIN32
    _putenv_s("WWHD_CONTROLLER", v);
#else
    if (*v) setenv("WWHD_CONTROLLER", v, 1);
    else unsetenv("WWHD_CONTROLLER");
#endif
}

int main() {
    // the text form
    const Spec round = parse(encode({"g1", "Pad; one", "aa:bb", "/dev/x=1", true}));
    CHECK(round.guid == "g1" && round.name == "Pad, one" && round.serial == "aa:bb" && round.path == "/dev/x=1" && round.ask);
    CHECK(parse("Xbox Wireless Controller").name == "Xbox Wireless Controller");
    CHECK(parse("").empty());

    // nothing chosen: every pad
    Selector s;
    const Device a = pad(1, "xb", "Xbox", "", "p1"), b = pad(2, "xb", "Xbox", "", "p2"), c = pad(3, "ps", "DualSense", "AA"),
                 d = pad(4, "ps", "DualSense", "BB");
    CHECK(s.update({a, b}) == State::kAll && s.uses(1) && s.uses(2) && !s.restricted());

    // two identical pads with serials: always the right one, whatever the order, path or connection
    s.set(spec_of(c, {c, d}));
    CHECK(!s.spec().ask);
    CHECK(s.update({d, c}) == State::kBound && s.uses(3) && !s.uses(4));
    CHECK(s.update({d}) == State::kWaiting && !s.uses(4));  // the other player's pad is never taken
    CHECK(s.update({d, pad(9, "ps-usb", "DualSense", "AA")}) == State::kBound && s.uses(9));

    // identical pads without serials, the path tells them apart (the second copy, started while both are on)
    s.set(spec_of(b, {a, b}));
    CHECK(s.spec().ask);
    CHECK(s.update({a, b}) == State::kBound && s.uses(2) && !s.uses(1));
    // unplugged: the other pad stays ignored; the same model coming back asks (ask) instead of guessing
    CHECK(s.update({a}) == State::kWaiting && !s.uses(1));
    const Device b2 = pad(7, "xb", "Xbox", "", "p3");
    CHECK(s.update({a, b2}) == State::kAsk && !s.uses(7) && !s.uses(1));
    CHECK(s.claim(7, {a, b2}) && s.uses(7));  // L + R held on it

    // one pad of its model (no ask): a reconnect with a new path binds again by itself
    s.set(spec_of(a, {a, c}));
    CHECK(!s.spec().ask);
    CHECK(s.update({a, c}) == State::kBound && s.uses(1));
    CHECK(s.update({c}) == State::kWaiting);
    CHECK(s.update({c, b2}) == State::kBound && s.uses(7));
    // a second, identical pad that was already connected when ours left is not taken over
    s.set(parse("guid=xb;name=Xbox;path=p1"));
    CHECK(s.update({a, b}) == State::kBound && s.uses(1));
    CHECK(s.update({b}) == State::kWaiting && !s.uses(2));
    CHECK(s.update({b, b2}) == State::kBound && s.uses(7) && !s.uses(2));

    // names only (the macOS app): two identical pads wait for L + R
    s.set(parse("name=Xbox;ask=1"));
    const Device m1 = pad(11, "", "Xbox"), m2 = pad(12, "", "Xbox"), other = pad(13, "", "Pro Controller");
    CHECK(s.update({}) == State::kWaiting);
    CHECK(s.update({m1}) == State::kAsk && !s.uses(11));  // pads arrive one by one at start
    CHECK(s.update({m1, m2, other}) == State::kAsk);
    CHECK(!s.claim(13, {m1, m2, other}));  // another model
    CHECK(s.claim(12, {m1, m2, other}) && s.uses(12) && !s.uses(11));
    CHECK(s.update({m1, m2}) == State::kBound && s.uses(12));
    // a name without ask: one is taken, several ask
    s.set(parse("Xbox"));
    CHECK(s.update({m1, m2}) == State::kAsk);
    s.set(parse("Xbox"));
    CHECK(s.update({m1, other}) == State::kBound && s.uses(11) && !s.uses(13));
    // picked in this process: that very pad, also among identical ones
    s.set(spec_of(m2, {m1, m2}), 12);
    CHECK(s.update({m1, m2}) == State::kBound && s.uses(12) && !s.uses(11));

    // precedence: session over WWHD_CONTROLLER over the setting
    set_env("");
    CHECK(update("", {m1, other}).state() == State::kAll && !restricted());
    CHECK(update("Xbox", {m1, other}).uses(11) && restricted());
    set_env("Pro Controller");
    CHECK(update("Xbox", {m1, other}).uses(13));
    set_session("Xbox", 11);
    CHECK(update("Xbox", {m1, other}).uses(11));
    set_session("");
    CHECK(update("Xbox", {m1, other}).uses(13));
    set_env("");
    CHECK(update("", {m1, other}).state() == State::kAll && !restricted());

    puts("pad_choice_test: ok");
    return 0;
}
