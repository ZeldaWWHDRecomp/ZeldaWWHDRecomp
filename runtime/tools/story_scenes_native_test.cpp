// Synthetic guest memory: proves native call contracts and lease cleanup, not game rendering.
#include "mods/story_scenes.h"
#include "mods/story_mail.h"
#include "mods/story_scene_choice.h"
#include "mods/story_particles.h"
#include "mods/mod_actor.h"
#include <map>
#include <stdexcept>
#include "mods/story_notebook_game.h"
#include "runtime.h"
#include "input.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <vector>
#include <cstdlib>
#include <string>
#include <optional>
#include <cstdint>
#include <utility>
#include <string_view>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <cstdlib>
#include <string>
#include <optional>
#include <cstdint>
#include <utility>
#include <string_view>
#endif
#include <cstdarg>
void log_msg(const char* f,...){if(!std::getenv("TEST_LOG"))return;va_list a;va_start(a,f);std::vfprintf(stderr,f,a);va_end(a);std::fputc(10,stderr);}
namespace {
constexpr uint32_t kArena=0x20000000,kPlay=kArena,kCamera=kArena+0x10000,kLookC=kArena+0x10000-0x248+0xE8,kLookE=kArena+0x10000-0x248+0xDC,kLookF=kArena+0x10000-0x248+0xD4,kManager=kArena+0x20000,kScratch=kArena+0x30000,kActor=kArena+0x40000;
std::map<uint32_t,void(*)(Cpu*)> choice_hooks;bool native_choice=false;unsigned choice_answer=0;
bool fake_mod=false,walk_finished=false;unsigned actor_claims=0,actor_releases=0,actor_paths=0,actor_animations=0;uint32_t actor_lease=0;std::vector<story_notebook::WorldPoint> last_path;
std::vector<std::string> reward_flags;
unsigned native_calls=0,end_calls=0,finished=0,sounds=0;
unsigned particle_calls=0;bool particle_accept=true,particle_identity=true;story_particles::Placement last_particle;
uint32_t pad_buttons=0;void(*trim_hook)(Cpu*)=nullptr;bool armed=false;unsigned message_status=0,close_ticks=0,reset_calls=0,camera_resets=0,order_calls=0,line_checks=0,demo_holds=0;bool line_blocked=false;float fade_rate=0;bool admit_ok=true,advance_close=true;
std::vector<unsigned> mode_calls;
uint32_t camera_body=kCamera;  // dCam_getBody: 0x248 while a stage changes (no camera process; the body is at +0x248)
void* map(uint32_t at,uint32_t bytes){
#ifdef _WIN32
return VirtualAlloc(mem::ptr(at),bytes,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
#else
return mmap(mem::ptr(at),bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0);
#endif
}
void sound(Cpu*,const char*){++sounds;}
struct VibrationCall{uint32_t fn,strength,flags;bool operator==(const VibrationCall&)const=default;};std::vector<VibrationCall> vibration_calls;  // the game's camera shake and rumble
uint32_t game_call(Cpu* c,uint32_t fn,std::initializer_list<uint32_t> args){
    ++native_calls;std::vector<uint32_t> a(args);
    switch(fn){
    case 0x025200D4:return kPlay;
    case 0x025CB610:assert(a.size()==2&&a[0]==kPlay+0x599C&&a[1]==0xFFFFFFFFu);vibration_calls.push_back({0x025CB610,0,0});return 1;  // dVibration_c::StopQuake
    case 0x025CB374:case 0x025CB408:assert(a.size()==4&&a[0]==kPlay+0x599C&&u32_as_f32(ld32(a[3]+4))==1.f&&u32_as_f32(ld32(a[3]))==0.f);vibration_calls.push_back({fn,a[1],a[2]});return 1;  // dVibration_c::StartShock, StartQuake
    case 0x024F8044:return camera_body;
    case 0x0253EC0C:++order_calls;assert(a.size()==9&&a[0]==kPlay+0x51D0&&a[1]==3&&a[2]==1&&a[5]==0&&a[6]==0&&a[7]==0xFFFFFFFF&&a[8]==0xFF);st8(kPlay+0x5290,1);return 1;
    case 0x0253FD1C:if(!admit_ok)return 0;assert(ld8(kPlay+0x5290)==1);st8(kPlay+0x5290,0);st8(kPlay+0x5292,3);st16(kPlay+0x51D0+0xD8,0xFFFF);st32(kPlay+0x51D0+0xC4,0xFFFFFFFF);st32(kPlay+0x51D0+0xC8,0xFFFFFFFF);return 1;
    case 0x0253EFA8:assert(a[0]==kPlay+0x51D0);++end_calls;st8(kPlay+0x5292,0);return 1;
    case 0x02514F2C:assert(a.size()==1&&a[0]==kCamera);st8(kCamera+4,0);return 0;
    case 0x02514F38:st8(kCamera+4,1);return 0;
    case 0x02515280:st32(kCamera+0x600,a[1]);return 1;
    case 0x02515048:assert(a.size()==1&&a[0]==kCamera);++camera_resets;return 1;
    case 0x024FCBE8:assert(a.size()==4&&a[0]==kCamera&&a[3]==0x7F);++line_checks;return line_blocked?1:0;  // dCamera_c::lineBGCheck
    case 0x02514F50:assert(a.size()==3);std::memcpy(mem::ptr(kCamera+0x10),mem::ptr(a[1]),12);std::memcpy(mem::ptr(kCamera+0x1C),mem::ptr(a[2]),12);
        std::memcpy(mem::ptr(kLookC),mem::ptr(a[1]),12);std::memcpy(mem::ptr(kLookE),mem::ptr(a[2]),12);return 1;  // and the camera's Run draws it (its look-at)
    case 0x025F7DB0:assert(armed&&a[0]==kManager&&a[1]==0x2CF3&&a[2]==0);if(native_choice){Cpu nested=*c;nested.r[3]=kManager;nested.r[4]=0x2CF3;nested.r[5]=0;choice_hooks.at(0x025F7980)(&nested);if(nested.r[3]==0xFFFFFFFFu)return nested.r[3];st32(kManager+0x948,choice_answer);}message_status=14;return 1;
    case 0x025F50E8:assert(a.size()==4&&a[0]==kArena+0x1000&&a[1]==kManager+0x14);assert(std::strcmp(reinterpret_cast<char*>(mem::ptr(ld32(a[2]))),"dummy")==0);st32(kManager+0x240,kArena+0x2000);st32(kManager+0x1C,kArena+0x1800);st32(kArena+0x1800+4,8);st32(kManager+0x12C,7);return 1;
    case 0x026AE194:assert(a==std::vector<uint32_t>({kArena+0x6000,7,0x2CF3,1,0}));st32(kArena+0x6000+0x5C,0x2CF3);return 1;
    case 0x025F795C:return message_status;
    case 0x025F74D0:
        if(a[1]==19)assert(message_status==18||message_status==19);
        message_status=a[1];if(a[1]==16)close_ticks=3;return 0;
    case 0x025F78C4:++reset_calls;message_status=0;close_ticks=0;return 0;
    case 0x025916C4:st8(kPlay+0x5C22,0);return 0;
    case 0x0259169C:st8(kPlay+0x5C22,1);return 0;
    case 0x025F069C:fade_rate=float(c->f[1].ps0);return 0;
    case 0x025D54C4:st32(a[1],kActor);return 1;
    case 0x022BED70:st32(a[0]+0x89C,a[1]);return 0;
    case 0x022C2D6C:case 0x022C2CC0:case 0x022BF3A0:case 0x024F08A8:return 0;
    case 0x022BF480:assert(a[0]==kActor&&a[1]==kActor+0x690&&a[2]==kActor+0x314);return 0;
    case 0x025D6870:{float speed=u32_as_f32(ld32(a[0]+0x370));double angle=double(int16_t(ld16(a[0]+0x322)))*3.14159265358979323846/32768.0;
        st32(a[0]+0x314,f32_as_u32(u32_as_f32(ld32(a[0]+0x314))+float(std::sin(angle))*speed));
        st32(a[0]+0x31C,f32_as_u32(u32_as_f32(ld32(a[0]+0x31C))+float(std::cos(angle))*speed));return 0;}

    default:assert(false);return 0;
    }
}
void test_tick(Cpu* cpu,bool skip=false,unsigned frames=1){
    // The native message window updates asynchronously once per base game pass.
    if(advance_close&&close_ticks){--close_ticks;message_status=close_ticks?17:18;}
    story_scenes::tick(cpu,skip,frames);
}
void clear_guest(){std::memset(mem::ptr(kArena),0,0x50000);st32(0x101F4B5C,kManager);st8(kCamera+4,1);st8(kPlay+0x5C22,1);st32(kCamera+0x73C+0x6C,f32_as_u32(60));st32(kCamera+0x600,0);st32(kCamera+0x10,f32_as_u32(123));st32(kPlay+0x5B34,kActor);std::memcpy(mem::ptr(kPlay+0x5134),"sea",4);}
}
namespace story_particles {
bool burst_named(Cpu*,std::string_view effect,const Placement& placement,Options options){
    assert((effect=="auction-sparkle"||effect=="beacon-sparkle")&&options.scale==1.5f&&options.alpha==180);
    ++particle_calls;last_particle=placement;return particle_accept;
}
}
namespace mod_actor {
bool identify(Cpu*,uint32_t actor,Identity& out){if(!fake_mod||actor!=kActor)return false;out={"mod","sprite",1,ld32(kActor+4)};return true;}
bool has_animation(Cpu*,const Identity&,const std::string& clip){return clip=="walk"||clip=="talk"||clip=="idle";}
unsigned bone_index(Cpu*,const Identity&,const std::string&){return 0;}
bool bone_matrix(Cpu*,const Identity&,unsigned,std::array<float,12>&){return false;}
bool snapshot(Cpu*,const Identity&,State& out){out.position={u32_as_f32(ld32(kActor+0x314)),u32_as_f32(ld32(kActor+0x318)),u32_as_f32(ld32(kActor+0x31C))};return true;}
bool scene_rotation(Cpu*,const Identity&,uint32_t lease,story_notebook::WorldPoint point){assert(lease==actor_lease);st16(kActor+0x32A,uint16_t(point.y*65536.f/360.f));return true;}
bool begin_scene(Cpu*,const Identity& id,uint32_t lease){assert(id.mod=="mod"&&id.token==1&&id.process_id==ld32(kActor+4));if(actor_lease&&actor_lease!=lease)return false;actor_lease=lease;++actor_claims;return true;}
bool end_scene(Cpu*,const Identity& id,uint32_t lease){assert(id.process_id==ld32(kActor+4)&&lease==actor_lease);actor_lease=0;++actor_releases;return true;}
bool scene_path(Cpu*,const Identity&,uint32_t lease,const std::vector<story_notebook::WorldPoint>& points,float speed){assert(lease==actor_lease&&points.size()>=2&&speed>0);++actor_paths;last_path=points;walk_finished=false;return true;}
bool scene_animation(Cpu*,const Identity&,uint32_t lease,const std::string& clip,float blend,bool loop,bool){assert(lease==actor_lease&&clip=="talk"&&std::fabs(blend-6)<1e-6&&!loop);++actor_animations;return true;}
bool get_motion(Cpu*,const Identity&,MotionState& out){out.finished=walk_finished;return true;}
}
namespace input {PadState read(){PadState p;p.buttons=pad_buttons;return p;}}
std::u16string last_said;
namespace story_mail {void say(uint32_t,const std::u16string* t){armed=true;if(t)last_said=*t;}void unsay(){armed=false;}bool can_say(){return true;}uint32_t choice_number=0;void choice_carrier(uint32_t n){choice_number=n;}unsigned last_opening=0;void say_opening(uint8_t s){last_opening=s;}}
namespace story_notebook {const GameUi& game_ui(){static GameUi ui=[] {GameUi u;u.sound=sound;return u;}();return ui;}}
#ifdef STORY_SCENES_EDITOR_PREVIEW_TEST
// The world editor (--editor) with no scene declared at start-up: before enable_editor_previews nothing
// is installed and a preview is refused; after it the camera trim and choice hooks are installed and a
// new, never declared scene (one camera step of 3 s, then the end) plays as a preview and ends.
int main(){
    assert(map(kArena,0x50000)==mem::ptr(kArena));assert(map(0x101F0000,0x10000)==mem::ptr(0x101F0000));clear_guest();
    Cpu cpu{};story_scenes::set_game_calls(game_call);story_scenes::set_scratch_memory(kScratch);
    story_scenes::set_callbacks([](Cpu*,const std::string&,const std::string&){return kActor;},[](const std::string&,const std::vector<story_notebook::StoryAction>&){++finished;return true;});
    using namespace story_notebook;
    ManifestScene s;s.id="shot";SceneStep camera;camera.kind=SceneStep::Kind::Camera;camera.frames=90;camera.eye={1,2,3};camera.target={4,5,6};
    SceneStep end;end.kind=SceneStep::Kind::End;s.steps={camera,end};std::string why;
    const auto replaced_by=[](uint32_t){return std::string();};
    const auto replace=[](uint32_t address,void(*hook)(Cpu*)){if(address==0x024FF8A0)trim_hook=hook;else{assert(address==0x025F7980||address==0x027046D4);choice_hooks[address]=hook;}};
    // a start without a declared scene and without the editor: inert
    story_scenes::install([](Cpu*,uint32_t){},replaced_by,replace);
    assert(!trim_hook&&choice_hooks.empty()&&!story_scenes::editor_previews());
    assert(!story_scenes::editor_preview("mod",s,false,why)&&why.find("restart")==std::string::npos);
    test_tick(&cpu);assert(native_calls==0);
    // the editor: installed without a declaration
    story_scenes::enable_editor_previews();assert(story_scenes::editor_previews());
    story_scenes::install([](Cpu*,uint32_t){},replaced_by,replace);
    assert(trim_hook&&choice_hooks.size()==2);
    test_tick(&cpu);assert(native_calls==0&&!story_scenes::active());  // nothing runs before a preview
    why.clear();assert(story_scenes::editor_preview("mod",s,false,why));
    bool waiting=false,playing=false,native=false;size_t step=0;
    assert(story_scenes::editor_state("mod","editor-preview",waiting,playing,native,step)&&waiting&&!playing);
    test_tick(&cpu);assert(story_scenes::active()&&ld8(kPlay+0x5292)==3);
    unsigned ticks=1;while(u32_as_f32(ld32(kCamera+0x10))!=4&&ticks<3){test_tick(&cpu);++ticks;}  // the step's first frame
    assert(u32_as_f32(ld32(kCamera+0x10))==4&&u32_as_f32(ld32(kCamera+0x1C))==1);  // the step's view: target, eye
    assert(story_scenes::editor_state("mod","editor-preview",waiting,playing,native,step)&&playing&&!native&&step==0);
    while(story_scenes::active()&&ticks<400){test_tick(&cpu);++ticks;}
    assert(!story_scenes::active()&&ticks>=90&&ticks<=93&&end_calls==1);
    assert(!story_scenes::declared_scene("mod","shot",s));  // a preview is not a declaration
    std::puts("story scenes editor preview passed");
}
#else
int main(){
    assert(map(kArena,0x50000)==mem::ptr(kArena));assert(map(0x101F0000,0x10000)==mem::ptr(0x101F0000));clear_guest();st16(kActor+8,0x175);
    Cpu cpu{};story_scenes::set_game_calls(game_call);story_scenes::set_scratch_memory(kScratch);
    test_tick(&cpu);assert(native_calls==0); // no declarations means no guest calls/writes
    using namespace story_notebook;ManifestScene s;s.id="intro";SceneStep camera;camera.kind=SceneStep::Kind::Camera;camera.frames=2;camera.eye={1,2,3};camera.target={4,5,6};camera.pan=true;camera.eye_to={-30,20,1};camera.target_to={40,50,60};
    SceneStep say;say.kind=SceneStep::Kind::Say;say.frames=5;say.text="Hello.";
    SceneStep fade;fade.kind=SceneStep::Kind::Fade;fade.frames=2;
    SceneStep end;end.kind=SceneStep::Kind::End;end.then.push_back({StoryAction::Kind::Flag,"done",1});
    SceneStep face;face.kind=SceneStep::Kind::Face;face.actor="resident";face.position={10,0,0};face.frames=1;
    SceneStep se;se.kind=SceneStep::Kind::Sound;se.sound="SE_MENU_CANCEL";se.frames=1;
    s.steps={camera,say,fade,face,se,end};std::string why;
    story_scenes::set_callbacks([](Cpu*,const std::string&,const std::string&){return kActor;},[](const std::string&,const std::vector<StoryAction>& actions){++finished;for(const auto& a:actions)reward_flags.push_back(a.id);return true;});
    story_scenes::set_particle_resolver([](Cpu*,const std::string& mod,const std::string& id,unsigned room,WorldPoint& out){
        if(!particle_identity||mod!="mod"||id!="sprite"||room!=ld8(kActor+0x326)||!ld32(kActor+4))return false;
        out={u32_as_f32(ld32(kActor+0x314)),u32_as_f32(ld32(kActor+0x318)),u32_as_f32(ld32(kActor+0x31C))};return true;
    });
    assert(story_scenes::declare("mod",{s},why));
    const unsigned declaration_calls=native_calls;ManifestScene copied;
    assert(story_scenes::declared_scene("mod","intro",copied)&&copied.steps.size()==s.steps.size()&&native_calls==declaration_calls);
    copied.steps[0].frames=999;copied.id="mutated";assert(story_scenes::declared_scene("mod","intro",copied)&&copied.id=="intro"&&copied.steps[0].frames==2);
    assert(!story_scenes::declared_scene("foreign","intro",copied)&&copied.id.empty()&&copied.steps.empty()&&native_calls==declaration_calls);
    const auto declaration_checkpoint=story_scenes::checkpoint();auto transient=s;transient.id="transient";assert(story_scenes::declare("mod",{transient},why));assert(story_scenes::rollback(declaration_checkpoint));assert(!story_scenes::declared_scene("mod","transient",copied)&&native_calls==declaration_calls);

    // Enumeration is a pure copy, includes only optional-native declarations,
    // preserves module identity, and rolls back with its actual source registry.
    assert(story_scenes::native_scene_ids().empty());
    auto native_enum=s;native_enum.id="native-enumeration";native_enum.native.emplace();
    assert(story_scenes::declare("mod",{native_enum},why));
    assert(story_scenes::declare("other",{native_enum},why));
    const std::vector<story_scenes::NativeSceneId> expected_native_ids{{"mod","native-enumeration"},{"other","native-enumeration"}};
    auto native_ids=story_scenes::native_scene_ids();assert(native_ids==expected_native_ids&&native_calls==declaration_calls);
    native_ids[0].first="mutated";assert(story_scenes::native_scene_ids()==expected_native_ids);
    assert(story_scenes::rollback(declaration_checkpoint)&&story_scenes::native_scene_ids().empty());

    story_scenes::install([](Cpu*,uint32_t){},[](uint32_t){return std::string();},[](uint32_t address,void(*hook)(Cpu*)){assert(address==0x024FF8A0);trim_hook=hook;});assert(trim_hook);
    admit_ok=false;assert(story_scenes::request("mod","intro"));test_tick(&cpu);assert(!story_scenes::active()&&ld8(kPlay+0x5290)==0&&ld8(kPlay+0x5292)==0);admit_ok=true;
    // a stage changing (no camera: dCam_getBody gives 0x248): no scene starts, no event is ordered, no camera is stopped
    camera_body=0x248;assert(story_scenes::request("mod","intro"));test_tick(&cpu);assert(!story_scenes::active()&&ld8(kPlay+0x5290)==0&&ld8(kPlay+0x5292)==0&&ld8(kCamera+4)==1);camera_body=kCamera;
    assert(story_scenes::request("mod","intro"));assert(!story_scenes::request("mod","intro"));
    st8(kPlay+0x5292,1);test_tick(&cpu);assert(!story_scenes::active()&&end_calls==0);
    st8(kPlay+0x5292,0);test_tick(&cpu);assert(story_scenes::active()&&ld8(kPlay+0x5292)==3&&ld32(kCamera+0x600)==2);
    assert(ld8(kPlay+0x5C22)==0);Cpu trim_cpu{};trim_cpu.r[3]=kCamera;trim_hook(&trim_cpu);assert(u32_as_f32(ld32(kCamera+0x5FC))==15);
    uint8_t mid_state[story_scenes::kScratchBytes];std::memcpy(mid_state,mem::ptr(kScratch),sizeof(mid_state));
    for(unsigned i=0;i<20&&story_scenes::active();++i)test_tick(&cpu);
    assert(sounds==1&&ld16(kActor+0x322)==0x4000&&ld16(kActor+0x32A)==0x4000);
    // the end: the camera starts again and eases from the scene's last shot (near Link), not from the view before it
    assert(!story_scenes::active()&&finished==1&&end_calls==1&&!armed&&ld8(kPlay+0x5292)==0&&ld8(kCamera+4)==1&&ld8(kPlay+0x5C22)==1&&u32_as_f32(ld32(kCamera+0x10))!=123&&fade_rate==-1);
    // Load a state captured during that now-finished scene: guest marker restores control even
    // though no host scene is active. The loaded camera snapshot is used, not stale live state.
    std::memcpy(mem::ptr(kScratch),mid_state,sizeof(mid_state));st8(kPlay+0x5292,3);st8(kCamera+4,0);story_scenes::state_loaded();test_tick(&cpu);
    assert(end_calls==2&&finished==1&&ld8(kPlay+0x5292)==0&&ld8(kCamera+4)==1);
    assert(story_scenes::request("mod","intro"));test_tick(&cpu);assert(story_scenes::active());test_tick(&cpu,true);assert(!story_scenes::active()&&finished==1&&end_calls==3);
    assert(story_scenes::request("mod","intro"));test_tick(&cpu);assert(story_scenes::active());pad_buttons=input::kPlus;test_tick(&cpu);assert(!story_scenes::active()&&finished==1);pad_buttons=0;test_tick(&cpu);
    assert(story_scenes::request("mod","intro"));test_tick(&cpu);assert(story_scenes::active());story_scenes::state_loaded();test_tick(&cpu);assert(!story_scenes::active()&&finished==1&&end_calls==5);
    // Link taken into another room of the stage (a demo walking him through a door): the scene goes on to its end and the
    // player's camera comes back (reset behind Link and started again), but the view from before the scene, in the room
    // he left, is not put back.
    {
        const uint8_t room=ld8(kActor+0x326);const unsigned ends=end_calls,resets=camera_resets;
        assert(story_scenes::request("mod","intro"));test_tick(&cpu);assert(story_scenes::active()&&ld8(kCamera+4)==0);
        st8(kActor+0x326,uint8_t(room+4));test_tick(&cpu);assert(story_scenes::active());
        for(unsigned i=0;i<20&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&end_calls==ends+1&&ld8(kPlay+0x5292)==0&&ld8(kCamera+4)==1&&camera_resets==resets+1&&u32_as_f32(ld32(kCamera+0x10))!=123);
        st8(kActor+0x326,room);
    }
    // The way back to play. A last shot near Link with nothing between: the camera starts from it at once (its own chase is
    // the ease), the picture stays in. A wall between (the camera's own line check): through black, the camera stopped
    // on the last shot while the picture fades out, then started under black, then the picture fades in with the HUD.
    {
        SceneStep close_shot;close_shot.kind=SceneStep::Kind::Camera;close_shot.frames=2;close_shot.eye={300,200,100};close_shot.target={0,100,0};
        SceneStep fin;fin.kind=SceneStep::Kind::End;ManifestScene view;view.id="near-view";view.steps={close_shot,fin};
        assert(story_scenes::declare("blend",{view},why));
        // Link faces away from the last shot's eye: the play camera goes there (behind him), a short way round
        const float lx=u32_as_f32(ld32(kActor+0x314)),lz=u32_as_f32(ld32(kActor+0x31C));
        const uint16_t facing=uint16_t(int16_t(std::lround(std::atan2(-(300-lx),-(100-lz))*32768.0/3.14159265358979323846)));
        st16(kActor+0x32A,facing);
        line_blocked=false;unsigned resets=camera_resets,checks=line_checks;
        assert(story_scenes::request("blend","near-view"));test_tick(&cpu);assert(story_scenes::active());
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&line_checks==checks+1&&camera_resets==resets+1&&ld8(kCamera+4)==1&&fade_rate==-1&&ld8(kPlay+0x5C22)==1);
        // the same shot with Link turned round (the shot in front of him): more than 45 degrees round him, through black
        // even with nothing in the line check's way (a tent or an actor without collision could stand there)
        st16(kActor+0x32A,uint16_t(facing+0x8000));resets=camera_resets;checks=line_checks;
        assert(story_scenes::request("blend","near-view"));test_tick(&cpu);assert(story_scenes::active());
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&line_checks==checks&&camera_resets==resets&&ld8(kCamera+4)==0&&fade_rate>0);
        for(unsigned i=0;i<120&&fade_rate>0;++i)test_tick(&cpu);
        for(unsigned i=0;i<30;++i)test_tick(&cpu);
        st16(kActor+0x32A,facing);
        line_blocked=true;resets=camera_resets;
        assert(story_scenes::request("blend","near-view"));test_tick(&cpu);assert(story_scenes::active());
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&camera_resets==resets&&ld8(kCamera+4)==0&&fade_rate>0&&ld8(kPlay+0x5C22)==0);  // fading out, stopped
        assert(std::fabs(fade_rate*24-1)<1e-4f);  // a fade-out of 24 steps, as the game's own stage change
        const uint32_t bars=ld32(kCamera+0x600);const float before=u32_as_f32(ld32(kCamera+0x5FC));
        {Cpu frame{};frame.r[3]=kCamera;trim_hook(&frame);}  // a camera frame during the fade-out: the hook keeps the bars
        assert(u32_as_f32(ld32(kCamera+0x5FC))>before);  // eased towards the cinema height, as during the scene
        const uint32_t height=ld32(kCamera+0x5FC);
        for(unsigned i=0;i<23;++i)test_tick(&cpu);
        assert(camera_resets==resets&&ld8(kCamera+4)==0&&ld32(kCamera+0x600)==bars&&ld32(kCamera+0x5FC)==height);  // still fading out: the camera stays on the last shot, the cinema bars stay
        test_tick(&cpu);
        assert(ld32(kCamera+0x600)!=bars&&ld32(kCamera+0x5FC)!=height);  // black: the bars go
        assert(camera_resets==resets+1&&ld8(kCamera+4)==1&&fade_rate>0&&ld8(kPlay+0x5C22)==0);  // started under black
        for(unsigned i=0;i<27;++i){test_tick(&cpu);assert(fade_rate>0);}  // black for at least 28 steps
        test_tick(&cpu);
        assert(std::fabs(fade_rate*20+1)<1e-4f&&ld8(kPlay+0x5C22)==0);  // fading in over 20 steps, the HUD not yet
        for(unsigned i=0;i<19;++i){test_tick(&cpu);assert(ld8(kPlay+0x5C22)==0);}
        test_tick(&cpu);assert(ld8(kPlay+0x5C22)==1);  // the picture full: the HUD back
        // A new scene during the way back: the picture comes in, and the HUD comes back after that scene (its snapshot
        // must not take the hidden HUD of the black as the player's)
        assert(story_scenes::request("blend","near-view"));test_tick(&cpu);assert(story_scenes::active());
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        for(unsigned i=0;i<5;++i)test_tick(&cpu);
        assert(fade_rate>0&&ld8(kPlay+0x5C22)==0);  // fading out
        line_blocked=false;
        assert(story_scenes::request("blend","near-view"));test_tick(&cpu);assert(story_scenes::active());
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&fade_rate==-1&&ld8(kPlay+0x5C22)==1&&ld8(kCamera+4)==1);  // camera started, HUD on
    }
    // A finished demo's last frame: while a scene runs, each camera frame lets the demo hold its last shot (the frame the
    // game has removed the demo and the port has not yet released it showed the play camera between demo and scene)
    {
        // the held shot goes when a camera step runs and when the scene gives control back (a new event too)
        static unsigned forgets=0;
        story_scenes::DemoBackend hold;hold.hold=[](uint32_t camera){assert(camera==kCamera);++demo_holds;return false;};hold.forget=[]{++forgets;};
        story_scenes::register_demo_backend(hold);
        assert(story_scenes::request("blend","near-view"));
        unsigned before=forgets;test_tick(&cpu);assert(story_scenes::active()&&forgets>before);  // the new event, its camera step
        Cpu frame{};frame.r[3]=kCamera;const unsigned holds=demo_holds;trim_hook(&frame);
        assert(demo_holds==holds+1);
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        before=forgets;
        assert(story_scenes::request("blend","near-view"));test_tick(&cpu);
        for(unsigned i=0;i<40&&story_scenes::active();++i){before=forgets;test_tick(&cpu);}
        assert(!story_scenes::active()&&forgets>before);  // the end
        story_scenes::register_demo_backend(story_scenes::DemoBackend{});
    }
    // A last shot far from Link (another place): through black, without a line check
    {
        SceneStep distant_shot;distant_shot.kind=SceneStep::Kind::Camera;distant_shot.frames=2;distant_shot.eye={9000,500,9000};distant_shot.target={9000,0,9500};
        SceneStep fin;fin.kind=SceneStep::Kind::End;ManifestScene view;view.id="far-view";view.steps={distant_shot,fin};
        assert(story_scenes::declare("ease",{view},why));
        const unsigned resets=camera_resets,checks=line_checks;
        assert(story_scenes::request("ease","far-view"));test_tick(&cpu);assert(story_scenes::active());
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&line_checks==checks&&camera_resets==resets&&ld8(kCamera+4)==0&&fade_rate>0);
        for(unsigned i=0;i<24;++i)test_tick(&cpu);
        assert(camera_resets==resets+1&&ld8(kCamera+4)==1&&fade_rate>0);  // started under black
        {  // seeded close behind Link by his facing: 6 m behind him
            const float a=float(int16_t(ld16(kActor+0x32A)))*3.14159265f/32768.f;
            assert(std::fabs(u32_as_f32(ld32(kCamera+0x1C))-(u32_as_f32(ld32(kActor+0x314))-std::sin(a)*600))<1&&
                   std::fabs(u32_as_f32(ld32(kCamera+0x24))-(u32_as_f32(ld32(kActor+0x31C))-std::cos(a)*600))<1);
        }
        for(unsigned i=0;i<30;++i){  // the camera still moving under black (past the shortest black): the picture stays black
            st32(kCamera+0x1C,f32_as_u32(u32_as_f32(ld32(kCamera+0x1C))+50));test_tick(&cpu);assert(fade_rate>0&&ld8(kPlay+0x5C22)==0);
        }
        for(unsigned i=0;i<3;++i)test_tick(&cpu);  // settled: the picture fades in, the HUD once it is full
        assert(fade_rate<0&&ld8(kPlay+0x5C22)==0);
        for(unsigned i=0;i<20;++i)test_tick(&cpu);
        assert(ld8(kPlay+0x5C22)==1);
    }
    // A chain: a scene whose end ("then") starts the next one hands over in the next step without a frame of play: the
    // event stays (no end, no new order), the camera stays stopped on the last shot and the HUD hidden; only the chain's
    // last scene gives them back (the camera easing on from its last shot).
    {
        SceneStep shot;shot.kind=SceneStep::Kind::Camera;shot.frames=2;shot.eye={1,2,3};shot.target={4,5,6};
        SceneStep last;last.kind=SceneStep::Kind::End;StoryAction go;go.kind=StoryAction::Kind::StartScene;go.id="second";last.then={go};
        ManifestScene first;first.id="first";first.steps={shot,last};
        SceneStep shot2=shot;shot2.eye={7,8,9};SceneStep end2;end2.kind=SceneStep::Kind::End;
        ManifestScene second;second.id="second";second.steps={shot2,end2};
        assert(story_scenes::declare("chain",{first,second},why));
        {  // Link faces away from the shots (behind him: the play camera's side, the near hand-back)
            const float lx=u32_as_f32(ld32(kActor+0x314)),lz=u32_as_f32(ld32(kActor+0x31C));
            st16(kActor+0x32A,uint16_t(int16_t(std::lround(std::atan2(-(4-lx),-(6-lz))*32768.0/3.14159265358979323846))));
        }
        story_scenes::set_callbacks([](Cpu*,const std::string&,const std::string&){return kActor;},[](const std::string& mod,const std::vector<StoryAction>& acts){
            for(const auto& x:acts)if(x.kind==StoryAction::Kind::StartScene&&!story_scenes::request(mod,x.id))return false;return true;});
        const unsigned ends=end_calls,orders=order_calls;const float view=u32_as_f32(ld32(kCamera+0x10));
        assert(story_scenes::request("chain","first"));test_tick(&cpu);assert(story_scenes::active()&&order_calls==orders+1&&ld8(kCamera+4)==0);
        bool gap_seen=false;unsigned ticks=0;
        while(ticks++<40&&end_calls==ends){
            test_tick(&cpu);
            if(!story_scenes::active())gap_seen=true;
            // every step of the chain: the event held, the camera stopped, the HUD hidden
            assert(ld8(kPlay+0x5292)==3&&ld8(kCamera+4)==0&&ld8(kPlay+0x5C22)==0);
            if(story_scenes::active()&&u32_as_f32(ld32(kCamera+0x1C))==7)break;  // the second scene's shot
        }
        assert(end_calls==ends&&order_calls==orders+1&&u32_as_f32(ld32(kCamera+0x1C))==7);
        (void)gap_seen;
        for(unsigned i=0;i<20&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&end_calls==ends+1&&order_calls==orders+1&&ld8(kPlay+0x5292)==0&&ld8(kCamera+4)==1&&ld8(kPlay+0x5C22)==1&&u32_as_f32(ld32(kCamera+0x10))==4&&view!=4);  // the camera eases on from the last scene's shot
        // chained next scene fails preflight -> control back: the next scene's preflight refuses it (an animation of an
        // actor that isn't there); acquire takes nothing, the scene has left the queue, and the chain ends in the same
        // step with the whole restore. Nothing retries: the event, camera and HUD stay with the player afterwards.
        SceneStep pose;pose.kind=SceneStep::Kind::Animation;pose.frames=2;pose.actor="nobody";pose.clip="wave";second.steps={pose,end2};
        assert(story_scenes::declare("chain-refused",{first,second},why));
        story_scenes::set_callbacks([](Cpu*,const std::string&,const std::string& id){return id=="nobody"?0u:kActor;},[](const std::string& mod,const std::vector<StoryAction>& acts){
            for(const auto& x:acts)if(x.kind==StoryAction::Kind::StartScene&&!story_scenes::request(mod,x.id))return false;return true;});
        assert(story_scenes::request("chain-refused","first"));test_tick(&cpu);assert(story_scenes::active());for(unsigned i=0;i<60&&story_scenes::active();++i)test_tick(&cpu);test_tick(&cpu);
        assert(!story_scenes::active()&&end_calls==ends+2&&ld8(kPlay+0x5292)==0&&ld8(kCamera+4)==1&&ld8(kPlay+0x5C22)==1);
        const unsigned orders_after=order_calls;
        for(unsigned i=0;i<30;++i)test_tick(&cpu);  // no retry of the refused scene, no new event or camera hold
        assert(!story_scenes::active()&&end_calls==ends+2&&order_calls==orders_after&&ld8(kPlay+0x5292)==0&&ld8(kCamera+4)==1&&ld8(kPlay+0x5C22)==1);
        story_scenes::set_callbacks([](Cpu*,const std::string&,const std::string&){return kActor;},[](const std::string&,const std::vector<StoryAction>& actions){++finished;for(const auto& a:actions)reward_flags.push_back(a.id);return true;});
    }
    // Interruption by a different native event never resets the new owner's control/camera.
    assert(story_scenes::request("mod","intro"));test_tick(&cpu);st8(kPlay+0x5292,1);test_tick(&cpu);assert(!story_scenes::active()&&end_calls==16&&ld8(kPlay+0x5292)==1);
    SceneStep move;move.kind=SceneStep::Kind::Move;move.frames=4;s.steps={move,end};assert(!story_scenes::declare("unsupported",{s},why));assert(why.find("placed resident")!=std::string::npos);
    st8(kPlay+0x5292,0);move.actor="resident";move.position={10,0,20};s.id="walking";s.steps={move,end};
    st16(kActor+8,0x175);st32(kActor+0x8A0,kActor+0x2000);st32(kActor+0x8C0,f32_as_u32(30));st32(kActor+0x2000+0x40,f32_as_u32(100));
    assert(story_scenes::declare("mod",{s},why));assert(story_scenes::request("mod","walking"));test_tick(&cpu);
    for(unsigned i=0;i<10&&story_scenes::active();++i)test_tick(&cpu);
    assert(!story_scenes::active()&&finished==3&&std::fabs(u32_as_f32(ld32(kActor+0x314))-10)<1&&std::fabs(u32_as_f32(ld32(kActor+0x31C))-20)<1);
    // Skip while a real message is waiting for input: native FINISH16 alone can
    // require another A press. Non-natural exits reset only the owned message core
    // immediately and restore control even when the window never progresses.
    advance_close=false;
    const unsigned before_abort_resets=reset_calls;
    for(unsigned cycle=0;cycle<5;++cycle){
        assert(story_scenes::request("mod","intro"));test_tick(&cpu);test_tick(&cpu);test_tick(&cpu);test_tick(&cpu);
        assert(message_status==14&&ld8(kScratch+13)==0&&ld32(kScratch+160)==0);
        const unsigned prior_ends=end_calls;
        if(cycle%2){story_scenes::abort();test_tick(&cpu);}else test_tick(&cpu,true);
        assert(!story_scenes::active()&&message_status==0&&end_calls==prior_ends+1);
        assert(reset_calls==before_abort_resets+cycle+1&&ld8(kPlay+0x5292)==0);
    }
    // A dialogue the player hasn't confirmed yet waits: neither its step deadline
    // nor the scene's total runs out while the box is open. Only an exit ends it,
    // which resets the message core immediately and applies no end rewards.
    const unsigned before_deadline_resets=reset_calls,before_deadline_rewards=finished;
    assert(story_scenes::request("mod","intro"));test_tick(&cpu);
    for(unsigned i=0;i<120;++i)test_tick(&cpu);
    assert(story_scenes::active()&&message_status==16&&reset_calls==before_deadline_resets&&finished==before_deadline_rewards);
    story_scenes::abort();test_tick(&cpu);
    assert(!story_scenes::active()&&reset_calls==before_deadline_resets+1&&message_status==0&&finished==before_deadline_rewards);
    // A full-state abort during an owned dialogue follows the same no-input path.
    assert(story_scenes::request("mod","intro"));test_tick(&cpu);test_tick(&cpu);test_tick(&cpu);test_tick(&cpu);
    const unsigned before_state_resets=reset_calls;story_scenes::state_loaded();test_tick(&cpu);
    assert(!story_scenes::active()&&reset_calls==before_state_resets+1&&message_status==0&&ld8(kPlay+0x5292)==0);
    advance_close=true;
    // Walking cleanup also runs if a different event takes over the event control.
    st32(kActor+0x370,f32_as_u32(19));assert(story_scenes::request("mod","walking"));test_tick(&cpu);st32(kActor+0x314,0);test_tick(&cpu);st8(kPlay+0x5292,1);test_tick(&cpu);assert(!story_scenes::active()&&u32_as_f32(ld32(kActor+0x370))==19&&ld8(kPlay+0x5292)==1);
    // A queued room trigger belongs to its room; loading there aborts without retriggering.
    s.id="room-scene";s.trigger="room";s.stage="sea";s.room=1;s.steps={camera,end};assert(story_scenes::declare("mod",{s},why));st8(kActor+0x326,1);test_tick(&cpu);assert(!story_scenes::active());st8(kActor+0x326,2);st8(kPlay+0x5292,0);test_tick(&cpu);assert(!story_scenes::active());st8(kActor+0x326,1);test_tick(&cpu);assert(story_scenes::active());story_scenes::state_loaded();test_tick(&cpu);assert(!story_scenes::active());test_tick(&cpu);assert(!story_scenes::active());
    face.actor="link";s.id="link-face";s.trigger.clear();s.steps={face,end};assert(!story_scenes::declare("mod",{s},why));
    face.actor="resident";s.id="resident-face";s.steps={face,end};assert(story_scenes::declare("mod",{s},why));
    const auto before_face_rewards=finished;const auto prior_angle=ld16(kActor+0x322);
    for(uint16_t process:{uint16_t(0xB6),uint16_t(0x125)}){st16(kActor+8,process);assert(story_scenes::request("mod","resident-face"));test_tick(&cpu);assert(!story_scenes::active()&&finished==before_face_rewards&&ld16(kActor+0x322)==prior_angle);}
    st16(kActor+8,0x175);
    // Smooth multi-point camera uses authored endpoints and easing; no eye/target singularities.
    SceneStep path;path.kind=SceneStep::Kind::CameraPath;path.frames=4;path.easing="smoothstep";
    path.camera_keys={{{0,10,20},{0,0,0},2},{{10,10,20},{10,0,0},2},{{20,10,20},{20,0,0},0}};
    s.id="camera-path";s.steps={path,end};assert(story_scenes::declare("mod",{s},why));const unsigned before_camera=finished;
    assert(story_scenes::request("mod",s.id));test_tick(&cpu);test_tick(&cpu);assert(std::fabs(u32_as_f32(ld32(kCamera+0x10))-5)<1e-6);test_tick(&cpu);assert(u32_as_f32(ld32(kCamera+0x10))==10);test_tick(&cpu);assert(u32_as_f32(ld32(kCamera+0x10))==15);test_tick(&cpu);assert(u32_as_f32(ld32(kCamera+0x10))==20);test_tick(&cpu);assert(!story_scenes::active()&&finished==before_camera+1);
    auto bad_path=path;bad_path.camera_keys[1].eye=bad_path.camera_keys[1].target;s.id="bad-path";s.steps={bad_path,end};assert(!story_scenes::declare("mod",{s},why));
    SceneStep follow;follow.kind=SceneStep::Kind::CameraFollow;follow.actor="resident";follow.frames=4;follow.eye_offset={0,50,100};follow.target_offset={0,20,0};follow.half_life=0;
    s.id="follow";s.steps={follow,end};assert(story_scenes::declare("mod",{s},why));st32(kActor+4,33);st32(kActor+0x314,f32_as_u32(10));assert(story_scenes::request("mod",s.id));test_tick(&cpu);test_tick(&cpu);assert(u32_as_f32(ld32(kCamera+0x10))==10);st32(kActor+0x314,f32_as_u32(30));test_tick(&cpu);assert(u32_as_f32(ld32(kCamera+0x10))==30);
    const unsigned before_identity=finished;st32(kActor+4,34);test_tick(&cpu);assert(!story_scenes::active()&&finished==before_identity); // Reused address cannot silently change followed identity.

    // Real choice adapter selects only one forward branch and uses that branch's end actions.
    assert(map(0x10480000,0x10000)==mem::ptr(0x10480000));st32(0x101F4AE8,kArena+0x1000);st32(0x1048D774,1);st32(0x1048D760,kArena+0x3000);st32(kManager+0x960,kArena+0x6000);st32(kArena+0x6000+0x8C,kManager+0x14);
    SceneStep choice;choice.kind=SceneStep::Kind::Choice;choice.text="Which way?";choice.frames=20;choice.choices={{"Walk","left",1},{"Stay","right",3}};choice.successors={1,3};
    auto left_sound=se;left_sound.successors={2};auto right_sound=se;right_sound.successors={4};auto left_end=end;left_end.then={{StoryAction::Kind::Flag,"branch-left",1}};auto right_end=end;right_end.then={{StoryAction::Kind::Flag,"branch-right",1}};
    s.id="branch";s.steps={choice,left_sound,left_end,right_sound,right_end};assert(story_scenes::declare("mod",{s},why));
    story_scenes::install([](Cpu*,uint32_t){},[](uint32_t){return std::string();},[](uint32_t address,void(*hook)(Cpu*)){assert(address==0x025F7980||address==0x027046D4);choice_hooks[address]=hook;});
    native_choice=true;
    for(unsigned selected=0;selected<2;++selected){message_status=0;choice_answer=selected;const auto previous_sounds=sounds;const auto previous_rewards=finished;assert(story_scenes::request("mod","branch"));test_tick(&cpu);test_tick(&cpu);assert(story_scene_choice::active()&&story_mail::choice_number==0x2CF3);input::PadState pad;pad.lx=.7f;pad.buttons=input::kPlus;story_scenes::mute(pad);assert(pad.lx==.7f&&!(pad.buttons&input::kPlus));for(unsigned n=0;n<20&&story_scenes::active();++n)test_tick(&cpu);assert(!story_scenes::active()&&sounds==previous_sounds+1&&finished==previous_rewards+1&&reward_flags.back()==(selected?"branch-right":"branch-left"));}
    assert(story_mail::choice_number==0);  // the carrier's voice back once the choice is answered
    message_status=0;assert(story_scenes::request("mod","branch"));test_tick(&cpu);test_tick(&cpu);const auto before_choice_load=finished;story_scenes::state_loaded();test_tick(&cpu);assert(!story_scenes::active()&&!story_scene_choice::active()&&message_status==0&&finished==before_choice_load);
    // A demo that plays to its end, then a choice in the same scene (the sky island's ferry: "Fly up?"): the choice
    // opens after the demo, its answer is taken and its branch runs, with the demo's last shot held in between
    {
        static int poll=1;static unsigned holds=0,forgets=0,scene_ends=0;
        story_scenes::DemoBackend fake;
        fake.start=[](Cpu*,const demo_scene::Demo&,bool,std::function<uint32_t(const std::string&)>,std::string&){poll=1;return true;};
        fake.poll=[](Cpu*,std::string&){return poll;};
        fake.hold=[](uint32_t){++holds;return true;};fake.forget=[]{++forgets;};fake.scene_ended=[]{++scene_ends;};
        story_scenes::register_demo_backend(fake);
        SceneStep look;look.kind=SceneStep::Kind::Demo;look.frames=400;look.demo=demo_scene::Demo{};look.demo->frames=20;
        auto ask=choice;ask.successors={2,4};
        auto yes=se;yes.successors={3};auto yes_end=end;yes_end.then={{StoryAction::Kind::Flag,"ferry-yes",1}};auto no=se;no.successors={5};auto no_end=end;no_end.then={{StoryAction::Kind::Flag,"ferry-no",1}};
        ask.choices={{"Yes","yes",2},{"No","no",4}};
        ManifestScene up;up.id="up";up.steps={look,ask,yes,yes_end,no,no_end};assert(story_scenes::declare("ferry",{up},why));
        for(unsigned selected=0;selected<2;++selected){
            message_status=0;choice_answer=selected;reward_flags.clear();
            assert(story_scenes::request("ferry","up"));test_tick(&cpu);assert(story_scenes::active()&&!story_scene_choice::active());
            const unsigned ends_at_start=scene_ends;  // (the new event told the demo backend: nothing hidden from before)
            test_tick(&cpu);poll=2;test_tick(&cpu);  // the demo plays to its end
            for(unsigned i=0;i<3&&!story_scene_choice::active();++i)test_tick(&cpu);
            assert(story_scene_choice::active()&&scene_ends==ends_at_start);  // between the demo and what follows: still the scene's
            Cpu frame{};frame.r[3]=kCamera;trim_hook(&frame);  // a camera frame with the demo's last shot held
            for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
            assert(!story_scenes::active()&&reward_flags.size()==1&&reward_flags[0]==(selected?"ferry-no":"ferry-yes"));
            assert(scene_ends>ends_at_start);  // the scenes ended: a room actor the demo hid is drawn again
        }
        story_scenes::register_demo_backend(story_scenes::DemoBackend{});
    }
    native_choice=false;

    // Music has a real owned callback; missing/failed hooks cannot silently award rewards.
    SceneStep music;music.kind=SceneStep::Kind::Music;music.cue="harbor";music.music_action="start";music.fade_frames=12;music.frames=1;
    s.id="music";s.steps={music,end};assert(story_scenes::declare("music-owner",{s},why));const auto before_music=finished;assert(story_scenes::request("music-owner","music"));test_tick(&cpu);assert(!story_scenes::active()&&finished==before_music);
    std::vector<story_scenes::MusicPhase> phases;std::vector<story_scenes::StopReason> reasons;bool music_restore=true;
    assert(story_scenes::register_music_hook("music-owner",[&](Cpu*,const std::string& cue,story_scenes::MusicPhase phase,unsigned fade,story_scenes::StopReason reason){assert(cue=="harbor"&&fade==12);phases.push_back(phase);reasons.push_back(reason);return phase!=story_scenes::MusicPhase::Restore||music_restore;}));
    assert(!story_scenes::register_music_hook("music-owner",[](Cpu*,const std::string&,story_scenes::MusicPhase,unsigned,story_scenes::StopReason){return true;}));
    assert(story_scenes::request("music-owner","music"));test_tick(&cpu);test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active()&&finished==before_music+1&&phases==std::vector<story_scenes::MusicPhase>({story_scenes::MusicPhase::Start,story_scenes::MusicPhase::Restore}));
    phases.clear();assert(story_scenes::request("music-owner","music"));test_tick(&cpu);test_tick(&cpu,true);assert(phases==std::vector<story_scenes::MusicPhase>({story_scenes::MusicPhase::Start,story_scenes::MusicPhase::Restore})&&reasons.back()==story_scenes::StopReason::Skipped);
    assert(story_scenes::request("music-owner","music"));test_tick(&cpu);story_scenes::abort();test_tick(&cpu);assert(reasons.back()==story_scenes::StopReason::Aborted&&!story_scenes::active());
    music_restore=false;const auto before_failed_music=finished;assert(story_scenes::request("music-owner","music"));test_tick(&cpu);test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active()&&finished==before_failed_music);music_restore=true;

    // Generic actors use their own native scene lease/path/clip contract, never resident offsets.
    fake_mod=true;SceneStep clip;clip.kind=SceneStep::Kind::Animation;clip.actor="sprite";clip.clip="talk";clip.blend_seconds=.2f;clip.loop=false;clip.frames=1;
    SceneStep walk;walk.kind=SceneStep::Kind::Walk;walk.actor="sprite";walk.frames=5;walk.speed=100;walk.loop=false;walk.walk_points={{0,0,0},{10,0,0}};
    s.id="sprite-scene";s.steps={clip,walk,end};assert(story_scenes::declare("mod",{s},why));const auto before_actor_rewards=finished;assert(story_scenes::request("mod",s.id));test_tick(&cpu);test_tick(&cpu);assert(actor_claims==1&&actor_animations==1&&actor_paths==1);test_tick(&cpu);assert(story_scenes::active());walk_finished=true;test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active()&&actor_releases==1&&finished==before_actor_rewards+1);
    assert(story_scenes::request("mod","sprite-scene"));test_tick(&cpu);test_tick(&cpu);const auto before_blocked=finished;for(unsigned n=0;n<8&&story_scenes::active();++n)test_tick(&cpu);assert(!story_scenes::active()&&actor_releases==2&&finished==before_blocked); // Blocked walk expires, no branch/end reward.
    auto missing_clip=clip;missing_clip.clip="missing";s.id="missing-clip";s.steps={missing_clip,end};assert(story_scenes::declare("mod",{s},why));const auto preflight_ends=end_calls,preflight_claims=actor_claims;assert(story_scenes::request("mod",s.id));test_tick(&cpu);assert(!story_scenes::active()&&end_calls==preflight_ends&&actor_claims==preflight_claims);
    assert(story_scenes::request("mod","sprite-scene"));test_tick(&cpu);uint8_t actor_state[story_scenes::kScratchBytes];std::memcpy(actor_state,mem::ptr(kScratch),sizeof(actor_state));const uint32_t saved_actor_lease=actor_lease;
    test_tick(&cpu);walk_finished=true;test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active());const auto before_actor_load_rewards=finished,before_actor_load_release=actor_releases;
    std::memcpy(mem::ptr(kScratch),actor_state,sizeof(actor_state));actor_lease=saved_actor_lease;st8(kPlay+0x5292,3);story_scenes::state_loaded();test_tick(&cpu);assert(!story_scenes::active()&&actor_releases==before_actor_load_release+1&&finished==before_actor_load_rewards);
    auto quest_walk=walk;quest_walk.quest_place="harbor-place";quest_walk.walk_points.clear();quest_walk.speed=1500;s.id="quest-walk";s.steps={quest_walk,end};assert(story_scenes::declare("mod",{s},why));
    bool far_place=false;story_scenes::set_place_resolver([&](Cpu*,const std::string& owner,const std::string& id)->std::optional<WorldPoint>{assert(owner=="mod"&&id=="harbor-place");return WorldPoint{far_place?20000.f:40.f,0,50};});st32(kActor+0x318,f32_as_u32(1040));assert(story_scenes::request("mod",s.id));test_tick(&cpu);assert(last_path.size()==2&&last_path[0].y==1040&&last_path[1].y==1040);walk_finished=true;test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active());
    far_place=true;const auto before_far_place_ends=end_calls;assert(story_scenes::request("mod",s.id));test_tick(&cpu);assert(!story_scenes::active()&&end_calls==before_far_place_ends);st32(kActor+0x318,0);
    fake_mod=false;

    // A full snapshot restores the music lease marker even after its host scene finished.
    assert(story_scenes::request("music-owner","music"));test_tick(&cpu);uint8_t music_state[story_scenes::kScratchBytes];std::memcpy(music_state,mem::ptr(kScratch),sizeof(music_state));test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active());const auto before_music_load_rewards=finished;
    std::memcpy(mem::ptr(kScratch),music_state,sizeof(music_state));st8(kPlay+0x5292,3);story_scenes::state_loaded();test_tick(&cpu);assert(!story_scenes::active()&&finished==before_music_load_rewards&&reasons.back()==story_scenes::StopReason::StateLoaded);
    s.id="throwing-music";s.steps={music,end};assert(story_scenes::declare("throwing-owner",{s},why));assert(story_scenes::register_music_hook("throwing-owner",[](Cpu*,const std::string&,story_scenes::MusicPhase,unsigned,story_scenes::StopReason)->bool{throw std::runtime_error("test hook");}));const auto before_throw_rewards=finished;assert(story_scenes::request("throwing-owner",s.id));test_tick(&cpu);assert(!story_scenes::active()&&finished==before_throw_rewards);

    // Restore owner A's guest snapshot while host owner B is active. Cleanup
    // must dispatch from restored SceneIndex, never stale host g_current.
    std::vector<std::pair<std::string,story_scenes::MusicPhase>> owner_music;
    std::vector<std::pair<std::string,story_scenes::StopReason>> owner_reasons;
    for(const std::string& owner:{std::string("restore-a"),std::string("restore-b")}){auto owned_music=music;owned_music.cue=owner;s.id="cross-owner";s.steps={owned_music,end};assert(story_scenes::declare(owner,{s},why));assert(story_scenes::register_music_hook(owner,[&,owner](Cpu*,const std::string& cue,story_scenes::MusicPhase phase,unsigned,story_scenes::StopReason reason){assert(cue==owner);owner_music.emplace_back(owner,phase);owner_reasons.emplace_back(owner,reason);return true;}));}
    assert(story_scenes::request("restore-a","cross-owner"));test_tick(&cpu);uint8_t owner_a_state[story_scenes::kScratchBytes];std::memcpy(owner_a_state,mem::ptr(kScratch),sizeof(owner_a_state));test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active());
    assert(story_scenes::request("restore-b","cross-owner"));test_tick(&cpu);assert(story_scenes::active());assert(owner_music.back()==std::make_pair(std::string("restore-b"),story_scenes::MusicPhase::Start));const unsigned before_cross_owner_rewards=finished;
    std::memcpy(mem::ptr(kScratch),owner_a_state,sizeof(owner_a_state));st8(kPlay+0x5292,3);story_scenes::state_loaded();test_tick(&cpu);assert(!story_scenes::active()&&finished==before_cross_owner_rewards);assert(owner_music.back()==std::make_pair(std::string("restore-a"),story_scenes::MusicPhase::Restore));assert(owner_reasons.back()==std::make_pair(std::string("restore-a"),story_scenes::StopReason::StateLoaded));

    // Sixteen different mods' queued scenes survive FIFO execution, and reload clears pending work.
    SceneStep short_wait;short_wait.kind=SceneStep::Kind::Wait;short_wait.frames=1;s.id="queued";s.steps={short_wait,end};
    for(unsigned n=0;n<17;++n)assert(story_scenes::declare("queue-"+std::to_string(n),{s},why));
    for(unsigned n=0;n<16;++n)assert(story_scenes::request("queue-"+std::to_string(n),"queued"));assert(!story_scenes::request("queue-16","queued"));assert(!story_scenes::request("queue-0","queued"));
    const auto before_queue=finished;for(unsigned n=0;n<50;++n)test_tick(&cpu);assert(finished==before_queue+16&&!story_scenes::active());
    for(unsigned n=0;n<16;++n)assert(story_scenes::request("queue-"+std::to_string(n),"queued"));test_tick(&cpu);story_scenes::state_loaded();test_tick(&cpu);for(unsigned n=0;n<50;++n)test_tick(&cpu);assert(finished==before_queue+16&&!story_scenes::active());
    // Native interruption clears later owners even when stage/room strings
    // stay identical, as with a same-room progress reload. Plus skip deliberately
    // retains the later owners; it is not a native-generation change.
    assert(story_scenes::request("queue-0","queued"));assert(story_scenes::request("queue-1","queued"));assert(story_scenes::request("queue-2","queued"));test_tick(&cpu);assert(story_scenes::active());const auto before_interrupt_rewards=finished;
    st8(kPlay+0x5292,1);test_tick(&cpu);assert(!story_scenes::active());st8(kPlay+0x5292,0);for(unsigned n=0;n<12;++n)test_tick(&cpu);assert(!story_scenes::active()&&finished==before_interrupt_rewards);
    assert(story_scenes::request("queue-0","queued"));assert(story_scenes::request("queue-1","queued"));assert(story_scenes::request("queue-2","queued"));test_tick(&cpu);assert(story_scenes::active());test_tick(&cpu,true);for(unsigned n=0;n<12;++n)test_tick(&cpu);assert(!story_scenes::active()&&finished==before_interrupt_rewards+2);
    // An instant particle step emits once at its copied world position. A
    // missing native bank aborts the scene before its end reward.
    SceneStep particle;particle.kind=SceneStep::Kind::Particle;particle.particle="auction-sparkle";
    particle.position={11,22,33};particle.particle_has_position=true;particle.particle_scale=1.5f;particle.particle_alpha=180;
    s.id="particle";s.steps={particle,end};assert(story_scenes::declare("mod",{s},why));
    const auto before_particle_rewards=finished;assert(story_scenes::request("mod","particle"));test_tick(&cpu);
    assert(particle_calls==1&&last_particle.position.x==11&&last_particle.position.y==22&&last_particle.position.z==33);
    test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active()&&finished==before_particle_rewards+1);
    particle_accept=false;assert(story_scenes::request("mod","particle"));test_tick(&cpu);
    assert(particle_calls==2&&!story_scenes::active()&&finished==before_particle_rewards+1);particle_accept=true;
    particle.actor="sprite";particle.particle_has_position=false;s.id="actor-particle";s.steps={particle,end};
    assert(story_scenes::declare("mod",{s},why));st32(kActor+4,33);st8(kActor+0x326,1);
    st32(kActor+0x314,f32_as_u32(45));st32(kActor+0x318,f32_as_u32(46));st32(kActor+0x31C,f32_as_u32(47));
    assert(story_scenes::request("mod","actor-particle"));test_tick(&cpu);
    assert(particle_calls==3&&last_particle.position.x==45&&last_particle.position.y==46&&last_particle.position.z==47);
    test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active());
    particle_identity=false;const auto before_stale_actor=particle_calls;
    assert(story_scenes::request("mod","actor-particle"));test_tick(&cpu);
    assert(!story_scenes::active()&&particle_calls==before_stale_actor);particle_identity=true;
    particle.particle="beacon-sparkle";particle.actor.clear();particle.particle_has_position=true;s.id="beacon-particle";s.steps={particle,end};assert(story_scenes::declare("mod",{s},why));const auto before_beacon=particle_calls;assert(story_scenes::request("mod","beacon-particle"));test_tick(&cpu);assert(particle_calls==before_beacon+1);test_tick(&cpu);test_tick(&cpu);assert(!story_scenes::active());
    // The curtain (demo fades). A demo's fade_out closes it at its frame (the picture fades to black while the demo
    // plays on); a stage change behind it ends the scene without a fade-in or the HUD; it opens with a demo's fade_in
    // after its hold, or, without one to come, a hold on the new stage and the game's own fade-in, then the HUD.
    {
        static uint32_t demo_frame=0xFFFFFFFFu;static int demo_poll=1;
        story_scenes::DemoBackend fake;
        fake.start=[](Cpu*,const demo_scene::Demo&,bool,std::function<uint32_t(const std::string&)>,std::string&){demo_frame=0xFFFFFFFFu;demo_poll=1;return true;};
        fake.poll=[](Cpu*,std::string&){return demo_poll;};
        fake.frame=[]{return demo_frame;};
        story_scenes::register_demo_backend(fake);
        const uint32_t graphics=0x101F4808;
        const auto black=[&]{return u32_as_f32(ld32(graphics+8))==1.f&&u32_as_f32(ld32(graphics+0xC))==0.f&&ld8(graphics+0x1F)==1;};
        const auto stage=[](const char* name){std::memset(mem::ptr(kPlay+0x5134),0,8);std::memcpy(mem::ptr(kPlay+0x5134),name,std::strlen(name));};
        SceneStep away;away.kind=SceneStep::Kind::Demo;away.frames=400;away.demo=demo_scene::Demo{};away.demo->frames=200;away.demo->fade_out=demo_scene::FadeOut{50,30};
        SceneStep arrive;arrive.kind=SceneStep::Kind::Demo;arrive.frames=400;arrive.demo=demo_scene::Demo{};arrive.demo->frames=200;arrive.demo->fade_in=demo_scene::FadeIn{20,10};
        SceneStep wait;wait.kind=SceneStep::Kind::Wait;wait.frames=40;
        SceneStep fin;fin.kind=SceneStep::Kind::End;
        ManifestScene fly;fly.id="fly";fly.steps={away,fin};ManifestScene land;land.id="land";land.steps={arrive,fin};ManifestScene late;late.id="late";late.steps={wait,arrive,fin};
        assert(story_scenes::declare("fades",{fly,land,late},why));
        // fade_out at frame 50 over 30 frames
        st8(kPlay+0x5C22,1);fade_rate=0;
        assert(story_scenes::request("fades","fly"));test_tick(&cpu);assert(story_scenes::active());
        demo_frame=49;test_tick(&cpu);assert(fade_rate==0);
        demo_frame=50;test_tick(&cpu);assert(std::fabs(fade_rate-1.f/30)<1e-6f);
        for(unsigned i=0;i<30;++i){++demo_frame;test_tick(&cpu);}
        assert(black());  // closed: held at black every step
        // the demo's code changes the stage: the scene ends without the picture or the HUD
        st8(kPlay+0x5140+12,1);for(unsigned i=0;i<60;++i){test_tick(&cpu);assert(black());}  // the change pending: no opening
        st8(kPlay+0x5140+12,0);
        stage("isle");test_tick(&cpu);
        assert(!story_scenes::active()&&std::fabs(fade_rate-1.f/30)<1e-6f&&ld8(kPlay+0x5C22)==0);
        st32(graphics+8,f32_as_u32(0.f));st32(graphics+0xC,f32_as_u32(-0.04f));  // the game's own fade-in on the new stage
        test_tick(&cpu);assert(black());  // held black over it
        for(unsigned i=0;i<15;++i){test_tick(&cpu);assert(black()&&fade_rate>0);}  // the light settles and Link takes his first steps (18)
        for(unsigned i=0;i<3&&fade_rate>0;++i)test_tick(&cpu);
        assert(std::fabs(fade_rate+1.f/28)<1e-6f&&ld8(kPlay+0x5C22)==0);  // opens over the game's 28 steps
        for(unsigned i=0;i<28;++i)test_tick(&cpu);
        assert(ld8(kPlay+0x5C22)==1);  // open: the HUD back
        // a demo with fade_in starts black and opens after its hold (10 frames) over its 20
        fade_rate=0;
        assert(story_scenes::request("fades","land"));test_tick(&cpu);assert(story_scenes::active()&&black());
        demo_frame=9;test_tick(&cpu);assert(fade_rate==0&&black());
        demo_frame=10;test_tick(&cpu);assert(std::fabs(fade_rate+1.f/20)<1e-6f);
        demo_poll=2;for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&ld8(kPlay+0x5C22)==1);
        // closed (fade_out, a stage change), then a scene whose fade_in demo comes later: the curtain waits for it past the hold
        stage("sea");assert(story_scenes::request("fades","fly"));test_tick(&cpu);
        demo_frame=50;test_tick(&cpu);for(unsigned i=0;i<30;++i)test_tick(&cpu);assert(black());
        stage("isle");test_tick(&cpu);assert(!story_scenes::active());
        assert(story_scenes::request("fades","late"));test_tick(&cpu);assert(story_scenes::active());
        for(unsigned i=0;i<45&&story_scenes::active();++i){test_tick(&cpu);assert(black()&&fade_rate>0);}  // past the 33 steps: waits for the demo
        demo_frame=10;for(unsigned i=0;i<5&&fade_rate>0;++i)test_tick(&cpu);
        assert(std::fabs(fade_rate+1.f/20)<1e-6f);  // opened by the demo's fade_in
        demo_poll=2;for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        // a stage change the moment the picture is black: the black lasts at least 30 steps, not only the settle
        stage("sea");assert(story_scenes::request("fades","fly"));test_tick(&cpu);demo_frame=50;test_tick(&cpu);
        for(unsigned i=0;i<30;++i)test_tick(&cpu);stage("isle");test_tick(&cpu);assert(!story_scenes::active());
        for(unsigned i=0;i<20;++i){test_tick(&cpu);assert(black()&&fade_rate>0);}  // past the settle: still black
        for(unsigned i=0;i<12&&fade_rate>0;++i)test_tick(&cpu);
        assert(std::fabs(fade_rate+1.f/28)<1e-6f);
        for(unsigned i=0;i<30;++i)test_tick(&cpu);
        // a fade_in demo that starts while the curtain opens: the picture is held at the level it reached (no dip, no
        // blink), and the demo's fade-in goes on from there
        stage("sea");assert(story_scenes::request("fades","fly"));test_tick(&cpu);demo_frame=50;test_tick(&cpu);
        for(unsigned i=0;i<30;++i)test_tick(&cpu);stage("isle");test_tick(&cpu);assert(!story_scenes::active());
        for(unsigned i=0;i<40&&fade_rate>0;++i)test_tick(&cpu);
        assert(fade_rate<0);test_tick(&cpu);  // opening
        st32(graphics+8,f32_as_u32(0.7f));st32(graphics+0xC,f32_as_u32(-1.f/28));  // the picture part way in
        assert(story_scenes::request("fades","land"));test_tick(&cpu);assert(story_scenes::active());
        for(unsigned i=0;i<5;++i){test_tick(&cpu);assert(u32_as_f32(ld32(graphics+8))==0.7f&&u32_as_f32(ld32(graphics+0xC))==0.f);}  // held there: no dip
        demo_frame=10;test_tick(&cpu);assert(std::fabs(u32_as_f32(ld32(graphics+0xC))+1.f/20)<1e-6f&&u32_as_f32(ld32(graphics+8))==0.7f);  // on from there
        demo_poll=2;for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        for(unsigned i=0;i<25;++i)test_tick(&cpu);
        // Link not yet on the new stage (his actor comes some steps after its first frame): the curtain waits for him and
        // his first steps (a quest step his execute sets starts a scene then), past the settle
        stage("sea");assert(story_scenes::request("fades","fly"));test_tick(&cpu);demo_frame=50;test_tick(&cpu);
        for(unsigned i=0;i<30;++i)test_tick(&cpu);
        const uint32_t link=ld32(kPlay+0x5B34);st32(kPlay+0x5B34,0);stage("isle");
        for(unsigned i=0;i<30;++i){test_tick(&cpu);assert(black()&&fade_rate>0);}
        st32(kPlay+0x5B34,link);
        for(unsigned i=0;i<17;++i){test_tick(&cpu);assert(fade_rate>0);}
        for(unsigned i=0;i<3&&fade_rate>0;++i)test_tick(&cpu);
        assert(std::fabs(fade_rate+1.f/28)<1e-6f);
        for(unsigned i=0;i<30;++i)test_tick(&cpu);
        // a loaded state has its own picture: the curtain goes
        stage("sea");assert(story_scenes::request("fades","fly"));test_tick(&cpu);demo_frame=50;test_tick(&cpu);
        story_scenes::state_loaded();for(unsigned i=0;i<5;++i)test_tick(&cpu);
        st32(graphics+8,f32_as_u32(0.5f));test_tick(&cpu);assert(u32_as_f32(ld32(graphics+8))==0.5f);  // no longer held
        stage("sea");story_scenes::register_demo_backend(story_scenes::DemoBackend{});
    }
    // A demo's music: cues started and stopped at their demo frames through the package's music hook; the cues it
    // started or stopped are restored at the scene's end; a package without a music hook can't start such a scene
    {
        static uint32_t demo_frame=0xFFFFFFFFu;static int demo_poll=1;
        story_scenes::DemoBackend fake;
        fake.start=[](Cpu*,const demo_scene::Demo&,bool,std::function<uint32_t(const std::string&)>,std::string&){demo_frame=0xFFFFFFFFu;demo_poll=1;return true;};
        fake.poll=[](Cpu*,std::string&){return demo_poll;};
        fake.frame=[]{return demo_frame;};
        story_scenes::register_demo_backend(fake);
        SceneStep played;played.kind=SceneStep::Kind::Demo;played.frames=400;played.demo=demo_scene::Demo{};played.demo->frames=300;
        played.demo->music={{100,"flight_up",true,0},{200,"flight_down",false,30}};
        SceneStep fin;fin.kind=SceneStep::Kind::End;ManifestScene arrival;arrival.id="arrival";arrival.steps={played,fin};
        assert(story_scenes::declare("demo-music",{arrival},why));
        assert(!story_scenes::request("demo-music","arrival")||(test_tick(&cpu),!story_scenes::active()));  // no music hook: refused
        std::vector<std::pair<std::string,story_scenes::MusicPhase>> heard;
        assert(story_scenes::register_music_hook("demo-music",[&](Cpu*,const std::string& cue,story_scenes::MusicPhase phase,unsigned fade,story_scenes::StopReason){assert(fade==(cue=="flight_down"?30u:0u));heard.push_back({cue,phase});return true;}));
        using P=story_scenes::MusicPhase;
        assert(story_scenes::request("demo-music","arrival"));test_tick(&cpu);assert(story_scenes::active());
        demo_frame=99;test_tick(&cpu);assert(heard.empty());
        demo_frame=100;test_tick(&cpu);assert(heard==(std::vector<std::pair<std::string,P>>{{"flight_up",P::Start}}));
        demo_frame=150;test_tick(&cpu);assert(heard.size()==1);
        demo_frame=210;test_tick(&cpu);assert(heard.size()==2&&heard[1]==std::make_pair(std::string("flight_down"),P::Stop));
        demo_poll=2;for(unsigned i=0;i<20&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&heard.size()==4&&heard[2]==std::make_pair(std::string("flight_up"),P::Restore)&&heard[3]==std::make_pair(std::string("flight_down"),P::Restore));  // once per cue it started or stopped
        // skipped before its first cue: nothing to restore
        heard.clear();assert(story_scenes::request("demo-music","arrival"));test_tick(&cpu);demo_frame=50;test_tick(&cpu);
        test_tick(&cpu,true);for(unsigned i=0;i<20&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&heard.empty());
        story_scenes::register_demo_backend(story_scenes::DemoBackend{});
    }
    // a shouted say line: {big} becomes the game's size tag (150 %), back to 100 % at its end
    {
        SceneStep shout=say;shout.text="{big}WREN!!";SceneStep fin;fin.kind=SceneStep::Kind::End;ManifestScene yell;yell.id="yell";yell.steps={shout,fin};
        assert(story_scenes::declare("shout",{yell},why));message_status=0;last_said.clear();
        assert(story_scenes::request("shout","yell"));test_tick(&cpu);test_tick(&cpu);
        assert(last_said==(std::u16string{0x0E,0,2,2,150}+u"WREN!!"+std::u16string{0x0E,0,2,2,100}));
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
    }
    // A demo's shakes: a jolt at its frame (StartShock), a quake from its frame for its frames (StartQuake, then
    // StopQuake), the game's own flags (-0x21: camera and rumble; without bit 0 with rumble off), up as the direction;
    // a quake still running when the demo ends is stopped
    {
        static uint32_t demo_frame=0xFFFFFFFFu;static int demo_poll=1;
        story_scenes::DemoBackend fake;
        fake.start=[](Cpu*,const demo_scene::Demo&,bool,std::function<uint32_t(const std::string&)>,std::string&){demo_frame=0xFFFFFFFFu;demo_poll=1;return true;};
        fake.poll=[](Cpu*,std::string&){return demo_poll;};
        fake.frame=[]{return demo_frame;};
        story_scenes::register_demo_backend(fake);
        SceneStep shaken;shaken.kind=SceneStep::Kind::Demo;shaken.frames=400;shaken.demo=demo_scene::Demo{};shaken.demo->frames=200;
        shaken.demo->shakes={{5,0,6,true},{10,20,3,false},{100,90,8,true}};
        shaken.demo->eye.keys={{0,{0,500,900}}};shaken.demo->target.keys={{0,{0,0,0}}};
        SceneStep fin;fin.kind=SceneStep::Kind::End;ManifestScene quake;quake.id="quake";quake.steps={shaken,fin};
        assert(story_scenes::declare("shakes",{quake},why));
        using V=VibrationCall;vibration_calls.clear();
        assert(story_scenes::request("shakes","quake"));test_tick(&cpu);assert(story_scenes::active()&&vibration_calls.empty());
        demo_frame=4;test_tick(&cpu);assert(vibration_calls.empty());
        demo_frame=5;test_tick(&cpu);assert(vibration_calls==std::vector<V>({{0x025CB374,6,0xFFFFFFDF}}));
        demo_frame=10;test_tick(&cpu);assert(vibration_calls.size()==2&&vibration_calls[1]==(V{0x025CB408,3,0xFFFFFFDE}));
        demo_frame=29;test_tick(&cpu);assert(vibration_calls.size()==2);
        // the camera's shake offsets on the demo camera's view (a demo with camera tracks): eye, centre, fovy, bank
        st32(kCamera+0x578+4,f32_as_u32(2.f));st32(kCamera+0x56C,f32_as_u32(-1.f));st32(kCamera+0x584,f32_as_u32(0.5f));st16(kCamera+0x588,100);
        st32(kLookE+4,f32_as_u32(10.f));st32(kLookC,f32_as_u32(3.f));st32(kLookF,f32_as_u32(60.f));st16(kCamera-0x248+0x100,7);
        test_tick(&cpu);assert(u32_as_f32(ld32(kLookE+4))==12.f&&u32_as_f32(ld32(kLookC))==2.f&&u32_as_f32(ld32(kLookF))==60.5f&&ld16(kCamera-0x248+0x100)==107);
        for(uint32_t o:{0x56Cu,0x570u,0x574u,0x578u,0x57Cu,0x580u,0x584u})st32(kCamera+o,0);st16(kCamera+0x588,0);
        demo_frame=30;test_tick(&cpu);assert(vibration_calls.size()==3&&vibration_calls[2]==(V{0x025CB610,0,0}));
        demo_frame=120;test_tick(&cpu);assert(vibration_calls.size()==4&&vibration_calls[3]==(V{0x025CB408,8,0xFFFFFFDF}));  // a frame later than its own: started at once
        demo_poll=2;test_tick(&cpu);assert(vibration_calls.size()==5&&vibration_calls[4].fn==0x025CB610);  // the demo ended: stopped
        for(unsigned i=0;i<10&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&vibration_calls.size()==5);  // stopped once
        // skipped while a quake runs: restore stops it
        vibration_calls.clear();assert(story_scenes::request("shakes","quake"));test_tick(&cpu);demo_frame=10;test_tick(&cpu);assert(vibration_calls.size()==2);
        test_tick(&cpu,true);for(unsigned i=0;i<10&&story_scenes::active();++i)test_tick(&cpu);
        assert(!story_scenes::active()&&vibration_calls.size()==3&&vibration_calls[2].fn==0x025CB610);
        story_scenes::register_demo_backend(story_scenes::DemoBackend{});
    }
    // a say line's voice: a tag voice goes in front of its text, an opening sound with the line (story_mail)
    {
        SceneStep hoho=say;hoho.voice={text_voice::Voice::Kind::Tag,259};SceneStep hoy=say;hoy.voice={text_voice::Voice::Kind::Opening,95};
        SceneStep fin;fin.kind=SceneStep::Kind::End;ManifestScene voiced;voiced.id="voiced";voiced.steps={hoho,fin};ManifestScene opened;opened.id="opened";opened.steps={hoy,fin};
        assert(story_scenes::declare("voices",{voiced,opened},why));
        message_status=0;last_said.clear();story_mail::last_opening=7;
        assert(story_scenes::request("voices","voiced"));test_tick(&cpu);test_tick(&cpu);
        assert(last_said.size()>4&&last_said[0]==0x0E&&last_said[1]==4&&last_said[2]==259&&last_said[3]==0&&story_mail::last_opening==0);
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
        message_status=0;last_said.clear();
        assert(story_scenes::request("voices","opened"));test_tick(&cpu);test_tick(&cpu);
        assert(!last_said.empty()&&last_said[0]!=0x0E&&story_mail::last_opening==95);
        for(unsigned i=0;i<40&&story_scenes::active();++i)test_tick(&cpu);
    }
    // A room scene whose demo failed is armed again for its next trigger, twice a room visit at most; a skipped one never
    {
        static int starts=0,poll_result=3;
        story_scenes::DemoBackend fake;
        fake.start=[](Cpu*,const demo_scene::Demo&,bool,std::function<uint32_t(const std::string&)>,std::string&){++starts;return true;};
        fake.poll=[](Cpu*,std::string& why){why="the game did not start the demo";return poll_result;};
        fake.frame=[]{return 0xFFFFFFFFu;};
        story_scenes::register_demo_backend(fake);
        SceneStep shown;shown.kind=SceneStep::Kind::Demo;shown.frames=100;shown.demo=demo_scene::Demo{};shown.demo->frames=60;
        SceneStep fin;fin.kind=SceneStep::Kind::End;
        ManifestScene meet;meet.id="meet";meet.trigger="room";meet.stage="sea";meet.room=7;meet.steps={shown,fin};
        assert(story_scenes::declare("rearm",{meet},why));
        std::memset(mem::ptr(kPlay+0x5134),0,8);std::memcpy(mem::ptr(kPlay+0x5134),"sea",3);st8(kPlay+0x5292,0);
        st8(kActor+0x326,7);
        for(unsigned i=0;i<60;++i)test_tick(&cpu);
        assert(starts==3&&!story_scenes::active());  // the first try and two more, then left for the next room visit
        st8(kActor+0x326,6);test_tick(&cpu);st8(kActor+0x326,7);  // a new room visit: armed again
        for(unsigned i=0;i<60;++i)test_tick(&cpu);
        assert(starts==6&&!story_scenes::active());
        // skipped: never armed again
        poll_result=1;st8(kActor+0x326,6);test_tick(&cpu);st8(kActor+0x326,7);test_tick(&cpu);test_tick(&cpu);assert(story_scenes::active()&&starts==7);
        test_tick(&cpu,true);for(unsigned i=0;i<60;++i)test_tick(&cpu);
        assert(starts==7&&!story_scenes::active());
        story_scenes::register_demo_backend(story_scenes::DemoBackend{});
    }
    std::puts("story scene native contract tests passed (synthetic memory)");
    return 0;
}
#endif
