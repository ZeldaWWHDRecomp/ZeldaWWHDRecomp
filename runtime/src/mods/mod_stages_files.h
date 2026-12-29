// SPDX-License-Identifier: MPL-2.0
// Mod stages: the stage cache's files the game reads (hle/fs.cpp serves them). A unit of its own, free of the
// game side, so the file layer and its tests need nothing else of mod_stages (mod_stages.h registers).
#pragma once
#include <functional>
#include <string>

namespace mod_stages {

// a stage file name ("<name>_Stage.szs", "<name>_Room<n>.szs") -> the cached file (a held file is there now)
void register_file(const std::string& file_name, const std::string& path);
// A stage file the builder is still writing (a stage built in the background, mod_stages.h): registered now, and a
// read of it waits until register_file says it is there or drop_file that it won't be.
void hold_file(const std::string& file_name, const std::string& path);
// a held file that won't be built (its stage is left out): reads find nothing, and those waiting go on
void drop_file(const std::string& file_name);
// told before (true) and after (false) a read waits for a held file (a guest thread gives up its core meanwhile)
void set_file_wait(std::function<void(bool begin)> wait);
// The cached archive of a stage file name, or "" (the editor's placement index, warp). Waits while it is held.
std::string cached_file(const std::string& file_name);
// The stage cache's file for a game read of /vol/content/Common/Stage/<name>_..., or "" (not a mod stage's).
std::string archive_for(const std::string& guest_path);

}  // namespace mod_stages
