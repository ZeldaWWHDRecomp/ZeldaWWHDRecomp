// SPDX-License-Identifier: MPL-2.0
// What a cutscene skip shows (mods/cutscene_skip.cpp): the hint while + is held, a black picture while the scene runs
// through, and why a skip stopped early.
#pragma once
namespace overlay {
void add_cutscene_cover();  // at start-up, before the overlay's first frame (extensions.h)
}
