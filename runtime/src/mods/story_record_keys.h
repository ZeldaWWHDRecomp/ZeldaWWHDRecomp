// Which story records (story_mail_book.h) a package owns, from its manifest alone: the keys its quests,
// letters, charts, actor flags, items and stages use in a Quest Log's story area. Pure code.
//
//   story_keys: quests, letters, charts, actor flags and items (the world editor's test-mode reset and
//               test states use this set);
//   stage_keys: its stages' resume records (key mod_stages::save_key(mod, stage)) and its save groups'
//               slots (key save_key(mod, "group:" + group)). A save group's stage record bytes
//               (kRecordStageMemory, key slot << 8 | byte) belong to whoever owns that slot's group.
//
// Portable save states (portable_mod_progress.h) use both to say whose progress a state holds.
// Keys are 16-bit hashes of the package id and the item/stage/group id; versions are not part of them.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "mod_json.h"
#include "mod_stages_manifest.h"
#include "story_items_core.h"
#include "story_mail_book.h"

namespace story_record_keys {

struct Key {
    uint8_t kind = 0;
    uint16_t key = 0;
    bool operator==(const Key& o) const { return kind == o.kind && key == o.key; }
};

// a package that is installed: its id, version and the keys of its records
struct Owner {
    std::string mod, version;
    std::vector<Key> keys;
};

inline void add_key(std::vector<Key>& out, uint8_t kind, uint16_t key) {
    const Key k{kind, key};
    if (std::find(out.begin(), out.end(), k) == out.end()) out.push_back(k);
}

inline std::vector<Key> story_keys(const std::string& mod, const mods::json::Value& manifest) {
    using namespace story_mail;
    using mods::json::Value;
    std::vector<Key> out;
    auto add = [&](uint8_t kind, uint16_t key) { add_key(out, kind, key); };
    auto flag = [&](const std::string& id) {
        if (!id.empty()) add(kRecordActorFlag, letter_key(mod, "actor-flag:" + id));
    };
    auto actions = [&](const Value& then) {
        for (const auto& a : then.array)
            if (a.get("action").string() == "flag") flag(a.get("id").string());
    };
    for (const auto& a : manifest.get("actors").array) {
        flag(a.get("flag").string());
        actions(a.get("then"));
        for (const auto& talk : a.get("talks").array) actions(talk.get("then"));
    }
    for (const auto& s : manifest.get("scenes").array)
        for (const auto& st : s.get("steps").array) actions(st.get("then"));
    for (const auto& q : manifest.get("quests").array) {
        const uint16_t key = letter_key(mod, q.get("id").string());  // story_notebook_list.h quest_key
        for (uint8_t kind : {kRecordQuest, kRecordTracked, kRecordCarried, kRecordQuestFlags, kRecordSailLine, kRecordQuestOrder,
                             kRecordQuestActionReward, story_items::kRecordQuestRewardItem})
            add(kind, key);
        if (q.get("letter").get("id").type == Value::String) {
            add(kRecordLetter, letter_key(mod, q.get("letter").get("id").text));
            add(kRecordLetterEnclosures, letter_key(mod, q.get("letter").get("id").text));
        }
    }
    for (const auto& l : manifest.get("letters").array)
        for (uint8_t kind : {kRecordLetter, kRecordLetterEnclosures, kRecordLetterDayLow, kRecordLetterDayHigh})
            add(kind, letter_key(mod, l.get("id").string()));
    // the mod's charts (owned, opened, finished: story_chart.h) and items (how many, their place in the bag,
    // the game number lent to them, their buttons: story_items_core.h)
    for (const auto& c : manifest.get("charts").array) add(kRecordMarker, letter_key(mod, c.get("id").string()));
    for (const auto& it : manifest.get("items").array)
        for (uint8_t kind : {story_items::kRecordItemCount, story_items::kRecordItemPlace, story_items::kRecordItemNumber,
                             story_items::kRecordItemButtons})
            add(kind, story_items::item_key(mod, it.get("id").string()));
    return out;
}

inline std::vector<Key> stage_keys(const std::string& mod, const mods::json::Value& manifest) {
    std::vector<Key> out;
    for (const auto& s : manifest.get("stages").array) {
        const std::string id = s.get("id").string();
        if (id.empty()) continue;
        const std::string group = s.get("save_group").string(id);  // (default: the stage's id, mod_stages_manifest.h)
        add_key(out, story_mail::kRecordStageResume, mod_stages::save_key(mod, id));
        add_key(out, story_mail::kRecordStageResumePoint, mod_stages::save_key(mod, id));
        add_key(out, story_mail::kRecordStageGroup, mod_stages::save_key(mod, "group:" + group));
    }
    return out;
}

inline Owner owner(const std::string& mod, const mods::json::Value& manifest) {
    Owner o{mod, manifest.get("version").string(), story_keys(mod, manifest)};
    for (const Key& k : stage_keys(mod, manifest)) add_key(o.keys, k.kind, k.key);
    return o;
}

}  // namespace story_record_keys
