// Renderer-independent guest HUD storage. Guest buffers are copied before publication.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <chrono>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace guestmods::hud {
using Handle = uint32_t;
inline constexpr uint32_t kMaxCommands=1024, kMaxImages=32, kMaxLists=2, kMaxVertices=32768, kMaxClipDepth=16;
inline constexpr size_t kMaxPixels=16*1024*1024, kMaxText=64*1024;
inline constexpr size_t kMaxPortPixels=48*1024*1024;  // the port's own pages at most (Store::raise_pixel_quota)
inline constexpr uint32_t kMaxPortImages=96;  // the port's own pages at most (Store::raise_image_quota)
// Optional HUD features a mod finds with an unsigned setting (wwhd_setting_get, guest_mods.cpp); 0 / missing on
// older hosts. "hud.mirrored-images.version" 1: an image's reversed UVs (u1 < u0, v1 < v0) sample it mirrored.
inline constexpr uint32_t kMirroredImagesVersion=1;
struct Image { uint32_t width,height; std::vector<uint8_t> rgba; };
enum class Anchor : uint32_t { Center,TopLeft,Top,TopRight,Left,Right,BottomLeft,Bottom,BottomRight };
enum class Blend : uint32_t { Alpha,Additive };
struct Point {float x,y;};
// Preserve height-based game coordinates, extending the horizontal virtual canvas.
// Anchors shift the authored 16:9 edge to the corresponding displayed edge. anchor_extra overrides
// the half extra width for the HUD aspect constraint (aspect.h); it centres the canvas unchanged.
inline Point anchored(float x,float y,Anchor anchor,float width,float height,float base_width,float base_height,
                      float anchor_extra=std::numeric_limits<float>::quiet_NaN()) {
    float scale=height/base_height,extra=(width/scale-base_width)*.5f;
    if(!std::isfinite(anchor_extra))anchor_extra=extra;
    float shift=0;
    if(anchor==Anchor::TopLeft||anchor==Anchor::Left||anchor==Anchor::BottomLeft)shift=-anchor_extra;
    if(anchor==Anchor::TopRight||anchor==Anchor::Right||anchor==Anchor::BottomRight)shift=anchor_extra;
    return {(extra+x+shift)*scale,y*scale};
}
struct Command {
    enum Kind { Rect,Text,Picture,RectOutline,Circle,CircleOutline,Line,ClipPush,ClipPop } kind=Rect;
    float x=0,y=0,w=0,h=0,size=0;
    float thickness=1,rotation=0,u0=0,v0=0,u1=1,v1=1;
    Anchor anchor=Anchor::Center;
    Blend blend=Blend::Alpha;
    uint32_t rgba=0xFFFFFFFF;
    std::string text;
    std::shared_ptr<const Image> image;
    uint32_t font=0;  // a mod's text that asks for one of the game's fonts (mod_hud_font.h), until its list is finished
};
struct List {
    std::string owner;
    uint32_t screen=0;
    size_t text_bytes=0,vertices=0;
    uint32_t clip_depth=0;
    bool invalid=false;
    bool fonts=false;  // it has a text that asks for one of the game's fonts
    uint64_t step=0;  // the logic step it was committed in (Store::set_step)
    std::vector<Command> commands;
};
// Frame interpolation: a list committed once per logic step is drawn between the step before and this
// one (positions, sizes, thickness, rotation) when both lists have the same elements (kind, anchor,
// blend, text, picture, colour aside) in the same order; an element that moved more than `kSnap` units
// is drawn where it is.
inline constexpr float kSnap=256.f;
inline bool blendable(const Command& a,const Command& b) {
    return a.kind==b.kind&&a.anchor==b.anchor&&a.blend==b.blend&&a.text==b.text&&a.image==b.image;
}
inline float lerp(float a,float b,float t) {return a+(b-a)*t;}
// the list drawn at fraction t (0: `before`, 1: `after`); nullptr when they do not match
inline std::shared_ptr<const List> blend_lists(const List& before,const List& after,float t) {
    if(before.commands.size()!=after.commands.size()||before.screen!=after.screen)return nullptr;
    auto out=std::make_shared<List>(after);
    bool moved=false;
    for(size_t i=0;i<after.commands.size();++i) {
        const Command& a=before.commands[i];const Command& b=after.commands[i];
        if(!blendable(a,b))return nullptr;
        if(std::abs(b.x-a.x)>kSnap||std::abs(b.y-a.y)>kSnap||std::abs(b.w-a.w)>kSnap||std::abs(b.h-a.h)>kSnap)continue;
        Command& c=out->commands[i];
        c.x=lerp(a.x,b.x,t);c.y=lerp(a.y,b.y,t);c.w=lerp(a.w,b.w,t);c.h=lerp(a.h,b.h,t);
        c.size=lerp(a.size,b.size,t);c.thickness=lerp(a.thickness,b.thickness,t);
        if(std::abs(b.rotation-a.rotation)<=3.2f)c.rotation=lerp(a.rotation,b.rotation,t);
        if(c.kind!=Command::Line){c.w=std::max(c.w,0.f);c.h=std::max(c.h,0.f);}
        moved=moved||c.x!=b.x||c.y!=b.y||c.w!=b.w||c.h!=b.h||c.size!=b.size||c.rotation!=b.rotation;
    }
    return moved?std::shared_ptr<const List>(out):nullptr;
}
class Store {
    struct OwnedImage { std::string owner; std::shared_ptr<const Image> image; };
    std::mutex mutex;
    uint64_t next=1;
    // A process-specific epoch also distinguishes a full-state load in a fresh process.
    uint64_t generation=uint64_t(std::chrono::steady_clock::now().time_since_epoch().count())|1;
    std::map<Handle,List> pending;
    std::map<Handle,OwnedImage> images;
    std::map<std::string,std::vector<std::weak_ptr<const Image>>> allocations;
    std::map<std::string,size_t> raised_pixels;  // (raise_pixel_quota)
    std::map<std::string,uint32_t> raised_images;  // (raise_image_quota)
    std::map<std::pair<std::string,uint32_t>,std::shared_ptr<const List>> published;
    std::map<std::pair<std::string,uint32_t>,std::shared_ptr<const List>> previous;  // (the one it replaced)
    std::atomic<uint64_t> step_{0};
    std::atomic<float> fraction_{1.f};
    std::atomic<bool> visible{false};
    std::atomic<float> pixel_scale[2]{0.f,0.f};
    std::map<std::string,std::string> errors;
    Handle handle() {return next<=UINT32_MAX?uint32_t(next++):0;}
    static bool uv(float v) {return v>=0&&v<=1;}
    static bool geometry(const Command& c) {
        return std::isfinite(c.x)&&std::isfinite(c.y)&&std::isfinite(c.w)&&std::isfinite(c.h)&&
               std::isfinite(c.size)&&std::abs(c.x)<=65536&&std::abs(c.y)<=65536&&
               std::abs(c.w)<=65536&&std::abs(c.h)<=65536&&c.size>=0&&c.size<=1024&&
               (c.kind==Command::Line||(c.w>=0&&c.h>=0))&&
               std::isfinite(c.thickness)&&c.thickness>0&&c.thickness<=1024&&
               std::isfinite(c.rotation)&&std::abs(c.rotation)<=65536&&
               std::isfinite(c.u0)&&std::isfinite(c.v0)&&std::isfinite(c.u1)&&std::isfinite(c.v1)&&
               uv(c.u0)&&uv(c.v0)&&uv(c.u1)&&uv(c.v1)&&
               // an image with u1 < u0 (or v1 < v0) is drawn mirrored on that axis (HUD v3)
               (c.kind==Command::Picture||(c.u1>=c.u0&&c.v1>=c.v0))&&
               uint32_t(c.anchor)<=uint32_t(Anchor::BottomRight)&&uint32_t(c.blend)<=uint32_t(Blend::Additive);
    }
    static bool utf8(const std::string& text) {
        for(size_t i=0;i<text.size();) {
            uint32_t cp=uint8_t(text[i++]);unsigned more=0;uint32_t minimum=0;
            if(cp<0x80){if(!cp)return false;continue;}
            if(cp>=0xC2&&cp<=0xDF){more=1;minimum=0x80;cp&=31;}
            else if(cp>=0xE0&&cp<=0xEF){more=2;minimum=0x800;cp&=15;}
            else if(cp>=0xF0&&cp<=0xF4){more=3;minimum=0x10000;cp&=7;}
            else return false;
            if(more>text.size()-i)return false;
            while(more--){uint8_t next=uint8_t(text[i++]);if((next&0xC0)!=0x80)return false;cp=(cp<<6)|(next&63);}
            if(cp<minimum||cp>0x10FFFF||(cp>=0xD800&&cp<=0xDFFF))return false;
        }
        return true;
    }
    bool append_locked(const std::string& owner,Handle handle,Command command) {
        auto it=pending.find(handle);
        if(it==pending.end()||it->second.owner!=owner)return false;
        auto& list=it->second;
        bool clip=command.kind==Command::ClipPush||command.kind==Command::ClipPop;
        if((command.kind==Command::ClipPush&&list.clip_depth>=kMaxClipDepth)||
           (command.kind==Command::ClipPop&&!list.clip_depth)) {
            list.invalid=true;errors[owner]="HUD draw list dropped: invalid clip nesting";return false;
        }
        size_t vertices=clip?0:command.kind==Command::Text?std::min(command.text.size(),kMaxText+1)*4:
                        (command.kind==Command::Circle||command.kind==Command::CircleOutline)?256:32;
        if(list.invalid||!geometry(command)||(command.kind==Command::Text&&!utf8(command.text))||list.commands.size()>=kMaxCommands||
           command.text.size()>kMaxText-list.text_bytes||vertices>kMaxVertices-list.vertices) {
            list.invalid=true;errors[owner]="HUD draw list dropped: invalid geometry or element/vertex/text limit";
            return false;
        }
        if(command.kind==Command::ClipPush)++list.clip_depth;
        if(command.kind==Command::ClipPop)--list.clip_depth;
        list.fonts|=command.font!=0;
        list.text_bytes+=command.text.size();list.vertices+=vertices;
        list.commands.push_back(std::move(command));return true;
    }
public:
    Handle begin(const std::string& owner,uint32_t screen) {
        std::lock_guard lock(mutex);
        if(owner.empty()||screen>2)return 0;
        size_t count=0;for(const auto& [h,list]:pending)count+=list.owner==owner;
        if(count>=kMaxLists){errors[owner]="HUD pending-list limit exceeded";return 0;}
        Handle h=handle();if(h)pending.emplace(h,List{owner,screen});return h;
    }
    bool fail(const std::string& owner,Handle h,const std::string& message) {
        std::lock_guard lock(mutex);auto it=pending.find(h);
        if(it!=pending.end()&&it->second.owner==owner){it->second.invalid=true;errors[owner]=message;}
        return false;
    }
    bool append(const std::string& owner,Handle h,Command command) {
        // Image references can only come from the ownership-checked picture() method.
        if(command.kind==Command::Picture||command.image||command.kind<Command::Rect||command.kind>Command::ClipPop)
            return fail(owner,h,"HUD draw list dropped: invalid primitive");
        std::lock_guard lock(mutex);return append_locked(owner,h,std::move(command));
    }
    Handle create_image(const std::string& owner,uint32_t width,uint32_t height,uint32_t stride,
                        const uint8_t* source,size_t bytes) {
        if(owner.empty()||!source||!width||!height||width>2048||height>2048||uint64_t(width)*4>stride)return 0;
        const uint64_t required=uint64_t(height-1)*stride+uint64_t(width)*4;
        const size_t size=size_t(width)*height*4;
        if(required>bytes||size>kMaxPixels)return 0;
        std::lock_guard lock(mutex);
        auto& live=allocations[owner];size_t used=0,count=0;
        std::erase_if(live,[](const auto& weak){return weak.expired();});
        for(const auto& weak:live)if(auto image=weak.lock()){used+=image->rgba.size();++count;}
        auto raised=raised_pixels.find(owner);
        const size_t limit=raised==raised_pixels.end()?kMaxPixels:raised->second;
        auto raised_count=raised_images.find(owner);
        const uint32_t most=raised_count==raised_images.end()?kMaxImages:raised_count->second;
        if(count>=most||used>limit-size)return 0;
        Handle h=handle();if(!h)return 0;
        auto image=std::make_shared<Image>();image->width=width;image->height=height;image->rgba.resize(size);
        for(uint32_t y=0;y<height;++y)std::copy_n(source+size_t(y)*stride,size_t(width)*4,image->rgba.data()+size_t(y)*width*4);
        images.emplace(h,OwnedImage{owner,image});live.push_back(image);return h;
    }
    // The port's own pages only (host code; a mod has no call that reaches this, and mods keep
    // kMaxPixels): a higher limit for an owner's images, for text that needs it on a large screen,
    // between kMaxPixels and kMaxPortPixels. It only ever rises.
    void raise_pixel_quota(const std::string& owner,size_t bytes) {
        std::lock_guard lock(mutex);auto& limit=raised_pixels[owner];
        limit=std::max(limit,std::clamp(bytes,kMaxPixels,kMaxPortPixels));
    }
    // Likewise for the number of an owner's images (kMaxImages), between kMaxImages and kMaxPortImages:
    // a port page's text pages, its boxes and those it released that a list still draws.
    void raise_image_quota(const std::string& owner,uint32_t count) {
        std::lock_guard lock(mutex);auto& limit=raised_images[owner];
        limit=std::max(limit,std::clamp(count,kMaxImages,kMaxPortImages));
    }
    bool picture(const std::string& owner,Handle list,Handle image,Command command) {
        std::lock_guard lock(mutex);auto it=images.find(image);
        if(it==images.end()||it->second.owner!=owner) {
            auto pending_list=pending.find(list);
            if(pending_list!=pending.end()&&pending_list->second.owner==owner) {
                pending_list->second.invalid=true;errors[owner]="HUD draw list dropped: invalid texture handle";
            }
            return false;
        }
        command.kind=Command::Picture;command.image=it->second.image;
        return append_locked(owner,list,std::move(command));
    }
    bool release(const std::string& owner,Handle h) {
        std::lock_guard lock(mutex);auto it=images.find(h);
        if(it==images.end()||it->second.owner!=owner)return false;
        images.erase(it);return true;
    }
    // The commands of a list that is being recorded, taken out (false: no text in it asks for a game font, or the list is dropped
    // anyway: nothing is touched) and put back changed
    // by the port (a mod's texts in the game's font become pictures, mod_hud_font.h). Pictures count as any element's.
    bool take(const std::string& owner,Handle h,std::vector<Command>& out) {
        std::lock_guard lock(mutex);auto it=pending.find(h);
        if(it==pending.end()||it->second.owner!=owner||it->second.invalid||!it->second.fonts)return false;
        out=std::move(it->second.commands);it->second.commands.clear();return true;
    }
    void put(const std::string& owner,Handle h,std::vector<Command> commands) {
        std::lock_guard lock(mutex);auto it=pending.find(h);
        if(it==pending.end()||it->second.owner!=owner)return;
        if(commands.size()>kMaxCommands+64){it->second.invalid=true;errors[owner]="HUD draw list dropped: too many elements";}
        it->second.commands=std::move(commands);
    }
    bool commit(const std::string& owner,Handle h) {
        std::lock_guard lock(mutex);auto it=pending.find(h);
        if(it==pending.end()||it->second.owner!=owner)return false;
        auto key=std::make_pair(owner,it->second.screen);
        if(it->second.clip_depth){it->second.invalid=true;errors[owner]="HUD draw list dropped: unbalanced clip stack";}
        bool valid=!it->second.invalid;
        auto old=published.find(key);
        if(old!=published.end())previous[key]=old->second;else previous.erase(key);
        if(!valid||it->second.commands.empty())published.erase(key);
        else {it->second.step=step_.load(std::memory_order_relaxed);published[key]=std::make_shared<const List>(std::move(it->second));}
        visible.store(!published.empty(),std::memory_order_release);
        pending.erase(it);return valid;
    }
    bool cancel(const std::string& owner,Handle h) {
        std::lock_guard lock(mutex);auto it=pending.find(h);
        if(it==pending.end()||it->second.owner!=owner)return false;
        pending.erase(it);return true;
    }
    std::vector<std::shared_ptr<const List>> snapshot(uint32_t screen) {
        std::lock_guard lock(mutex);std::vector<std::shared_ptr<const List>> out;
        const float t=fraction_.load(std::memory_order_relaxed);
        for(const auto& [key,list]:published) {
            if(key.second!=screen&&key.second!=2)continue;
            auto before=previous.find(key);
            std::shared_ptr<const List> blended;
            if(t<1.f&&before!=previous.end()&&before->second->step+1==list->step&&list->step==step_.load(std::memory_order_relaxed))
                blended=blend_lists(*before->second,*list,t);
            out.push_back(blended?blended:list);
        }
        return out;
    }
    // frame interpolation (interp.cpp): the logic step lists are committed in, and the fraction between
    // the step before and this one of the frame being drawn (1: exact, or interpolation off)
    void set_step(uint64_t step) {step_.store(step,std::memory_order_relaxed);}
    uint64_t step() const {return step_.load(std::memory_order_relaxed);}
    void set_fraction(float t) {fraction_.store(std::isfinite(t)?std::clamp(t,0.f,1.f):1.f,std::memory_order_relaxed);}
    void note(const std::string& owner,const std::string& message) {std::lock_guard lock(mutex);errors[owner]=message;}
    std::string error(const std::string& owner) {std::lock_guard lock(mutex);auto it=errors.find(owner);return it==errors.end()?std::string{}:it->second;}
    void drop(const std::string& owner) {
        std::lock_guard lock(mutex);
        std::erase_if(pending,[&](const auto& item){return item.second.owner==owner;});
        std::erase_if(published,[&](const auto& item){return item.first.first==owner;});
        std::erase_if(previous,[&](const auto& item){return item.first.first==owner;});
        visible.store(!published.empty(),std::memory_order_release);
    }
    uint64_t state_generation() {std::lock_guard lock(mutex);return generation;}
    // The real pixels per screen unit a screen's lists were last presented at (the TV: its 1280 x 720
    // units, the GamePad: its 854 x 480), from the renderer; 0 before the first presentation. A list
    // can compose its pictures at that size (story_notebook_font.h).
    void note_pixels(uint32_t screen,float pixels) {
        if(screen<2&&std::isfinite(pixels)&&pixels>0)pixel_scale[screen].store(pixels,std::memory_order_relaxed);
    }
    float pixels(uint32_t screen) const {return screen<2?pixel_scale[screen].load(std::memory_order_relaxed):0.f;}
    bool active() const {return visible.load(std::memory_order_acquire);}
    void reset() {
        std::lock_guard lock(mutex);pending.clear();images.clear();published.clear();previous.clear();
        visible.store(false,std::memory_order_release);
        // Old render snapshots may still own pixels: keep their weak quota records.
        if(++generation==0)generation=1;
    }
};
inline Store& store() {static Store value;return value;}
} // namespace guestmods::hud
