// SPDX-License-Identifier: MPL-2.0
// How code changes the look of a mod's skinned model while it is in the game (docs/mod-sdk-v3.md "Detailed models"): the
// colour, glow, texture and visibility of each of its materials, for each actor on its own. Pure values and the layout of the
// game's material data (decomp JSystem/J3DGraph/ModelDataPipeline.h); mod_actor.cpp reads and writes it.
//
// The game's toon shader multiplies the texture by a colour between two: the shaded one and the lit one. The game writes both
// into every material's parameters each time the model is drawn, from the room's light (setLightTevColorType). These are the
// values that change here: a colour multiplies both, and glow takes both towards white (and above it), so a glowing material
// shows its texture as painted whatever the light is. Nothing new is asked of the shaders or the renderers.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace mod_actor::look {
inline constexpr unsigned kMaxMaterials=16,kMaxTextures=16;
inline constexpr float kMaxColour=4,kMaxGlow=4;
struct Material {std::array<float,3> colour{1,1,1};float glow=0;uint32_t texture=0;bool hidden=false;  // texture: 0 its own, else an extra one's number + 1
    bool plain()const{return colour==std::array<float,3>{1,1,1}&&glow==0&&!texture&&!hidden;}};
inline bool valid_colour(float v){return std::isfinite(v)&&v>=0&&v<=kMaxColour;}
inline bool valid_glow(float v){return std::isfinite(v)&&v>=0&&v<=kMaxGlow;}
// one of the two light colours the shader multiplies the texture by
inline float light(float lit,float colour,float glow){const float w=std::min(glow,1.f);return (lit+(1-lit)*w)*colour*std::max(glow,1.f);}
// J3DModel: its material packets; a packet: its FMAT and the words of its textures
inline constexpr uint32_t ModelPackets=0x34,ModelPacketCount=0x2A,PacketBytes=0x3C,PacketTextures=0x2C,ModelData=0xAC;
// its model data: the materials (0x39C each): flags of changed parameters, 11 colours (4: the tev colour 0, 7: konst 0), the shape
inline constexpr uint32_t DataMaterialCount=0x0C,DataMaterials=0x10,MaterialBytes=0x39C,MaterialShape=0x08,ShapeShown=0x04,MaterialChanged=0xA0,MaterialColours=0xA4,ShadedColour=4,LitColour=7;
}
