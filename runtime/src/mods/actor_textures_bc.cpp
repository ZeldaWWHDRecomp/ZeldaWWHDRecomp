// SPDX-License-Identifier: MPL-2.0
#include "actor_textures_bc.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
namespace actor_textures_bc {
namespace {
using Colour=std::array<float,3>;
struct Level {uint32_t width,height,columns,rows,pitch;size_t size;};
// LatteAddrLib's linear aligned surfaces: levels above 0 are padded to powers of two, a row of blocks to 64 of them
Level level_of(uint32_t width,uint32_t height,uint32_t level,uint32_t block){
    const uint32_t w=std::max(1u,width>>level),h=std::max(1u,height>>level);
    const uint32_t pw=level?std::bit_ceil(w):w,ph=level?std::bit_ceil(h):h;
    Level l{w,h,(w+3)/4,(h+3)/4,0,0};l.pitch=((pw+3)/4+63)/64*64;l.size=size_t(l.pitch)*((ph+3)/4)*block;return l;
}
uint32_t level_count(uint32_t width,uint32_t height){return uint32_t(std::bit_width(std::max(width,height)));}
uint16_t pack565(const Colour& c){
    auto q=[](float v,int n){return uint32_t(std::clamp(std::lround(v*float(n)/255.f),0L,long(n)));};
    return uint16_t(q(c[0],31)<<11|q(c[1],63)<<5|q(c[2],31));
}
Colour unpack565(uint16_t v){const int r=v>>11,g=v>>5&63,b=v&31;return {float(r<<3|r>>2),float(g<<2|g>>4),float(b<<3|b>>2)};}
struct ColourBlock {uint16_t a=0,b=0;uint32_t bits=0;float error=1e30f;};
// four colours: the two ends and the two between them
ColourBlock fit(const std::array<Colour,16>& px,uint16_t a,uint16_t b){
    if(a<b)std::swap(a,b);
    ColourBlock out{a,b,0,0};Colour p[4]={unpack565(a),unpack565(b)};const int count=a==b?1:4;
    for(int k=0;k<3;++k){p[2][k]=(2*p[0][k]+p[1][k])/3;p[3][k]=(p[0][k]+2*p[1][k])/3;}
    for(int i=0;i<16;++i){float best=1e30f;uint32_t at=0;for(int j=0;j<count;++j){const float r=px[i][0]-p[j][0],g=px[i][1]-p[j][1],bl=px[i][2]-p[j][2],d=r*r+g*g+bl*bl;if(d<best){best=d;at=uint32_t(j);}}out.bits|=at<<(2*i);out.error+=best;}
    return out;
}
ColourBlock compress(const std::array<Colour,16>& px){
    Colour mean{},low{255,255,255},high{};for(const auto& c:px)for(int k=0;k<3;++k){mean[k]+=c[k]/16;low[k]=std::min(low[k],c[k]);high[k]=std::max(high[k],c[k]);}
    // the direction the colours spread along: the covariance's main axis
    float cov[6]={};for(const auto& c:px){const float r=c[0]-mean[0],g=c[1]-mean[1],b=c[2]-mean[2];cov[0]+=r*r;cov[1]+=r*g;cov[2]+=r*b;cov[3]+=g*g;cov[4]+=g*b;cov[5]+=b*b;}
    Colour axis{high[0]-low[0],high[1]-low[1],high[2]-low[2]};
    for(int n=0;n<6;++n){const Colour v{cov[0]*axis[0]+cov[1]*axis[1]+cov[2]*axis[2],cov[1]*axis[0]+cov[3]*axis[1]+cov[4]*axis[2],cov[2]*axis[0]+cov[4]*axis[1]+cov[5]*axis[2]};const float m=std::max({std::fabs(v[0]),std::fabs(v[1]),std::fabs(v[2])});if(m<1e-6f)break;axis={v[0]/m,v[1]/m,v[2]/m};}
    const float length=axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2];float lo=0,hi=0;
    if(length>1e-6f)for(const auto& c:px){const float t=((c[0]-mean[0])*axis[0]+(c[1]-mean[1])*axis[1]+(c[2]-mean[2])*axis[2])/length;lo=std::min(lo,t);hi=std::max(hi,t);}
    auto at=[&](float t){Colour c;for(int k=0;k<3;++k)c[k]=std::clamp(mean[k]+axis[k]*t,0.f,255.f);return c;};
    ColourBlock best=fit(px,pack565(at(hi)),pack565(at(lo)));
    {const float inset=(hi-lo)/16;const auto tighter=fit(px,pack565(at(hi-inset)),pack565(at(lo+inset)));if(tighter.error<best.error)best=tighter;}
    // better ends for the chosen steps (least squares), as long as it helps
    for(int n=0;n<3&&best.error>0&&best.a!=best.b;++n){
        static constexpr float weight[4]={1,0,2.f/3,1.f/3};float aa=0,ab=0,bb=0;Colour x{},y{};
        for(int i=0;i<16;++i){const float u=weight[best.bits>>(2*i)&3],v=1-u;aa+=u*u;ab+=u*v;bb+=v*v;for(int k=0;k<3;++k){x[k]+=u*px[i][k];y[k]+=v*px[i][k];}}
        const float det=aa*bb-ab*ab;if(std::fabs(det)<1e-4f)break;Colour a,b;
        for(int k=0;k<3;++k){a[k]=std::clamp((x[k]*bb-y[k]*ab)/det,0.f,255.f);b[k]=std::clamp((y[k]*aa-x[k]*ab)/det,0.f,255.f);}
        const auto next=fit(px,pack565(a),pack565(b));if(next.error>=best.error)break;best=next;
    }
    return best;
}
void put(uint8_t* out,const ColourBlock& c){out[0]=uint8_t(c.a);out[1]=uint8_t(c.a>>8);out[2]=uint8_t(c.b);out[3]=uint8_t(c.b>>8);for(int i=0;i<4;++i)out[4+i]=uint8_t(c.bits>>(8*i));}
void alpha_steps(int a,int b,int (&p)[8]){p[0]=a;p[1]=b;for(int i=2;i<8;++i)p[i]=((8-i)*a+(i-1)*b+3)/7;}
void put_alpha(uint8_t* out,const std::array<int,16>& v){
    const int high=*std::max_element(v.begin(),v.end()),low=*std::min_element(v.begin(),v.end());std::memset(out,0,8);out[0]=uint8_t(high);out[1]=uint8_t(low);if(high==low)return;
    int p[8];alpha_steps(high,low,p);uint64_t bits=0;for(int i=0;i<16;++i){int best=1000;uint64_t at=0;for(int j=0;j<8;++j)if(const int d=std::abs(v[size_t(i)]-p[j]);d<best){best=d;at=uint64_t(j);}bits|=at<<(3*i);}
    for(int i=0;i<6;++i)out[2+i]=uint8_t(bits>>(8*i));
}
// one level as rows of blocks, each row `pitch` blocks long
void encode_level(const std::vector<float>& px,const Level& l,bool alpha,uint8_t* out){
    const uint32_t block=alpha?16:8;
    for(uint32_t by=0;by<l.rows;++by)for(uint32_t bx=0;bx<l.columns;++bx){
        std::array<Colour,16> c;std::array<int,16> a;uint32_t seen=0;Colour visible{};
        for(uint32_t i=0;i<16;++i){const uint32_t x=std::min(bx*4+i%4,l.width-1),y=std::min(by*4+i/4,l.height-1);const float* t=&px[(size_t(y)*l.width+x)*4];c[i]={t[0],t[1],t[2]};a[i]=int(std::lround(t[3]));if(a[i]>0){++seen;for(int k=0;k<3;++k)visible[k]+=t[k];}}
        uint8_t* at=out+(size_t(by)*l.pitch+bx)*block;
        if(alpha){put_alpha(at,a);at+=8;if(seen&&seen<16)for(uint32_t i=0;i<16;++i)if(!a[i])c[i]={visible[0]/float(seen),visible[1]/float(seen),visible[2]/float(seen)};}
        put(at,compress(c));
    }
}
float to_linear(float v){v/=255;return v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
float to_srgb(float v){return 255*(v<=.0031308f?12.92f*v:1.055f*std::pow(v,1/2.4f)-.055f);}
// The next smaller copy in linear light. The colour of a cut-out's clear texels doesn't count, so its edges keep their
// colour. Odd sides: every texel covers the source texels it touches.
std::vector<float> half(const std::vector<float>& in,uint32_t w,uint32_t h,bool alpha){
    const uint32_t dw=std::max(1u,w/2),dh=std::max(1u,h/2);std::vector<float> out(size_t(dw)*dh*4);
    for(uint32_t y=0;y<dh;++y)for(uint32_t x=0;x<dw;++x){
        const uint32_t x0=x*w/dw,x1=std::max(x0+1,(x+1)*w/dw),y0=y*h/dh,y1=std::max(y0+1,(y+1)*h/dh);float sum[4]={},plain[3]={},n=0;
        for(uint32_t yy=y0;yy<y1;++yy)for(uint32_t xx=x0;xx<x1;++xx){const float* t=&in[(size_t(yy)*w+xx)*4];const float weight=alpha?t[3]:1;for(int k=0;k<3;++k){sum[k]+=t[k]*weight;plain[k]+=t[k];}sum[3]+=t[3];n+=1;}
        float* o=&out[(size_t(y)*dw+x)*4];for(int k=0;k<3;++k)o[k]=!alpha||sum[3]<=0?plain[k]/n:sum[k]/sum[3];o[3]=sum[3]/n;
    }
    return out;
}
// A cut-out's smaller copies keep the part of the picture that is drawn: averaging alone thins leaves and fins out at a
// distance until they vanish. The alpha of each level is scaled so that as much of it passes the alpha test as at level 0.
float coverage(const std::vector<float>& px,float scale){size_t n=0;for(size_t i=3;i<px.size();i+=4)n+=px[i]*scale>=.5f;return float(n)/float(px.size()/4);}
float keep_coverage(const std::vector<float>& px,float wanted){
    if(wanted<=0||wanted>=1)return 1;float low=.25f,high=4;for(int n=0;n<12;++n){const float middle=(low+high)/2;(coverage(px,middle)<wanted?low:high)=middle;}
    return (low+high)/2;
}
}
size_t stored_bytes(uint32_t width,uint32_t height,bool alpha){
    const uint32_t block=alpha?16:8,levels=level_count(width,height);size_t mips=0;for(uint32_t n=1;n<levels;++n)mips=(mips+255)/256*256+level_of(width,height,n,block).size;
    return level_of(width,height,0,block).size+mips;
}
Surface encode(std::span<const uint8_t> rgba,uint32_t width,uint32_t height,bool alpha){
    Surface out;if(!width||!height||rgba.size()!=size_t(width)*height*4)return out;
    const uint32_t block=alpha?16:8;out.width=width;out.height=height;out.format=alpha?kBc3Srgb:kBc1Srgb;out.levels=level_count(width,height);
    float linear[256];for(int i=0;i<256;++i)linear[i]=to_linear(float(i));
    std::vector<float> level(rgba.size()),shown(rgba.size());
    for(size_t i=0;i<rgba.size();++i){const bool a=i%4==3;level[i]=a?(alpha?float(rgba[i])/255:1):linear[rgba[i]];shown[i]=a?(alpha?float(rgba[i]):255):float(rgba[i]);}
    const float wanted=alpha?coverage(level,1):1;
    const Level first=level_of(width,height,0,block);out.pitch=first.pitch;out.image.assign(first.size,0);encode_level(shown,first,alpha,out.image.data());out.mip_offsets[0]=uint32_t(first.size);
    for(uint32_t n=1,w=width,h=height;n<out.levels;++n){
        level=half(level,w,h,alpha);const Level l=level_of(width,height,n,block);w=l.width;h=l.height;
        const float scale=alpha?keep_coverage(level,wanted):1;shown.resize(level.size());for(size_t i=0;i<level.size();++i)shown[i]=i%4==3?std::min(1.f,level[i]*scale)*255:std::clamp(to_srgb(level[i]),0.f,255.f);
        const size_t at=(out.mips.size()+255)/256*256;out.mips.resize(at+l.size,0);if(n>=2)out.mip_offsets[n-1]=uint32_t(at);encode_level(shown,l,alpha,out.mips.data()+at);
    }
    return out;
}
std::vector<uint8_t> decode(const Surface& s){
    std::vector<uint8_t> out(size_t(s.width)*s.height*4);const bool alpha=s.format==kBc3Srgb;
    for(uint32_t y=0;y<s.height;++y)for(uint32_t x=0;x<s.width;++x){
        const uint8_t* b=&s.image[(size_t(y/4)*s.pitch+x/4)*(alpha?16u:8u)];uint8_t* o=&out[(size_t(y)*s.width+x)*4];const uint32_t i=y%4*4+x%4;o[3]=255;
        if(alpha){int p[8];alpha_steps(b[0],b[1],p);uint64_t bits=0;for(int k=0;k<6;++k)bits|=uint64_t(b[2+k])<<(8*k);o[3]=uint8_t(b[0]>b[1]?p[bits>>(3*i)&7]:b[0]);b+=8;}
        const uint16_t e0=uint16_t(b[0]|b[1]<<8),e1=uint16_t(b[2]|b[3]<<8);const uint32_t bits=uint32_t(b[4])|uint32_t(b[5])<<8|uint32_t(b[6])<<16|uint32_t(b[7])<<24,k=bits>>(2*i)&3;const Colour p=unpack565(e0),q=unpack565(e1);
        for(int c=0;c<3;++c)o[c]=uint8_t(k==0?p[c]:k==1?q[c]:k==2?(2*p[c]+q[c])/3:(p[c]+2*q[c])/3);
    }
    return out;
}
std::vector<uint8_t> pack(const std::vector<Named>& list){
    std::vector<uint8_t> out;auto word=[&](uint32_t v){for(int k=0;k<4;++k)out.push_back(uint8_t(v>>(8*k)));};
    for(char c:{'W','M','T','X'})out.push_back(uint8_t(c));word(1);word(uint32_t(list.size()));
    for(const auto& [name,s]:list){std::array<char,32> text{};std::copy_n(name.begin(),std::min<size_t>(name.size(),31),text.begin());for(char c:text)out.push_back(uint8_t(c));
        for(uint32_t v:{s.width,s.height,s.format,s.levels,s.pitch})word(v);for(uint32_t v:s.mip_offsets)word(v);word(uint32_t(s.image.size()));word(uint32_t(s.mips.size()));}
    for(const auto& entry:list)for(const auto* data:{&entry.surface.image,&entry.surface.mips}){while(out.size()%16)out.push_back(0);out.insert(out.end(),data->begin(),data->end());}
    return out;
}
}
