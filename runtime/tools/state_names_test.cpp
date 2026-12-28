// The player's names for save state slots 1..5 (state_names.h): what a name may hold, and its file.
#include "state_names.h"
#include <cassert>
#include <cstdio>

using namespace state_names;

int main() {
    // a name is kept as typed, "%" and "##" included (it is never a format string or an ImGui label)
    assert(clean("Before Ganon") == "Before Ganon");
    assert(clean("100% ##run %s = 2") == "100% ##run %s = 2");
    // one line, no spaces around it; nothing left: no name
    assert(clean("  a\tb\r\nc  ") == "a b  c");
    assert(clean("").empty() && clean("  \n\t ").empty() && clean("\xE3\x80\x80").empty());
    assert(clean(std::string("a\0b", 3)) == "a b");
    assert(clean("a\x7F\xC2\x85\xE2\x80\xA8z") == "a   z");  // DEL, C1, U+2028
    // nor wide or no-break ones, before or after; inside they stay
    const std::string nbsp = "\xC2\xA0", wide = "\xE3\x80\x80";
    assert(clean(wide + nbsp + "a" + nbsp + wide + "b" + wide + nbsp + " ") == "a" + nbsp + wide + "b");
    assert(clean("a" + nbsp) == "a" && clean("a" + wide) == "a");
    assert(clean(std::string(31, 'x') + wide + "y") == std::string(31, 'x'));  // the cut leaves a space at the end
    // the length is in the text prompt's UTF-16 units, and a cut never splits a character: what is kept fits the prompt
    assert(clean(std::string(200, 'x')) == std::string(size_t(kMaxLen), 'x'));
    std::string kana, boats;
    for (int i = 0; i < 40; i++) kana += "\xE3\x81\x82", boats += "\xE2\x9B\xB5\xF0\x9F\x8C\x8A";
    assert(clean(kana) == kana.substr(0, size_t(kMaxLen) * 3));
    assert(clean(boats) == boats.substr(0, 10 * 7 + 3));  // 1 + 2 units a pair: ten pairs, one more boat, no half wave
    std::string waves;
    for (int i = 0; i < 40; i++) waves += "\xF0\x9F\x8C\x8A";
    assert(clean(waves) == waves.substr(0, size_t(kMaxLen) / 2 * 4));
    for (const std::string& s : {kana, boats, waves}) assert(utf16(clean(s)).size() <= size_t(kMaxLen));
    assert(clean(clean(boats)) == clean(boats));
    // invalid UTF-8 is left out: stray and cut bytes, overlong forms, surrogates, values that are no character
    assert(clean("a\x80" "b\xE3\x81") == "ab");
    assert(clean("\xC0\xAF" "a\xE0\x80\xAF" "b\xED\xA0\x80" "c\xF4\x90\x80\x80" "d\xFF") == "abcd");
    // the text prompt's UTF-16
    assert(utf16("a\xC3\xA9\xE3\x81\x82") == u"a\u00E9\u3042");
    assert(utf16("\xF0\x9F\x8C\x8A") == u"\U0001F30A");

    // the file: round trip, only named slots are written
    Names names;
    names[1] = "Outset";
    names[3] = "\xC3\x8Ele = 100%";
    names[5] = kana;
    const std::string text = format(names);
    assert(text == "slot1=Outset\nslot3=\xC3\x8Ele = 100%\nslot5=" + kana.substr(0, size_t(kMaxLen) * 3) + "\n");
    const Names back = parse(text);
    assert(back[1] == names[1] && back[2].empty() && back[3] == names[3] && back[4].empty() && back[5] == clean(kana));
    assert(format(back) == text);
    // removing a name leaves the others
    names[1].clear();
    assert(parse(format(names))[1].empty() && parse(format(names))[3] == names[3]);
    // a name can't write a line of its own
    names = {};
    names[2] = "x\nslot4=y";
    assert(parse(format(names))[2] == "x slot4=y" && parse(format(names))[4].empty());

    // no file (or an empty one), damaged ones, other lines: no name, never an error
    assert(parse("") == Names{});
    const char junk[] = "\0\xFF\xFE=\n\n=\nslot\nslot1\nslot0=a\nslot6=b\nslot12=c\nSlot2=d";
    assert(parse(std::string(junk, sizeof junk - 1)) == Names{});
    assert(parse("slot2=Forest\r\nslot4=cut of\xE3")[2] == "Forest");
    assert(parse("slot2=Forest\r\nslot4=cut of\xE3")[4] == "cut of");
    assert(parse("slot1=old\nslot1=new\n")[1] == "new");
    assert(parse("slot1=" + std::string(100000, 'x'))[1].size() == size_t(kMaxLen));
    std::puts("state names: all tests passed");
}
