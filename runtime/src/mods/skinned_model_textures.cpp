// SPDX-License-Identifier: MPL-2.0
#include "skinned_model_textures.h"
#include "guest_png.h"
#include <algorithm>
#include <exception>
namespace skinned_models {
bool textures(const story_notebook::ManifestModel& model,const std::filesystem::path& package,std::span<const uint8_t> glb,const static_models::ModelInfo& info,std::vector<actor_textures_bc::Named>* out,std::string& why){
    const auto& limit=static_models::kHigh;auto fail=[&](const std::string& s){why=s;return false;};
    for(const auto& look:model.looks)if(std::count(info.material_names.begin(),info.material_names.end(),look.material)!=1)return fail("the model has no material named "+look.material+" (or several)");
    if(!model.high)return true;
    size_t stored=0;std::vector<actor_textures_bc::Named> result;
    auto add=[&](const std::string& name,const guestmods::hud::Pixels& p,bool alpha){
        stored+=actor_textures_bc::stored_bytes(p.width,p.height,alpha);
        if(stored>limit.stored_textures)return fail("the compressed textures, with the extra ones, take more than "+std::to_string(limit.stored_textures>>20)+" MiB (an opaque 2048 x 2048 texture takes 2.7 MiB, one with clear parts 5.3 MiB)");
        if(out)result.push_back({name,actor_textures_bc::encode(p.rgba,p.width,p.height,alpha)});
        return true;
    };
    try {
        for(size_t i=0;i<info.images.size();++i){const auto& image=info.images[i];const auto p=guestmods::hud::decode_png(glb.subspan(image.offset,image.size));
            if(p.width!=image.width||p.height!=image.height)return fail("invalid model PNG");
            if(!add("image"+std::to_string(i),p,image.cutout))return false;}
        for(const auto&[id,file]:model.textures){
            guestmods::hud::Pixels p;try{p=guestmods::hud::load_png(package,file);}catch(const std::exception& e){return fail("texture "+id+" ("+file+"): "+e.what());}
            if(p.width>limit.texture_side||p.height>limit.texture_side||p.width%64||p.height%8)return fail("texture "+id+": the width must be a multiple of 64, the height of 8, both at most "+std::to_string(limit.texture_side));
            bool alpha=false;for(size_t n=3;n<p.rgba.size()&&!alpha;n+=4)alpha=p.rgba[n]<255;
            if(!add("tx_"+id,p,alpha))return false;
        }
    } catch(const std::exception& e){return fail(e.what());}
    if(out)*out=std::move(result);
    return true;
}
}
