// SPDX-License-Identifier: MPL-2.0
// How code changes the look of a mod's skinned model while it is in the game (docs/mod-sdk-v3.md "Detailed models"): the
// colour, glow, texture and visibility of each of its materials, for each actor on its own. Pure values and the layout of the
// game's material data (decomp JSystem/J3DGraph/ModelDataPipeline.h); mod_actor.cpp reads and writes it.
//
// The game's toon shader multiplies the texture by shaded + (lit - shaded) * t. t comes from the material's second texture, the
// toon ramp, by how the point faces the light and whether it lies in a shadow (there it is 0). The lit colour is a parameter of
// the material, written here: a colour multiplies it, and glow takes it towards white (and above it). The shaded colour is one
// for the whole model (cAmbColor), so a material can only change in the shade by a ramp that isn't dark there: the converter
// adds kRamps copies of the game's ramp, number k never below k / kRamps, and ramp() picks the one that brings the shade to
// where glow wants it. From glow 1 on it is the last one: the lit colour everywhere. Nothing new is asked of the shaders or
// the renderers. A colour below 1 can't darken the shade.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace mod_actor::look {
inline constexpr unsigned kMaxMaterials=16,kMaxTextures=16;
inline constexpr unsigned kRamps=16;  // skinned_actor_model.py LIGHT_RAMPS
inline constexpr float kMaxColour=4,kMaxGlow=4;
struct Material {std::array<float,3> colour{1,1,1};float glow=0;uint32_t texture=0;bool hidden=false;  // texture: 0 its own, else an extra one's number + 1
    bool plain()const{return colour==std::array<float,3>{1,1,1}&&glow==0&&!texture&&!hidden;}};
inline bool valid_colour(float v){return std::isfinite(v)&&v>=0&&v<=kMaxColour;}
inline bool valid_glow(float v){return std::isfinite(v)&&v>=0&&v<=kMaxGlow;}
// one of the two light colours the shader multiplies the texture by
inline float light(float lit,float colour,float glow){const float w=std::min(glow,1.f);return (lit+(1-lit)*w)*colour*std::max(glow,1.f);}
// which ramp (0: the game's own) brings the shade closest to what this colour and glow want, when the lit colour is already light()
inline unsigned ramp(const std::array<float,3>& shaded,const std::array<float,3>& lit,const Material& m){
    if(m.glow>=1)return kRamps;
    float want=0,range=0;for(unsigned k=0;k<3;++k){want+=light(shaded[k],m.colour[k],m.glow)-shaded[k];range+=light(lit[k],m.colour[k],m.glow)-shaded[k];}
    return range>1e-3f&&want>0?unsigned(std::lround(std::min(want/range,1.f)*kRamps)):0;}
// J3DModel: its material packets; a packet: its FMAT and the words of its textures
inline constexpr uint32_t ModelPackets=0x34,ModelPacketCount=0x2A,PacketBytes=0x3C,PacketTextures=0x2C,RampWord=4,ModelData=0xAC;
// its model data: the materials (0x39C each): flags of changed parameters, 11 colours (4: the tev colour 0, 7: konst 0), the shape
inline constexpr uint32_t DataMaterialCount=0x0C,DataMaterials=0x10,MaterialBytes=0x39C,MaterialShape=0x08,ShapeShown=0x04,MaterialChanged=0xA0,MaterialColours=0xA4,ShadedColour=4,LitColour=7;
}
