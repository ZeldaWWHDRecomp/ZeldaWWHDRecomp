// SPDX-License-Identifier: MPL-2.0
// Mod stages: the stage cache's files (mod_stages_files.h).
#include "mod_stages_files.h"

#include <condition_variable>
#include <cstring>
#include <map>
#include <mutex>

namespace mod_stages {
namespace {
struct File {
    std::string path;
    bool held = false;  // the builder is still writing it
};
// never destroyed: a guest thread may still wait for a held file while the process exits
std::mutex& g_mutex = *new std::mutex;
std::condition_variable& g_changed = *new std::condition_variable;
std::map<std::string, File>& g_files = *new std::map<std::string, File>;
std::function<void(bool)> g_wait;
}  // namespace

void register_file(const std::string& file_name, const std::string& path) {
    {
        std::lock_guard lock(g_mutex);
        g_files[file_name] = File{path, false};
    }
    g_changed.notify_all();
}

void hold_file(const std::string& file_name, const std::string& path) {
    std::lock_guard lock(g_mutex);
    g_files[file_name] = File{path, true};
}

void drop_file(const std::string& file_name) {
    {
        std::lock_guard lock(g_mutex);
        auto it = g_files.find(file_name);
        if (it != g_files.end() && it->second.held) g_files.erase(it);
    }
    g_changed.notify_all();
}

void set_file_wait(std::function<void(bool)> wait) {
    std::lock_guard lock(g_mutex);
    g_wait = std::move(wait);
}

std::string cached_file(const std::string& file_name) {
    std::unique_lock lock(g_mutex);
    auto it = g_files.find(file_name);
    if (it == g_files.end()) return {};
    if (it->second.held) {
        const auto wait = g_wait;
        lock.unlock();
        if (wait) wait(true);
        lock.lock();
        g_changed.wait(lock, [&] {
            const auto f = g_files.find(file_name);
            return f == g_files.end() || !f->second.held;
        });
        lock.unlock();
        if (wait) wait(false);
        lock.lock();
        it = g_files.find(file_name);
        if (it == g_files.end()) return {};
    }
    return it->second.path;
}

std::string archive_for(const std::string& guest_path) {
    constexpr const char* prefix = "/vol/content/Common/Stage/";
    if (guest_path.rfind(prefix, 0) != 0) return {};
    return cached_file(guest_path.substr(strlen(prefix)));
}

}  // namespace mod_stages
