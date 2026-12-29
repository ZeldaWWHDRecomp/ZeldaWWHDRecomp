// A model's compressed pictures (actor_textures_bc.h): the surface layout is the one the game's GX2 library computes, the
// colours stay close, a cut-out keeps its coverage in the small copies.
#include "mods/actor_textures_bc.h"
#include "Cafe/OS/libs/gx2/GX2_Surface.h"
#include "gx2_surface_calc.h"
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
using namespace actor_textures_bc;
namespace {
std::vector<uint8_t> picture(uint32_t w,uint32_t h,bool leaf){
    std::vector<uint8_t> out(size_t(w)*h*4);
    for(uint32_t y=0;y<h;++y)for(uint32_t x=0;x<w;++x){uint8_t* p=&out[(size_t(y)*w+x)*4];const float u=float(x)/float(w),v=float(y)/float(h);
        p[0]=uint8_t(60+90*u+40*std::sin(v*31));p[1]=uint8_t(110+80*v+20*std::sin(u*57));p[2]=uint8_t(90+60*std::sin((u+v)*23)*.5f);p[3]=leaf?(std::fabs(std::sin(u*40))*(1-v)>.45f?255:0):255;}
    return out;
}
void layout(uint32_t w,uint32_t h,bool alpha){
    const auto s=encode(picture(w,h,alpha),w,h,alpha);
    GX2Surface g;std::memset(&g,0,sizeof g);g.dim=Latte::E_DIM::DIM_2D;g.width=w;g.height=h;g.depth=1;g.numLevels=14;g.format=Latte::E_GX2SURFFMT(s.format);g.resFlag=1;g.tileMode=Latte::E_GX2TILEMODE::TM_LINEAR_ALIGNED;
    gx2calc::CalcSurfaceSizeAndAlignment(&g);
    assert(uint32_t(g.numLevels)==s.levels&&uint32_t(g.pitch)==s.pitch&&uint32_t(g.imageSize)==s.image.size()&&uint32_t(g.mipSize)==s.mips.size()&&uint32_t(g.alignment)<=0x2000);
    for(uint32_t n=0;n<13;++n)assert(uint32_t(g.mipOffset[n])==s.mip_offsets[n]);
    assert(stored_bytes(w,h,alpha)==s.image.size()+s.mips.size());
}
}
int main(){
    for(const bool alpha:{false,true})for(const auto& [w,h]:{std::pair{1024u,1024u},{1024u,768u},{1024u,192u},{512u,384u},{64u,64u},{64u,8u},{192u,40u},{128u,1024u}})layout(w,h,alpha);
    const auto start=std::chrono::steady_clock::now();const auto source=picture(1024,1024,false);const auto skin=encode(source,1024,1024,false);
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    const auto back=decode(skin);double error=0;for(size_t i=0;i<back.size();++i)if(i%4!=3)error+=(double(back[i])-source[i])*(double(back[i])-source[i]);
    const double db=10*std::log10(255.*255./(error/(double(back.size())*3/4)));std::printf("1024 x 1024: %zu bytes, %.1f dB, %.0f ms\n",skin.image.size()+skin.mips.size(),db,ms);assert(db>38);
    // one colour stays that colour (5:6:5), a clear block is clear, the smallest level is the mean
    std::vector<uint8_t> flat(64*64*4);for(size_t i=0;i<flat.size();i+=4){flat[i]=200;flat[i+1]=100;flat[i+2]=48;flat[i+3]=0;}
    const auto clear=encode(flat,64,64,true);const auto seen=decode(clear);assert(seen[3]==0&&std::abs(seen[0]-200)<=4&&std::abs(seen[1]-100)<=2&&std::abs(seen[2]-48)<=4);
    const auto solid=encode(flat,64,64,false);assert(decode(solid)[3]==255);
    // a cut-out: the small copies pass the alpha test about as often as the picture
    const auto leaf=encode(picture(512,512,true),512,512,true);auto covered=[](const uint8_t* data,uint32_t columns,uint32_t rows,uint32_t pitch){Surface s;s.width=columns*4;s.height=rows*4;s.format=kBc3Srgb;s.pitch=pitch;s.image.assign(data,data+size_t(pitch)*rows*16);const auto px=decode(s);size_t n=0;for(size_t i=3;i<px.size();i+=4)n+=px[i]>=128;return double(n)/double(px.size()/4);};
    const double whole=covered(leaf.image.data(),128,128,leaf.pitch),distant=covered(leaf.mips.data()+leaf.mip_offsets[3],8,8,64);std::printf("coverage %.2f, at 32 x 32 %.2f\n",whole,distant);assert(std::fabs(whole-distant)<.12);
    const auto file=pack({{"skin",skin},{"a name that is longer than thirty-one letters",leaf}});assert(std::memcmp(file.data(),"WMTX",4)==0&&file[4]==1&&file[8]==2&&file.size()>skin.image.size()+skin.mips.size()+leaf.image.size()+leaf.mips.size());
    assert(encode(flat,64,63,true).levels==0);
    std::puts("actor_textures_bc: ok");return 0;
}
