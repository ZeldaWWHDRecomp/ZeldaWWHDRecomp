// item_modes.h (the switch order) and the manifest's "mode_of" (story_manifest.h)
#include "mods/item_modes.h"
#include "mods/story_manifest.h"
#include <cassert>
#include <cstdio>

int main() {
    using item_modes::next;
    // the item's own mode, then each unlocked mode in turn, then its own again
    const uint16_t two[] = {0x101, 0x202};
    assert(next(0, two, 2) == 0x101 && next(0x101, two, 2) == 0x202 && next(0x202, two, 2) == 0);
    const uint16_t one[] = {0x101};
    assert(next(0, one, 1) == 0x101 && next(0x101, one, 1) == 0);
    assert(next(0, nullptr, 0) == 0 && next(0x101, nullptr, 0) == 0);  // nothing unlocked
    assert(next(0x303, two, 2) == 0);                                   // a mode no longer unlocked: back to its own
    // "mode_of" in a manifest
    auto parse = [](const char* text, std::vector<story_notebook::ManifestItem>& items, std::string& why) {
        const mods::json::Value v = mods::json::parse(text);
        return story_notebook::parse_items(v, items, why);
    };
    std::vector<story_notebook::ManifestItem> items;
    std::string why;
    assert(parse(R"({"items":[{"id":"frost","name":"Frost","description":"d","icon":"assets/f.png","mode_of":{"item":"boomerang","tint":"#a6d8ff"}}]})", items, why));
    assert(items.size() == 1 && items[0].mode_of == 0x2D && items[0].mode_tint == 0xA6D8FF);
    assert(parse(R"({"items":[{"id":"frost","name":"Frost","description":"d","icon":"assets/f.png","mode_of":{"item":"boomerang"}}]})", items, why));
    assert(items[0].mode_tint == 0xFFFFFF);
    assert(!parse(R"({"items":[{"id":"f","name":"F","description":"d","icon":"a/f.png","mode_of":{"item":"bow"}}]})", items, why));
    assert(why.find("boomerang") != std::string::npos);
    assert(!parse(R"({"items":[{"id":"f","name":"F","description":"d","icon":"a/f.png","mode_of":{"item":"boomerang","tint":"blue"}}]})", items, why));
    assert(!parse(R"({"items":[{"id":"f","name":"F","description":"d","icon":"a/f.png","use":{"action":"show"},"mode_of":{"item":"boomerang"}}]})", items, why));
    assert(why.find("never in the bag") != std::string::npos);
    std::printf("item modes tests passed\n");
}
