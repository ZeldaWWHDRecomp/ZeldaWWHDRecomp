// Mod progress beside portable save states (runtime/src/portable_mod_progress.h): whose records a state holds (the
// package keys of story_record_keys.h, a save group's stage record bytes through its slot), the file's round trip and
// guard, the area a state makes (the save file's own records kept, a full area refused) and the missing mods.
// story_mail_test.cpp runs the same with story_store's areas.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "mods/story_block.h"
#include "portable_mod_progress.h"

using namespace pmods;
using story_mail::Book;

static int failures = 0;
#define CHECK(cond)                                                 \
    do {                                                            \
        if (!(cond)) {                                              \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
            failures++;                                             \
        }                                                           \
    } while (0)

static std::vector<story_record_keys::Owner> owners() {
    const auto rime = mods::json::parse(R"({"version":"0.10.1","items":[{"id":"rime-boomerang"}],
        "stages":[{"id":"rime"},{"id":"rime-boss","save_group":"rime"}],"quests":[{"id":"frost","letter":{"id":"invite"}}]})");
    const auto other = mods::json::parse(R"({"version":"2.0","stages":[{"id":"cave"}],"charts":[{"id":"map"}]})");
    return {story_record_keys::owner("rime-observatory", rime), story_record_keys::owner("cave-mod", other)};
}

static void test_keys() {
    const auto o = owners();
    CHECK(o[0].mod == "rime-observatory" && o[0].version == "0.10.1");
    auto has = [&](size_t i, uint8_t kind, uint16_t key) {
        for (const auto& k : o[i].keys)
            if (k.kind == kind && k.key == key) return true;
        return false;
    };
    const uint16_t group = mod_stages::save_key("rime-observatory", "group:rime");
    CHECK(has(0, story_mail::kRecordStageGroup, group));
    CHECK(has(0, story_mail::kRecordStageResume, mod_stages::save_key("rime-observatory", "rime-boss")));
    CHECK(has(0, story_items::kRecordItemCount, story_items::item_key("rime-observatory", "rime-boomerang")));
    CHECK(has(0, story_mail::kRecordQuest, story_mail::letter_key("rime-observatory", "frost")));
    CHECK(has(0, story_mail::kRecordLetter, story_mail::letter_key("rime-observatory", "invite")));
    CHECK(has(1, story_mail::kRecordMarker, story_mail::letter_key("cave-mod", "map")));
    CHECK(!has(1, story_mail::kRecordStageGroup, group));
    // one save group record for two stages of the group
    unsigned groups = 0;
    for (const auto& k : o[0].keys) groups += k.kind == story_mail::kRecordStageGroup;
    CHECK(groups == 1);
}

static std::vector<uint8_t> sample_area() {
    std::vector<uint8_t> area(story_block::kAreaSize, 0);
    Book b(area.data(), story_block::kAreaRecords);
    const uint16_t rime = mod_stages::save_key("rime-observatory", "group:rime"), cave = mod_stages::save_key("cave-mod", "group:cave");
    b.set(story_mail::kRecordStageGroup, rime, 2);
    b.set(story_mail::kRecordStageGroup, cave, 1);
    b.set(story_mail::kRecordStageMemory, 2 << 8 | 0, 0x05);  // rime: chests 0 and 2
    b.set(story_mail::kRecordStageMemory, 1 << 8 | 4, 0x80);  // cave: a switch
    b.set(story_mail::kRecordStageMemory, 7 << 8 | 4, 0x01);  // a slot no group names
    b.set(story_items::kRecordItemCount, story_items::item_key("rime-observatory", "rime-boomerang"), 1);
    b.set(story_mail::kRecordQuest, story_mail::letter_key("gone-mod", "q"), 255);
    b.set(story_mail::kRecordLongName, 0x100, 12);   // the save file's own
    b.set(story_mail::kRecordAppearance, 0, 1);
    return area;
}

static void test_capture() {
    const auto area = sample_area();
    const Progress p = capture(area.data(), owners(), 0xCAFEF00D);
    CHECK(p.state_crc == 0xCAFEF00D);
    CHECK(p.mods.size() == 2 && p.mods[0].id == "rime-observatory" && p.mods[1].id == "cave-mod");
    CHECK(p.mods[0].records.size() == 3);  // group, its stage byte, the boomerang
    CHECK(p.mods[1].records.size() == 2);  // group, its stage byte
    CHECK(p.other.size() == 2);            // the slot no group names, the removed package's quest
    CHECK(p.records() == 7);
    for (const auto& m : p.mods)
        for (const auto& r : m.records) CHECK(!file_kind(r.kind));
    // no area, an empty one
    CHECK(capture(nullptr, owners(), 1).records() == 0);
    std::vector<uint8_t> empty(story_block::kAreaSize, 0);
    CHECK(capture(empty.data(), owners(), 1).records() == 0 && capture(empty.data(), owners(), 1).mods.empty());
}

static void test_file() {
    const auto area = sample_area();
    const Progress p = capture(area.data(), owners(), 0x0000ABCD);
    const std::string text = write(p);
    CHECK(text.find("crc32:0000ABCD") != std::string::npos);
    Progress back;
    std::string why;
    CHECK(read(text, back, why));
    CHECK(back.state_crc == p.state_crc && back.mods.size() == p.mods.size() && back.other == p.other);
    for (size_t i = 0; i < p.mods.size() && i < back.mods.size(); ++i)
        CHECK(back.mods[i].id == p.mods[i].id && back.mods[i].version == p.mods[i].version && back.mods[i].records == p.mods[i].records);
    // the guard
    auto refused = [&](const std::string& t) {
        Progress x;
        std::string w;
        return !read(t, x, w) && !w.empty();
    };
    CHECK(refused("not json"));
    CHECK(refused(R"({"format":2,"state":"crc32:00000001","mods":[],"other":[]})"));
    CHECK(refused(R"({"format":1,"state":"crc32:0001","mods":[],"other":[]})"));
    CHECK(refused(R"({"format":1,"state":"crc32:00000001","mods":[],"other":[],"memory":"00"})"));
    CHECK(refused(R"({"format":1,"state":"crc32:00000001","mods":[],"other":[[0,1,1]]})"));
    CHECK(refused(R"({"format":1,"state":"crc32:00000001","mods":[],"other":[[4,65536,1]]})"));
    CHECK(refused(R"({"format":1,"state":"crc32:00000001","mods":[],"other":[[4,1,256]]})"));
    CHECK(refused(R"({"format":1,"state":"crc32:00000001","mods":[],"other":[[4,1.5,1]]})"));
    CHECK(refused(R"({"format":1,"state":"crc32:00000001","mods":[],"other":[[27,1,1]]})"));  // the save file's own
    CHECK(refused(R"({"format":1,"state":"crc32:00000001","mods":[{"id":"a","version":"1","records":[[4,1,1]]}],"other":[[4,1,2]]})"));
    CHECK(refused(R"({"format":1,"state":"crc32:00000001","mods":[{"id":"","version":"1","records":[]}],"other":[]})"));
    std::string many = R"({"format":1,"state":"crc32:00000001","mods":[],"other":[)";
    for (unsigned i = 0; i < story_block::kAreaRecords + 1; ++i) many += (i ? "," : "") + std::string("[4,") + std::to_string(i) + ",1]";
    CHECK(refused(many + "]}"));
    CHECK(refused(std::string(kMaxFileSize + 1, ' ')));
    CHECK(read(R"({"format":1,"state":"crc32:00000001","mods":[],"other":[]})", back, why) && back.records() == 0);
}

static void test_build() {
    const auto area = sample_area();
    const Progress p = capture(area.data(), owners(), 1);
    // the Quest Log the state goes into: another long name, its own records of other progress
    std::vector<uint8_t> keep(story_block::kAreaSize, 0);
    Book k(keep.data(), story_block::kAreaRecords);
    k.set(story_mail::kRecordLongName, 0x100, 5);
    k.set(story_mail::kRecordQuest, story_mail::letter_key("rime-observatory", "frost"), 3);  // progress: replaced
    std::vector<uint8_t> out(story_block::kAreaSize, 0xEE);
    std::string why;
    CHECK(build_area(p, keep.data(), out.data(), why));
    Book b(out.data(), story_block::kAreaRecords);
    CHECK(b.get(story_mail::kRecordLongName, 0x100) == 5 && !b.has(story_mail::kRecordAppearance, 0));
    CHECK(!b.has(story_mail::kRecordQuest, story_mail::letter_key("rime-observatory", "frost")));
    CHECK(b.get(story_mail::kRecordStageMemory, 2 << 8 | 0) == 0x05 && b.get(story_mail::kRecordQuest, story_mail::letter_key("gone-mod", "q")) == 255);
    CHECK(b.records() - b.free_records() == p.records() + 1);
    CHECK(build_area(p, nullptr, out.data(), why) && b.records() - b.free_records() == p.records());
    // full: a state of 255 records and a save file name of its own
    Progress full;
    for (unsigned i = 0; i < story_block::kAreaRecords; ++i) full.other.push_back(Record{story_mail::kRecordQuest, uint16_t(i + 1), 1});
    CHECK(!build_area(full, keep.data(), out.data(), why) && !why.empty());
    // missing packages
    CHECK(missing(p, {"rime-observatory", "cave-mod"}).empty());
    CHECK(missing(p, {"rime-observatory"}) == std::vector<std::string>{"cave-mod"});
}

int main() {
    test_keys();
    test_capture();
    test_file();
    test_build();
    if (failures) {
        fprintf(stderr, "portable_mod_progress_test: %d failure(s)\n", failures);
        return 1;
    }
    puts("portable_mod_progress_test: ok");
    return 0;
}
