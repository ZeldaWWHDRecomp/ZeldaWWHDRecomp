#include "../exception_report.h"
#include "code_mods.h"
#include "code_mods_io.h"
#include "guest_build.h"
#include "packages.h"
#include "randomizer_fallback.h"
#include "../overlay/hostui.h"
#include "../platform/host.h"
#include "../platform/start_folder.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>
#include <cstdio>
#include <cstdlib>
#ifdef __ANDROID__
#include "guest_mods.h"
#include "../platform/android_code_mods.h"
#include <chrono>
#endif

namespace mods::code {
namespace {
namespace fs=std::filesystem;
std::mutex mutex;
Status state;
std::string pending_mod;
std::vector<std::string> launch_args;
fs::path install_dir;
fs::path status_path,cancel_path;
std::atomic<bool> stopping{false};  // the process exits: a follower of the phone's setup stops polling
struct Worker {
    std::thread thread;
    ~Worker(){if(thread.joinable()){stopping=true;if(!cancel_path.empty())std::ofstream(cancel_path)<<"cancel";thread.join();}}
} worker;
json::Value read(const fs::path& path) { return read_build_json(path); }
}
namespace {
bool g_fixed_build=false;  // startup(..., true): the decomp version
void environment(const char* name,const std::string& value){
#ifdef _WIN32
    _putenv_s(name,value.c_str());
#else
    setenv(name,value.c_str(),1);
#endif
}
bool replace(const std::string& executable,std::string& error){
    if(launch_args.empty()){error="Restart command is unavailable";return false;}
    auto args=launch_args;args[0]=executable;
#ifdef _WIN32
    std::wstring command;
    for(const auto& a:args){if(!command.empty())command+=L' ';command+=host::process_quote(host::process_wide(a));}
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(!CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)){error="Cannot restart the game";return false;}
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);std::_Exit(0);
#else
    std::vector<char*> argv;for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);
    execv(executable.c_str(),argv.data());error="Cannot restart the game (error "+std::to_string(errno)+")";return false;
#endif
}
#ifdef __APPLE__
bool same_contents(const fs::path& a,const fs::path& b){
    std::error_code ec;
    const auto size=fs::file_size(a,ec);
    if(ec||size!=fs::file_size(b,ec)||ec)return false;
    std::ifstream fa(a,std::ios::binary),fb(b,std::ios::binary);
    std::vector<char> x(1<<20),y(1<<20);
    for(auto left=size;left;){
        const auto n=std::streamsize(std::min<std::uintmax_t>(left,x.size()));
        if(!fa.read(x.data(),n)||!fb.read(y.data(),n)||std::memcmp(x.data(),y.data(),size_t(n)))return false;
        left-=std::uintmax_t(n);
    }
    return true;
}
#endif
fs::path selected(){
    if(!fs::is_regular_file(install_dir/"code-mods-active.json"))return {};
    auto active=read(install_dir/"code-mods-active.json");
    if(active.get("state").string()!="ready")return {};
    if(const char* override=std::getenv("WWHD_CODE_MODS"))
        if((std::string(override)=="1")!=active.get("hooks").boolean)return {};
    auto exe=fs::path(active.get("exe").string());
    // code-builds/<first 16 hex digits of the fingerprint> (setup's code_mods.cache_name); releases up to
    // v0.2.12 used all 64 digits
    const auto fingerprint=active.get("fingerprint").string();
    auto cache=install_dir/"code-builds"/fingerprint.substr(0,16);
    if(!fs::is_directory(cache))cache=install_dir/"code-builds"/fingerprint;
    if(!fs::is_regular_file(exe)||fs::weakly_canonical(exe.parent_path())!=fs::weakly_canonical(cache/"bin"))return {};
    auto record=read(cache/"ready.json");
    if(record.get("fingerprint")!=active.get("fingerprint")||record.get("hooks")!=active.get("hooks"))return {};
    auto user=active.get("user_dir").string();if(!user.empty())environment("WWHD_USER_DIR",user);
    return exe;
}
}
void startup(int argc,char** argv,bool fixed_build,bool has_mod_hooks){
    launch_args.assign(argv,argv+argc);
    g_fixed_build=fixed_build;
    if(const char* dir=std::getenv("WWHD_INSTALL_DIR"))install_dir=dir;
    else install_dir=start_folder::install_folder(host::exe_dir());
#ifdef __APPLE__
    // setup's macOS app (only the executable is in it): a build started from it keeps its settings (gfx/menu.mm)
    const fs::path exe_folder=host::exe_dir();
    const fs::path bundle=exe_folder.parent_path().parent_path();
    const bool in_app=exe_folder.filename()=="MacOS"&&bundle.extension()==".app";
    if(in_app)environment("WWHD_APP_BUNDLE",bundle.string());
#endif
    // the decomp version outside a portable release lives in DATA/decomp/bin (tools/installer/decomp_setup.py
    // exe_path): its install folder is DATA, the folder with setup's install.json, not DATA/decomp
    if(fixed_build&&!std::getenv("WWHD_INSTALL_DIR")&&install_dir.filename()=="decomp"&&
       !fs::is_regular_file(install_dir/"install.json")&&fs::is_regular_file(install_dir.parent_path()/"install.json"))
        install_dir=install_dir.parent_path();
    environment("WWHD_INSTALL_DIR",install_dir.string());
    auto config=install_dir/"guest-sdk.json";
    if(!std::getenv("WWHD_GUEST_BUILD_CONFIG")&&fs::is_regular_file(config))environment("WWHD_GUEST_BUILD_CONFIG",config.string());
    // the decomp version (setup's option, docs/decomp-build.md) is a build of its own, without code-mod
    // support: it is never replaced by the cached code-mod build of the normal game
    if(fixed_build){
        // a code-mod switch rebuilds the normal game only (setup's code_mods.rebuild): when the chosen support is on but
        // this decomp version was built without it, say how to get it (a setup repair builds the decomp version again
        // with the install's choice)
        try {
            if(fs::is_regular_file(install_dir/"code-mods-active.json")){
                auto active=read(install_dir/"code-mods-active.json");
                if(active.get("state").string()=="ready"&&active.get("hooks").boolean&&!has_mod_hooks){
                    std::lock_guard guard(mutex);
                    state.error="The decomp version was built without code-mod support: run setup's Repair to build it again with code mods";
                    fprintf(stderr,"[code mods] %s\n",state.error.c_str());
                }
            }
        }catch(const std::exception&){}
        return;
    }
    try {
        auto exe=selected();if(exe.empty())return;
        // a randomized game whose files were deleted by hand is selected: the normal game plays instead (its build, or
        // this installed executable itself), and that game says so once (randomizer_fallback.h)
        if(const auto missing=randomizer_fallback::missing_selected(install_dir)){
            std::string why;
            if(randomizer_fallback::switch_to_normal(install_dir,missing->normal_build,why)){
                fprintf(stderr,"[randomizer] the files of randomized game %s are gone: the normal game plays (%s)\n",
                        missing->seed.c_str(),missing->normal_build.empty()?"the installed executable":"its build");
                environment(randomizer_fallback::kNoticeEnv,missing->seed);
                exe=selected();if(exe.empty())return;
            }else fprintf(stderr,"[randomizer] the files of randomized game %s are gone; %s\n",missing->seed.c_str(),why.c_str());
        }
        auto current=fs::path(host::exe_dir())/fs::path(argv[0]).filename();
        if(fs::exists(current)&&fs::equivalent(current,exe))return;
#ifdef __APPLE__
        // setup keeps a copy of the app's own build in code-builds: that one plays from the app itself (its name, icon
        // and microphone description)
        if(in_app&&same_contents(current,exe))return;
#endif
        // a hidden job of setup or a tool (WWHD_KEEP_BUILD=1: setup's shader warm and models step, the editor's
        // background game) plays the executable it started: the selected build would run outside its launcher, which
        // can neither follow nor end it (#1101)
        if(const char* keep=std::getenv("WWHD_KEEP_BUILD");keep&&!std::strcmp(keep,"1")){
            fprintf(stderr,"[code mods] WWHD_KEEP_BUILD=1: this executable plays, not the selected build %s\n",exe.string().c_str());
            return;
        }
        // (setup's models step recognises this line: model_sweep.SWITCH_LINE)
        fprintf(stderr,"[code mods] starting the selected build %s\n",exe.string().c_str());fflush(stderr);
        std::string error;if(!replace(exe.string(),error))fprintf(stderr,"[code mods] %s; retaining previous build\n",error.c_str());
    }catch(const std::exception& e){fprintf(stderr,"[code mods] %s; retaining previous build\n",e.what());}
}
const std::vector<std::string>& launch_arguments(){return launch_args;}
bool relaunch(std::string& error){
#ifdef __ANDROID__
    error="Close and reopen the app";return false;
#else
    if(launch_args.empty()){error="Restart command is unavailable";return false;}
    const auto exe=fs::path(host::exe_dir())/fs::path(launch_args[0]).filename();
    if(!fs::is_regular_file(exe)){error="The game's executable was not found";return false;}
    return replace(exe.string(),error);
#endif
}
bool restart(std::string& error){
    auto failed=[&]{std::lock_guard guard(mutex);state.error=error;return false;};
#ifdef __ANDROID__
    // the app loads the new build when it starts again (WwhdActivity); it cannot relaunch itself
    error="Close and reopen the app to use the rebuilt game code";return failed();
#endif
#ifdef WWHD_DECOMP
    // the decomp version: setup's code-mod rebuild builds it again too (its result's "decomp": "ready"); it then
    // restarts itself, otherwise the rebuild's reason ("decomp_error") stays on screen
    if(g_fixed_build){
        auto report=read(status_path);
        if(report.get("decomp").string()!="ready"){
            error=report.get("decomp_error").string("Setup did not rebuild the decomp version; run setup's Repair, or start the normal game");
            return failed();
        }
        {std::lock_guard guard(mutex);if(state.ready&&std::getenv("WWHD_CODE_MODS"))environment("WWHD_CODE_MODS",state.target?"1":"0");}
        if(!relaunch(error))return failed();
        return true;
    }
#else
    if(g_fixed_build){error="The decomp version has no code-mod support; start the normal game for code mods";return failed();}
#endif
    // The relaunched game uses the support the player just built: an explicit WWHD_CODE_MODS from the
    // launch (automated runs) would otherwise select the other build and stop a setup that resumes there.
    {std::lock_guard guard(mutex);if(state.ready&&std::getenv("WWHD_CODE_MODS"))environment("WWHD_CODE_MODS",state.target?"1":"0");}
    try {auto exe=selected();if(exe.empty()){error="No completed code-mod build is available";return failed();}if(!replace(exe.string(),error))return failed();return true;}
    catch(const std::exception& e){error=e.what();return failed();}
}

bool play_normal_game(std::string& error){
#ifdef __ANDROID__
    error="Choose Play the game as it is in the setup screen (Randomized game...)";return false;
#else
    if(g_fixed_build){error="The decomp version plays the normal game already";return false;}
    try {
        bool hooks=false;
        if(auto active=mods::code::poll_build_json(install_dir/"code-mods-active.json"))hooks=active->get("hooks").boolean;
        std::string normal;
        if(auto registry=mods::code::poll_build_json(install_dir/"randomizer"/"seeds.json"))
            normal=randomizer_fallback::normal_build(*registry,install_dir,hooks);
        if(!randomizer_fallback::switch_to_normal(install_dir,normal,error))return false;
        fprintf(stderr,"[randomizer] switching to the normal game (%s)\n",normal.empty()?"the installed executable":"its build");
        if(auto exe=selected();!exe.empty())return replace(exe.string(),error);
        // no build selected: the installed executable (setup's install.json "exe", relative to the install folder)
        auto st=read(install_dir/"install.json");
        fs::path exe=st.get("exe").string();
        if(!exe.empty()&&exe.is_relative())exe=install_dir/exe;
        if(exe.empty()||!fs::is_regular_file(exe)){error="The normal game's executable was not found; run setup again";return false;}
        return replace(exe.string(),error);
    }catch(const std::exception& e){error=e.what();return false;}
#endif
}

const char* rebuild_duration(){
#ifdef __ANDROID__
    return "about as long as the first setup";
#else
    return "about 5 minutes";
#endif
}
bool enabled(){
    // A recovery override disables guest loading even in an Android build that
    // contains the hooks. It never changes the compiled game or save paths.
    if(const char* value=std::getenv("WWHD_CODE_MODS"))return std::string(value)=="1";
#ifdef __ANDROID__
    // the phone's build is the choice: the setup builds the game code with or without mod support
    return guestmods::hooks_built();
#endif
    std::string value;return hostui::get("code-mods",value)&&value=="1";
}
void request(bool on,const std::string& mod){std::lock_guard guard(mutex);if(state.building)return;state={};state.requested=true;state.target=on;state.mod=mod;pending_mod=mod;fprintf(stderr,"[code mods] rebuild offer: support %s%s%s\n",on?"on":"off",mod.empty()?"":" for ",mod.c_str());}
void dismiss(){std::lock_guard guard(mutex);state.requested=false;}
Status status(){
    std::lock_guard guard(mutex);
    // setup publishes the status atomically; before its first publication a poll finds nothing
    if(state.building&&!status_path.empty())if(auto v=poll_build_json(status_path))try {
        state.stage=v->get("stage").string();
        state.done=unsigned(v->get("done").number);state.total=unsigned(v->get("total").number);
    }catch(...){}
    return state;
}
void cancel(){
    std::lock_guard guard(mutex);
#ifdef __ANDROID__
    state.building=false;return;  // stop following: the setup itself goes on (its screen can pause it)
#endif
    if(state.building&&!cancel_path.empty())std::ofstream(cancel_path)<<"cancel";
}
#ifdef __ANDROID__
// The phone's setup builds the game code (SetupService, its own process) while the game runs; this
// follows its progress until the new build is active, for the next start of the app.
void begin_android(){
    auto error=host::android::request_code_mod_build(state.target);
    if(!error.empty()){state.error=error;return;}
    state.building=true;state.error.clear();state.ready=false;state.stage="Starting setup";
    fprintf(stderr,"[code mods] setup rebuild requested: support %s\n",state.target?"on":"off");
    worker.thread=std::thread([target=state.target,mod=pending_mod]{
        while(!stopping) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            json::Value report;
            try{report=json::parse(host::android::code_mod_build_status());}catch(...){continue;}
            std::lock_guard lock(mutex);
            if(!state.building)return;  // dismissed
            const auto phase=report.get("state").string();
            state.stage=report.get("stage").string(state.stage);
            state.done=unsigned(report.get("done").number);state.total=unsigned(report.get("total").number);
            if(phase=="failed"){state.building=false;state.error=report.get("error").string("Setup failed; open setup for details");return;}
            if(phase!="ready")continue;
            state.building=false;state.ready=true;
            fprintf(stderr,"[code mods] setup rebuild ready (support %s); restart the app\n",target?"on":"off");
            if(!mod.empty()) {
                std::string why;
                if(!packages::enable_after_code_rebuild(mod,why))state.error="Game code rebuilt, but the mod could not be queued: "+why;
            }
            return;
        }
    });
}
#endif
bool fixed_build(){return g_fixed_build;}
std::vector<std::string> setup_command(fs::path& data_dir,fs::path* script){
    const char* override=std::getenv("WWHD_GUEST_BUILD_CONFIG");
    fs::path config=override?fs::path(override):fs::path("guest-sdk.json");
    auto cfg=read(config);auto base=fs::absolute(config).parent_path();
    // the same rules as the guest build bridge: $RELEASE/ (AppImage), relative paths, stale AppImage mounts
    const auto release=guestmods::release_root();
    auto resolve=[&](const std::string& name){auto p=guestmods::resolve_path(cfg.get(name.c_str()).string(),base,release);if(p.empty())exception_report::raise("Code-mod setup tools are missing; run setup again");return fs::path(p);};
    auto python=guestmods::BuildBridge::arguments(cfg.get("python"));
    if(python.empty())exception_report::raise("Code-mod setup tools are missing; run setup again");
    python.front()=guestmods::resolve_path(python.front(),base,release,true);
    // issue #472: the private Python is still to be downloaded; the Python that ran setup runs setup.py,
    // which downloads it first (pending_python_retry) for the steps that need it
    if(std::error_code ec;fs::path(python.front()).has_parent_path()&&!fs::is_regular_file(python.front(),ec)
       &&cfg.get("python_pending").type==mods::json::Value::String&&cfg.get("setup_python").type==mods::json::Value::Array){
        python=guestmods::BuildBridge::arguments(cfg.get("setup_python"));
        python.front()=guestmods::resolve_path(python.front(),base,release,true);
    }
    data_dir=resolve("data_dir");auto setup=resolve("setup");
    if(script)*script=setup;
    python.insert(python.end(),{setup.string(),"--data-dir",data_dir.string()});
    return python;
}
void begin(){
    std::lock_guard guard(mutex);if(state.building||!state.requested)return;
    if(worker.thread.joinable())worker.thread.join();
#ifdef __ANDROID__
    begin_android();return;
#endif
    try {
        fs::path data;auto python=setup_command(data);
        status_path=data/"code-mods-status.json";cancel_path=data/"code-mods-cancel";
        std::error_code ec;fs::remove(status_path,ec);fs::remove(cancel_path,ec);
        python.insert(python.end(),{"--rebuild-code-mods","--code-mods",state.target?"1":"0","--code-mods-status",status_path.string(),"--code-mods-cancel",cancel_path.string(),"--jobs","4"});
        state.building=true;state.error.clear();state.ready=false;state.stage="Starting setup";
        bool target=state.target;auto mod=pending_mod;
        worker.thread=std::thread([command=std::move(python),target,mod]{
            auto result=host::run_process(command);
            std::lock_guard lock(mutex);state.building=false;
            try {
                auto report=read(status_path);
                if(result.code||!result.error.empty()||report.get("state").string()!="ready")
                    exception_report::raise(report.get("message").string(result.error.empty()?"Code-mod rebuild failed; see setup.log. Previous build retained.":result.error));
                state.ready=true;state.exe=report.get("exe").string();
                fprintf(stderr,"[code mods] rebuild ready; restart required\n");
                if(!mod.empty()) {
                    std::string error;
                    if(!packages::enable_after_code_rebuild(mod,error))exception_report::raise("Game code rebuilt, but the mod could not be queued: "+error);
                }
                hostui::post([target]{hostui::set("code-mods",target?"1":"0");});
            }catch(const std::exception& e){state.error=e.what();}
        });
    }catch(const std::exception& e){state.error=e.what();}
}
}
