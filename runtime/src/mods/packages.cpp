#include "game_clips_source.h"
#include "../exception_report.h"
#include "packages.h"
#include "build_constraint.h"
#include "mod_stages_manifest.h"
#include "story_game_objects_package.h"
#include "manager.h"
#include "mods.h"
#include "camera_mouse.h"
#include "traversal.h"
#include "mod_archive.h"
#include "mod_hash.h"
#include "catalogue_setup.h"
#include "guest_build.h"
#include "guest_addr.h"
#include "guest_png.h"
#include "guest_hud.h"
#include "content.h"
#include "cemu_pack.h"
#include "save_backup.h"
#include "../platform/host.h"
#include "wwhd_mod.h"
#include "story_manifest.h"
#include "guest_actor_textures_manifest.h"
#include "skinned_model_textures.h"
#include "story_scene_needs.h"
#include "static_model_validation.h"
#include "startup_plan.h"
#include "skinned_model_validation.h"
#include "player_model_packages.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <unordered_set>

namespace mods::packages {
namespace {
namespace fs=std::filesystem;
using json::Value;
struct Requirement {std::string id,version;};
struct Manifest {
    save_profile::Declaration save_profile;
    Value world; // cached validated manifest for aggregate actor/scene graph checks
    std::string id,name,version,author,description,kind,binary,problem,fingerprint,trust_fingerprint,manifest_fingerprint; // fingerprint: SHA-256 of the native library or guest ELF
    std::vector<Requirement> dependencies;
    bool story_optional=false;  // {"id": "story-notebook", "optional": true}: its story content plays only with the notebook
    std::vector<std::string> conflicts;
    std::vector<Option> options;
    std::map<std::string,bool> settings;
    content::Files files;
    std::vector<std::pair<std::string,std::string>> content_hashes;
    std::shared_ptr<cemu::Pack> graphics;
    uint32_t heap_size=256*1024;
    int guest_api=0;  // guest.api_version
    std::vector<catalogue::Step> setup;
    std::vector<std::string> setup_tools;
    bool experimental=false;
    bool gameplay=false;  // "gameplay": true: it changes how the game plays (online co-op checks it; coop_modset.h)
    // the Story Notebook package's "notebook" block (the notebook's look): its files and its layout
    // folder, exempt from the HUD texture budget with limits of their own (notebook_look)
    std::set<std::string> notebook_files;
    std::string notebook_folder;
    // the pictures the package's stage rooms ("textures", "extra_materials") and actor textures name: the stage builder
    // and the actor texture loader check them with limits of their own, so they are not HUD textures (budget below)
    std::set<std::string> world_pictures;
};
struct Record {Manifest manifest;fs::path path;bool active=false,loading=false;std::string status,error;Value startup_config;};
std::mutex mutex;
std::map<std::string,Record> records;
Value database;
fs::path root;
// the story cache folder (story_cache_directory), set with root; its own mutex, not the manager's
std::mutex story_mutex;
std::string story_dir;
bool ready=false,guests_started=false,code_mod_support=false;
bool metadata_ready=false, activation_ready=false, metadata_needs_save=false;
std::vector<std::string> metadata_sequence;
std::map<std::string,std::string> save_profile_inventory;
std::set<std::string> save_profile_session_enabled;
std::map<std::string,bool> save_profile_builtins;
std::vector<std::string> guest_startup_ids;
save_profile::Selection planned_save_profile, frozen_save_profile;
std::string save_profile_problem;
bool save_profile_frozen=false, save_profile_supported=true;
std::string save_profile_unsupported_reason;
GuestInspect guest_inspect;
GuestBuild guest_build;
std::set<std::string> validated_guest_cache;
content::Files startup_content;
std::string last_problem;
// The last startup plan's skipped mods: ID -> the message shown next to it in Settings → Mods (Record::error)
std::map<std::string,std::string> skip_reasons;
std::vector<std::string> notices;
std::atomic<bool> dirty{false},running{false},profile_changed{false};
ReadMemory read_memory=nullptr;WriteMemory write_memory=nullptr;
void require(bool ok,const std::string& message){if(!ok)exception_report::raise(message);}
// a dependency that isn't installed: the story system's required package is downloaded by the manager
std::string missing(const std::string& id){return id==story_notebook::kNotebookPackage?"Needs the Story Notebook quest (downloading\xE2\x80\xA6)":"Missing dependency: "+id;}
bool id_ok(const std::string& s){return !s.empty()&&s.size()<=64&&s[0]!='.'&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.';});}
std::array<unsigned,3> version(const std::string& s) {
    std::array<unsigned,3> result{};size_t p=0;
    for(int i=0;i<3;i++){size_t end=i==2?s.size():s.find('.',p);require(end!=std::string::npos&&end>p,"Version must be major.minor.patch");auto parse=std::from_chars(s.data()+p,s.data()+end,result[i]);require(parse.ec==std::errc()&&parse.ptr==s.data()+end,"Invalid version");p=end+1;}
    return result;
}
std::string string_field(const Value& v,const char* key,bool optional=false,size_t limit=8192){const auto& f=v.get(key);if(optional&&f.type==Value::Null)return {};require(f.type==Value::String&&f.text.size()<=limit&&f.text.find('\0')==std::string::npos,"Invalid field: "+std::string(key));return f.text;}
using hash::sha256_file;
// The manifest sections the story system reads (story_manifest.h, story_world_manifest.h)
constexpr const char* kStorySections[]={"quests","charts","letters","items","models","actors","scenes","paths"};
// The Story Notebook package's "notebook" block: {"icon": png, "model": glb, "layout": json}. Only that
// package has one. Its files are its own: a PNG icon (up to 1024 x 1024), a binary glTF model (up to
// 8 MiB) and a layout description whose folder holds the page's art (up to 64 PNGs, 64 MiB decoded);
// none of them counts against the HUD texture budget.
void notebook_look(Manifest& m,const Value& look,const fs::path& path) {
    if(look.type==Value::Null)return;
    require(look.type==Value::Object,"Invalid notebook block");
    require(m.id==story_notebook::kNotebookPackage,"Only the Story Notebook package has a notebook block");
    auto file=[&](const char* key,const char* extension,uint64_t limit) {
        const auto name=string_field(look,key,true,256);
        if(name.empty())return name;
        require(archive::relative_path(name)&&fs::path(name).extension()==extension,std::string("Invalid notebook ")+key);
        fs::path checked=path;for(const auto& part:fs::path(name)){checked/=part;require(!fs::is_symlink(checked),"Notebook files may not use symlinks");}
        require(fs::is_regular_file(checked)&&fs::file_size(checked)<=limit,std::string("The notebook ")+key+" is missing or too large");
        m.notebook_files.insert(fs::path(name).generic_string());
        return name;
    };
    if(auto icon=file("icon",".png",4u<<20);!icon.empty()) {
        auto image=guestmods::hud::load_png(path,icon);
        require(image.width<=1024&&image.height<=1024,"The notebook icon is larger than 1024 x 1024");
    }
    if(auto model=file("model",".glb",8u<<20);!model.empty()) {
        std::ifstream in(path/model,std::ios::binary);char magic[4]{};in.read(magic,4);
        require(in&&std::string(magic,4)=="glTF","The notebook model is not a binary glTF file");
    }
    if(auto layout=file("layout",".json",1u<<20);!layout.empty()) {
        m.notebook_folder=fs::path(layout).parent_path().generic_string();
        require(!m.notebook_folder.empty(),"The notebook layout must sit in a folder of its own");
        size_t count=0,pixels=0;
        for(const auto& entry:fs::recursive_directory_iterator(path/m.notebook_folder))if(entry.is_regular_file()&&entry.path().extension()==".png") {
            require(++count<=64,"The notebook layout has more than 64 images");
            auto image=guestmods::hud::load_png(path,entry.path().lexically_relative(path).generic_string());
            pixels+=image.rgba.size();require(pixels<=64u<<20,"The notebook layout's images exceed 64 MiB decoded");
        }
    }
}
std::string package_fingerprint(const fs::path& path) {
    std::map<std::string,std::string> inventory;uint64_t bytes=0;
    for(const auto& entry:fs::recursive_directory_iterator(path)) {
        require(!entry.is_symlink(),"Packages may not contain symlinks");
        if(entry.is_directory())continue;
        require(entry.is_regular_file(),"Package contains a special file");
        bytes+=entry.file_size();require(inventory.size()<4096&&bytes<=512ull*1024*1024,"Package exceeds limits");
        inventory.emplace(entry.path().lexically_relative(path).generic_string(),sha256_file(entry.path()));
    }
    std::string text;for(const auto& [name,hash]:inventory){text+=name;text+='\0';text+=hash;text+='\n';}
    return hash::sha256_text(text);
}
std::string read_text(const fs::path& p){require(fs::is_regular_file(p)&&!fs::is_symlink(p)&&fs::file_size(p)<=1024*1024,"Missing or oversized JSON file: "+p.filename().string());std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
bool valid_option(const Option& o,const Value& v){
    if(o.type=="bool")return v.type==Value::Bool;
    if(o.type=="number")return v.type==Value::Number&&std::isfinite(v.number)&&v.number>=o.minimum&&v.number<=o.maximum;
    if(o.type=="string")return v.type==Value::String&&v.text.size()<=1024&&v.text.find('\0')==std::string::npos;
    if(o.type=="enum")return v.type==Value::String&&std::find(o.choices.begin(),o.choices.end(),v.text)!=o.choices.end();
    return false;
}
Manifest manifest(const fs::path& path){
    auto manifest_text=read_text(path/"manifest.json");auto v=json::parse(manifest_text);require(v.type==Value::Object,"Manifest must be an object");
    require(v.get("format_version").type==Value::Number&&v.get("format_version").number==1,"Unsupported manifest format");
    Manifest m;if(v.get("models").type!=Value::Null||v.get("actors").type!=Value::Null||v.get("scenes").type!=Value::Null)m.world=v;m.manifest_fingerprint=hash::sha256_text(manifest_text);m.id=string_field(v,"id",false,64);require(id_ok(m.id)&&!manager::find(m.id),"Invalid or reserved mod ID");
    m.name=string_field(v,"name",false,128);require(!m.name.empty(),"Mod name is empty");
    m.version=string_field(v,"version",false,64);version(m.version);
    m.author=string_field(v,"author",true,256);m.description=string_field(v,"description",true);
    m.kind=string_field(v,"kind",false,32);require(m.kind=="native"||m.kind=="guest"||m.kind=="settings"||m.kind=="content"||m.kind=="cemu"||m.kind==player_model_packages::kKind,"Unsupported mod kind");
    const auto& experimental=v.get("experimental");require(experimental.type==Value::Null||experimental.type==Value::Bool,"Invalid experimental flag");
    m.experimental=experimental.boolean;
    const auto& gameplay=v.get("gameplay");require(gameplay.type==Value::Null||gameplay.type==Value::Bool,"Invalid gameplay flag");
    m.gameplay=gameplay.boolean;
    if(!game_id_supported(string_field(v,"game_id",false,64)))m.problem="This package targets another game";
    auto minimum=string_field(v,"minimum_manager_version",true,64);
    if(!minimum.empty()&&version(minimum)>version(kManagerVersion))m.problem="This mod needs a newer version of the game (mod manager "+minimum+"; this one has "+std::string(kManagerVersion)+")";
    auto build_problem=game_build_constraint_problem(v,
        !minimum.empty()&&version(minimum)>=version("1.8.0"));
    if(m.problem.empty()&&!build_problem.empty())m.problem=std::move(build_problem);
    m.save_profile=save_profile::parse(v,m.kind=="guest",
        !minimum.empty()&&version(minimum)>=version(save_profile::kMinimumManagerVersion));
    bool world_declarations = false;
    // The manifest's story sections (story_manifest.h, story_world_manifest.h): present, even as an empty list
    const bool story_sections=std::any_of(std::begin(kStorySections),std::end(kStorySections),[&](const char* key){return v.get(key).type!=Value::Null;});
    // story quests (story_manifest.h): an NPC this port's catalogue doesn't know, or a newer catalogue
    // version, keeps the mod from being enabled with the reason, never a silent no-op
    if(m.problem.empty()&&(story_sections||v.get("npc_catalogue").type!=Value::Null)){
        std::vector<story_notebook::ManifestQuest> quests;std::vector<story_notebook::ManifestChart> charts;
        std::vector<story_notebook::ManifestActor> actors;std::vector<story_notebook::ManifestScene> scenes;
        std::vector<story_notebook::ManifestLetter> letters;std::vector<story_notebook::ManifestItem> items;std::string why;
        if(!story_notebook::parse_quests(v,quests,why)||!story_notebook::parse_charts(v,charts,why)||!story_notebook::parse_letters(v,letters,why)||
           !story_notebook::parse_items(v,items,why)||!story_notebook::parse_actors(v,actors,why)||!story_notebook::parse_scenes(v,scenes,why))m.problem="Story quests: "+why;
        else world_declarations = !quests.empty() || !charts.empty() || !letters.empty() ||
                                  !items.empty() || !actors.empty() || !scenes.empty();
        // the game's own objects and island buildings by reference: the package holds no game data (they come from the player's game files)
        if(m.problem.empty()&&(std::any_of(actors.begin(),actors.end(),[](const story_notebook::ManifestActor& a){return a.game_object()||a.game_piece()||a.kit_model;})))
            if(const auto found=story_game_objects::game_data_file(path);!found.empty())
                m.problem="Game objects: the package holds game data ("+found+"); game objects and buildings come from the player's own game files";
    }
    std::vector<story_notebook::ManifestModel> models;std::string model_error;
    require(story_notebook::parse_models(v,models,model_error),"Models: "+model_error);
    world_declarations = world_declarations || (!models.empty() && m.problem.empty());
    // mod stages (mod_stages_manifest.h; built at start-up from the player's game files): an invalid "stages"
    // section or a missing ground model keeps the package from being enabled, with the reason
    if(m.problem.empty()&&v.get("stages").type!=Value::Null){
        std::vector<mod_stages::Stage> stages;std::string why;
        if(!mod_stages::parse(v,stages,why))m.problem="Stages: "+why;
        for(const auto& stage:stages)for(const auto& room:stage.rooms){
            for(const auto& [texture,png]:room.textures)m.world_pictures.insert(png);
            for(const auto& [name,extra]:room.extra_materials)for(const auto& [texture,png]:extra.textures)m.world_pictures.insert(png);
            if(!room.map_image.empty())m.world_pictures.insert(room.map_image);  // the dungeon map's picture of the room (its own 4 MiB, 2048 x 2048 limit)
            if(room.kit_ground)continue;  // the kit room as it is: no file of the package
            auto checked=path;for(const auto& part:fs::path(room.ground)){checked/=part;require(!fs::is_symlink(checked),"Stage ground paths may not use symlinks");}
            if(m.problem.empty()&&(!fs::is_regular_file(checked)||fs::file_size(checked)>16u*1024*1024))m.problem="Stages: "+stage.id+" room "+std::to_string(room.room)+": the ground model "+room.ground+" is missing or larger than 16 MiB";
        }
        world_declarations = world_declarations || (!stages.empty() && m.problem.empty());
    }
    for(const auto& model:models){
        auto checked=path;for(const auto& part:fs::path(model.source)){checked/=part;require(!fs::is_symlink(checked),"Model source paths may not use symlinks");}
        // a kit model (drawn with a kit room's materials, story_kit_models.h) has no pictures of its own and a mod
        // stage ground's size; its converter checks it when the game starts
        if(model.kind=="kit"){
            require(fs::is_regular_file(checked)&&fs::file_size(checked)<=16u*1024*1024,"Missing kit model source or larger than 16 MiB");
            // no game textures in the package: a material named as a game material carries none (the converter checks the names)
            std::ifstream input(checked,std::ios::binary);std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input),{}};
            std::vector<std::string> names;if(!model.kit_material.empty())names.push_back(model.kit_material);for(const auto&[from,to]:model.kit_materials){names.push_back(from);names.push_back(to);}
            static_models::KitInfo kit;require(static_models::validate_kit_glb(bytes,names,kit,model_error),"Model "+model.id+": "+model_error);
            continue;
        }
        require(fs::is_regular_file(checked)&&fs::file_size(checked)<=static_models::kMaxSourceBytes,"Missing or oversized model source");
        std::ifstream input(checked,std::ios::binary);std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input),{}};
        static_models::ModelInfo info;
        if(model.kind=="game_clips"){require(game_clips_source::check(bytes,model_error),"Model "+model.id+": "+model_error);continue;}  // the model is the game's (game_clips.py)
        if(model.kind=="skinned"){skinned_models::ModelInfo skin;require(skinned_models::validate_glb(bytes,skin,model_error,static_models::limits(model.high)),"Model "+model.id+": "+model_error);info=skin;
            for(const auto&[texture,file]:model.textures){auto picture=path;for(const auto& part:fs::path(file)){picture/=part;require(!fs::is_symlink(picture),"Model texture paths may not use symlinks");}m.world_pictures.insert(file);}
            require(skinned_models::textures(model,path,bytes,skin,nullptr,model_error),"Model "+model.id+": "+model_error);}
        else{require(static_models::validate_glb(bytes,info,model_error,std::any_of(v.get("actors").array.begin(),v.get("actors").array.end(),[&](const auto& actor){return actor.get("collision").get("mesh").string()==model.id;}),static_models::limits(model.high)),"Model "+model.id+": "+model_error);
            if(model.high)require(skinned_models::textures(model,path,bytes,info,nullptr,model_error),"Model "+model.id+": "+model_error);}
        // every colour texture (a model may have up to 16 materials, one PNG each)
        auto images=info.images;if(images.empty())images.push_back({info.image_offset,info.image_size,info.texture_width,info.texture_height});
        for(const auto& image:images){const auto pixels=guestmods::hud::decode_png(std::span<const uint8_t>(bytes).subspan(image.offset,image.size));
            require(pixels.width==image.width&&pixels.height==image.height,"Model "+model.id+": invalid model PNG");}
    }
    if(m.kind=="native") {
        require(v.get("abi_version").type==Value::Number&&v.get("abi_version").number==1,"Unsupported native mod ABI");
        const auto& binaries=v.get("binaries");require(binaries.type==Value::Object&&!binaries.object.empty(),"Native mod has no binaries");
        for(const auto& [platform,b]:binaries.object)require(b.type==Value::String&&archive::relative_path(b.text),"Invalid native library path");
        m.binary=binaries.get(platform_key()).string();
        if(m.binary.empty()&&m.problem.empty())m.problem="No binary for "+platform_key();
        else if(m.problem.empty()&&(!fs::is_regular_file(path/m.binary)||fs::is_symlink(path/m.binary)))m.problem="Native library is missing";
        if(m.problem.empty())m.fingerprint=sha256_file(path/m.binary);
    } else if(m.kind=="guest") {
        const auto& guest=v.get("guest");
        require(guest.type==Value::Object&&guest.get("api_version").type==Value::Number&&
                guest.get("api_version").number==1,"Unsupported guest mod API");
        m.guest_api=int(guest.get("api_version").number);
        const auto& heap=guest.get("heap_size");
        if(heap.type!=Value::Null){require(heap.type==Value::Number&&heap.number>=0&&heap.number<=8*1024*1024&&std::floor(heap.number)==heap.number,"Invalid guest heap size");m.heap_size=(uint32_t(heap.number)+15)&~15u;}
        m.binary=guest.get("elf").type==Value::Null?"mod.elf":string_field(guest,"elf",false,512);
        require(archive::relative_path(m.binary),"Invalid guest ELF path");
        auto checked=path;
        for(const auto& part:fs::path(m.binary)){checked/=part;require(!fs::is_symlink(checked),"Guest ELF paths may not use symlinks");}
        require(fs::is_regular_file(checked)&&fs::file_size(checked)<=64ull*1024*1024,"Guest ELF is missing or larger than 64 MiB");
        std::ifstream elf(checked,std::ios::binary);char header[6]{};elf.read(header,sizeof header);
        require(elf.gcount()==sizeof header&&std::string(header,6)==std::string("\x7f" "ELF\x01\x02",6),
                "Guest mod must contain a 32-bit big-endian ELF");
        if(m.problem.empty())m.fingerprint=sha256_file(checked);
    } else if(m.kind=="cemu") {
        auto folder=string_field(v,"cemu_dir",false,512);
        require(folder.empty()||archive::relative_path(folder),"Invalid Cemu directory");
        auto checked=path;for(const auto& part:fs::path(folder)){checked/=part;require(!fs::is_symlink(checked),"Cemu paths may not use symlinks");}
        m.graphics=std::make_shared<cemu::Pack>(cemu::parse(path/folder));
        auto schema=cemu::options(*m.graphics);if(v.get("options").type==Value::Null)v["options"]=schema;else require(v.get("options")==schema,"Cemu preset options do not match rules.txt");
    } else if(m.kind=="content") {
        // A content package that only declares story content (a chart and its letter, say) needs no
        // content folder: without "content_dir" it replaces no game files.
        const bool story_only=(story_sections||v.get("stages").type!=Value::Null||v.get("actor_textures").type!=Value::Null)&&v.get("content_dir").type==Value::Null;  // or stages (or piece textures) only
        if(!story_only){
            auto folder=string_field(v,"content_dir",false,512);
            require(archive::relative_path(folder),"Invalid content directory");
            auto checked=path;for(const auto& part:fs::path(folder)){checked/=part;require(!fs::is_symlink(checked),"Content paths may not use symlinks");}
            m.files=content::index(path/folder, world_declarations && m.problem.empty());
        }
    } else if(m.kind==player_model_packages::kKind) {
        // a GameCube player model: its Link.arc, converted after the install (model/Link.szs)
        const auto source=path/player_model_packages::kSource;
        require(fs::is_regular_file(source)&&!fs::is_symlink(source),"Player model package without its Link.arc");
    } else {
        const auto& settings=v.get("settings");require(settings.type==Value::Object&&!settings.object.empty(),"Settings mod has no settings");
        for(const auto& [id,b]:settings.object){require(manager::find(id)&&b.type==Value::Bool,"Unknown built-in setting: "+id);m.settings[id]=b.boolean;}
    }
    // textures a mod shows on native actors (guest_actor_textures_manifest.h): a code mod's on the actors it spawns
    // (Obj_Magmarock), a code or content mod's on the moving pieces and gates of mod stages. Each PNG a noninterlaced
    // 8-bit RGBA of 64x8 multiples, at most 512x512 and 2 MiB (decoded again at start-up)
    if(m.problem.empty()&&v.get("actor_textures").type!=Value::Null){
        if(m.kind!="guest"&&m.kind!="content")m.problem="Actor textures: only a code (guest) or content mod can declare actor_textures";
        std::vector<guest_actor_textures::ManifestTexture> textures;std::string why;
        if(m.problem.empty()&&!guest_actor_textures::parse(v,textures,why,m.id))m.problem="Actor textures: "+why;
        for(const auto& t:textures)
            if(m.problem.empty()&&m.kind!="guest"&&!guest_actor_textures::automatic(t.target))
                m.problem="Actor textures: "+t.id+": only a code (guest) mod can declare Obj_Magmarock textures (it binds them itself)";
        for(const auto& t:textures)m.world_pictures.insert(fs::path(t.png).lexically_normal().generic_string());
        for(const auto& t:textures){
            if(!m.problem.empty())break;
            auto png=path;for(const auto& part:fs::path(t.png)){png/=part;require(!fs::is_symlink(png),"Actor texture paths may not use symlinks");}
            std::error_code error;
            if(!fs::is_regular_file(png,error)||fs::file_size(png,error)>2u*1024u*1024u){m.problem="Actor textures: "+t.id+": "+t.png+" is missing or larger than 2 MiB";break;}
            std::ifstream in(png,std::ios::binary);unsigned char h[29]{};in.read(reinterpret_cast<char*>(h),sizeof h);
            auto be=[&](int i){return uint32_t(h[i])<<24|uint32_t(h[i+1])<<16|uint32_t(h[i+2])<<8|h[i+3];};
            const uint32_t w=be(16),hh=be(20);
            if(in.gcount()!=29||std::memcmp(h,"\x89PNG\r\n\x1a\n",8)||std::memcmp(h+12,"IHDR",4)||!w||!hh||w>512||hh>512||w%64||hh%8||h[24]!=8||h[25]!=6||h[28])
                m.problem="Actor textures: "+t.id+": the PNG must be noninterlaced 8-bit RGBA, width a multiple of 64, height of 8, at most 512x512";
        }
    }
    const auto& deps=v.get("dependencies");require(deps.type==Value::Null||deps.type==Value::Array,"Dependencies must be an array");
    for(const auto& dep:deps.array){
        // an optional dependency: only the Story Notebook, for a package that plays without its story content
        if(dep.get("optional").type!=Value::Null){
            require(dep.get("optional").type==Value::Bool,"A dependency's \"optional\" is true or false");
            if(dep.get("optional").boolean){require(dep.get("id").string()==story_notebook::kNotebookPackage,"Only the Story Notebook can be an optional dependency");m.story_optional=true;continue;}
        }
        Requirement r;r.id=string_field(dep,"id",false,80);r.version=string_field(dep,"minimum_version",true,64);if(r.version.empty())r.version="0.0.0";version(r.version);require(id_ok(r.id)||(r.id.starts_with("builtin:")&&manager::find(r.id.substr(8))),"Invalid dependency ID");m.dependencies.push_back(r);}
    // every story mod depends on the story system's required package (required.h), declared or not:
    // without it the story system stays off, and its letters, charts, items, quests and actors with it.
    // Wordless scenes (no text, sounds or story actions) don't need it (story_scene_needs.h).
    if(m.id!=story_notebook::kNotebookPackage&&!m.story_optional&&story_scene_needs::needs_story(v)&&
       std::none_of(m.dependencies.begin(),m.dependencies.end(),[](const Requirement& r){return r.id==story_notebook::kNotebookPackage;}))
        m.dependencies.push_back({story_notebook::kNotebookPackage,"0.0.0"});
    const auto& conflicts=v.get("conflicts");require(conflicts.type==Value::Null||conflicts.type==Value::Array,"Conflicts must be an array");
    for(const auto& c:conflicts.array){require(c.type==Value::String&&(id_ok(c.text)||(c.text.starts_with("builtin:")&&manager::find(c.text.substr(8)))),"Invalid conflict ID");m.conflicts.push_back(c.text);}
    const auto& options=v.get("options");require(options.type==Value::Null||(options.type==Value::Array&&options.array.size()<=32),"Invalid options");std::set<std::string> option_ids;
    for(const auto& option:options.array){
        Option o;o.id=string_field(option,"id",false,64);require(id_ok(o.id)&&option_ids.insert(o.id).second,"Invalid or duplicate option ID");o.name=string_field(option,"name",false,128);o.description=string_field(option,"description",true);o.type=string_field(option,"type",false,32);o.default_value=option.get("default");{const auto& sec=option.get("section");if(sec.type==Value::String&&sec.text.size()<=64)o.section=sec.text;const auto& menu=option.get("menu");o.menu=menu.type==Value::Bool&&menu.boolean;const auto& live=option.get("live");o.live=live.type==Value::Bool&&live.boolean;const auto& permission=option.get("permission");if(permission.type!=Value::Null){require(permission.type==Value::String&&permission.text=="microphone"&&o.type=="bool","Invalid option permission (only \"microphone\" on a bool option)");o.permission=permission.text;}}
        if(o.type=="number"){const auto& lo=option.get("min");const auto& hi=option.get("max");const auto& step=option.get("step");require(lo.type==Value::Number&&hi.type==Value::Number&&lo.number<=hi.number,"Invalid numeric bounds");o.minimum=lo.number;o.maximum=hi.number;o.step=step.type==Value::Number?step.number:1;require(o.step>0&&std::isfinite(o.step),"Invalid numeric step");}
        if(o.type=="enum"){const auto& choices=option.get("choices");require(choices.type==Value::Array&&!choices.array.empty()&&choices.array.size()<=64,"Invalid enum choices");for(const auto& c:choices.array){require(c.type==Value::String&&c.text.size()<=128,"Invalid enum value");o.choices.push_back(c.text);}}
        require(valid_option(o,o.default_value),"Invalid default for "+o.id);o.value=o.default_value;m.options.push_back(o);
    }
    m.setup=catalogue::steps(v.get("setup"));
    for(const auto& step:m.setup) {
        require(step.type!="build_guest_mod"||m.kind=="guest","Guest build setup requires a guest package");
        if(step.type=="run_tool") {
            catalogue::confined_file(path,step.tool);m.setup_tools.push_back(step.tool);
        }else if(step.type=="choice"||step.type=="confirm") {
            auto option=std::find_if(m.options.begin(),m.options.end(),[&](const auto& o){return o.id==step.option;});
            require(option!=m.options.end(),"Setup option is missing from manifest");
            require(step.type=="confirm"?option->type=="bool":option->type=="enum"&&option->choices==step.choices,"Setup option schema differs from manifest");
        }
    }
    if(m.kind=="guest") {
        auto folder=string_field(v,"content_dir",true,512);
        if(folder.empty()&&fs::exists(path/"content"))folder="content";
        if(!folder.empty()) {
            require(archive::relative_path(folder),"Invalid guest content directory");
            auto checked=path;for(const auto& part:fs::path(folder)){checked/=part;require(!fs::is_symlink(checked),"Guest content paths may not use symlinks");}
            m.files=content::index(checked);
            for(const auto& [name,file]:m.files)m.content_hashes.emplace_back(name,sha256_file(file));
        }
        notebook_look(m,v.get("notebook"),path);
        if(!m.files.empty()||fs::exists(path/"textures")||fs::exists(path/"assets")) {
            m.trust_fingerprint=package_fingerprint(path);
            for(const auto* folder:{"textures","assets"})if(fs::exists(path/folder)) {
                require(fs::is_directory(path/folder),"Guest image folder must be a directory");
                size_t pixels=0,count=0;
                for(const auto& entry:fs::recursive_directory_iterator(path/folder))if(entry.is_regular_file()) {
                    auto extension=entry.path().extension().string();
                    for(char& c:extension)if(c>='A'&&c<='Z')c+='a'-'A';
                    if(extension!=".png")continue;
                    const auto relative=entry.path().lexically_relative(path).generic_string();
                    if(m.notebook_files.contains(relative)||(!m.notebook_folder.empty()&&relative.starts_with(m.notebook_folder+"/")))continue;  // the notebook's look
                    if(m.world_pictures.contains(relative))continue;  // a stage room's or actor's picture (its own limits)
                    require(++count<=32,"Guest package exceeds 32 HUD textures");
                    auto image=guestmods::hud::load_png(path,entry.path().lexically_relative(path).generic_string());
                    pixels+=image.rgba.size();require(pixels<=guestmods::hud::kMaxTextureBytes,"Guest package HUD textures exceed 16 MiB decoded");
                }
            }
        }
    }
    if(m.kind=="native"||m.kind=="guest"||!m.setup_tools.empty())m.trust_fingerprint=package_fingerprint(path);
    if(m.trust_fingerprint.empty())m.trust_fingerprint=m.fingerprint;
    if(m.kind=="content") {
        // Content packages are switched on at startup, before any code package loads, so they can't wait
        // for a dependency to load or be confirmed: they declare none. The one exception is the Story
        // Notebook for story content (letters, charts, items, quests, models, actors, scenes): it carries
        // no game files, and the story system checks itself that the notebook is there (without it the
        // story content stays off).
        require(m.dependencies.empty()||(story_sections&&std::all_of(m.dependencies.begin(),m.dependencies.end(),[](const Requirement& r){return r.id==story_notebook::kNotebookPackage;})),
                "Content packages can only depend on the Story Notebook, and only for story content (letters, charts, items, quests, models, actors, scenes)");
    }
    return m;
}
Value& profile(){return database["profiles"][database.get("active").string("Default")];}
bool wanted(const std::string& id){const auto& v=profile().get("enabled").get(id);return v.type==Value::Bool&&v.boolean;}
// ---- GameCube player models (player_model_packages.h): chosen per save file, never switched on
namespace pmp=player_model_packages;
PlayerModelSink player_model_sink;           // under mutex
std::vector<fs::path> player_model_extra;    // more models of the archive being installed (install() installs them next)
bool is_player_model(const Record& r){return r.manifest.kind==pmp::kKind;}
std::string player_model_szs_unlocked(const std::string& id){
    auto it=records.find(id);if(id.empty()||it==records.end()||!is_player_model(it->second)||it->second.loading)return {};
    auto p=it->second.path/pmp::kModel;std::error_code ec;return fs::is_regular_file(p,ec)&&!fs::is_symlink(p,ec)?p.string():std::string();
}
std::string chosen_player_model(int file){return profile().get("player_models").get(std::to_string(file)).string();}
// the runtime gets each file's model (outside the manager's lock)
void push_player_models(){
    PlayerModelSink sink;std::vector<std::pair<std::string,std::string>> files;
    {std::lock_guard guard(mutex);sink=player_model_sink;
     for(int f=1;f<=3;f++){auto id=ready?chosen_player_model(f):std::string();auto szs=player_model_szs_unlocked(id);files.push_back(szs.empty()?std::make_pair(std::string(),std::string()):std::make_pair(id,szs));}}
    if(sink)sink(files);
}
// the model converted on a thread (the manager's lock held by the caller); the package shows how far
void convert_player_model_async(const std::string& id){
    auto& r=records.at(id);r.loading=true;r.error.clear();r.status="Converting the model for HD Link";
    const fs::path package=r.path,pack=pmp::game_pack(content::game_root_path());
    std::thread([id,package,pack]{
        std::string why;int shown=-1;
        const bool ok=pmp::convert(package,pack,[&](int pc){if(pc/10==shown)return;shown=pc/10;std::lock_guard guard(mutex);auto it=records.find(id);if(it!=records.end())it->second.status="Converting the model for HD Link ("+std::to_string(pc)+" %)";},why);
        {std::lock_guard guard(mutex);auto it=records.find(id);if(it!=records.end()){it->second.loading=false;it->second.status=ok?"Converted for HD Link":"Conversion failed";it->second.error=ok?std::string():why;}}
        fprintf(stderr,"[mod-manager] player model %s: %s\n",id.c_str(),ok?"converted":why.c_str());
        push_player_models();
    }).detach();
}
// Test aid: WWHD_TEST_TRUST_NATIVE_MODS=id[,id...] pre-confirms packages, only in isolated test runs
// (WWHD_NO_HOST_INPUT plus an explicit WWHD_MOD_MANAGER_DIR). Nothing is written to profiles.json.
bool test_trusted(const std::string& id){
    const char* list=std::getenv("WWHD_TEST_TRUST_NATIVE_MODS");if(!list||!std::getenv("WWHD_NO_HOST_INPUT")||!std::getenv("WWHD_MOD_MANAGER_DIR"))return false;
    for(std::string_view rest=list;!rest.empty();){auto comma=rest.find(',');if(rest.substr(0,comma)==id)return true;if(comma==std::string_view::npos)break;rest.remove_prefix(comma+1);}
    return false;
}
// Settings presets never ask; native code runs only after the player confirmed this exact library.
const std::string& trust_fingerprint(const Manifest& m){return m.trust_fingerprint.empty()?m.fingerprint:m.trust_fingerprint;}
// Trust rebuilds (developer mode, per mod): a guest package installed locally, without setup tools, that the
// player confirmed once keeps that confirmation when its files change, while its dependencies stay those it had
// when the switch was turned on (or last confirmed). Catalogue installs never qualify.
// what the package may do beyond its files: its dependencies, guest API, heap, save profile claim and permissions;
// a change of any of them asks again
std::string capability_key(const Manifest& m){
    std::string key="deps=";for(const auto& d:m.dependencies)key+=d.id+">="+d.version+",";
    key+=";api="+std::to_string(m.guest_api)+";heap="+std::to_string(m.heap_size)+";save=";
    if(m.save_profile.present)key+=m.save_profile.provider+"/"+m.save_profile.identity;
    key+=";permissions=";for(const auto& o:m.options)if(!o.permission.empty())key+=o.id+"="+o.permission+",";
    return key;}
bool from_catalogue(const std::string& id){return database.get("catalogue_installed").get(id).type==Value::Bool;}
bool rebuild_trust_possible(const Manifest& m){return m.kind=="guest"&&m.setup_tools.empty()&&!from_catalogue(m.id)&&database.get("native_trust").get(m.id).type==Value::String;}
bool rebuild_trusted(const Manifest& m){const auto& t=database.get("trust_rebuilds").get(m.id);return t.type==Value::Object&&rebuild_trust_possible(m)&&t.get("capabilities").string()==capability_key(m);}
bool confirmed(const Record& r){const auto& m=r.manifest;const auto& fingerprint=trust_fingerprint(m);return (m.kind!="native"&&m.kind!="guest"&&m.setup_tools.empty())||test_trusted(m.id)||(!fingerprint.empty()&&database.get("native_trust").get(m.id).string()==fingerprint)||rebuild_trusted(m);}
// Experimental: the package's manifest says so, or the catalogue entry it was installed from did.
bool experimental(const Record& r){const auto& flag=database.get("catalogue_experimental").get(r.manifest.id);return r.manifest.experimental||(flag.type==Value::Bool&&flag.boolean);}
// Enabling an experimental package needs the player's confirmation, which backs up the saves first
// (acknowledge_experimental). The record is used up by the enable it was made for; an old one
// (a cancelled setup, say) asks again.
constexpr double kExperimentalAckSeconds=3600;
bool experimental_acknowledged(const std::string& id){
    const auto& ack=database.get("experimental_ack").get(id).get("time");
    auto now=double(std::time(nullptr));
    return ack.type==Value::Number&&ack.number<=now+60&&now-ack.number<=kExperimentalAckSeconds;
}
// Packages that enabling `id` newly turns on (itself, disabled dependencies) that are experimental.
std::vector<std::string> newly_experimental(const std::string& id){
    std::vector<std::string> result;std::set<std::string> seen;
    std::function<void(const std::string&)> visit=[&](const std::string& current){
        auto it=records.find(current);if(it==records.end()||wanted(current)||!seen.insert(current).second)return;
        for(const auto& d:it->second.manifest.dependencies)if(!d.id.starts_with("builtin:"))visit(d.id);
        if(experimental(it->second))result.push_back(current);
    };
    visit(id);return result;
}
void require_experimental_ack(const std::string& id){
    for(const auto& current:newly_experimental(id))
        require(experimental_acknowledged(current),records.at(current).manifest.name+" is experimental: confirm the warning first (it backs up your saves)");
}
std::string setup_identity_unlocked(const std::string& id) {
    Value snapshot;std::set<std::string> seen;
    std::function<void(const std::string&)> visit=[&](const auto& current) {
        if(!seen.insert(current).second)return;
        auto it=records.find(current);if(it==records.end()){snapshot[current]="missing";return;}
        const auto& m=it->second.manifest;
        snapshot[current]["manifest"]=m.manifest_fingerprint;snapshot[current]["version"]=m.version;snapshot[current]["fingerprint"]=trust_fingerprint(m);
        for(const auto& dep:m.dependencies)if(!dep.id.starts_with("builtin:"))visit(dep.id);
    };visit(id);return json::dump(snapshot);
}
const char* kUnconfirmed="Not loaded: it contains native code you have not confirmed. Enable it again to review.";
Value config(const Manifest& m){Value out;out.type=Value::Object;for(const auto& o:m.options){const auto& saved=profile().get("config").get(m.id).get(o.id);out[o.id]=valid_option(o,saved)?saved:o.default_value;}return out;}
void save(){if(!ready)return;fs::create_directories(root);auto tmp=root/"profiles.json.tmp";std::ofstream f(tmp,std::ios::binary|std::ios::trunc);f<<json::dump(database)<<'\n';f.close();require(bool(f)&&host::replace_file(tmp.string(),(root/"profiles.json").string()),"Cannot save mod profiles");}
void save_letterbox_options(Value& options) {
    options["target-letterbox.mode"] = double(targeting_letterbox_mode());
}
void load_letterbox_options(const Value& options) {
    if (std::getenv("WWHD_TARGET_LETTERBOX") || std::getenv("WWHD_TARGET_LETTERBOX_MODE")) return;
    const auto& value = options.get("target-letterbox.mode");
    // The legacy boolean remains authoritative for old profiles and settings presets.
    if (!letterbox_while_targeting() && value.type == Value::Number &&
        (value.number == 1 || value.number == 2)) set_targeting_letterbox_mode(int(value.number));
}
void save_fast_forward_options(Value& options) {
    options["fast-forward.rate"] = double(fast_forward_rate());
    options["fast-forward.button"] = double(fast_forward_button());
    options["fast-forward.mute"] = fast_forward_mute();
}
void load_fast_forward_options(const Value& options) {
    const auto& rate = options.get("fast-forward.rate");
    if (!std::getenv("WWHD_MOD_FF_RATE"))
        set_fast_forward_rate(rate.type == Value::Number && rate.number >= 2 && rate.number <= 4 && std::floor(rate.number) == rate.number ? unsigned(rate.number) : 2);
    const auto& button = options.get("fast-forward.button");
    if (!std::getenv("WWHD_MOD_FF_BUTTON")) {
        set_fast_forward_button(0x40);
        if (button.type == Value::Number && button.number >= 0 && button.number <= UINT32_MAX && std::floor(button.number) == button.number)
            set_fast_forward_button(uint32_t(button.number));
    }
    const auto& mute = options.get("fast-forward.mute");
    if (!std::getenv("WWHD_MOD_FF_MUTE")) set_fast_forward_mute(mute.type == Value::Bool ? mute.boolean : mute.type == Value::Number ? mute.number != 0 : true);
}
void save_lock_on_options(Value& options) {
    options["lock-on.range"] = double(lock_on_range());
    options["lock-on.cycling"] = lock_on_cycling();
}
void load_lock_on_options(const Value& options, bool startup = false) {
    const auto& range = options.get("lock-on.range");
    // Older profiles inherit host preferences at startup; switching profiles restores defaults.
    if (!std::getenv("WWHD_MOD_LOCK_ON_RANGE") && !(startup && range.type == Value::Null))
        set_lock_on_range(range.type == Value::Number && std::isfinite(range.number) &&
                          range.number >= 1 && range.number <= 3 ? float(range.number) : 1.f);
    const auto& cycling = options.get("lock-on.cycling");
    if (!std::getenv("WWHD_MOD_LOCK_ON_CYCLING") && !(startup && cycling.type == Value::Null)) {
        bool on = true;
        if (cycling.type == Value::Bool) on = cycling.boolean;
        // remember_option stores checkbox values as numeric 0/1.
        else if (cycling.type == Value::Number && (cycling.number == 0 || cycling.number == 1))
            on = cycling.number == 1;
        set_lock_on_cycling(on);
    }
}
void load_quick_use_speed(const Value& options, bool startup = false) {
    if (std::getenv("WWHD_MOD_QUICK_USE_SPEED")) return;
    const auto& speed = options.get("quick-use.speed");
    // Older profiles inherit settings.ini at startup, but switching profiles resets to vanilla.
    if (startup && speed.type == Value::Null) return;
    set_quick_use_speed(speed.type == Value::Number &&
        (speed.number == 1.0 || speed.number == 1.25 || speed.number == 1.5) ? float(speed.number) : 1.f);
}
void save_move_speed_options(Value& options) {
    options["move-speed.land"] = double(move_speed_land_factor());
    options["move-speed.swim"] = double(move_speed_swim_factor());
    options["move-speed.stamina"] = double(move_speed_stamina_seconds());
    options["move-speed.cooldown"] = double(move_speed_cooldown_seconds());
    options["move-speed.mode"] = double((int)move_speed_mode());
    options["move-speed.anim"] = std::string(move_anim_label(move_speed_anim()));
    options["move-speed.button"] = double(move_speed_button());
    options["move-speed.bar"] = move_speed_bar();
}
void load_move_speed_options(const Value& options, bool startup = false) {
    auto number = [&](const char* key, const char* env, double lo, double hi, float fallback, void (*apply)(float)) {
        if (std::getenv(env)) return;
        const auto& v = options.get(key);
        apply(v.type == Value::Number && v.number >= lo && v.number <= hi ? float(v.number) : fallback);
    };
    // a profiles.json from before the split stored one factor, which applied to both states
    const auto& old = options.get("move-speed.factor");
    const bool legacy = old.type == Value::Number && old.number >= 1.0 && old.number <= 4.0;
    number("move-speed.land", "WWHD_MOD_MOVE_FACTOR", 1.0, 4.0, legacy ? float(old.number) : kDefaultLandFactor, set_move_speed_land_factor);
    number("move-speed.swim", "WWHD_MOD_MOVE_SWIM", 1.0, 4.0, legacy ? float(old.number) : kDefaultSwimFactor, set_move_speed_swim_factor);
    number("move-speed.stamina", "WWHD_MOD_MOVE_STAMINA", 0.0, 60.0, kDefaultStaminaSeconds, set_move_speed_stamina_seconds);
    number("move-speed.cooldown", "WWHD_MOD_MOVE_COOLDOWN", 0.0, 60.0, kDefaultCooldownSeconds, set_move_speed_cooldown_seconds);
    const auto& mode = options.get("move-speed.mode");
    set_move_speed_mode(mode.type == Value::Number && mode.number != 0 ? MoveMode::kToggle : MoveMode::kHold);
    const auto& anim = options.get("move-speed.anim");
    // Before the animation UI updated profiles, only settings.ini held this choice. On startup an
    // old profile with no animation key inherits that loaded setting; profile switches use defaults.
    if (!std::getenv("WWHD_MOD_MOVE_ANIM") && !(startup && anim.type == Value::Null))
        set_move_speed_anim(move_anim_from_id(anim.string("native")));
    const auto& button = options.get("move-speed.button");
    if (!std::getenv("WWHD_MOD_MOVE_BUTTON") && button.type == Value::Number && button.number >= 0 &&
        button.number <= UINT32_MAX && std::floor(button.number) == button.number)
        set_move_speed_button(uint32_t(button.number));
    // "Show boost bar". Older profiles have no key: at startup they keep the loaded setting,
    // profile switches show the bar (the default).
    const auto& bar = options.get("move-speed.bar");
    if (!std::getenv("WWHD_MOD_MOVE_BAR") && !(startup && bar.type == Value::Null)) {
        bool on = true;
        if (bar.type == Value::Bool) on = bar.boolean;
        // remember_option stores checkbox values as numeric 0/1.
        else if (bar.type == Value::Number && (bar.number == 0 || bar.number == 1)) on = bar.number == 1;
        set_move_speed_bar(on);
    }
}
void save_traversal_options(Value& options) {
    for (const auto& option : manager::traversal_options()) options[option.profile_key] = double(option.value());
    options["jump-anywhere.double"] = double_jump();
    options["jump-anywhere.no-auto"] = no_auto_jump();
    options["jump-anywhere.button"] = double(jump_button());
    options["quick-doors.mode"] = double(door_mode());  // 0 faster, 1 walk through
    options["quick-doors.by-a"] = walk_doors_by_a();
}
void load_traversal_options(const Value& options) {
    for (const auto& option : manager::traversal_options()) {
        if (std::getenv(option.startup_env)) continue;
        const auto& v = options.get(option.profile_key);
        option.apply(v.type == Value::Number && v.number >= 1.0 && v.number <= 3.0 ? float(v.number) : traversal::kDefaultFactor);
    }
    auto flag = [&](const char* key, const char* env, void (*apply)(bool)) {
        if (std::getenv(env)) return;
        const auto& v = options.get(key);
        apply(v.type == Value::Bool ? v.boolean : v.type == Value::Number && v.number != 0);
    };
    flag("jump-anywhere.double", "WWHD_MOD_JUMP_DOUBLE", set_double_jump);
    flag("jump-anywhere.no-auto", "WWHD_MOD_JUMP_NO_AUTO", set_no_auto_jump);
    flag("quick-doors.by-a", "WWHD_MOD_WALK_DOORS_A", set_walk_doors_by_a);
    if (!std::getenv("WWHD_MOD_DOOR_MODE")) {
        const auto& m = options.get("quick-doors.mode");
        set_door_mode(m.type == Value::Number && m.number == 1 ? kDoorWalk : kDoorFaster);
    }
    if (!std::getenv("WWHD_MOD_JUMP_BUTTON")) {
        const auto& b = options.get("jump-anywhere.button");
        set_jump_button(b.type == Value::Number && b.number >= 0 && b.number <= UINT32_MAX && std::floor(b.number) == b.number &&
                                valid_jump_button(uint32_t(b.number)) ? uint32_t(b.number) : 0x20);
    }
}
void defaults(){database=Value{};database["format_version"]=1;database["active"]="Default";auto& p=profile();save_letterbox_options(p["builtin_options"]);save_fast_forward_options(p["builtin_options"]);save_move_speed_options(p["builtin_options"]);save_traversal_options(p["builtin_options"]);save_lock_on_options(p["builtin_options"]);p["builtin_options"]["quick-use.speed"]=double(quick_use_speed());p["enabled"].type=Value::Object;for(const auto& e:manager::entries())p["builtins"][e.id]=e.enabled();p["builtin_options"]["direct-camera.speed"]=double(camera_speed());p["builtin_options"]["mouse-camera.sensitivity"]=double(mouse_sensitivity());p["builtin_options"]["mouse-camera.first-person"]=double(mouse_first_person_scale());}
// A package folder deleted by hand (not with Remove): its trust records go with it, so another package dropped in
// later under the same ID is asked about again. True when something was forgotten (the caller saves).
bool forget_missing_trust(){
    if(!fs::exists(root/"Mods"))return false; // no folder read: nothing known to be gone
    bool changed=false;
    for(const char* key:{"native_trust","trust_rebuilds","catalogue_installed"}){
        if(database.get(key).type!=Value::Object)continue;
        auto& entries=database[key].object;
        for(auto it=entries.begin();it!=entries.end();)if(records.contains(it->first))++it;else it=entries.erase(it),changed=true;
    }
    return changed;
}
void scan(bool create=true){records.clear();if(!ready)return;if(create)fs::create_directories(root/"Mods");else if(!fs::exists(root/"Mods"))return;for(const auto& e:fs::directory_iterator(root/"Mods")){if(!e.is_directory()||e.is_symlink()||!id_ok(e.path().filename().string()))continue;Record r;r.path=e.path();try{r.manifest=manifest(e.path());require(r.manifest.id==e.path().filename(),"Folder and manifest IDs differ");}catch(const std::exception& ex){r.manifest.id=e.path().filename().string();r.manifest.name=r.manifest.id;r.manifest.problem=ex.what();}auto id=r.manifest.id;records.emplace(id,std::move(r));}}
std::string source_warning(const std::vector<catalogue::Step>& steps) {
    catalogue::Sources sources(database.get("game_sources"));
    for(const auto& step:steps)if(!step.optional&&catalogue::uses_game_source(step,"gc_wind_waker")) {
        bool valid=true;
        if(step.type=="game_path")valid=!sources.get(step.game).empty();
        else for(const auto* game:{"gc_wind_waker","gc_usa","gc_eur","gc_jpn"})
            if(catalogue::uses_game_source(step,game)&&sources.get(game).empty())valid=false;
        if(!valid)return "Needs the GameCube version of the game: set it in Settings → Mods → GameCube game for mods";
    }
    return {};
}
std::string source_warning(const Manifest& manifest,std::set<std::string>& seen) {
    if(!seen.insert(manifest.id).second)return {};
    auto warning=source_warning(manifest.setup);if(!warning.empty())return warning;
    for(const auto& dep:manifest.dependencies) {
        auto found=records.find(dep.id);if(found==records.end())continue;
        warning=source_warning(found->second.manifest,seen);if(!warning.empty())return warning;
    }
    return {};
}
std::string source_warning(const Manifest& manifest){std::set<std::string> seen;return source_warning(manifest,seen);}
void require_source(const Manifest& m){auto warning=source_warning(m);require(warning.empty(),warning);}
// Why `m` can't start because of the GameCube game its setup reads (its own steps; its dependencies say
// theirs), as a full sentence that names what is missing and how to fix it; empty when the game is there.
std::string source_problem(const Manifest& m) {
    if(source_warning(m.setup).empty())return {};
    const std::string fix=" Choose it in Settings → Mods → GameCube game for mods, or turn the mod off.";
    const auto path=catalogue::Sources(database.get("game_sources")).stored("gc_wind_waker");
    if(path.empty())return m.name+" needs the GameCube version of the game, and no GameCube game for mods is chosen."+fix;
    std::error_code error;
    if(!fs::exists(path,error))return m.name+": the GameCube game for mods was not found at "+path+"."+fix;
    return m.name+": the GameCube game for mods at "+path+" is not a GameCube Wind Waker this mod can use."+fix;
}
// What stops this package from starting by itself: a broken manifest, a missing GameCube game, a missing,
// too old or unavailable dependency. Dependencies that are off or skipped are startup_plan's part.
std::string own_problem(const Record& r) {
    const auto& m=r.manifest;
    if(!m.problem.empty())return m.name+": "+m.problem;
    if(m.graphics) {
        try { cemu::validate({cemu::Selection{m.id,*m.graphics,config(m)}}); }
        catch(const std::exception& e) { return m.name+": "+e.what(); }
    }
    if(m.save_profile.present&&!save_profile_supported)
        return m.name+": "+(save_profile_unsupported_reason.empty()?"Save profiles are unavailable on this platform":save_profile_unsupported_reason);
    if(auto problem=source_problem(m);!problem.empty())return problem;
    for(const auto& dep:m.dependencies) {
        if(dep.id.starts_with("builtin:")) {
            auto* e=manager::find(dep.id.substr(8));
            if(!e||version("1.0.0")<version(dep.version))
                return m.name+" needs the built-in "+dep.id.substr(8)+" "+dep.version+", which this version of the port doesn't have. Update the port, or turn "+m.name+" off.";
            continue;
        }
        auto d=records.find(dep.id);
        if(d==records.end())
            return dep.id==story_notebook::kNotebookPackage?m.name+" needs the Story Notebook quest (downloading\xE2\x80\xA6)"
                :m.name+" needs "+dep.id+", which is not installed. Install it in Settings → Mods, or turn "+m.name+" off.";
        if(version(d->second.manifest.version)<version(dep.version))
            return m.name+" needs "+d->second.manifest.name+" "+dep.version+" or newer ("+d->second.manifest.version+" is installed). Update it in Settings → Mods, or turn "+m.name+" off.";
    }
    return {};
}
// Which enabled mods start (in dependency order) and why the others don't (startup_plan.h). One mod's
// unmet requirement skips that mod and the mods that need it, never the rest: before, order() threw on
// the first one and no mod started at all.
startup_plan::Plan startup_order(const std::set<std::string>& enabled) {
    std::map<std::string,startup_plan::Mod> mods;
    for(const auto& [id,r]:records) {
        startup_plan::Mod mod;mod.name=r.manifest.name;
        // a malformed version string throws from version(): that is this mod's problem, shown like the others
        try{mod.problem=own_problem(r);}catch(const std::exception& e){mod.problem=r.manifest.name+": "+e.what();}
        for(const auto& dep:r.manifest.dependencies)if(!dep.id.starts_with("builtin:"))mod.dependencies.push_back(dep.id);
        mods.emplace(id,std::move(mod));
    }
    auto plan=startup_plan::plan(mods,enabled);
    // the reason stays next to the mod in Settings → Mods; one that starts again loses a reason it had from here
    for(const auto& [id,why]:skip_reasons)if(!plan.skipped.contains(id))if(auto it=records.find(id);it!=records.end()&&it->second.error==why)it->second.error.clear();
    // a guest, content or Cemu mod that is running stays so until the restart: no reason next to it
    auto running_until_restart=[](const Record& r){const auto& k=r.manifest.kind;return r.active&&(k=="guest"||k=="content"||k=="cemu");};
    for(const auto& [id,why]:plan.skipped)if(auto it=records.find(id);it!=records.end()&&!running_until_restart(it->second))it->second.error=why;
    skip_reasons=plan.skipped;
    return plan;
}
std::set<std::string> started(const startup_plan::Plan& plan){return {plan.order.begin(),plan.order.end()};}
std::vector<std::string> order(const std::set<std::string>& enabled,bool check_sources=true){
    std::map<std::string,int> mark;std::vector<std::string> result;
    std::function<void(const std::string&)> visit=[&](const std::string& id){require(mark[id]!=1,"Dependency cycle at "+id);if(mark[id]==2)return;mark[id]=1;auto it=records.find(id);require(it!=records.end(),missing(id));const auto& m=it->second.manifest;require(m.problem.empty(),m.name+": "+m.problem);if(check_sources)require_source(m);for(const auto& dep:m.dependencies){if(dep.id.starts_with("builtin:")){auto* e=manager::find(dep.id.substr(8));require(e&&version("1.0.0")>=version(dep.version),"Built-in dependency version is unavailable");continue;}auto d=records.find(dep.id);require(d!=records.end(),missing(dep.id));require(version(d->second.manifest.version)>=version(dep.version),"Dependency "+dep.id+" needs version "+dep.version);require(enabled.contains(dep.id),"Dependency is disabled: "+dep.id);visit(dep.id);}mark[id]=2;result.push_back(id);};
    for(const auto& id:enabled)visit(id);return result;
}
std::set<std::string> enabled_set(){std::set<std::string> result;for(const auto& [id,r]:records)if(wanted(id))result.insert(id);return result;}
// Saved choices may change for the next launch. The loaded save-profile session
// keeps its original package set until the process exits.
std::set<std::string> activation_enabled_set() {
    return frozen_save_profile.empty()?enabled_set():save_profile_session_enabled;
}
std::string graphics_conflict(const std::string& a,const std::string& b){
    const auto& x=records.at(a).manifest;const auto& y=records.at(b).manifest;
    if(!x.graphics||!y.graphics)return {};
    return cemu::conflict_reason({a,*x.graphics,config(x)},{b,*y.graphics,config(y)});
}
// Selection history is only a migration tie-breaker, never a rendering order.
std::vector<std::string> repair_graphics(){
    auto enabled=enabled_set();std::vector<std::string> candidates(enabled.begin(),enabled.end()),kept,messages;
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){
        if(records.at(a).active!=records.at(b).active)return records.at(a).active;
        auto rank=[](const auto& id){return profile().get("enabled_since").get(id).number;};
        return rank(a)<rank(b);
    });
    for(const auto& id:candidates){
        // Invalid settings in one pack skip that pack, not an unrelated save owner.
        if(records.at(id).manifest.graphics&&!own_problem(records.at(id)).empty())continue;
        bool reject=false;for(const auto& other:kept)if(!graphics_conflict(id,other).empty()){
        profile()["enabled"][id]=false;messages.push_back(records.at(id).manifest.name+" was turned off: it conflicts with "+records.at(other).manifest.name);reject=true;break;
    }if(!reject)kept.push_back(id);}
    return messages;
}
// The dependency plan predates trust/code-support checks: those normally run in
// start_guests. Resolve only declarations whose complete startup closure could
// actually activate; merely installed/untrusted/code-off mods own no save path.
save_profile::Selection save_selection(const std::vector<std::string>& sequence) {
    if(std::none_of(sequence.begin(),sequence.end(),[](const std::string& id) {
        return records.at(id).manifest.save_profile.present;
    }))return {};
    std::map<std::string,bool> eligible;
    std::vector<save_profile::Claim> claims;
    for(const auto& id:sequence) {
        const auto& record=records.at(id);
        const auto& manifest=record.manifest;
        bool can_start=own_problem(record).empty()&&confirmed(record);
        if(manifest.kind=="guest"&&!code_mod_support)can_start=false;
        for(const auto& dependency:manifest.dependencies)if(!dependency.id.starts_with("builtin:")) {
            auto found=eligible.find(dependency.id);
            if(found==eligible.end()||!found->second)can_start=false;
        }
        if(manifest.graphics&&!manifest.graphics->shaders.empty()&&!cemu::vulkan())can_start=false;
        eligible[id]=can_start;
        if(can_start)claims.push_back({id,manifest.name,trust_fingerprint(manifest),manifest.save_profile});
    }
    auto selection=save_profile::select(claims);
    if(!selection.empty())selection.fingerprint=hash::sha256_text(setup_identity_unlocked(selection.owner));
    return selection;
}
void check_frozen_save_profile(const std::vector<std::string>& sequence) {
    if(save_profile_frozen&&save_selection(sequence)!=frozen_save_profile)
        throw save_profile::Error("The active save profile changed after save startup; restart before activating this mod");
}
const char* kSessionChange = "This package belongs to the current save profile. Turn off the profile mod in Settings > Mods and restart before changing its files or options. Switching mods off now takes effect at the next launch.";
void require_session_mutable(const std::string& id) {
    require(!save_profile_inventory.contains(id),kSessionChange);
}
void check_session_enabled(const std::set<std::string>& enabled) {
    if(frozen_save_profile.empty())return;
    for(const auto& [id,fingerprint]:save_profile_inventory)
        require(enabled.contains(id),kSessionChange);
    for(const auto& id:enabled)for(const auto& [setting,on]:records.at(id).manifest.settings) {
        auto locked=save_profile_builtins.find(setting);
        require(locked==save_profile_builtins.end()||locked->second==on,kSessionChange);
    }
    check_frozen_save_profile(startup_order(enabled).order);
}
void check_session_profile(const Value& chosen) {
    if(frozen_save_profile.empty())return;
    std::set<std::string> enabled;
    for(const auto& [id,record]:records)
        if(chosen.get("enabled").get(id).boolean)enabled.insert(id);
    check_session_enabled(enabled);
    for(const auto& [id,fingerprint]:save_profile_inventory)
        require(chosen.get("config").get(id)==profile().get("config").get(id),kSessionChange);
    for(const auto& [id,on]:save_profile_builtins) {
        const auto& value=chosen.get("builtins").get(id);
        const auto* entry=manager::find(id);
        require((value.type==Value::Bool?value.boolean:entry->default_enabled)==on,kSessionChange);
    }
}
void validate_conflicts(const std::set<std::string>& enabled,const Value* planned=nullptr){
    // Also reject conflicting eligible ownership during an enable operation.
    // Unrelated skipped packages retain their existing startup behavior.
    if(std::any_of(enabled.begin(),enabled.end(),[](const std::string& id) {
        auto found=records.find(id);
        return found!=records.end()&&found->second.manifest.save_profile.present;
    }))(void)save_selection(startup_order(enabled).order);
    std::vector<std::pair<std::string,Value>> world_packages;
    for(const auto& id:enabled)if(records.at(id).manifest.world.type!=Value::Null)world_packages.push_back({id,records.at(id).manifest.world});
    std::string world_error;require(story_notebook::world_manifest::validate_world_packages(world_packages,world_error),world_error);
    auto builtin_on=[&](const std::string& id){return planned?planned->get(id).boolean:manager::find(id)->enabled();};
    std::map<std::string,std::string> setting_owners,file_owners;
    std::vector<cemu::Selection> graphics;
    for(const auto& id:enabled){const auto& m=records.at(id).manifest;if(m.graphics)graphics.push_back({id,*m.graphics,config(m)});}
    cemu::validate(graphics);
    for(const auto& id:enabled){const auto& m=records.at(id).manifest;for(const auto& [file,path]:m.files){auto [it,inserted]=file_owners.emplace(file,id);require(inserted,"Content file conflict: "+file+" between "+id+" and "+it->second);}for(const auto& dep:m.dependencies)if(dep.id.starts_with("builtin:"))require(builtin_on(dep.id.substr(8)),"Built-in dependency is disabled: "+dep.id);for(const auto& conflict:m.conflicts){bool on=conflict.starts_with("builtin:")?builtin_on(conflict.substr(8)):enabled.contains(conflict);require(!on,m.name+" conflicts with "+conflict);}for(const auto& [setting,on]:m.settings){auto [it,inserted]=setting_owners.emplace(setting,id);require(inserted,m.name+" overlaps a setting from "+it->second);}}
}
using Reservations=std::map<std::string,std::pair<uint32_t,uint32_t>>;
Reservations guest_reservations() {
    constexpr uint32_t start=0x7F000000,end=0x80000000;
    Reservations reservations;
    // Keep valid saved assignments for installed packages, including disabled mods.
    for(const auto& [id,value]:database.get("guest_regions").object) {
        auto record=records.find(id);if(record==records.end()||record->second.manifest.kind!="guest")continue;
        const auto& b=value.get("base");const auto& n=value.get("size");
        if(b.type!=Value::Number||n.type!=Value::Number||b.number<start||b.number>=end||
           n.number<=0||n.number>end-start||std::floor(b.number)!=b.number||std::floor(n.number)!=n.number)continue;
        auto base=uint32_t(b.number),size=uint32_t(n.number);
        if((base&0xFFFF)||(size&0xFFFF)||size>end-base)continue;
        bool overlap=false;for(const auto& [other,r]:reservations)if(base<r.first+r.second&&r.first<base+size)overlap=true;
        if(!overlap)reservations[id]={base,size};
    }
    return reservations;
}
uint32_t assign_guest_region(const std::string& id,uint32_t bytes) {
    constexpr uint32_t start=0x7F000000,end=0x80000000;
    auto reservations=guest_reservations();
    require(bytes&&!(bytes&0xFFFF)&&bytes<=end-start,"Invalid guest mod allocation size");
    auto found=reservations.find(id);
    if(found==reservations.end()||found->second.second<bytes) {
        reservations.erase(id);
        std::vector<std::pair<uint32_t,uint32_t>> ranges;
        for(const auto& [other,range]:reservations)ranges.push_back(range);
        std::sort(ranges.begin(),ranges.end());uint32_t base=start;
        for(const auto& [address,size]:ranges){if(bytes<=address-base)break;base=address+size;}
        require(base<end&&bytes<=end-base,"Guest mod memory region is full");
        reservations[id]={base,bytes};
    }
    auto [base,size]=reservations.at(id);
    database["guest_regions"][id]["base"]=double(base);
    database["guest_regions"][id]["size"]=double(size);
    save(); // assignments survive a failed build and remain stable next launch
    return base;
}
template<class Fn> bool operation(std::string& error,Fn fn){try{std::lock_guard guard(mutex);require(ready,"Mod manager storage is unavailable");fn();error.clear();return true;}catch(const std::exception& e){error=e.what();return false;}}
struct Context {std::string id,path,status;Value config;WWHDModHostV1 host{};};
struct Live {std::unique_ptr<Context> context;WWHDModV1 api{};void* library=nullptr;bool initialized=false;std::map<std::string,bool> previous;std::string kind;};
std::map<std::string,Live> live; // game thread exclusively
std::vector<std::string> live_order;
const Value& option(void* c,const char* id){return static_cast<Context*>(c)->config.get(id?id:"");}
void unload(Live& item){if(item.initialized&&item.api.on_unload)item.api.on_unload(item.api.instance);for(const auto& [id,on]:item.previous)if(const auto* e=manager::find(id))e->apply(on);if(item.library){
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(item.library));
#else
    dlclose(item.library);
#endif
}item.library=nullptr;}
void load(Live& item,const Record& record,const Value& configuration){
    item.kind=record.manifest.kind;item.context=std::make_unique<Context>();auto& c=*item.context;c.id=record.manifest.id;c.path=record.path.string();c.config=configuration;
    if(item.kind=="settings"){
        for(const auto& [id,on]:record.manifest.settings) {
            std::string why;require(builtin_change_allowed(id,on,why),why);
        }
        for(const auto& [id,on]:record.manifest.settings){auto* e=manager::find(id);item.previous[id]=e->enabled();
        if(e->restart_required){std::lock_guard guard(mutex);const auto& saved=profile().get("builtins").get(id);if(saved.type==Value::Bool)item.previous[id]=saved.boolean;}
        e->apply(on);}return;}
    auto path=record.path/record.manifest.binary;
#ifdef _WIN32
    // A file that is not a valid DLL makes the loader raise a "Bad Image" hard-error dialog unless
    // the error mode suppresses it; with no window (CI, CREATE_NO_WINDOW) nobody can dismiss it and
    // the load never returns. Fail with an error instead, as dlopen does.
    DWORD previous_mode=0;const bool quiet=SetThreadErrorMode(SEM_FAILCRITICALERRORS|SEM_NOOPENFILEERRORBOX,&previous_mode);
    item.library=LoadLibraryW(path.wstring().c_str());const DWORD load_error=GetLastError();
    if(quiet)SetThreadErrorMode(previous_mode,nullptr);
    require(item.library,"Cannot load native mod library (Windows error "+std::to_string(load_error)+")");auto init=reinterpret_cast<WWHDModInitV1>(GetProcAddress(static_cast<HMODULE>(item.library),"wwhd_mod_init_v1"));
#else
    item.library=dlopen(path.c_str(),RTLD_NOW|RTLD_LOCAL);if(!item.library){const char* reason=dlerror();exception_report::raise(reason?reason:"Cannot load native library");}auto init=reinterpret_cast<WWHDModInitV1>(dlsym(item.library,"wwhd_mod_init_v1"));
#endif
    require(init,"Native library has no wwhd_mod_init_v1 entry point");
    c.host={sizeof(WWHDModHostV1),1,&c,kNativeHostGameId,c.path.c_str(),
        [](void*,uint32_t a,void* b,size_t n){return read_memory?read_memory(a,b,n):0;},
        [](void*,uint32_t a,const void* b,size_t n){return write_memory?write_memory(a,b,n):0;},
        [](void* p,const char* s){fprintf(stderr,"[mod:%s] %s\n",static_cast<Context*>(p)->id.c_str(),s?s:"");},
        [](void* p,const char* s){auto* ctx=static_cast<Context*>(p);ctx->status=s?std::string(s).substr(0,1024):"";},
        [](void* p,const char* id){return option(p,id).text.c_str();},
        [](void* p,const char* id){return option(p,id).number;},
        [](void* p,const char* id){return int(option(p,id).boolean);}};
    item.api.size=sizeof(WWHDModV1);item.api.abi_version=1;
    require(init(&c.host,&item.api)!=0,"Native mod initialization failed");require(item.api.size>=sizeof(WWHDModV1)&&item.api.abi_version==1,"Native library ABI does not match");item.initialized=true;
}
}

std::string platform_key(){
#ifdef _WIN32
    std::string key="windows";
#elif defined(__APPLE__)
    std::string key="macos";
#elif defined(__ANDROID__)
    std::string key="android";
#else
    std::string key="linux";
#endif
#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
    return key+"-arm64";
#else
    return key+"-x86_64";
#endif
}
namespace {
// This phase reads declarations and trust receipts only. It does not apply
// settings, publish content/graphics, load code, or write profile/save files.
void prepare_metadata_unlocked() {
    if (metadata_ready)
        return;
    const char *override = std::getenv("WWHD_MOD_MANAGER_DIR");
    if (std::getenv("WWHD_NO_HOST_INPUT") && !override)
        return;
    root = override ? fs::path(override) : fs::path(host::config_dir()) / "ModManager";
    // Defaults are only a candidate until existing profile data has been read
    // and validated. A failed read must leave every persistence API disabled.
    ready = false;
    defaults();
    if (fs::exists(root / "profiles.json")) {
        auto saved = json::parse(read_text(root / "profiles.json"));
        require(saved.get("format_version").type == Value::Number &&
                    saved.get("format_version").number == 1,
                "Unsupported profile format");
        require(saved.get("profiles").type == Value::Object &&
                    !saved.get("profiles").object.empty(),
                "Invalid profiles");
        require(saved.get("active").type == Value::String &&
                    saved.get("profiles").object.contains(saved.get("active").text),
                "Invalid active profile");
        for(const auto& [name, value]:saved.get("profiles").object)
            require(value.type==Value::Object,"Invalid profile data: "+name);
        database = std::move(saved);
    }
    ready = true;
    scan(false);
    auto messages = repair_graphics();
    for(const auto& message:messages)
        if(std::find(notices.begin(),notices.end(),message)==notices.end())notices.push_back(message);
    metadata_needs_save=forget_missing_trust()||!messages.empty();
    // A rebuild offer queues an enable for this profile. Apply it only in a
    // new process whose generated code registered the actual hook marker.
    if (code_mod_support && !profile().get("code_mod_pending").object.empty()) {
        metadata_needs_save=true;
        auto previous = database;
        try {
            auto enabled = enabled_set();
            auto planned = profile().get("builtins");
            std::set<std::string> seen;
            std::function<void(const std::string &)> add = [&](const std::string &id) {
                require(records.contains(id), "Pending code mod is missing: " + id);
                if (!seen.insert(id).second)
                    return;
                const auto &r = records.at(id);
                require(confirmed(r), "Pending code mod changed; confirm its code again");
                for (const auto &dep : r.manifest.dependencies) {
                    if (dep.id.starts_with("builtin:")) {
                        auto builtin = dep.id.substr(8);
                        require(manager::find(builtin) != nullptr,
                                "Missing built-in dependency: " + builtin);
                        planned[builtin] = true;
                    } else
                        add(dep.id);
                }
                enabled.insert(id);
            };
            for (const auto &[id, value] : profile().get("code_mod_pending").object) {
                require(records.contains(id) &&
                            records.at(id).manifest.trust_fingerprint == value.string(),
                        "Pending code mod changed; confirm its code again");
                add(id);
            }
            order(enabled);
            planned_save_profile = save_selection(startup_order(enabled).order);
            validate_conflicts(enabled, &planned);
            profile()["builtins"] = planned;
            for (const auto &id : enabled) {
                profile()["enabled"][id] = true;
                database["experimental_ack"].object.erase(id);
            }
            profile()["code_mod_pending"].object.clear();
        } catch (const std::exception &e) {
            if (!planned_save_profile.empty() || dynamic_cast<const save_profile::Error *>(&e))
                throw save_profile::Error("Cannot prepare requested save profile: " +
                                          std::string(e.what()));
            database = previous;
            for (const auto &[id, value] : profile().get("code_mod_pending").object)
                if (records.contains(id))
                    records.at(id).error = e.what();
            profile()["code_mod_pending"].object.clear();
        }
    }

    auto plan = startup_order(activation_enabled_set());
    metadata_sequence = plan.order;
    // Preserve candidate ownership before any other validation can fail.
    planned_save_profile = save_selection(metadata_sequence);
    auto builtins = profile().get("builtins");
    for (const auto &entry : manager::entries()) {
        const auto &saved = builtins.get(entry.id);
        const bool env_owned = std::getenv(entry.startup_env) ||
                               (std::string_view(entry.id) == "target-letterbox" &&
                                std::getenv("WWHD_TARGET_LETTERBOX_MODE"));
        builtins[entry.id] = env_owned                    ? entry.enabled()
                             : saved.type == Value::Bool    ? saved.boolean
                                                            : entry.enabled();
    }
    validate_conflicts(started(plan), &builtins);
    metadata_ready = true;
}
void apply_saved_builtin_preferences() {
        for (const auto &e : manager::entries()) {
            const auto &v = profile().get("builtins").get(e.id);
            if (!std::getenv(e.startup_env) &&
                !(std::string_view(e.id) == "target-letterbox" &&
                  std::getenv("WWHD_TARGET_LETTERBOX_MODE")) &&
                v.type == Value::Bool)
                e.apply(v.boolean);
        }
        const auto &options = profile().get("builtin_options");
        load_letterbox_options(options);
        load_fast_forward_options(options);
        load_move_speed_options(options, true);
        load_traversal_options(options);
        load_lock_on_options(options, true);
        load_quick_use_speed(options, true);
        auto speed = options.get("direct-camera.speed"),
             sens = options.get("mouse-camera.sensitivity"),
             fp = options.get("mouse-camera.first-person");
        if (!std::getenv("WWHD_MOD_CAMERA_SPEED") && speed.type == Value::Number &&
            speed.number >= .5 && speed.number <= 2)
            set_camera_speed(speed.number);
        if (!std::getenv("WWHD_MOD_MOUSE_SENS") && sens.type == Value::Number &&
            camera_mouse::valid_sensitivity(sens.number))
            set_mouse_sensitivity(sens.number);
        if (!std::getenv("WWHD_MOD_MOUSE_FP") && fp.type == Value::Number && camera_mouse::valid_first_person(fp.number))
            set_mouse_first_person_scale(fp.number);
}
void verify_save_profile_inventory() {
    for (const auto &[id, fingerprint] : save_profile_inventory) {
        auto found = records.find(id);
        if (found == records.end() || package_fingerprint(found->second.path) != fingerprint)
            throw save_profile::Error("Save-profile dependency changed after startup selection: " +
                                      id + "; restart and confirm the package again");
    }
}
} // namespace
void initialize() {
    std::lock_guard guard(mutex);
    if (activation_ready)
        return;
    try {
        prepare_metadata_unlocked();
        if (!ready)
            return;
        if (!save_profile_problem.empty())
            throw save_profile::Error(save_profile_problem);
        check_frozen_save_profile(metadata_sequence);
        verify_save_profile_inventory();
        {
            std::lock_guard story(story_mutex);
            story_dir = (root / "story").string();
        }
        fs::create_directories(root / "Mods");
        if(metadata_needs_save)save();
        apply_saved_builtin_preferences();
        const auto &sequence = metadata_sequence;
        guest_startup_ids.clear();
        for (const auto &id : sequence)
            if (records.at(id).manifest.kind == "guest") {
                guest_startup_ids.push_back(id);
                records.at(id).startup_config = config(records.at(id).manifest);
            }
        content::Files files;
        for (const auto &id : sequence) {
            auto &record = records.at(id);
            if (record.manifest.kind == "content") {
                files.insert(record.manifest.files.begin(), record.manifest.files.end());
                record.active = true;
                record.status = std::to_string(record.manifest.files.size()) + " replacement files";
            }
        }
        std::vector<cemu::Selection> graphics;
        for (const auto &id : sequence) {
            auto &record = records.at(id);
            if (record.manifest.graphics &&
                (record.manifest.graphics->shaders.empty() || cemu::vulkan())) {
                record.startup_config = config(record.manifest);
                cemu::Selection selected{id, *record.manifest.graphics, record.startup_config};
                try {
                    cemu::validate({selected});
                } catch(const std::exception& e) {
                    // An unrelated broken graphics pack cannot invalidate the
                    // selected save owner. Its dependents will fail normally.
                    record.error=e.what();
                    skip_reasons[id]=record.error;
                    fprintf(stderr,"[mod-manager] %s not loaded: %s\n",id.c_str(),e.what());
                    continue;
                }
                graphics.push_back(std::move(selected));
                record.active = true;
                record.status =
                    std::to_string(record.manifest.graphics->textures.size()) + " texture rules, " +
                    std::to_string(record.manifest.graphics->shaders.size()) + " shader candidates";
            }
        }
        cemu::activate(graphics);
        startup_content = files;
        content::activate(std::move(files));
        for (const auto &id : sequence)
            for (const auto &[setting, on] : records.at(id).manifest.settings) {
                const auto *entry = manager::find(setting);
                if (entry->restart_required && !std::getenv(entry->startup_env))
                    entry->apply(on);
            }
        // player models installed but not converted (the game closed meanwhile): converted now; a failure waits
        for (const auto &[id, record] : records)
            if (is_player_model(record) && !record.loading && !fs::exists(record.path / pmp::kModel) && !fs::exists(record.path / pmp::kFailed))
                convert_player_model_async(id);
        activation_ready = true;
        dirty = true;
    } catch (const std::exception &e) {
        last_problem = e.what();
        if (!planned_save_profile.empty() || !frozen_save_profile.empty() ||
            !save_profile_problem.empty())
            throw save_profile::Error("Cannot activate selected save profile: " +
                                      std::string(e.what()));
        // Keep metadata and saved built-ins available so Settings can disable
        // the conflicting package. No third-party package is activated here.
        guest_startup_ids.clear();
        metadata_sequence.clear();
        for(auto& [id,record]:records)record.error=e.what();
        try { if(ready)apply_saved_builtin_preferences(); }
        catch(const std::exception& preference_error) {last_problem += "; "+std::string(preference_error.what());}
        metadata_ready = ready;
        activation_ready = ready;
        dirty = false;
        fprintf(stderr, "[mod-manager] %s\n", e.what());
    }
}
void set_save_profile_support(bool supported, const std::string &reason) {
    std::lock_guard guard(mutex);
    require(!ready, "Save profile platform support must be selected before mod startup");
    save_profile_supported = supported;
    save_profile_unsupported_reason = reason;
}
save_profile::Selection startup_save_profile() {
    std::lock_guard guard(mutex);
    if (save_profile_frozen)
        return frozen_save_profile;
    const char *override = std::getenv("WWHD_MOD_MANAGER_DIR");
    const auto directory =
        override ? fs::path(override) : fs::path(host::config_dir()) / "ModManager";
    // No saved enable choices means no eligible claimant. Leave fresh-profile
    // defaults to ordinary initialize(), after host preferences have loaded.
    std::error_code metadata_error;
    const bool have_choices=fs::exists(directory / "profiles.json",metadata_error);
    if (!(std::getenv("WWHD_NO_HOST_INPUT") && !override) && !metadata_error && have_choices) {
        try {
            prepare_metadata_unlocked();
        } catch (const std::exception &e) {
            if (!planned_save_profile.empty() || dynamic_cast<const save_profile::Error *>(&e))
                throw save_profile::Error("Cannot select requested save profile: " +
                                          std::string(e.what()));
            // Existing ordinary manager errors keep their nonfatal behavior.
            metadata_ready = false;
            planned_save_profile = {};
        }
    }
    frozen_save_profile = planned_save_profile;
    save_profile_frozen = true;
    if (!frozen_save_profile.empty()) {
        save_profile_session_enabled=enabled_set();
        std::set<std::string> seen;
        std::function<void(const std::string &)> snapshot = [&](const std::string &id) {
            if (!seen.insert(id).second)
                return;
            const auto &record = records.at(id);
            save_profile_inventory[id] = package_fingerprint(record.path);
            for (const auto &dependency : record.manifest.dependencies)
                if (!dependency.id.starts_with("builtin:"))
                    snapshot(dependency.id);
                else if(const auto* entry=manager::find(dependency.id.substr(8)))
                    save_profile_builtins[entry->id]=true;
        };
        snapshot(frozen_save_profile.owner);
    }
    return frozen_save_profile;
}
const save_profile::Selection &current_save_profile() {
    // Published once before guest/state I/O threads start; runtime profile
    // switches affect the next launch and never mutate this frozen selection.
    return frozen_save_profile;
}
std::string directory(){std::lock_guard guard(mutex);return ready?(root/"Mods").string():"";}
// The story cache folder is fixed once the manager knows its root, so reading it never takes the manager
// mutex: start_guests holds that mutex while it calls the guests' start-up code, which asks for this folder
// (the NPC catalogue), and the mutex is not re-entrant (a start with the Story Notebook hung there).
std::string story_cache_directory(){std::lock_guard guard(story_mutex);return story_dir;}
std::string package_data_directory(const std::string& id){std::lock_guard guard(mutex);return ready&&records.contains(id)?(root/"Data"/id).string():"";}
std::vector<SetupView> setup_steps(const std::string& id) {
    std::lock_guard guard(mutex);std::vector<SetupView> out;
    auto it=records.find(id);if(it==records.end())return out;
    const auto& r=it->second;catalogue::Sources sources(database.get("game_sources"));
    auto options=config(r.manifest);
    for(const auto& step:r.manifest.setup) {
        bool satisfied=false;
        if(step.type=="game_path")satisfied=!sources.get(step.game).empty();
        else if(step.type=="run_tool") {
            try {
                satisfied=database.get("setup_receipts").get(id).get(step.id).string()==
                    catalogue::tool_receipt(step,sources,r.path,root/"Data"/id,trust_fingerprint(r.manifest))&&
                    catalogue::outputs_satisfied(step,root/"Data"/id);
            }catch(const std::exception&){satisfied=false;}
        }
        else if(step.type=="build_guest_mod") {
            const auto& built=database.get("guest_prepared").get(id);
            const auto& region=database.get("guest_regions").get(id);
            satisfied=(r.active&&built.get("elf").string()==r.manifest.fingerprint)||(validated_guest_cache.contains(id)&&built.get("elf").string()==r.manifest.fingerprint&&
                built.get("build").string()==g_guest_build_name&&built.get("base")==region.get("base")&&
                built.get("size")==region.get("size")&&fs::is_regular_file(built.get("module").string()));
        }
        else satisfied=profile().get("config").get(id).get(step.option).type!=Value::Null&&catalogue::option_satisfied(step,options.get(step.option));
        out.push_back({step,satisfied});
    }
    return out;
}
std::string setup_identity(const std::string& id) {
    std::lock_guard guard(mutex);return ready&&records.contains(id)?setup_identity_unlocked(id):"";
}
bool begin_setup_run(const std::string& id,const std::string& identity,
        const std::map<std::string,std::string>& choices,std::string& error) {
    return operation(error,[&]{
        require(records.contains(id),"Mod not found");
        require_session_mutable(id);
        require(!identity.empty()&&identity==setup_identity_unlocked(id),"Package changed; review setup and confirm again");
        std::set<std::string> seen;
        std::function<void(const std::string&)> check=[&](const auto& current) {
            require(records.contains(current),missing(current));if(!seen.insert(current).second)return;
            const auto& r=records.at(current);const auto& m=r.manifest;
            require(m.problem.empty(),m.problem);require(!r.loading,"Wait for mod preparation to finish");require_source(m);
            require(sha256_file(r.path/"manifest.json")==m.manifest_fingerprint,"Package changed; refresh it and confirm again");
            if(m.kind=="native"||m.kind=="guest"||!m.setup_tools.empty())
                require(package_fingerprint(r.path)==trust_fingerprint(m),"Package changed; refresh it and confirm again");
            for(const auto& dep:m.dependencies)if(!dep.id.starts_with("builtin:"))check(dep.id);
        };check(id);require_experimental_ack(id);
        auto previous=database;
        try {
            auto& m=records.at(id).manifest;auto cfg=config(m);
            for(const auto& step:m.setup)if(!step.optional&&(step.type=="confirm"||step.type=="choice")) {
                if(profile().get("config").get(id).get(step.option).type!=Value::Null&&catalogue::option_satisfied(step,cfg.get(step.option)))continue;
                Value value;
                if(step.type=="confirm")value=true;
                else {auto selected=choices.find(step.option);require(selected!=choices.end(),"Choose an option before continuing");value=selected->second;}
                auto option=std::find_if(m.options.begin(),m.options.end(),[&](const auto& o){return o.id==step.option;});
                require(option!=m.options.end()&&valid_option(*option,value)&&catalogue::option_satisfied(step,value),"Invalid setup choice");
                profile()["config"][id][step.option]=value;
            }
            for(const auto& current:seen) {
                const auto& m=records.at(current).manifest;
                if(!confirmed(records.at(current)))database["native_trust"][current]=trust_fingerprint(m);
            }
            profile()["setup_pending"][id]=setup_identity_unlocked(id);save();dirty=true;
        }catch(...){database=previous;throw;}
    });
}
bool save_setup_run(const std::string& id,bool pending,std::string& error) {
    return operation(error,[&]{
        require(records.contains(id),"Mod not found");
        require_session_mutable(id);
        auto previous=database;
        if(pending) {
            require_source(records.at(id).manifest);
            require(confirmed(records.at(id)),"Package changed; confirm its code again");
            profile()["setup_pending"][id]=setup_identity_unlocked(id);
        } else profile()["setup_pending"].object.erase(id);
        try{save();}catch(...){database=previous;throw;}
    });
}
std::vector<std::string> pending_setup_runs() {
    std::lock_guard guard(mutex);std::vector<std::string> result;if(!ready)return result;
    for(const auto& [id,value]:profile().get("setup_pending").object) {
        auto it=records.find(id);
        if(it!=records.end()&&value.string()==setup_identity_unlocked(id)&&confirmed(it->second))result.push_back(id);
    }
    return result;
}
GameSourceView game_source() {
    std::lock_guard guard(mutex);catalogue::Sources sources(database.get("game_sources"));
    GameSourceView view;view.path=sources.stored("gc_wind_waker");
    if(view.path.empty()){view.result="No GameCube game selected";return view;}
    for(const auto& [game,region]:std::vector<std::pair<std::string,std::string>>{{"gc_usa","USA"},{"gc_eur","Europe"},{"gc_jpn","Japan"}})
        if(catalogue::valid_game_source(game,view.path)){view.valid=true;view.result="Recognised GameCube Wind Waker · "+region;return view;}
    view.result="Cannot recognise GameCube Wind Waker: the path is missing, unreadable, or has invalid game/region metadata";return view;
}
std::string game_source_warning(const std::vector<catalogue::Step>& steps) {
    std::lock_guard guard(mutex);return source_warning(steps);
}
std::string game_source_warning(const catalogue::Entry& entry,const catalogue::Index& index) {
    std::lock_guard guard(mutex);std::set<std::string> seen;
    std::function<std::string(const catalogue::Entry&)> visit=[&](const auto& current) {
        if(!seen.insert(current.id).second)return std::string();
        auto warning=source_warning(current.setup);if(!warning.empty())return warning;
        for(const auto& dep:current.dependencies) {
            auto found=std::find_if(index.entries.begin(),index.entries.end(),[&](const auto& candidate){return candidate.id==dep;});
            if(found!=index.entries.end())warning=visit(*found);
            else if(auto installed=records.find(dep);installed!=records.end())warning=source_warning(installed->second.manifest);
            if(!warning.empty())return warning;
        }
        return std::string();
    };
    return visit(entry);
}
bool set_game_source(const std::string& game,const std::string& path,std::string& error) {
    return operation(error,[&]{catalogue::Sources sources(database.get("game_sources"));
        require(sources.set(game,path),"This source is not the requested game/region, or its metadata is unavailable");
        auto previous=database;
        if(sources.local_settings()==database.get("game_sources"))return;
        for(const auto& [id,r]:records)require(!r.loading,"Wait for mod preparation to finish before changing the game source");
        std::set<std::string> affected;bool undone=false;
        auto shared=game.starts_with("gc_")?std::string("gc_wind_waker"):game;
        auto uses_source=[&](const auto& record){return std::any_of(record.manifest.setup.begin(),record.manifest.setup.end(),[&](const auto& step){return catalogue::uses_game_source(step,shared);});};
        for(const auto& [id,r]:records)if(uses_source(r))affected.insert(id);
        // Check the whole affected closure before changing sources or receipts.
        bool added=true;while(added){added=false;for(const auto& [id,r]:records)
            for(const auto& dep:r.manifest.dependencies)if(affected.contains(dep.id)&&affected.insert(id).second)added=true;}
        for(const auto& id:affected)require_session_mutable(id);
        database["game_sources"]=sources.local_settings();
        for(const auto& [id,r]:records)if(uses_source(r)) {
            if(database.get("setup_receipts").object.contains(id)||database.get("guest_prepared").object.contains(id))undone=true;
            database["setup_receipts"].object.erase(id);database["guest_prepared"].object.erase(id);
        }
        for(auto& [name,p]:database["profiles"].object)for(const auto& id:affected){
            const auto& on=p.get("enabled").get(id);if(on.type==Value::Bool&&on.boolean)undone=true;
            p["enabled"][id]=false;p["code_mod_pending"].object.erase(id);p["setup_pending"].object.erase(id);}
        try{save();}catch(...){database=previous;throw;}
        dirty=true;
        // choosing the game for the first time (in a mod's review) switches nothing off: no notice then
        if(undone)notices.push_back("Your GameCube game changed. Mods that use it were switched off and need to be set up again (switch them on). A restart unloads them.");
    });
}
bool run_setup_tool(const std::string& id,const std::string& step_id,std::string& error,std::string& last_output) {
    std::vector<std::string> command,private_paths;fs::path data;std::string fingerprint,directory;catalogue::Step step;bool marked=false;
    last_output.clear();
    try {
        {
            std::lock_guard guard(mutex);require(ready&&records.contains(id),"Mod is unavailable");auto& r=records.at(id);
            require_session_mutable(id);
            require_source(r.manifest);
            require(!wanted(id)&&!r.active&&!r.loading,"Disable this mod and restart before preparing its files");
            require(confirmed(r),"Confirm this package's native code before running its preparation tool");
            require(!r.manifest.setup_tools.empty()&&package_fingerprint(r.path)==r.manifest.trust_fingerprint,"Package changed; refresh it and confirm its native code again");
            auto found=std::find_if(r.manifest.setup.begin(),r.manifest.setup.end(),[&](const auto& s){return s.id==step_id&&s.type=="run_tool";});
            require(found!=r.manifest.setup.end(),"Preparation tool step is unavailable");step=*found;
            data=fs::absolute(root/"Data"/id);
            require(!fs::is_symlink(data)&&!fs::is_symlink(data.parent_path()),"Mod data folder is a symlink");
            fs::create_directories(data);
            require(!fs::is_symlink(data)&&!fs::is_symlink(data.parent_path()),"Mod data folder is a symlink");
            directory=data.string();
            catalogue::Sources sources(database.get("game_sources"));command=catalogue::tool_arguments(step,sources,r.path,data);
            fingerprint=catalogue::tool_receipt(step,sources,r.path,data,trust_fingerprint(r.manifest));
            for(const auto& [game,path]:sources.local_settings().object)if(path.type==Value::String&&!path.text.empty())private_paths.push_back(path.text);
            if(fs::path(command[0]).extension()==".py") {
                auto bridge=guestmods::BuildBridge::read(guestmods::BuildBridge::config_path(),(root/"GuestBuild").string());
                command.insert(command.begin(),bridge.python.begin(),bridge.python.end());
                // -B: Python must not write __pycache__ into the package; it is fingerprinted, and new
                // .pyc files made every later step report "Package changed" (gc-minimap's prepare tool
                // imports its own modules)
                command.insert(command.begin()+std::ptrdiff_t(bridge.python.size()),"-B");
                // The Windows embeddable Python doesn't put the script's folder on sys.path, so a tool
                // importing its own modules failed there (issue #224): run it through a bootstrap that adds it
#ifdef __ANDROID__
                // Android 13's process spawning has no working-directory option (host::run_process): the
                // bootstrap enters the mod's data folder itself
                command.insert(command.begin()+std::ptrdiff_t(bridge.python.size())+1,{"-c",guestmods::tool_bootstrap_in_folder,data.string()});
                directory.clear();
#else
                command.insert(command.begin()+std::ptrdiff_t(bridge.python.size())+1,{"-c",guestmods::tool_bootstrap});
#endif
            }
            // A failed rerun must not reuse an earlier success and leftover outputs.
            auto previous=database;database["setup_receipts"][id].object.erase(step_id);
            try{save();}catch(...){database=previous;throw;}
            r.loading=true;r.status="Preparing local mod files";marked=true;
        }
        auto result=host::run_process(command,directory);
        last_output=result.output.substr(result.output.size()>16384?result.output.size()-16384:0);
        std::sort(private_paths.begin(),private_paths.end(),[](const auto& a,const auto& b){return a.size()>b.size();});
        for(const auto& path:private_paths)for(size_t from=0;(from=last_output.find(path,from))!=std::string::npos;from+=13)last_output.replace(from,path.size(),"[game source]");
        require(result.error.empty(),result.error);require(result.code==0,"Preparation tool failed (exit "+std::to_string(result.code)+")");
        require(catalogue::outputs_satisfied(step,data),"Preparation tool did not produce its declared outputs");
        {
            std::lock_guard guard(mutex);auto& r=records.at(id);
            auto previous=database;database["setup_receipts"][id][step_id]=fingerprint;
            try{save();}catch(...){database=previous;throw;}
            r.loading=false;r.status="Local mod files prepared";marked=false;
        }
        error.clear();return true;
    }catch(const std::exception& e) {
        error=e.what();if(marked){std::lock_guard guard(mutex);auto it=records.find(id);if(it!=records.end()){it->second.loading=false;it->second.status="Preparation failed";}}
        return false;
    }
}
std::vector<View> list(){std::lock_guard guard(mutex);std::vector<View> out;for(const auto& [id,r]:records){const auto& m=r.manifest;View v;v.id=id;v.name=m.name;v.version=m.version;v.author=m.author;v.description=m.description;v.kind=m.kind;v.restart_required=m.kind=="content"||m.kind=="cemu"||m.kind=="guest"||!frozen_save_profile.empty();v.enabled=wanted(id);v.active=r.active;v.compatible=m.problem.empty();v.native_confirmed=confirmed(r);v.experimental=experimental(r);v.trust_rebuilds=database.get("trust_rebuilds").get(id).type==Value::Object;v.can_trust_rebuilds=rebuild_trust_possible(m)&&database.get("native_trust").get(id).string()==trust_fingerprint(m);v.isolated_save_profile=m.kind=="guest"&&m.save_profile.present&&m.save_profile.error.empty();v.reason=!m.save_profile.error.empty()?m.save_profile.error:(m.problem.empty()?r.error:m.problem);if(!m.save_profile.error.empty())v.compatible=false;v.status=r.status;v.game_source_warning=source_warning(m);if(m.graphics){auto diagnostics=cemu::runtime_status(id);if(!diagnostics.empty())v.status+=". "+diagnostics;}if(m.kind=="guest"){auto hud_error=guestmods::hud::store().error(id);if(!hud_error.empty())v.status+=". "+hud_error;}v.options=m.options;v.setup_tools=m.setup_tools;v.content_hashes=m.content_hashes;v.gameplay=m.gameplay;v.fingerprint=m.fingerprint;auto cfg=config(m);v.pending_restart=v.restart_required&&(v.enabled!=v.active||((m.graphics||m.kind=="guest")&&v.active&&!(r.startup_config==cfg)));if(m.graphics&&!m.graphics->shaders.empty()&&!cemu::vulkan()){v.active=false;v.compatible=false;v.reason="GLSL shader packs require Vulkan; choose it in Graphics and restart";}for(auto& o:v.options)o.value=cfg.get(o.id);for(const auto& dep:m.dependencies)v.dependencies.push_back(dep.id+">="+dep.version);v.conflicts=m.conflicts;if(m.graphics)for(const auto& other:enabled_set())if(other!=id){try{auto reason=graphics_conflict(id,other);if(!reason.empty())v.graphics_conflicts.push_back({other,records.at(other).manifest.name,reason});}catch(const std::exception& e){v.reason=e.what();}}if(is_player_model(r)){v.restart_required=v.pending_restart=v.active=false;v.enabled=false;for(int f=1;f<=3;f++)if(chosen_player_model(f)==id)v.enabled=true;if(!r.loading&&r.error.empty()){std::error_code ec;if(fs::is_regular_file(r.path/pmp::kModel,ec))v.status="Converted for HD Link";else if(fs::is_regular_file(r.path/pmp::kFailed,ec)){v.status="Conversion failed";v.reason=read_text(r.path/pmp::kFailed);}else v.status="Not converted yet";}}
out.push_back(std::move(v));}return out;}
static bool content_name(std::string n){for(char& c:n)if(c>='A'&&c<='Z')c+='a'-'A';return n=="content";}
// fresh: a new package only (install_new): refused when the ID is installed or its folder exists
static bool install_package(const std::string& source,std::string& error,std::string* installed_id_out,bool fresh){return operation(error,[&]{
    auto nonce=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());auto stage=root/(".stage-"+nonce),backup=root/(".backup-"+nonce);fs::path target;bool backed=false,moved=false;
    try{if(fs::is_regular_file(source)&&content::known_pack(fs::path(source).filename().string())){
        require(!fs::is_symlink(source)&&fs::file_size(source)<=128ull*1024*1024,"Invalid or oversized replacement pack");
        std::ifstream input(source,std::ios::binary);char magic[4]{};input.read(magic,4);require(std::string(magic,4)=="SARC"||std::string(magic,4)=="Yaz0","Replacement pack is not a SARC/Yaz0 archive");
        fs::create_directories(stage);fs::copy_file(source,stage/fs::path(source).filename());
    }else archive::stage(fs::path(source),stage);if(!fs::exists(stage/"manifest.json")){
        bool graphics=false;for(const auto& file:fs::recursive_directory_iterator(stage))if(file.is_regular_file()){
            auto name=file.path().filename().string();if(name.ends_with("_vs.txt")||name.ends_with("_ps.txt"))graphics=true;
            if(name=="rules.txt"){auto text=read_text(file.path());for(char& c:text)if(c>='A'&&c<='Z')c+='a'-'A';if(text.find("[preset]")!=std::string::npos||text.find("[textureredefine]")!=std::string::npos||text.find("[default]")!=std::string::npos)graphics=true;}
        }
        // a mod's own content folder selected on its own is named after the mod (Arabic_Hesham/content -> Arabic_Hesham)
        auto named=fs::path(source).lexically_normal();if(named.filename().empty())named=named.parent_path();
        if(content_name(named.filename().string())&&!named.parent_path().filename().empty())named=named.parent_path();
        // a GameCube player model pack (a Link.arc, made for the GameCube game): each Link.arc is a package of its own
        if(auto arcs=pmp::find_arcs(stage);!arcs.empty()){
            const auto models=root/(".models-"+nonce);fs::create_directories(models);
            std::vector<fs::path> made;
            try{for(size_t k=0;k<arcs.size()&&k<64;k++){auto out=models/std::to_string(k);fs::create_directories(out);pmp::make_package(stage,arcs[k],out,named.stem().string());made.push_back(out);}}
            catch(...){fs::remove_all(models);throw;}
            fs::remove_all(stage);fs::rename(made.front(),stage);if(made.size()==1)fs::remove(models);
            for(size_t k=1;k<made.size();k++)player_model_extra.push_back(made[k]);
        }
        else if(graphics)cemu::import_legacy(stage,named.filename().string());else content::import_legacy(stage,named.filename().string());
    }auto m=manifest(stage);require(m.problem.empty()||m.problem.starts_with("No binary for")||m.problem.starts_with("GLSL shader packs require Vulkan"),m.problem);require_session_mutable(m.id);target=root/"Mods"/m.id;auto it=records.find(m.id);if(fresh){std::error_code exists_error;require(it==records.end()&&!fs::exists(fs::symlink_status(target,exists_error)),"A mod with the ID "+m.id+" is installed already");}require(it==records.end()||(!wanted(m.id)&&!it->second.active&&!it->second.loading),it!=records.end()&&(it->second.manifest.kind=="content"||it->second.manifest.kind=="cemu"||it->second.manifest.kind=="guest")?"Disable this content mod and restart before updating":"Disable this mod and wait for it to unload before updating");fs::create_directories(target.parent_path());if(fs::exists(target)){fs::rename(target,backup);backed=true;}fs::rename(stage,target);moved=true;m=manifest(target);Record r;r.path=target;r.manifest=std::move(m);auto installed_id=r.manifest.id;records[installed_id]=std::move(r);if(installed_id_out)*installed_id_out=installed_id;if(is_player_model(records.at(installed_id)))convert_player_model_async(installed_id);if(backed){std::error_code cleanup;fs::remove_all(backup,cleanup);}dirty=true;
    }catch(...){if(moved)fs::remove_all(target);if(backed)fs::rename(backup,target);if(fs::exists(stage))fs::remove_all(stage);throw;}
});}
bool install(const std::string& source,std::string& error,std::string* installed_id_out){
    const bool ok=install_package(source,error,installed_id_out,false);
    // the other player models of the same archive: packages of their own
    for(;;){fs::path next;{std::lock_guard guard(mutex);if(player_model_extra.empty())break;next=player_model_extra.back();player_model_extra.pop_back();}
        std::string more;if(ok&&!install_package(next.string(),more,nullptr,false))fprintf(stderr,"[mod-manager] %s\n",more.c_str());
        std::error_code ec;fs::remove_all(next,ec);if(fs::is_empty(next.parent_path(),ec))fs::remove(next.parent_path(),ec);}
    if(ok)push_player_models();
    return ok;
}
static bool remove_package(const std::string& id,std::string& error);
bool remove(const std::string& id,std::string& error){const bool ok=remove_package(id,error);if(ok)push_player_models();return ok;}
std::string player_model(int file){std::lock_guard guard(mutex);return ready&&file>=1&&file<=3?chosen_player_model(file):std::string();}
bool choose_player_model(int file,const std::string& id,std::string& error){
    const bool ok=operation(error,[&]{
        require(file>=1&&file<=3,"No such save file");
        if(!id.empty()){auto it=records.find(id);require(it!=records.end()&&is_player_model(it->second),"Player model not found");
            require(!player_model_szs_unlocked(id).empty(),it->second.loading?"Wait for the model's conversion to finish":"This model is not converted");}
        auto previous=database;
        if(id.empty())profile()["player_models"].object.erase(std::to_string(file));else profile()["player_models"][std::to_string(file)]=id;
        try{save();}catch(...){database=previous;throw;}
    });
    if(ok)push_player_models();
    return ok;
}
std::string player_model_report(const std::string& id){
    fs::path p;{std::lock_guard guard(mutex);auto it=records.find(id);if(it==records.end()||!is_player_model(it->second))return {};p=it->second.path/pmp::kReport;}
    try{return read_text(p);}catch(...){return {};}
}
bool convert_player_model(const std::string& id,std::string& error){return operation(error,[&]{auto it=records.find(id);require(it!=records.end()&&is_player_model(it->second),"Player model not found");require(!it->second.loading,"The model is being converted");convert_player_model_async(id);});}
void set_player_model_sink(PlayerModelSink sink){{std::lock_guard guard(mutex);player_model_sink=std::move(sink);}push_player_models();}
std::string player_model_szs(const std::string& id){std::lock_guard guard(mutex);return player_model_szs_unlocked(id);}
void player_model_new_game(int file){
    {std::lock_guard guard(mutex);if(!ready||file<0||file>2||chosen_player_model(file+1).empty())return;
     auto previous=database;profile()["player_models"].object.erase(std::to_string(file+1));
     try{save();}catch(const std::exception& e){database=previous;fprintf(stderr,"[mod-manager] %s\n",e.what());}}
    push_player_models();
}
bool install_new(const std::string& source,std::string& error,std::string* installed_id_out){return install_package(source,error,installed_id_out,true);}
static bool remove_package(const std::string& id,std::string& error){return operation(error,[&]{require_session_mutable(id);auto it=records.find(id);require(it!=records.end(),"Mod not found");require(!(id==story_notebook::kNotebookPackage&&story_system()),"The Story Notebook is part of the story system: turn off the story system to remove it");require(!wanted(id)&&!it->second.active&&!it->second.loading,(it->second.manifest.kind=="content"||it->second.manifest.kind=="cemu"||it->second.manifest.kind=="guest")?"Disable this content mod and restart before removing":"Disable this mod and wait for it to unload before removing");for(const auto& [other,r]:records)if(wanted(other))for(const auto& d:r.manifest.dependencies)require(d.id!=id,r.manifest.name+" depends on this mod");auto previous=database;for(auto& [name,p]:database["profiles"].object){p["enabled"].object.erase(id);if(p.get("player_models").type==Value::Object)for(auto& [file,c]:p["player_models"].object)if(c.string()==id)c=Value();p["config"].object.erase(id);p["setup_pending"].object.erase(id);}database["native_trust"].object.erase(id);database["experimental_ack"].object.erase(id);database["catalogue_experimental"].object.erase(id);database["catalogue_installed"].object.erase(id);database["trust_rebuilds"].object.erase(id);database["guest_regions"].object.erase(id);database["guest_prepared"].object.erase(id);database["setup_receipts"].object.erase(id);try{save();}catch(...){database=previous;throw;}fs::remove_all(it->second.path);std::error_code ignored;fs::remove_all(root/"Data"/id,ignored);records.erase(it);dirty=true;});}
uint64_t disk_use(const std::string& id){
    // the package files and the files its setup prepared (Data/<id>); Remove deletes both
    fs::path package,data;{std::lock_guard guard(mutex);auto it=records.find(id);if(!ready||it==records.end())return 0;package=it->second.path;data=root/"Data"/id;}
    uint64_t total=0;
    for(const auto& folder:{package,data}){std::error_code error;if(!fs::is_directory(folder,error)||fs::is_symlink(folder,error))continue;
        for(fs::recursive_directory_iterator it(folder,fs::directory_options::skip_permission_denied,error),end;!error&&it!=end;it.increment(error))
            if(!it->is_symlink(error)&&it->is_regular_file(error))total+=it->file_size(error);}
    return total;
}
bool has_code_mod_support(){std::lock_guard guard(mutex);return code_mod_support;}
void set_code_mod_support(bool built){std::lock_guard guard(mutex);code_mod_support=built;}
bool needs_code_mod_support(const std::string& id){
    std::lock_guard guard(mutex);std::set<std::string> seen;
    std::function<bool(const std::string&)> visit=[&](const std::string& current){
        auto it=records.find(current);if(it==records.end()||!seen.insert(current).second)return false;
        if(it->second.manifest.kind=="guest")return true;
        for(const auto& dep:it->second.manifest.dependencies)if(visit(dep.id))return true;
        return false;
    };return !code_mod_support&&visit(id);
}
bool enable_after_code_rebuild(const std::string& id,std::string& error){return operation(error,[&]{
    require(records.contains(id),"Mod not found");std::set<std::string> seen;
    std::function<void(const std::string&)> check=[&](const std::string& current){
        require(records.contains(current),missing(current));if(!seen.insert(current).second)return;
        const auto& r=records.at(current);require_source(r.manifest);require(confirmed(r),r.manifest.name+" contains native code that has not been confirmed");
        for(const auto& dep:r.manifest.dependencies)if(!dep.id.starts_with("builtin:"))check(dep.id);
    };check(id);require_experimental_ack(id);
    auto previous=database;profile()["code_mod_pending"][id]=records.at(id).manifest.trust_fingerprint;
    try{save();}catch(...){database=previous;throw;}
});}
bool enable(const std::string& id,bool on,std::string& error,bool switch_conflicts){bool deferred=false;std::vector<std::string> builtin_dependencies,experimental_ids;bool ok=operation(error,[&]{require(records.contains(id),"Mod not found");require(!is_player_model(records.at(id)),"A player model is chosen for a save file on its page, not switched on");require(!records.at(id).loading,"Wait for this mod's current operation to finish");deferred=!frozen_save_profile.empty();auto enabled=enabled_set();if(on){
    std::set<std::string> visiting;
    std::function<void(const std::string&)> add=[&](const std::string& current){require(!visiting.contains(current),"Dependency cycle at "+current);require(records.contains(current),missing(current));require(!records.at(current).loading,"Wait for mod preparation to finish: "+current);require(records.at(current).manifest.kind!="guest"||code_mod_support,"This mod needs code-mod support. Enable code mods in Settings > Mods, rebuild and restart first");const auto& graphics=records.at(current).manifest.graphics;if(graphics&&!graphics->shaders.empty())require(cemu::vulkan(),"GLSL shader packs require Vulkan; choose it in Graphics and restart");if(enabled.contains(current))return;visiting.insert(current);for(const auto& d:records.at(current).manifest.dependencies){if(d.id.starts_with("builtin:"))builtin_dependencies.push_back(d.id.substr(8));else add(d.id);}visiting.erase(current);require(confirmed(records.at(current)),records.at(current).manifest.name+" contains native code that has not been confirmed");enabled.insert(current);};add(id);
    require_experimental_ack(id);experimental_ids=newly_experimental(id);
    if(switch_conflicts)for(auto it=enabled.begin();it!=enabled.end();){if(*it!=id&&!graphics_conflict(id,*it).empty())it=enabled.erase(it);else ++it;}
    }else{require(!(id==story_notebook::kNotebookPackage&&story_system()),"The Story Notebook is part of the story system: turn off the story system to turn it off");enabled.erase(id);
        if(deferred) {
            bool changed=true;
            while(changed){changed=false;for(auto it=enabled.begin();it!=enabled.end();) {
                const auto& dependencies=records.at(*it).manifest.dependencies;
                if(std::any_of(dependencies.begin(),dependencies.end(),[&](const auto& dep){return !dep.id.starts_with("builtin:")&&!enabled.contains(dep.id);})) {it=enabled.erase(it);changed=true;}
                else ++it;
            }}
        }
    }
    if(deferred&&on)for(const auto& current:enabled)for(const auto& [setting,value]:records.at(current).manifest.settings){auto locked=save_profile_builtins.find(setting);require(locked==save_profile_builtins.end()||locked->second==value,kSessionChange);}
    if(!(deferred&&!on))order(enabled,on);auto planned=profile().get("builtins");if(!deferred)for(const auto& entry:manager::entries())planned[entry.id]=entry.enabled();for(const auto& dependency:builtin_dependencies)planned[dependency]=true;
    if(!(deferred&&!on))validate_conflicts(enabled,&planned);
    auto previous=database;profile()["builtins"]=planned;
    double serial=profile().get("enable_serial").number;
    for(const auto& [key,r]:records){if(enabled.contains(key)&&!wanted(key))profile()["enabled_since"][key]=++serial;profile()["enabled"][key]=enabled.contains(key);}profile()["enable_serial"]=serial;
    for(const auto& key:experimental_ids)database["experimental_ack"].object.erase(key); // the confirmation is used up
    try{save();}catch(...){database=previous;throw;}for(const auto& key:enabled)records.at(key).error.clear();if(!deferred)dirty=true;});
    if(ok&&!deferred)for(const auto& key:builtin_dependencies)manager::set_enabled(key,true);
    if(ok&&deferred)post_toast("Mod changes will apply after restarting the game. The current save profile stays active until then.");
    return ok;}
// The guest packages of this start again (required.h installed or enabled one after initialize()),
// while the guest mods haven't started yet
void refresh_guest_startup() {
    std::lock_guard guard(mutex);
    if(!ready||guests_started)return;
    try {
        auto plan=startup_order(activation_enabled_set());
        const auto& sequence=plan.order;
        validate_conflicts(started(plan));
        check_frozen_save_profile(sequence);
        guest_startup_ids.clear();
        for(const auto& id:sequence)if(records.at(id).manifest.kind=="guest") {
            guest_startup_ids.push_back(id);
            records.at(id).startup_config=config(records.at(id).manifest);
        }
    } catch(const save_profile::Error& e) {
        save_profile_problem=e.what();last_problem=e.what();
    } catch(const std::exception& e) {last_problem=e.what();}
}
std::vector<std::pair<std::string,std::string>> unacknowledged_experimental(const std::string& id){
    std::lock_guard guard(mutex);std::vector<std::pair<std::string,std::string>> result;if(!ready)return result;
    for(const auto& current:newly_experimental(id))if(!experimental_acknowledged(current))result.emplace_back(current,records.at(current).manifest.name);
    return result;
}
bool acknowledge_experimental(const std::string& id,std::string& error){return operation(error,[&]{
    require(records.contains(id),"Mod not found");
    auto ids=newly_experimental(id);require(!ids.empty(),"This mod is not experimental or is already enabled");
    // One backup for the whole set, made now: before any of them can become active.
    saves::Result backup;
    {
        std::lock_guard saves_guard(saves::mutex());
        backup=saves::store().create("before-mod",id,records.at(id).manifest.name);
    }
    require(backup.ok,backup.error+". "+records.at(id).manifest.name+" was not turned on.");
    auto previous=database;
    for(const auto& current:ids){auto& ack=database["experimental_ack"][current];ack["time"]=double(std::time(nullptr));ack["backup"]=backup.name;}
    try{save();}catch(...){database=previous;throw;}
    fprintf(stderr,"[mod-manager] experimental %s confirmed; %s\n",id.c_str(),backup.created?("saves backed up to "+backup.name).c_str():"no save data to back up yet");
});}
void mark_experimental(const std::string& id,bool on){std::string ignored;operation(ignored,[&]{
    require(records.contains(id),"Mod not found");
    auto previous=database;
    if(on)database["catalogue_experimental"][id]=true;else database["catalogue_experimental"].object.erase(id);
    try{save();}catch(...){database=previous;throw;}
});}
void mark_from_catalogue(const std::string& id){std::string ignored;operation(ignored,[&]{
    require(records.contains(id),"Mod not found");
    if(from_catalogue(id))return; // already known: nothing to save
    auto previous=database;database["catalogue_installed"][id]=true;database["trust_rebuilds"].object.erase(id);
    try{save();}catch(...){database=previous;throw;}
});}
bool trust_rebuilds(const std::string& id,bool on,std::string& error){return operation(error,[&]{
    auto it=records.find(id);require(it!=records.end(),"Mod not found");const auto& m=it->second.manifest;
    require(!on||(rebuild_trust_possible(m)&&database.get("native_trust").get(id).string()==trust_fingerprint(m)),"Only a guest mod installed locally, without setup tools, whose current files you confirmed can trust its rebuilds");
    auto previous=database;
    if(on){Value t;t.type=Value::Object;t.object["capabilities"]=capability_key(m);database["trust_rebuilds"][id]=t;}
    else database["trust_rebuilds"].object.erase(id);
    try{save();}catch(...){database=previous;throw;}
    fprintf(stderr,"[mod-manager] trust rebuilds %s for %s\n",on?"on":"off",id.c_str());
});}
std::vector<std::pair<std::string,std::string>> unconfirmed_native(const std::string& id){
    std::lock_guard guard(mutex);std::vector<std::pair<std::string,std::string>> result;if(!ready)return result;
    auto enabled=enabled_set();std::set<std::string> seen;
    // Same walk as enable(); missing dependencies and cycles are left for enable() to report.
    std::function<void(const std::string&)> visit=[&](const std::string& current){auto it=records.find(current);if(it==records.end()||enabled.contains(current)||!seen.insert(current).second)return;for(const auto& d:it->second.manifest.dependencies)if(!d.id.starts_with("builtin:"))visit(d.id);if(!confirmed(it->second)){auto name=it->second.manifest.name;if(!it->second.manifest.setup_tools.empty()){name+=" (setup tools:";for(const auto& tool:it->second.manifest.setup_tools)name+=" "+tool;name+=")";}result.emplace_back(current,std::move(name));}};
    visit(id);return result;
}
bool confirm_native(const std::string& id,std::string& error){return operation(error,[&]{auto it=records.find(id);require(it!=records.end(),"Mod not found");const auto& m=it->second.manifest;require((m.kind=="native"||m.kind=="guest"||!m.setup_tools.empty())&&m.problem.empty()&&!trust_fingerprint(m).empty(),"This package has no loadable native code");auto previous=database;database["native_trust"][id]=trust_fingerprint(m);if(database.get("trust_rebuilds").get(id).type==Value::Object)database["trust_rebuilds"][id]["capabilities"]=capability_key(m);try{save();}catch(...){database=previous;throw;}});}
OptionObserver g_option_observer;
void set_option_observer(OptionObserver observer){g_option_observer=std::move(observer);}
bool configure(const std::string& id,const std::string& option_id,const Value& value,std::string& error){bool live=false;const bool ok=configure_option(id,option_id,value,error,live);if(ok&&g_option_observer)g_option_observer(id,option_id,value,live);return ok;}
bool configure_option(const std::string& id,const std::string& option_id,const Value& value,std::string& error,bool& live){return operation(error,[&]{require_session_mutable(id);require(records.contains(id),"Mod not found");require(!records.at(id).loading,"Wait for mod preparation to finish before changing options");auto& opts=records.at(id).manifest.options;auto it=std::find_if(opts.begin(),opts.end(),[&](const Option& o){return o.id==option_id;});require(it!=opts.end()&&valid_option(*it,value),"Invalid configuration value");live=it->live;auto previous=database;profile()["config"][id][option_id]=value;try{if(records.at(id).manifest.graphics)cemu::validate({{id,*records.at(id).manifest.graphics,config(records.at(id).manifest)}});bool was_enabled=wanted(id);auto messages=was_enabled?repair_graphics():std::vector<std::string>{};if(was_enabled){order(enabled_set());validate_conflicts(enabled_set());}save();notices.insert(notices.end(),messages.begin(),messages.end());}catch(...){database=previous;throw;}dirty=true;});}
std::vector<std::string> startup_problems(){std::lock_guard guard(mutex);std::vector<std::string> out;for(const auto& [id,why]:skip_reasons)out.push_back(why);return out;}
namespace {std::mutex g_toast_mutex;std::vector<Toast> g_toasts;}
void post_toast(const std::string& text,bool centre,bool album){std::lock_guard guard(g_toast_mutex);if(g_toasts.size()<8)g_toasts.push_back({text,centre,album});}
bool toasts_waiting(){std::lock_guard guard(g_toast_mutex);return !g_toasts.empty();}
std::vector<Toast> take_toasts(){std::lock_guard guard(g_toast_mutex);auto result=std::move(g_toasts);g_toasts.clear();return result;}
std::vector<std::string> take_notices(){std::lock_guard guard(mutex);auto result=std::move(notices);notices.clear();return result;}
void disable_all(){
    std::string error;bool deferred=false;
    const bool ok=operation(error,[&]{
        deferred=!frozen_save_profile.empty();
        auto previous=database;
        for(const auto& [id,r]:records)profile()["enabled"][id]=false;
        profile()["setup_pending"].object.clear();
        if(deferred)for(const auto& entry:manager::entries())profile()["builtins"][entry.id]=false;
        try{save();}catch(...){database=previous;throw;}
        if(!deferred)dirty=true;
    });
    if(ok&&!deferred)manager::disable_all();
    else if(ok)post_toast("Mods will be disabled after restarting the game. The current save profile stays active until then.");
    else post_toast(error);
}
std::vector<std::string> profiles(){std::lock_guard guard(mutex);std::vector<std::string> result;if(ready)for(const auto& [name,p]:database.get("profiles").object)result.push_back(name);return result;}
std::string current_profile(){std::lock_guard guard(mutex);return ready?database.get("active").string():"Default";}
bool create_profile(const std::string& name,std::string& error){return operation(error,[&]{require(!name.empty()&&name.size()<=64&&name.find('\0')==std::string::npos,"Invalid profile name");require(database.get("profiles").object.size()<64,"Profile limit reached");require(!database.get("profiles").object.contains(name),"Profile already exists");auto previous=database;Value copy=profile();copy["setup_pending"].object.clear();save_letterbox_options(copy["builtin_options"]);save_fast_forward_options(copy["builtin_options"]);save_move_speed_options(copy["builtin_options"]);save_traversal_options(copy["builtin_options"]);save_lock_on_options(copy["builtin_options"]);copy["builtin_options"]["quick-use.speed"]=double(quick_use_speed());for(const auto& e:manager::entries())copy["builtins"][e.id]=e.enabled();copy["builtin_options"]["direct-camera.speed"]=double(camera_speed());copy["builtin_options"]["mouse-camera.sensitivity"]=double(mouse_sensitivity());copy["builtin_options"]["mouse-camera.first-person"]=double(mouse_first_person_scale());database["profiles"][name]=std::move(copy);try{save();}catch(...){database=previous;throw;}});}
bool select_profile(const std::string& name,std::string& error){Value chosen;bool ok=operation(error,[&]{for(const auto& [id,r]:records)require(!r.loading,"Wait for mod preparation to finish before changing profiles");require(database.get("profiles").object.contains(name),"Profile not found");check_session_profile(database.get("profiles").get(name));auto previous=database;database["active"]=name;try{auto messages=repair_graphics();order(enabled_set());validate_conflicts(enabled_set(),&profile().get("builtins"));save();notices.insert(notices.end(),messages.begin(),messages.end());}catch(...){database=previous;throw;}chosen=profile();profile_changed=true;dirty=true;});if(ok){for(const auto& e:manager::entries()){const auto& v=chosen.get("builtins").get(e.id);manager::set_enabled(e.id,v.type==Value::Bool?v.boolean:e.default_enabled);}load_letterbox_options(chosen.get("builtin_options"));load_fast_forward_options(chosen.get("builtin_options"));load_move_speed_options(chosen.get("builtin_options"));load_traversal_options(chosen.get("builtin_options"));load_lock_on_options(chosen.get("builtin_options"));load_quick_use_speed(chosen.get("builtin_options"));auto speed=chosen.get("builtin_options").get("direct-camera.speed"),sens=chosen.get("builtin_options").get("mouse-camera.sensitivity"),fp=chosen.get("builtin_options").get("mouse-camera.first-person");if(speed.type==Value::Number&&speed.number>=.5&&speed.number<=2)set_camera_speed(speed.number);if(sens.type==Value::Number&&camera_mouse::valid_sensitivity(sens.number))set_mouse_sensitivity(sens.number);if(fp.type==Value::Number&&camera_mouse::valid_first_person(fp.number))set_mouse_first_person_scale(fp.number);}if(ok)push_player_models();return ok;}
bool delete_profile(const std::string& name,std::string& error){return operation(error,[&]{require(name!=database.get("active").string(),"Switch profiles before deleting the active one");require(database.get("profiles").object.contains(name),"Profile not found");auto previous=database;database["profiles"].object.erase(name);try{save();}catch(...){database=previous;throw;}});}
bool builtin_change_allowed(const std::string& id,bool on,std::string& error) {
    bool allowed=true;
    {
        std::lock_guard guard(mutex);
        auto locked=save_profile_builtins.find(id);
        if(locked!=save_profile_builtins.end()&&locked->second!=on){error=kSessionChange;allowed=false;}
        else error.clear();
    }
    if(!allowed)post_toast(error);
    return allowed;
}
void remember_builtin(const std::string& id,bool on){std::string error;operation(error,[&]{profile()["builtins"][id]=on;save();dirty=true;});}
void remember_option(const std::string& id,double value){std::string error;operation(error,[&]{profile()["builtin_options"][id]=value;save();});}
void remember_option(const std::string& id,const std::string& value){std::string error;operation(error,[&]{profile()["builtin_options"][id]=value;save();});}
bool refresh(std::string& error){return operation(error,[&]{for(const auto& [id,r]:records)require(!r.active&&!r.loading&&!wanted(id),(r.manifest.kind=="content"||r.manifest.kind=="cemu"||r.manifest.kind=="guest")?"Disable content mods and restart before rescanning":"Disable installed mods before rescanning");scan();auto previous=database;if(forget_missing_trust())try{save();}catch(...){database=previous;throw;}dirty=true;});}
void set_guest_builder(GuestInspect inspect,GuestBuild build,GuestCacheCheck check) {
    Value requests;requests.type=Value::Array;
    {
        std::lock_guard guard(mutex);guest_inspect=std::move(inspect);guest_build=std::move(build);
        validated_guest_cache.clear();
        for(const auto& [id,r]:records) {
            const auto& receipt=database.get("guest_prepared").get(id);
            const auto& base=receipt.get("base");
            if(r.manifest.kind!="guest"||receipt.get("elf").string()!=r.manifest.fingerprint||
               receipt.get("build").string()!=g_guest_build_name||base.type!=Value::Number||
               base.number<0x7F000000||base.number>=0x80000000||std::floor(base.number)!=base.number)continue;
            Value request;request["id"]=id;request["package"]=r.path.string();request["base"]=base;
            request["module"]=receipt.get("module");requests.array.push_back(std::move(request));
        }
    }
    // Probe the selected compiler once for the entire batch, outside the manager
    // mutex. The Mods tab only reads this in-memory result, never starts tools.
    if(check&&!requests.array.empty())try {
        auto valid=check(requests);std::lock_guard guard(mutex);
        for(const auto& id:valid)if(std::any_of(requests.array.begin(),requests.array.end(),
            [&](const Value& request){return request.get("id").string()==id;}))validated_guest_cache.insert(id);
    }catch(const std::exception&) {/* unavailable/stale tools leave the setup step unsatisfied */}
}
bool prepare_guest(const std::string& id,std::string& error) {
    GuestInspect inspect;GuestBuild build;GuestPackage pkg;bool marked=false;
    try {
        {
            std::lock_guard guard(mutex);require(ready&&records.contains(id),"Mod is unavailable");auto& r=records.at(id);
            require_source(r.manifest);
            require(r.manifest.kind=="guest","This package is not a guest mod");
            require(code_mod_support,"Enable code mods, rebuild and restart before preparing this mod");
            require(!r.active&&!r.loading,"This guest mod is already active or busy");
            require(confirmed(r),"Confirm this guest mod's native code before building it");
            require(package_fingerprint(r.path)==trust_fingerprint(r.manifest),"Package changed; refresh it and confirm its code again");
            require(bool(guest_inspect)&&bool(guest_build),"Guest build tools are unavailable");
            pkg={id,r.manifest.version,r.path.string(),(root/"Data"/id).string(),r.manifest.fingerprint,config(r.manifest),r.manifest.heap_size};
            inspect=guest_inspect;build=guest_build;r.loading=true;r.status="Inspecting guest module";marked=true;
        }
        uint32_t bytes=inspect(pkg),base;
        {
            std::lock_guard guard(mutex);base=assign_guest_region(id,bytes);records.at(id).status="Building guest module";
        }
        auto result=build(pkg,base);
        require(result.allocation_size&&!(result.allocation_size&0xFFFF)&&result.allocation_size<=bytes&&fs::is_regular_file(result.module),"Guest builder returned an invalid module or allocation");
        {
            std::lock_guard guard(mutex);auto& r=records.at(id);auto previous=database;
            auto& receipt=database["guest_prepared"][id];receipt["elf"]=pkg.fingerprint;receipt["build"]=g_guest_build_name;
            receipt["base"]=double(base);receipt["size"]=database.get("guest_regions").get(id).get("size");receipt["module"]=fs::absolute(result.module).string();
            try{save();}catch(...){database=previous;throw;}
            validated_guest_cache.insert(id);
            r.loading=false;r.error.clear();r.status="Guest module ready; restart to activate";marked=false;
        }
        error.clear();return true;
    }catch(const std::exception& e) {
        error=e.what();if(marked){std::lock_guard guard(mutex);auto it=records.find(id);if(it!=records.end()){it->second.loading=false;it->second.error=error;it->second.status="Guest preparation failed";}}
        return false;
    }
}
namespace { void activate_live_mods(); }
void start_guests(const GuestInspect& inspect,const GuestLoad& load) {
    // Paths and guest memory have been configured before this entry. Native
    // dependencies are eligible metadata even while unloaded; now activate them
    // and require success before any save-profile owner may execute guest code.
    if(!frozen_save_profile.empty())activate_live_mods();
    std::lock_guard guard(mutex);
    if(!ready||guests_started)return;
    if(!save_profile_problem.empty())throw save_profile::Error(save_profile_problem);
    check_frozen_save_profile(startup_order(activation_enabled_set()).order);
    guests_started=true;
    auto files=startup_content;
    for(const auto& id:guest_startup_ids) {
        auto it=records.find(id);if(it==records.end())continue;
        auto& r=it->second;
        try {
            // the GameCube game can go between the plan and this point (a file moved while it started)
            if(auto problem=source_problem(r.manifest);!problem.empty())exception_report::raise(problem);
            require(code_mod_support,"Guest mods are disabled: enable code mods, rebuild and restart first");
            require(confirmed(r),kUnconfirmed);
            if(rebuild_trusted(r.manifest)&&database.get("native_trust").get(id).string()!=trust_fingerprint(r.manifest)) {
                fprintf(stderr,"[mod-manager] %s was rebuilt: not asked again (Trust rebuilds is on)\n",id.c_str());
                auto previous=database;database["native_trust"][id]=trust_fingerprint(r.manifest);
                try{save();}catch(const std::exception& e){database=previous;fprintf(stderr,"[mod-manager] %s\n",e.what());}
            }
            if(r.manifest.trust_fingerprint!=r.manifest.fingerprint)require(package_fingerprint(r.path)==r.manifest.trust_fingerprint,"Package changed; reinstall and confirm it again");
            for(const auto& dep:r.manifest.dependencies)if(!dep.id.starts_with("builtin:")) {
                const auto& dependency=records.at(dep.id);
                require(dependency.active||dependency.manifest.kind=="settings",
                        r.manifest.name+" needs "+dependency.manifest.name+", which could not start"+
                        (dependency.error.empty()?std::string("."):": "+dependency.error));
            }
            verify_save_profile_inventory();
            if(save_profile_frozen&&r.manifest.save_profile.present&&
               (frozen_save_profile.owner!=id||
                r.manifest.save_profile.provider!=frozen_save_profile.provider||
                r.manifest.save_profile.identity!=frozen_save_profile.identity))
                throw save_profile::Error("This mod has no matching save profile selected at startup");
            GuestPackage pkg{id,r.manifest.version,r.path.string(),(root/"Data"/id).string(),r.manifest.fingerprint,r.startup_config,r.manifest.heap_size};pkg.name=r.manifest.name;for(const auto& o:r.manifest.options)if(o.permission=="microphone")pkg.mic_options.push_back({o.id,o.name});
            uint32_t bytes=inspect(pkg);
            uint32_t base=assign_guest_region(id,bytes);
            load(pkg,base);
            files.insert(r.manifest.files.begin(),r.manifest.files.end());
            r.active=true;r.error.clear();r.status=r.manifest.files.empty()?"Guest module loaded":"Guest module and content loaded";
        } catch(const std::exception& e) {
            r.active=false;r.error=e.what();
            fprintf(stderr,"[mod-manager] %s not loaded: %s\n",id.c_str(),e.what());
            if(save_profile_frozen&&id==frozen_save_profile.owner)
                throw save_profile::Error("The save-profile owner could not load: "+id+": "+e.what());
        }
    }
    content::activate(std::move(files));
}
void set_memory_access(ReadMemory read,WriteMemory write){read_memory=read;write_memory=write;}
namespace {
void activate_live_mods(){
    if(!activation_ready)return;
    if(dirty.exchange(false)){
        std::map<std::string,std::pair<Record,Value>> desired;std::vector<std::string> sequence;std::set<std::string> unconfirmed;Value baseline,baseline_options;bool switching=false;
        {std::lock_guard guard(mutex);switching=profile_changed.exchange(false);baseline=profile().get("builtins");baseline_options=profile().get("builtin_options");try{auto plan=startup_order(activation_enabled_set());sequence=plan.order;validate_conflicts(started(plan));std::erase_if(sequence,[](const auto& id){return records.at(id).manifest.kind=="content"||records.at(id).manifest.kind=="cemu"||records.at(id).manifest.kind=="guest";});for(const auto& id:sequence){desired[id]={records.at(id),config(records.at(id).manifest)};records.at(id).loading=true;if(!confirmed(records.at(id)))unconfirmed.insert(id);}}catch(const std::exception& e){last_problem=e.what();for(auto& [id,r]:records)if(wanted(id))r.error=e.what();sequence.clear();desired.clear();}}
        for(auto it=live_order.rbegin();it!=live_order.rend();++it)if(!desired.contains(*it)||(switching&&live.at(*it).kind=="settings")){auto found=live.find(*it);if(found!=live.end()){unload(found->second);live.erase(found);}std::lock_guard guard(mutex);if(records.contains(*it)){records.at(*it).active=false;records.at(*it).status.clear();}}
        if(switching){
            for(const auto& entry:manager::entries()){const auto& value=baseline.get(entry.id);entry.apply(value.type==Value::Bool?value.boolean:entry.default_enabled);}
            load_letterbox_options(baseline_options);
        }
        live_order.clear();
        for(const auto& id:sequence){const auto& [record,cfg]=desired.at(id);bool deps_ok=true;for(const auto& dep:record.manifest.dependencies)if(!dep.id.starts_with("builtin:")&&!live.contains(dep.id)){std::lock_guard guard(mutex);if(!records.at(dep.id).active)deps_ok=false;}
            if(!deps_ok){std::lock_guard guard(mutex);records.at(id).loading=false;records.at(id).error="A dependency is unavailable (content dependencies may require restart)";continue;}
            auto it=live.find(id);
            // Profile switches, older profiles and updated libraries can name native code the player never
            // confirmed: it stays unloaded and disabled with a note, like a failed load; the checkbox asks.
            if(it==live.end()&&unconfirmed.contains(id)){fprintf(stderr,"[mod-manager] %s not loaded: native code not confirmed\n",id.c_str());std::lock_guard guard(mutex);records.at(id).loading=false;records.at(id).error=kUnconfirmed;profile()["enabled"][id]=false;try{save();}catch(...){}continue;}
            if(it==live.end()){Live item;try{load(item,record,cfg);live.emplace(id,std::move(item));fprintf(stderr,"[mod-manager] loaded %s (%s)\n",id.c_str(),record.manifest.kind.c_str());}catch(const std::exception& e){unload(item);std::lock_guard guard(mutex);records.at(id).loading=false;records.at(id).error=e.what();profile()["enabled"][id]=false;try{save();}catch(...){}continue;}}
            else if(!(it->second.context->config==cfg)){it->second.context->config=cfg;if(it->second.api.on_config_changed)it->second.api.on_config_changed(it->second.api.instance);}
            live_order.push_back(id);std::lock_guard guard(mutex);records.at(id).active=true;records.at(id).loading=false;
        }
        running=!live.empty();
    }
}
} // namespace
void frame(uint64_t step){
    if(!activation_ready)return;
    if(!dirty.load(std::memory_order_relaxed)&&!running.load(std::memory_order_relaxed))return;
    static uint64_t previous=~uint64_t(0);if(step==previous)return;previous=step;
    activate_live_mods();
    for(const auto& id:live_order){auto& item=live.at(id);if(item.api.on_frame)item.api.on_frame(item.api.instance,step);if(item.context){std::lock_guard guard(mutex);if(records.contains(id))records.at(id).status=item.context->status;}}
}
}
