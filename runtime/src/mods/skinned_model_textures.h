// SPDX-License-Identifier: MPL-2.0
// The pictures of a "detail": "high" model (docs/mod-sdk-v3.md "Detailed models"): its own from the GLB and, for a skinned one,
// the package's extra ones that code shows on its materials, checked together and compressed for the model converter. A
// static model's info is a static_models::ModelInfo (no looks, no extra pictures).
#pragma once
#include "actor_textures_bc.h"
#include "skinned_model_validation.h"
#include "story_world_manifest.h"
#include <filesystem>
#include <span>
#include <string>
#include <vector>
namespace skinned_models {
// Checks the manifest's fields against the model: the materials it names exist, the extra pictures are there and fit. `out`
// (may be null) takes every picture compressed, the model's own first ("image0", ...), then the extra ones ("tx_<id>").
bool textures(const story_notebook::ManifestModel&,const std::filesystem::path& package,std::span<const uint8_t> glb,const static_models::ModelInfo&,std::vector<actor_textures_bc::Named>* out,std::string& why);
}
