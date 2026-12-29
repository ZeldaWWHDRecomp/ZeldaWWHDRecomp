// SPDX-License-Identifier: MPL-2.0
// message_fallback.h (#740): which labels get a stand-in and the stand-in's text (leading codes kept, the line,
// a terminator).
#include "mods/message_fallback.h"

#include <cassert>
#include <iostream>

namespace mf = mods::message_fallback;
using Bytes = std::vector<uint8_t>;
namespace {
void put(Bytes& b, std::initializer_list<uint16_t> units) {
    for (uint16_t u : units) b.push_back(uint8_t(u >> 8)), b.push_back(uint8_t(u));
}
size_t line_units() {
    size_t n = 0;
    while (mf::kLine[n]) n++;
    return n;
}
}  // namespace

int main() {
    assert(mf::numeric("00165") && mf::numeric("9") && !mf::numeric("") && !mf::numeric("T_Main") && !mf::numeric("x0122"));
    // the Green Rupee's get message: {1.0} (no parameters) then text
    Bytes rupee;
    put(rupee, {0x0E, 1, 0, 0, 'Y', 'o', 'u'});
    assert(mf::leading_codes(rupee) == 8);
    Bytes t = mf::text(rupee);
    assert(t.size() == 8 + 2 * line_units() + 2);
    assert(Bytes(t.begin(), t.begin() + 8) == Bytes(rupee.begin(), rupee.begin() + 8));
    assert(t[8] == 0 && t[9] == '(' && t[t.size() - 1] == 0 && t[t.size() - 2] == 0);
    // two tags (one with 2 bytes of parameters) and an end tag
    Bytes codes;
    put(codes, {0x0E, 0, 3, 2, 0xFFFF, 0x0F, 0, 3, 0x0E, 1, 6, 0, 'A'});
    assert(mf::leading_codes(codes) == 10 + 6 + 8);
    // no codes, a cut tag, too many codes: never past the text or kPrefixRoom
    Bytes plain;
    put(plain, {'H', 'i', 0});
    assert(mf::leading_codes(plain) == 0);
    Bytes cut;
    put(cut, {0x0E, 0, 3, 40});
    assert(mf::leading_codes(cut) == 0);
    Bytes many;
    for (int i = 0; i < 20; i++) put(many, {0x0E, 1, 0, 0});
    assert(mf::leading_codes(many) == 64 && mf::leading_codes(many) <= mf::kPrefixRoom);
    assert(mf::text({}).size() == 2 * line_units() + 2);
    std::cout << "message_fallback: labels, leading codes and stand-in text passed\n";
}
