// SPDX-License-Identifier: MPL-2.0
// Mod stages: the stage cache's files the game reads (mod_stages_files.h), with the held files of a stage built in
// the background: a read waits until the builder wrote the file, or finds nothing when the stage is left out.
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

#include "mods/mod_stages_files.h"

using namespace mod_stages;

int main() {
    // a stage cache file and the game's path of it; other paths are no mod stage's
    register_file("Zabc123_Stage.szs", "/cache/Zabc123/Zabc123_Stage.szs");
    assert(archive_for("/vol/content/Common/Stage/Zabc123_Stage.szs") == "/cache/Zabc123/Zabc123_Stage.szs");
    assert(archive_for("/vol/content/Common/Stage/sea_Room1.szs").empty());
    assert(archive_for("/vol/content/Common/Pack/Zabc123_Stage.szs").empty());
    assert(cached_file("Zabc123_Room0.szs").empty());

    std::atomic<int> waits{0}, begun{0};
    set_file_wait([&](bool begin) {
        if (begin) ++begun;
        else ++waits;
    });
    // held: the read waits until the builder registers the file
    hold_file("Zabc123_Room0.szs", "/cache/Zabc123/Zabc123_Room0.szs");
    std::atomic<bool> got{false};
    std::string path;
    std::thread reader([&] {
        path = archive_for("/vol/content/Common/Stage/Zabc123_Room0.szs");
        got = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    assert(!got);
    assert(begun == 1 && waits == 0);
    register_file("Zabc123_Room0.szs", "/cache/Zabc123/Zabc123_Room0.szs");
    reader.join();
    assert(got && path == "/cache/Zabc123/Zabc123_Room0.szs");
    assert(begun == 1 && waits == 1);
    // registered: no wait
    assert(cached_file("Zabc123_Room0.szs") == "/cache/Zabc123/Zabc123_Room0.szs");
    assert(begun == 1);

    // a held file whose stage is left out: the waiting read finds nothing
    hold_file("Zabc123_Room1.szs", "/cache/Zabc123/Zabc123_Room1.szs");
    std::string dropped = "unset";
    std::thread second([&] { dropped = cached_file("Zabc123_Room1.szs"); });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    drop_file("Zabc123_Room1.szs");
    second.join();
    assert(dropped.empty());
    assert(cached_file("Zabc123_Room1.szs").empty());
    // dropping a file that is there (built) changes nothing
    drop_file("Zabc123_Room0.szs");
    assert(cached_file("Zabc123_Room0.szs") == "/cache/Zabc123/Zabc123_Room0.szs");
    std::puts("mod_stages_files_test: ok");
    return 0;
}
