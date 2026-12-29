// text_size.h: {big}, {huge}, {small}, {size:N} and {/} in mod message text become the game's size tag (group 0,
// type 2, the percent) as its own shouts use it, back to 100 % at the end; other braces stay as they are.
#include "mods/text_size.h"
#include <cassert>
#include <cstdio>

static std::u16string tag(uint16_t p) { return std::u16string{0x0E, 0, 2, 2, char16_t(p)}; }

int main() {
    std::u16string out;
    std::string why;
    bool sized = true;
    assert(text_size::append("Hoy!", true, out, why, &sized) && out == u"Hoy!" && !sized);
    out.clear();
    assert(text_size::append("{big}WREN!!", true, out, why, &sized) && sized && out == tag(150) + u"WREN!!" + tag(100));
    out.clear();
    assert(text_size::append("Miss!\n{big}Miss Tetra!{/}", true, out, why) && out == u"Miss!\n" + tag(150) + u"Miss Tetra!" + tag(100));
    out.clear();
    assert(text_size::append("{huge}Brother!!!", true, out, why) && out == tag(200) + u"Brother!!!" + tag(100));
    out.clear();
    assert(text_size::append("{small}(psst){/} hello", true, out, why) && out == tag(75) + u"(psst)" + tag(100) + u" hello");
    out.clear();
    assert(text_size::append("{size:125}Fairy{size:125} Fountain", true, out, why) && out == tag(125) + u"Fairy Fountain" + tag(100));
    out.clear();
    assert(text_size::append("{/}plain {curly} and {", true, out, why, &sized) && out == u"plain {curly} and {" && !sized);
    out.clear();
    assert(!text_size::append("{size:300}no", true, out, why) && why.find("50..250") != std::string::npos);
    assert(!text_size::append("{size:x}no", true, out, why));
    assert(!text_size::append("{big}a\tb", true, out, why) && why.find("control") != std::string::npos);
    assert(!text_size::append("{big}a\nb", false, out, why));
    std::puts("text size: ok");
    return 0;
}
