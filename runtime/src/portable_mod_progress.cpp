// Mod progress in portable save states: see portable_mod_progress.h.
#include "portable_mod_progress.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <map>

#include "mods/mod_json.h"
#include "mods/story_block.h"
#include "mods/story_mail_book.h"

namespace pmods {
namespace {

using mods::json::Value;

Value record_value(const Record& r) {
    Value v;
    v.type = Value::Array;
    v.array = {Value(int(r.kind)), Value(int(r.key)), Value(int(r.value))};
    return v;
}
Value record_list(const std::vector<Record>& list) {
    Value v;
    v.type = Value::Array;
    for (const Record& r : list) v.array.push_back(record_value(r));
    return v;
}
bool whole(const Value& v, double lo, double hi, unsigned& out) {
    if (v.type != Value::Number || !std::isfinite(v.number) || v.number < lo || v.number > hi || std::floor(v.number) != v.number) return false;
    out = unsigned(v.number);
    return true;
}
bool read_list(const Value& v, std::vector<Record>& out, std::string& why) {
    if (v.type != Value::Array) return why = "a record list is not a list", false;
    for (const Value& r : v.array) {
        unsigned kind, key, value;
        if (r.type != Value::Array || r.array.size() != 3 || !whole(r.array[0], 1, 255, kind) || !whole(r.array[1], 0, 65535, key) ||
            !whole(r.array[2], 0, 255, value))
            return why = "a record is not [kind 1..255, key 0..65535, value 0..255]", false;
        if (file_kind(uint8_t(kind))) return why = "a record of the save file itself (not progress)", false;
        out.push_back(Record{uint8_t(kind), uint16_t(key), uint8_t(value)});
    }
    return true;
}
std::string crc_text(uint32_t crc) {
    char b[24];
    snprintf(b, sizeof b, "crc32:%08X", crc);
    return b;
}
bool text_ok(const std::string& s) { return s.size() <= kMaxIdBytes && s.find('\0') == std::string::npos; }

}  // namespace

size_t Progress::records() const {
    size_t n = other.size();
    for (const Mod& m : mods) n += m.records.size();
    return n;
}

bool file_kind(uint8_t kind) { return kind == story_mail::kRecordLongName || kind == story_mail::kRecordAppearance; }

Progress capture(const uint8_t* area, const std::vector<story_record_keys::Owner>& owners, uint32_t state_crc) {
    Progress p;
    p.state_crc = state_crc;
    if (!area) return p;
    std::vector<uint8_t> copy(area, area + story_block::kAreaSize);  // (Book takes a mutable pointer; read only)
    story_mail::Book book(copy.data(), story_block::kAreaRecords);
    if (!book.usable()) return p;
    auto owner_of = [&](uint8_t kind, uint16_t key) -> int {
        for (size_t i = 0; i < owners.size(); ++i)
            for (const auto& k : owners[i].keys)
                if (k.kind == kind && k.key == key) return int(i);
        return -1;
    };
    // a save group's stage record bytes (key slot << 8 | byte) belong to the owner of that slot's group
    std::map<uint8_t, int> slot_owner;
    for (unsigned r = 0; r < book.records(); ++r)
        if (book.record_kind(r) == story_mail::kRecordStageGroup)
            slot_owner[book.record_value(r)] = owner_of(story_mail::kRecordStageGroup, book.record_key(r));
    std::vector<std::vector<Record>> by_owner(owners.size());
    for (unsigned r = 0; r < book.records(); ++r) {
        const uint8_t kind = book.record_kind(r);
        if (kind == story_mail::kRecordFree || file_kind(kind)) continue;
        const Record rec{kind, book.record_key(r), book.record_value(r)};
        int who;
        if (kind == story_mail::kRecordStageMemory) {
            auto it = slot_owner.find(uint8_t(rec.key >> 8));
            who = it == slot_owner.end() ? -1 : it->second;
        } else {
            who = owner_of(kind, rec.key);
        }
        (who < 0 ? p.other : by_owner[size_t(who)]).push_back(rec);
    }
    for (size_t i = 0; i < owners.size(); ++i)
        if (!by_owner[i].empty()) p.mods.push_back(Mod{owners[i].mod, owners[i].version, std::move(by_owner[i])});
    return p;
}

std::string write(const Progress& p) {
    Value root;
    root["format"] = Value(kFormat);
    root["state"] = Value(crc_text(p.state_crc));
    Value mods;
    mods.type = Value::Array;
    for (const Mod& m : p.mods) {
        Value v;
        v["id"] = Value(m.id);
        v["version"] = Value(m.version);
        v["records"] = record_list(m.records);
        mods.array.push_back(v);
    }
    root["mods"] = mods;
    root["other"] = record_list(p.other);
    return mods::json::dump(root) + "\n";
}

bool read(const std::string& text, Progress& out, std::string& why) {
    out = Progress{};
    if (text.size() > kMaxFileSize) return why = "the mod progress file is too large", false;
    Value root;
    try {
        root = mods::json::parse(text);
    } catch (const std::exception& e) {
        return why = std::string("the mod progress file is not readable (") + e.what() + ")", false;
    }
    if (root.type != Value::Object) return why = "the mod progress file is not readable", false;
    for (const auto& [name, v] : root.object)
        if (name != "format" && name != "state" && name != "mods" && name != "other") return why = "unknown field " + name, false;
    unsigned format;
    if (!whole(root.get("format"), 0, 1e9, format) || format != unsigned(kFormat))
        return why = "the mod progress file has another format (made by a newer build?)", false;
    const std::string state = root.get("state").string();
    unsigned crc = 0;
    char tail = 0;
    if (state.size() != 14 || state.compare(0, 6, "crc32:") != 0 || sscanf(state.c_str() + 6, "%8X%c", &crc, &tail) != 1)
        return why = "the mod progress file names no state", false;
    out.state_crc = crc;
    const Value& mods = root.get("mods");
    if (mods.type != Value::Array || mods.array.size() > kMaxMods) return why = "the mod list is not readable", false;
    for (const Value& m : mods.array) {
        Mod mod;
        if (m.type != Value::Object || m.get("id").type != Value::String || m.get("version").type != Value::String)
            return why = "a mod entry is not readable", false;
        mod.id = m.get("id").text, mod.version = m.get("version").text;
        if (mod.id.empty() || !text_ok(mod.id) || !text_ok(mod.version)) return why = "a mod entry is not readable", false;
        if (!read_list(m.get("records"), mod.records, why)) return false;
        out.mods.push_back(std::move(mod));
    }
    if (!read_list(root.get("other"), out.other, why)) return false;
    // at most one area's records, each (kind, key) once
    if (out.records() > story_block::kAreaRecords) return why = "more records than a Quest Log holds", false;
    std::vector<uint32_t> seen;
    auto note = [&](const Record& r) {
        const uint32_t id = uint32_t(r.kind) << 16 | r.key;
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) return false;
        seen.push_back(id);
        return true;
    };
    for (const Mod& m : out.mods)
        for (const Record& r : m.records)
            if (!note(r)) return why = "a record is listed twice", false;
    for (const Record& r : out.other)
        if (!note(r)) return why = "a record is listed twice", false;
    return true;
}

bool build_area(const Progress& p, const uint8_t* keep, uint8_t* area, std::string& why) {
    std::memset(area, 0, story_block::kAreaSize);
    story_mail::Book to(area, story_block::kAreaRecords);
    if (keep) {
        std::vector<uint8_t> copy(keep, keep + story_block::kAreaSize);
        story_mail::Book from(copy.data(), story_block::kAreaRecords);
        if (from.usable())
            for (unsigned r = 0; r < from.records(); ++r)
                if (file_kind(from.record_kind(r))) to.set(from.record_kind(r), from.record_key(r), from.record_value(r));
    }
    auto put = [&](const Record& r) { return to.set(r.kind, r.key, r.value); };
    for (const Mod& m : p.mods)
        for (const Record& r : m.records)
            if (!put(r)) return why = "the Quest Log's story area is full", false;
    for (const Record& r : p.other)
        if (!put(r)) return why = "the Quest Log's story area is full", false;
    return true;
}

std::vector<std::string> missing(const Progress& p, const std::vector<std::string>& installed) {
    std::vector<std::string> out;
    for (const Mod& m : p.mods)
        if (!m.records.empty() && std::find(installed.begin(), installed.end(), m.id) == installed.end()) out.push_back(m.id);
    return out;
}

}  // namespace pmods
