// SPDX-License-Identifier: MPL-2.0
#include "marks.h"

#include <chrono>
#include <condition_variable>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

namespace editor::marks {
namespace fs = std::filesystem;
namespace {

std::mutex g_file_mu;  // one change of a marks file at a time
std::mutex g_added_mu;
std::condition_variable g_added_cv;
uint64_t g_added = 0;

bool write_file(const fs::path& path, const std::string& data, std::string& why) {
    const fs::path tmp = path.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out || !out.write(data.data(), std::streamsize(data.size())) || !out.flush()) return why = "cannot write " + tmp.string(), false;
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) return fs::remove(tmp, ec), why = "cannot write " + path.string(), false;
    return true;
}

bool load(const std::string& dir, Value& out, std::string& why) {
    out = Value();
    out["format"] = 1;
    out["next"] = 1;
    out["marks"].type = Value::Array;
    const fs::path file = fs::path(dir) / "marks.json";
    std::error_code ec;
    if (!fs::exists(file, ec)) return true;
    std::ifstream in(file, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    Value v;
    try {
        v = mods::json::parse(s.str());
    } catch (const std::exception& e) {
        return why = file.string() + ": " + e.what(), false;
    }
    if (v.get("format").number != 1 || v.get("marks").type != Value::Array || v.get("next").type != Value::Number)
        return why = file.string() + " is not a marks file (format 1)", false;
    out = v;
    return true;
}

}  // namespace

bool read(const std::string& dir, Value& out, std::string& why) {
    std::lock_guard<std::mutex> lk(g_file_mu);
    return load(dir, out, why);
}

const Value* find(const Value& list, int id) {
    for (const Value& m : list.get("marks").array)
        if (m.get("id").type == Value::Number && int(m.get("id").number) == id) return &m;
    return nullptr;
}

std::string clean_note(const std::string& note) {
    std::string s;
    for (char c : note) s += c == '\n' || c == '\r' || c == '\t' ? ' ' : c;
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    s = a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    if (s.size() > kMaxNote) {
        size_t cut = kMaxNote;
        while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;  // not inside a character
        s.resize(cut);
    }
    return s;
}

std::string now_utc() {
    const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return b;
}

bool add(const std::string& dir, Value mark, const std::string& png, const std::string& time, Value& stored, std::string& why) {
    {
        std::lock_guard<std::mutex> lk(g_file_mu);
        Value list;
        if (!load(dir, list, why)) return false;
        if (int(list.get("marks").array.size()) >= kMaxMarks) return why = "this mod has " + std::to_string(kMaxMarks) + " marks: resolve or delete some (" + dir + ")", false;
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) return why = "cannot make " + dir, false;
        const int id = int(list.get("next").number);
        mark["id"] = id;
        mark["time"] = time;
        mark["note"] = clean_note(mark.get("note").string());
        mark.object.erase("picture");
        mark.object.erase("resolved");
        if (!png.empty()) {
            const std::string name = "mark-" + std::to_string(id) + ".png";
            if (!write_file(fs::path(dir) / name, png, why)) return false;
            mark["picture"] = name;
        }
        list["marks"].array.push_back(mark);
        list["next"] = id + 1;
        if (!write_file(fs::path(dir) / "marks.json", mods::json::dump(list), why)) return false;
        stored = mark;
    }
    {
        std::lock_guard<std::mutex> lk(g_added_mu);
        ++g_added;
    }
    g_added_cv.notify_all();
    return true;
}

bool resolve(const std::string& dir, int id, const std::string& note, const std::string& time, Value& stored, std::string& why) {
    std::lock_guard<std::mutex> lk(g_file_mu);
    Value list;
    if (!load(dir, list, why)) return false;
    for (Value& m : list["marks"].array) {
        if (m.get("id").type != Value::Number || int(m.get("id").number) != id) continue;
        m["resolved"]["note"] = clean_note(note);
        m["resolved"]["time"] = time;
        if (!write_file(fs::path(dir) / "marks.json", mods::json::dump(list), why)) return false;
        stored = m;
        return true;
    }
    return why = "no mark " + std::to_string(id), false;
}

uint64_t added() {
    std::lock_guard<std::mutex> lk(g_added_mu);
    return g_added;
}

bool wait_added(uint64_t seen, int ms) {
    std::unique_lock<std::mutex> lk(g_added_mu);
    return g_added_cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return g_added > seen; });
}

}  // namespace editor::marks
