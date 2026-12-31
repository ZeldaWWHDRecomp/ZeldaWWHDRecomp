// Tests only the host input boundary. No game binary or renderer is involved.
#include <SDL3/SDL.h>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>
#include "motion/motion.h"
#include "input.h"
#include "gfx/renderer.h"
#include "input_map.h"
#include "rumble.h"
#include "platform/input_sdl.h"
#include "platform/mouse_sdl.h"
#include "platform/window_focus.h"
#include "platform/pad_choice.h"
#include "platform/steam_overlay.h"
#include "mods/mods.h"
#include "platform/android_controller.h"
#include "overlay/binding_capture.h"
#include "overlay/settings_shortcut.h"
#include "overlay/toggle_guard.h"
#include "platform/keycodes.h"
#include "remote_pad/remote_pad.h"
#include "test_user_folder.h"
static int audioResets=0;
namespace audio {void flush(){++audioResets;}}
static int savedSlot=0, loadedSlot=0, saveRequests=0, loadRequests=0;
namespace ss { void request_save(int slot){savedSlot=slot;++saveRequests;} void request_load(int slot){loadedSlot=slot;++loadRequests;} void notice(const std::string&){} }
static int graphicsRequests=0; static char graphicsKey=0;
namespace render { uint64_t frame_count(){return 0;} Api active(){return Api::Vulkan;} }
namespace dsweep { uint32_t pad_buttons(uint64_t){return 0;} }
namespace gx2 { void checkpoint_vulkan_caches(){} void checkpoint_present_observer(){} }
namespace gfxvk { bool graphics_hotkey(char key,bool activate){if(activate){++graphicsRequests;graphicsKey=key;}return true;} }
namespace gfx { bool drc_window_wanted(){return true;} int plusPresses=0; void display_plus_pressed(){++plusPresses;} }  // display_modes.cpp: GamePad screen while paused
static bool mouseCamera=false, wheelOption=false;
namespace mods { double game_time(){return 0;} void filter_pad(input::PadState&){} bool mouse_camera(){return mouseCamera;} bool mouse_wheel_owned(){return wheelOption;} void mouse_button(int,bool){} void mouse_add(float,float){} void mouse_wheel(float){} void aim_stick_filter(input::PadState&){} }
namespace interp { void set_mode(int){} uint64_t logic_steps(){return 0;} double input_step_offset(){return 0.0;} }
namespace timebase { uint64_t now(){return 0;} }
namespace game_hooks { uint64_t link_steps(){return 0;} bool state_loaded(){return false;} }  // test scenario clock (input_sdl.cpp)
namespace test_aids { void set_origin_step(uint64_t){} void tick(double,bool){} }
namespace t60 { void test_scenario_time(double){} }
namespace ss { void test_origin_reseed(){} uint64_t test_scenario_paused(uint64_t){return 0;} }
static int lockOnResets=0,quickUseResets=0,quickUseFilters=0;static bool quickUsePending=false;
static input::PadState quickUseSample{};
namespace mods {
 void lock_on_reset(){++lockOnResets;}
 void quick_use_reset(){++quickUseResets;quickUsePending=false;}
 void quick_use_filter_pad(input::PadState& s){++quickUseFilters;quickUseSample=s;if(quickUsePending){s.buttons|=input::kX;quickUsePending=false;}}
 void fast_forward_reset(){} }  // mods: release required on focus loss
// the log lines, for the tests that check what the host says (--deck-gyro)
static std::vector<std::string> logLines;static bool keepLog=false;
void log_msg(const char* fmt,...){if(!keepLog)return;char b[1024];va_list a;va_start(a,fmt);vsnprintf(b,sizeof b,fmt,a);va_end(a);logLines.push_back(b);}
static int logCount(const char* part){int n=0;for(auto& l:logLines)if(l.find(part)!=std::string::npos)n++;return n;}
// settings overlay: closed (keys reach the game and its shortcuts as before); the game's text prompt
// (overlay/text_entry.h) shows while promptShown: overlay::key takes every key then, as the real one does
static bool promptShown=false;static int promptKeys=0;static std::string promptText;
static bool overlayOpen=false;static int escapeKeys=0;
// Matrix: real SDL routing and shared production guard; the overlay API is a lightweight model
// (no renderer/game). MENU112_BASELINE pairs the pre-fix router with its original F1 semantics.
static bool menuMatrix=false; static double keyClock=0; static overlay::ToggleGuard keyGuard;
static bool lastPointerTouch=false;
static int pointerEvents=0;
// Home / Select toggle overlayOpen in the input pump through the real SettingsShortcut (settings_shortcut.h)
static double shortcutClock=0;
// a port's controller shortcut (overlay/extensions.h) when platformShortcut: LB + RB + Select, once per
// press; the overlay keeps the inputs it took from the settings shortcut and reports the poll as taken
static bool platformShortcut=false,shortcutTook=false;static int platformShortcuts=0;
namespace screenshot { bool key_down(int); }
static std::vector<std::string> setupOffers;
namespace overlay { void test_pad_values(float*){} void offer_controller_setup(const std::string&,const std::string& name){setupOffers.push_back(name);} bool pointer_shortcut(int,bool){return false;} void set_open(bool open,OpenReason,KeyOrigin){overlayOpen=open;} void focus_lost(){}
 void poll_controller_shortcuts(const float* v){static SettingsShortcut sc;static bool latched=false;
  using namespace input_map;bool select=v[kPadOptions]>0.5f;
  if(platformShortcut&&v[kPadLB]>0.5f&&v[kPadRB]>0.5f&&select){if(!latched){latched=true;shortcutTook=true;++platformShortcuts;}}
  if(!select)latched=false;if(latched)select=false;
  const auto a=sc.poll(shortcutClock,select,v[input_map::kPadHome]>0.5f,overlayOpen);if(a!=SettingsShortcut::None)overlayOpen=a==SettingsShortcut::Open;}
 bool shortcut_took_input(){const bool took=shortcutTook;shortcutTook=false;return took;}
 // the real filter (settings_shortcut.h) on the test's clock: Select stays from the game while a hold could open Settings
 void hold_select_for_settings(uint64_t device,float* game){static std::map<uint64_t,SelectForGame> s;
  game[input_map::kPadOptions]=s[device].filter(shortcutClock,game[input_map::kPadOptions],!overlayOpen);}
 bool key(int code,bool down,bool repeat,int mods,KeyOrigin){
  if(code==kVK_Escape)++escapeKeys;
  if(promptShown){++promptKeys;return true;}
  if(!menuMatrix || (!overlayOpen && (code != kVK_F1 || mods))) {
   const int a = input_map::shortcut_for_key(input_map::current(), code, mods);
   if (a < 0) return false;
   if (down && !repeat) {
    if (a >= input_map::kSave1 && a <= input_map::kSave5) ss::request_save(a-input_map::kSave1+1);
    else if (a >= input_map::kLoad1 && a <= input_map::kLoad5) ss::request_load(a-input_map::kLoad1+1);
    else if (a == input_map::kPhoto) screenshot::key_down(code);
    else if (a >= input_map::kResolution && a <= input_map::kFXAA) {
     const char keys[] = {'R','O','M','N','6','8'};
     gfxvk::graphics_hotkey(keys[a-input_map::kResolution],true);
    }
   }
   return true;
  }
#ifdef MENU112_BASELINE
  const bool press=down&&!repeat;
#else
  const bool press=code==kVK_F1&&keyGuard.press(down,repeat,keyClock);
#endif
  if(code==kVK_F1&&!mods){if(press)overlayOpen=!overlayOpen;return true;}
  return overlayOpen;
 } bool is_open(){return overlayOpen;} bool blocks_input(){return promptShown||overlayOpen;}
 bool captures(){return promptShown||overlayOpen;}
 bool mouse_move(float,float,bool touch){lastPointerTouch=touch;++pointerEvents;return overlayOpen;}
 bool mouse_button(int,bool,bool touch){lastPointerTouch=touch;++pointerEvents;return overlayOpen;} bool mouse_wheel(float,float){return false;}
 bool text(const char*){return false;} void set_clipboard_text(const char*){} bool wants_text(){return false;} }
namespace text_entry { bool active(){return promptShown;} void text(const char* s){promptText+=s;} void preedit(const char*){} }
namespace hostui { void graphics_changed(){} }
// screenshot.h: the binding as the real one (keys bound to Screenshot take the key)
static int shots=0;
namespace screenshot { bool key_down(int code){for(int k:input_map::current().keys[input_map::kScreenshot])if(k==code){++shots;return true;}return false;} void poll_controller(const float*){} }
// The runtime reads the C runtime's environment (getenv). On Windows SDL_setenv_unsafe only
// changes the Win32 environment block, which the CRT copy does not see.
static void set_env(const char* name,const char* value){
#ifdef _WIN32
 _putenv_s(name,value?value:"");
#else
 if(value)setenv(name,value,1);else unsetenv(name);
#endif
}
static int menu_matrix(){
 menuMatrix=true;
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS));
 auto* tv=SDL_CreateWindow("TV",32,32,SDL_WINDOW_HIDDEN);
 auto* drc=SDL_CreateWindow("GamePad",32,32,SDL_WINDOW_HIDDEN);
 assert(tv&&drc);input::set_prompt_window(tv);
#ifndef MENU112_BASELINE
 input::set_gamepad_window(drc);
#endif
 auto reset=[](){overlayOpen=false;keyGuard=overlay::ToggleGuard{};keyClock+=1;};
 auto key=[&](SDL_Window* w,bool down,int slot=1,SDL_Keymod mods=SDL_KMOD_NONE){
  SDL_Event e{};e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.windowID=SDL_GetWindowID(w);
  e.key.scancode=SDL_Scancode(SDL_SCANCODE_F1+slot-1);e.key.mod=mods;input::handle_event(e);
 };
 auto focus=[&](){SDL_Event e{};e.type=SDL_EVENT_WINDOW_FOCUS_LOST;e.window.windowID=SDL_GetWindowID(tv);input::handle_event(e);
  e.type=SDL_EVENT_WINDOW_FOCUS_GAINED;e.window.windowID=SDL_GetWindowID(drc);input::handle_event(e);};
 auto result=[](const char* name){printf("%s: %s\n",name,overlayOpen?"open":"closed");};
 reset();key(tv,true);focus();result("focus after F1");assert(overlayOpen);
 reset();key(tv,true);keyClock+=.016;key(tv,true);result("duplicate F1 down on TV");
#ifdef MENU112_BASELINE
 assert(!overlayOpen);
#else
 assert(overlayOpen);
#endif
 reset();key(tv,true);keyClock+=.016;key(tv,false);focus();key(tv,true);result("F1 down/up/down on TV across focus");
#ifdef MENU112_BASELINE
 assert(!overlayOpen);
#else
 assert(overlayOpen);
#endif
 reset();key(tv,true);keyClock+=.016;focus();key(drc,true);result("duplicate F1 down on GamePad");assert(overlayOpen);
 reset();key(tv,true);key(tv,false);keyClock+=.016;focus();key(drc,true);result("F1 down/up/down with second down on GamePad");assert(overlayOpen);
#ifndef MENU112_BASELINE
 reset();key(tv,true);focus();key(drc,false);keyClock+=.2;key(tv,true);
 result("release on GamePad then deliberate F1 on TV");assert(!overlayOpen);
#endif
 reset();overlay::SettingsShortcut view;
 assert(view.poll(0,true,false,false)==overlay::SettingsShortcut::None);
 assert(view.poll(.5,true,false,false)==overlay::SettingsShortcut::Open);overlayOpen=true;focus();
 assert(view.poll(.6,false,false,true)==overlay::SettingsShortcut::None);result("View hold/release across focus");assert(overlayOpen);
 reset();for(int slot=1;slot<=5;++slot)key(drc,true,slot,SDL_KMOD_SHIFT);
 for(int slot=2;slot<=5;++slot)key(drc,true,slot);
 printf("GamePad save/load requests: %d/%d\n",saveRequests,loadRequests);
#ifdef MENU112_BASELINE
 assert(saveRequests==0&&loadRequests==0);
#else
 assert(saveRequests==5&&loadRequests==4);
#endif
 promptShown=true;int saved=saveRequests,loaded=loadRequests;
 key(drc,true,1,SDL_KMOD_SHIFT);key(drc,true,2);assert(saveRequests==saved&&loadRequests==loaded);promptShown=false;
 SDL_DestroyWindow(drc);SDL_DestroyWindow(tv);SDL_Quit();return 0;
}
// Two copies on one computer (platform/pad_choice.h): a copy with one chosen controller reads that one, in
// the background too, and ignores the others: their buttons, their motors. Two identical pads without a
// serial (SDL's virtual pads) wait for L + R on one. Nothing chosen: both pads, as before.
static int one_controller(){
 const auto userDir=std::filesystem::temp_directory_path()/"wwhd-input-sdl-test-one-controller";
 std::filesystem::create_directories(userDir);set_env("WWHD_USER_DIR",userDir.string().c_str());
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS));
 input::init();input_map::set_current(input_map::Mapping::defaults(),false);
 auto* tv=SDL_CreateWindow("TV",32,32,SDL_WINDOW_HIDDEN);assert(tv);input::set_prompt_window(tv);
 static std::atomic<Uint16> motor[2];
 SDL_JoystickID id[2];SDL_Joystick* pad[2];
 for(int i=0;i<2;i++){
  SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
  d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.name="one-controller pad";
  d.userdata=&motor[i];d.Rumble=[](void* u,Uint16 low,Uint16){*static_cast<std::atomic<Uint16>*>(u)=low;return true;};
  id[i]=SDL_AttachVirtualJoystick(&d);assert(id[i]);
 }
 auto poll=[&](){SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();return input::read();};
 poll();
 for(int i=0;i<2;i++){pad[i]=SDL_OpenJoystick(id[i]);assert(pad[i]);}
 auto button=[&](int i,SDL_GamepadButton b,bool down){assert(SDL_SetJoystickVirtualButton(pad[i],b,down));return poll();};
 auto pressed=[&]{float v[input_map::kPadCount];input::controller_values(v);return v[input_map::kPadA]>0.5f;};
 auto info=[&](int i){for(auto& c:input::controllers())if(c.id==id[i])return c;assert(!"listed");return input::ControllerInfo{};};
 // default: hidden window, no focus, background option off: nothing; on: both pads drive the game
 auto m=input_map::Mapping::defaults();m.background_controllers=true;input_map::set_current(m,false);
 button(0,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(pressed());button(0,SDL_GAMEPAD_BUTTON_SOUTH,false);
 button(1,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(pressed());button(1,SDL_GAMEPAD_BUTTON_SOUTH,false);
 assert(!pad_choice::restricted()&&!info(0).ignored&&!info(1).ignored);
 // one of two identical pads chosen by name: neither until L + R on one; the background option off
 m=input_map::Mapping::defaults();m.only_controller="one-controller pad";input_map::set_current(m,false);
 button(1,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(pad_choice::restricted()&&!pressed()&&info(0).ignored&&info(1).ignored&&info(1).held);
 button(1,SDL_GAMEPAD_BUTTON_SOUTH,false);
 button(1,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,true);button(1,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,true);
 button(1,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,false);button(1,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,false);
 assert(!info(1).ignored&&info(0).ignored);
 auto p=button(1,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(pressed()&&p.buttons!=0);  // in the background
 button(1,SDL_GAMEPAD_BUTTON_SOUTH,false);
 p=button(0,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(!pressed()&&p.buttons==0&&info(0).held);button(0,SDL_GAMEPAD_BUTTON_SOUTH,false);
 const uint8_t on[15]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
 rumble::set_enabled(true);rumble::gamepad_pattern(0,on,120);input::update();assert(motor[1]==0xFFFF&&motor[0]==0);
 // a session's pick (Play on this computer) wins over the setting, at once; its motor moves along
 pad_choice::set_session("name=one-controller pad",(uint64_t)id[0]);poll();poll();
 assert(!info(0).ignored&&info(1).ignored&&motor[0]==0xFFFF&&motor[1]==0);
 // the chosen pad goes: the other is not taken over
 SDL_CloseJoystick(pad[0]);SDL_DetachVirtualJoystick(id[0]);poll();
 p=button(1,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(!pressed()&&p.buttons==0);button(1,SDL_GAMEPAD_BUTTON_SOUTH,false);
 pad_choice::set_session("");input_map::set_current(input_map::Mapping::defaults(),false);poll();
 assert(!pad_choice::restricted());
 button(1,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(!pressed());  // default again: no focus, nothing
 rumble::gamepad_stop(0);
 SDL_CloseJoystick(pad[1]);SDL_DetachVirtualJoystick(id[1]);input::set_prompt_window(nullptr);SDL_DestroyWindow(tv);
 SDL_Quit();puts("input_sdl_test --one-controller: passed");
 return 0;
}
// Issue #267: "Controller input in the background". A hidden dummy-driver window never gets the keyboard
// focus, so the game is in the background here: a controller press reaches the game only with the option
// on. Keyboard and mouse are released on focus loss either way. Since #406 SDL reads the controllers always
// on desktop (the hint stays on) and the host applies the focus rule itself (platform/window_focus.h).
static int background_controllers(){
 // a scratch user folder: input::init() reads controls.json from it, never the player's
 const auto userDir=std::filesystem::temp_directory_path()/"wwhd-input-sdl-test-267";
 std::filesystem::create_directories(userDir);set_env("WWHD_USER_DIR",userDir.string().c_str());
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS));
 assert(!input_map::Mapping::defaults().background_controllers);  // off by default
 input::init();input_map::set_current(input_map::Mapping::defaults(),false);
 auto* tv=SDL_CreateWindow("TV",32,32,SDL_WINDOW_HIDDEN);assert(tv);input::set_prompt_window(tv);
 assert(SDL_GetKeyboardFocus()==nullptr);  // the game is in the background
 input::update();
 auto hint=[]{return std::string(SDL_GetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS)?SDL_GetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS):"(unset)");};
 assert(!input::background_controllers()&&hint()=="1");
 static std::atomic<Uint16> motor{0};
 SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
 d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.name="background #267 pad";
 d.Rumble=[](void*,Uint16 low,Uint16){motor=low;return true;};
 const SDL_JoystickID id=SDL_AttachVirtualJoystick(&d);assert(id);
 for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);
 auto* pad=SDL_OpenJoystick(id);assert(pad);
 auto poll=[&](){SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();return input::read();};
 auto south=[&](bool down){assert(SDL_SetJoystickVirtualButton(pad,SDL_GAMEPAD_BUTTON_SOUTH,down));return poll();};
 auto pressed=[&]{float v[input_map::kPadCount];input::controller_values(v);return v[input_map::kPadA]>0.5f;};
 auto focusLost=[&]{SDL_Event e{};e.type=SDL_EVENT_WINDOW_FOCUS_LOST;e.window.windowID=SDL_GetWindowID(tv);input::handle_event(e);};
 auto key=[&](bool down){SDL_Event e{};e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.windowID=SDL_GetWindowID(tv);e.key.scancode=SDL_SCANCODE_K;input::handle_event(e);};
 // keyboard (K = A) and the mouse camera's capture: released on focus loss, the option off and on alike
 mods::mouse_init(tv);mouseCamera=true;
 auto click=[&](bool down){SDL_Event e{};e.type=down?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP;e.button.windowID=SDL_GetWindowID(tv);e.button.which=1;e.button.button=SDL_BUTTON_LEFT;input::handle_event(e);};
 auto keyboardAndMouseReleased=[&]{
  key(true);assert(input::read().buttons&input::kA);
  click(true);click(false);assert(mods::mouse_captured());
  focusLost();bool held[256];input::held_keys(held);
  assert(!held[input_map::key_from_id("K")]&&!(input::read().buttons&input::kA)&&!mods::mouse_captured());
  key(false);
 };
 keyboardAndMouseReleased();
 // option off: the host drops the background press, and no rumble there
 assert(!pressed());south(true);assert(!pressed()&&poll().buttons==0);south(false);
 const uint8_t on[15]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
 rumble::set_enabled(true);rumble::gamepad_pattern(0,on,120);input::update();assert(motor==0);
 // option on (saved with the controls): applies at once, at run time
 auto m=input_map::Mapping::defaults();m.background_controllers=true;input_map::set_current(m,false);
 assert(input::background_controllers());
 input::update();assert(hint()=="1");
 auto p=south(true);assert(pressed()&&p.buttons!=0);
 printf("#267 background press with the option on: buttons=%08X (focus window: %s)\n",p.buttons,SDL_GetKeyboardFocus()?"yes":"none");
 focusLost();p=poll();assert(pressed()&&p.buttons!=0);  // focus loss leaves the controller alone
 input::update();assert(motor==0xFFFF);  // rumble keeps running in the background
 keyboardAndMouseReleased();assert(pressed());  // keyboard and mouse: unchanged
 south(false);assert(!pressed());
 // Settings never opens from a background controller press with the option on (overlay.cpp)
 assert(!overlay::controller_may_open_settings(false,true));
 assert(overlay::controller_may_open_settings(false,false)&&overlay::controller_may_open_settings(true,true));
 // off again: the drop comes back (SDL keeps reading; the host gate decides)
 input_map::set_current(input_map::Mapping::defaults(),false);input::update();assert(hint()=="1");
 south(true);assert(!pressed());south(false);
 input::update();assert(motor==0);
 mouseCamera=false;rumble::gamepad_stop(0);
 SDL_CloseJoystick(pad);SDL_DetachVirtualJoystick(id);input::set_prompt_window(nullptr);SDL_DestroyWindow(tv);
 SDL_Quit();puts("input_sdl_test --background: option default off, background controller presses and rumble only with it on, keyboard and mouse released on focus loss either way: passed");
 return 0;
}
// Issue #406: controllers keep driving the game while the GamePad window (not only the TV window) has the
// focus; another window that is not the game's counts as the background. The dummy driver gives a window
// the keyboard focus when it is shown (SDL_ShowWindow without a driver ShowWindow), so the focus really
// moves between the windows here, with SDL's own focus-lost / focus-gained events.
static int focus_rule(){
 using window_focus::Front;
 // the rule itself (window_focus.h): which windows count, the option, keyboard and mouse
 static_assert(window_focus::controllers(Front::TV,false)&&window_focus::controllers(Front::GamePad,false));
 static_assert(!window_focus::controllers(Front::None,false)&&window_focus::controllers(Front::None,true));
 static_assert(window_focus::controllers(Front::NoWindows,false));
 static_assert(window_focus::keyboard_and_mouse(Front::TV)&&window_focus::keyboard_and_mouse(Front::GamePad));
 static_assert(!window_focus::keyboard_and_mouse(Front::None)&&!window_focus::keyboard_and_mouse(Front::NoWindows));
 const auto userDir=std::filesystem::temp_directory_path()/"wwhd-input-sdl-test-406";
 std::filesystem::create_directories(userDir);set_env("WWHD_USER_DIR",userDir.string().c_str());
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS));
 input::init();input_map::set_current(input_map::Mapping::defaults(),false);
 assert(window_focus::front(nullptr,nullptr)==Front::NoWindows);
 auto* tv=SDL_CreateWindow("TV",32,32,SDL_WINDOW_HIDDEN);
 auto* drc=SDL_CreateWindow("GamePad",32,32,SDL_WINDOW_HIDDEN);
 auto* other=SDL_CreateWindow("not the game's",32,32,SDL_WINDOW_HIDDEN);  // stands for another app in front
 assert(tv&&drc&&other);input::set_prompt_window(tv);input::set_gamepad_window(drc);
 static std::atomic<Uint16> motor{0};
 SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
 d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.name="focus #406 pad";
 d.Rumble=[](void*,Uint16 low,Uint16){motor=low;return true;};
 const SDL_JoystickID id=SDL_AttachVirtualJoystick(&d);assert(id);
 auto pump=[&]{SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();};
 pump();
 auto* pad=SDL_OpenJoystick(id);assert(pad);
 auto front=[&]{return window_focus::front(tv,drc);};
 auto pressA=[&](){  // the south face button
  assert(SDL_SetJoystickVirtualButton(pad,SDL_GAMEPAD_BUTTON_SOUTH,true));pump();
  const bool down=input::read().buttons!=0;  // (the south face button: Wii U B or A by the face layout)
  float v[input_map::kPadCount];input::controller_values(v);assert((v[input_map::kPadA]>0.5f)==down);  // Settings sees the same
  assert(SDL_SetJoystickVirtualButton(pad,SDL_GAMEPAD_BUTTON_SOUTH,false));pump();assert(input::read().buttons==0);
  return down;
 };
 auto stick=[&](){SDL_SetJoystickVirtualAxis(pad,SDL_GAMEPAD_AXIS_LEFTX,32767);pump();const float lx=input::read().lx;
  SDL_SetJoystickVirtualAxis(pad,SDL_GAMEPAD_AXIS_LEFTX,0);pump();return lx>0.9f;};
 auto key=[&](SDL_Window* w,bool down){SDL_Event e{};e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.windowID=SDL_GetWindowID(w);e.key.scancode=SDL_SCANCODE_K;input::handle_event(e);};
 auto keyHeld=[&]{bool held[256];input::held_keys(held);return held[input_map::key_from_id("K")];};
 const uint8_t on[15]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
 rumble::set_enabled(true);rumble::gamepad_pattern(0,on,120);
 auto report=[&](const char* what,bool a){printf("#406 %-46s front=%-8s press %s, window_focused=%d, motor=%s\n",what,
  front()==Front::TV?"TV":front()==Front::GamePad?"GamePad":front()==Front::None?"none":"no-wins",a?"reaches the game":"dropped",
  (int)input::window_focused(),motor?"on":"off");};
 // nothing shown: the game is in the background, option off
 assert(front()==Front::None);bool a=pressA();input::update();report("no game window focused, option off:",a);
 assert(!a&&!stick()&&!input::window_focused()&&motor==0);
 // the TV window takes the focus
 SDL_ShowWindow(tv);pump();assert(front()==Front::TV);
 a=pressA();input::update();report("TV window focused, option off:",a);assert(a&&stick()&&input::window_focused()&&motor==0xFFFF);
 key(tv,true);assert(keyHeld()&&(input::read().buttons&input::kA));
 // a click on the GamePad window: the focus moves to it (TV focus lost, GamePad focus gained)
 SDL_ShowWindow(drc);pump();assert(SDL_GetKeyboardFocus()==drc&&front()==Front::GamePad);
 assert(!keyHeld()&&!(input::read().buttons&input::kA));  // keyboard: released by the TV's focus loss, as before
 a=pressA();input::update();report("GamePad window focused, option off:",a);
 assert(a&&stick()&&input::window_focused()&&motor==0xFFFF);  // the controller (and rumble) keep working
 key(drc,true);assert(keyHeld());key(drc,false);  // keys typed into the GamePad window still play, as before
 // another window that is not the game's takes the focus: background, option off
 SDL_ShowWindow(other);pump();assert(SDL_GetKeyboardFocus()==other&&front()==Front::None);
 assert(!keyHeld());
 a=pressA();input::update();report("another window focused, option off:",a);assert(!a&&!stick()&&!input::window_focused()&&motor==0);
 // option on: controllers (and rumble) play in the background; keyboard and mouse still do not count as focused
 auto m=input_map::Mapping::defaults();m.background_controllers=true;input_map::set_current(m,false);
 a=pressA();input::update();report("another window focused, option on:",a);assert(a&&stick()&&!input::window_focused()&&motor==0xFFFF);
 assert(!input::gameplay_focused());
 // Windows (issue #406): after the click, the window system has the GamePad window in front while SDL's
 // keyboard focus stayed empty. The controller follows the window system (SDL's own filter dropped it here).
 input_map::set_current(input_map::Mapping::defaults(),false);
 SDL_HideWindow(other);SDL_HideWindow(drc);SDL_HideWindow(tv);pump();assert(SDL_GetKeyboardFocus()==nullptr&&front()==Front::None);
 window_focus::test_set_os_foreground(drc);pump();assert(SDL_GetKeyboardFocus()==nullptr&&front()==Front::GamePad);
 a=pressA();input::update();report("OS: GamePad in front, SDL focus empty, off:",a);assert(a&&stick()&&input::window_focused()&&motor==0xFFFF);
 window_focus::test_set_os_foreground(other);pump();assert(front()==Front::None);  // another program's window
 a=pressA();input::update();report("OS: another window in front, option off:",a);assert(!a&&!input::window_focused()&&motor==0);
 window_focus::test_set_os_foreground(nullptr);
 // back to the GamePad window with the option on, then off again
 input_map::set_current(m,false);pump();assert(front()==Front::None);
 SDL_ShowWindow(drc);pump();assert(front()==Front::GamePad);
 input_map::set_current(input_map::Mapping::defaults(),false);
 a=pressA();input::update();report("GamePad window focused again, option off:",a);assert(a&&motor==0xFFFF);
 // Select (Back) and Settings: the game gets Minus for a tap, on release; a hold opens Settings without it; and
 // the tap that closes Settings doesn't reach the game either (input_sdl.cpp, overlay::hold_select_for_settings)
 auto back=[&](bool down){assert(SDL_SetJoystickVirtualButton(pad,SDL_GAMEPAD_BUTTON_BACK,down));pump();
  return (input::read().buttons&input::kMinus)!=0;};
 auto later=[&](double s){shortcutClock+=s;pump();return (input::read().buttons&input::kMinus)!=0;};
 overlayOpen=false;
 assert(!back(true)&&!later(0.2));       // a tap: nothing while held
 assert(back(false));                     // ... Minus on release
 assert(!later(0.2));                     // ... for a moment only
 assert(!back(true)&&!later(0.3)&&!later(0.3)&&overlayOpen);  // a hold: Settings opens, the game never sees Minus
 assert(!back(false)&&!later(0.2));
 assert(!back(true)&&!overlayOpen);       // the closing tap (Settings closes on the press) ...
 assert(!later(0.05)&&!back(false)&&!later(0.05)&&!later(0.2));  // ... gives the game no Minus
 printf("#527 Select: tap -> Minus on release; hold -> Settings, no Minus; closing tap -> no Minus: passed\n");
 rumble::gamepad_stop(0);input::update();assert(motor==0);rumble::reset();
 SDL_CloseJoystick(pad);SDL_DetachVirtualJoystick(id);input::set_gamepad_window(nullptr);input::set_prompt_window(nullptr);
 SDL_DestroyWindow(other);SDL_DestroyWindow(drc);SDL_DestroyWindow(tv);SDL_Quit();
 puts("input_sdl_test --focus: controllers work while the TV or the GamePad window is focused, not while another window is "
      "(only with Controller input in the background on); keyboard follows the focus as before: passed");
 return 0;
}
static int gamecube_preset() {
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");
 SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
 assert(SDL_Init(SDL_INIT_EVENTS|SDL_INIT_VIDEO));input::init();input::release_keys();
 auto m=input_map::Mapping::defaults();input_map::apply_gamecube(m);input_map::set_current(m,false);
 SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
 d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=6;d.nbuttons=12;d.vendor_id=0x057e;d.product_id=0x0337;
 d.name="GameCube WUP-028 synthetic";
 auto id=SDL_AttachVirtualJoystick(&d);assert(id);
 char guid[33]{};SDL_GUIDToString(SDL_GetGamepadGUIDForID(id),guid,sizeof guid);
 // SDL HIDAPI WUP-028 physical button order, independent of printed button labels.
 std::string mapping=std::string(guid)+",GC fixture,a:b0,b:b2,x:b1,y:b3,dpleft:b4,dpright:b5,dpdown:b6,dpup:b7,start:b8,rightshoulder:b9,misc3:b11,misc4:b10,leftx:a0,lefty:a1~,rightx:a2,righty:a3~,lefttrigger:a4,righttrigger:a5,type:gamecube,hint:!SDL_GAMECONTROLLER_USE_GAMECUBE_LABELS:=1,";
 assert(SDL_AddGamepadMapping(mapping.c_str())>=0);
 for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);
 auto* joy=SDL_OpenJoystick(id);assert(joy);
 auto poll=[&](){SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();return input::read();};
 SDL_SetJoystickVirtualAxis(joy,4,-32768);SDL_SetJoystickVirtualAxis(joy,5,-32768);poll();
 const int buttons[]={0,1,2,3,9,11,10};
 const uint32_t bits[]={input::kA,input::kB,input::kX,input::kY,input::kR,input::kZL,input::kZR};
 for(int i=0;i<7;++i){SDL_SetJoystickVirtualButton(joy,buttons[i],true);assert(poll().buttons==bits[i]);SDL_SetJoystickVirtualButton(joy,buttons[i],false);assert(poll().buttons==0);}
 // The settings keyboard and menu use the exact same physical A/B as gameplay.
 assert(input_map::face_input(input_map::kA)==input_map::kPadA);
 assert(input_map::face_input(input_map::kB)==input_map::kPadX);
 SDL_SetJoystickVirtualAxis(joy,4,-17000);assert(!(poll().buttons&input::kZL));
 SDL_SetJoystickVirtualAxis(joy,4,-15000);assert(poll().buttons==input::kZL);
 SDL_SetJoystickVirtualAxis(joy,4,-32768);poll();
 SDL_SetJoystickVirtualAxis(joy,2,32767);assert(poll().rx>.99f);
 SDL_SetJoystickVirtualAxis(joy,2,0);poll();
 SDL_SetJoystickVirtualButton(joy,8,true);assert(poll().buttons==0);
 SDL_SetJoystickVirtualButton(joy,8,false);assert(poll().buttons==input::kPlus);SDL_Delay(110);assert(poll().buttons==0);
 SDL_SetJoystickVirtualButton(joy,8,true);poll();SDL_SetJoystickVirtualButton(joy,7,true);
 assert(poll().buttons==input::kStickR);
 SDL_SetJoystickVirtualButton(joy,8,false);assert(poll().buttons==0);
 SDL_SetJoystickVirtualButton(joy,7,false);assert(poll().buttons==0);
 // Home reaches the host shortcut before gameplay evaluation, even on a pad without Home.
 SDL_SetJoystickVirtualButton(joy,8,true);poll();SDL_SetJoystickVirtualButton(joy,5,true);
 poll();assert(overlayOpen);
 SDL_SetJoystickVirtualButton(joy,8,false);SDL_SetJoystickVirtualButton(joy,5,false);poll();overlayOpen=false;poll();
 assert(input::read().buttons==0);
 // Per-pad custom bindings survive polling / Automatic; shared GameCube mapping stays separate.
 m=input_map::current();int index=input_map::ensure_profile(m,guid,d.name);
 auto view=input_map::view_for(m,index);input_map::set_pad_binding(view,input_map::kA,input_map::kPadY);
 input_map::store_view(m,view,index);input_map::set_current(m,false);
 SDL_SetJoystickVirtualButton(joy,3,true);assert(poll().buttons&input::kA);
 SDL_SetJoystickVirtualButton(joy,3,false);poll();
 std::puts("GameCube SDL physical faces, Z, dual triggers, camera, Start/chords, Settings, confirm/back and custom profile passed");
 return 0;
}

static int gamecube_auto_prompts() {
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");
 SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
 assert(SDL_Init(SDL_INIT_EVENTS|SDL_INIT_VIDEO));input::init();input::release_keys();
 auto m=input_map::Mapping::defaults();input_map::set_face_auto(m,true);input_map::set_current(m,false);
 assert(!input_map::gamecube_pad());
 set_env("WWHD_TEST_VIRTUAL_GAMEPAD_DETECTION","1");
 SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
 d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=6;d.nbuttons=12;d.vendor_id=0x057e;d.product_id=0x0337;
 d.name="GameCube WUP-028 automatic fixture";
 auto id=SDL_AttachVirtualJoystick(&d);assert(id);
 char guid[33]{};SDL_GUIDToString(SDL_GetGamepadGUIDForID(id),guid,sizeof guid);
 std::string mapping=std::string(guid)+",GC automatic fixture,a:b0,b:b2,x:b1,y:b3,dpleft:b4,dpright:b5,dpdown:b6,dpup:b7,start:b8,rightshoulder:b9,misc3:b11,misc4:b10,leftx:a0,lefty:a1~,rightx:a2,righty:a3~,lefttrigger:a4,righttrigger:a5,type:gamecube,hint:!SDL_GAMECONTROLLER_USE_GAMECUBE_LABELS:=1,";
 assert(SDL_AddGamepadMapping(mapping.c_str())>=0);
 for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);
 assert(input_map::gamecube_pad());
 auto current=input_map::current();
 assert(current.prompts==input_map::Mapping::Prompts::kAuto&&current.controllers.size()==1);
 const int profile=input_map::profile_index(current,guid,d.name);assert(profile>=0);
 const auto view=input_map::view_for(current,profile);
 assert(view.preset.gamecube);
 assert(view.pad[input_map::kA]==input_map::kPadA);
 assert(view.pad[input_map::kB]==input_map::kPadX);
 assert(view.pad[input_map::kX]==input_map::kPadB);
 assert(input_map::prompt_style(view,input_map::PadFamily::kNintendo).face==input_map::FaceStyle::kGameCube);
 SDL_DetachVirtualJoystick(id);
 for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);
 set_env("WWHD_TEST_VIRTUAL_GAMEPAD_DETECTION",nullptr);
 assert(!input_map::gamecube_pad());
 assert(input_map::prompt_style(input_map::Mapping::defaults(),input_map::PadFamily::kXbox).face==input_map::FaceStyle::kXbox);
 SDL_Quit();
 std::puts("SDL GameCube detection selects GameCube prompts under Automatic and creates the matching per-pad layout profile: passed");
 return 0;
}

// Issue #566: the Steam Deck under Steam Input. Steam hides the Deck's built-in controller (28DE:1205) from
// games and gives them its virtual pad (28DE:11FF), which has no gyro. The host takes the Deck off Steam's
// ignore list (the other entries stay) and opens it next to the virtual pad for its gyro only: its buttons
// never reach the game (no double presses), it never rumbles, it is not listed as a controller; without the
// virtual pad it is the normal controller; WWHD_DECK_GYRO=0 is the behaviour before. SDL virtual joysticks
// with the Deck's and Steam's IDs stand in for the two devices (the real Deck path is Linux).
static int deck_gyro(){
 const auto userDir=std::filesystem::temp_directory_path()/"wwhd-input-sdl-test-566";
 std::filesystem::create_directories(userDir);set_env("WWHD_USER_DIR",userDir.string().c_str());
 keepLog=true;
 // before SDL_Init: Steam's ignore list loses the Deck only; SDL's HIDAPI Steam Deck driver on
 const char* steamList="0x28de/0x1205,0x28de/0x1142,0x054c/0x0ce6";
 auto sdlValue=[](const char* name){const char* h=SDL_GetHint(name);return std::string(h?h:"(unset)");};
 set_env("WWHD_DECK_GYRO",nullptr);
 set_env("SDL_GAMECONTROLLER_IGNORE_DEVICES",steamList);SDL_setenv_unsafe("SDL_GAMECONTROLLER_IGNORE_DEVICES",steamList,1);  // as Steam starts the game
 input::prepare_deck_gyro(false);  // not a Deck: nothing changes
 assert(sdlValue("SDL_GAMECONTROLLER_IGNORE_DEVICES")==steamList&&sdlValue(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK)=="(unset)");
 set_env("WWHD_DECK_GYRO","0");input::prepare_deck_gyro(true);  // WWHD_DECK_GYRO=0: nothing changes
 assert(sdlValue("SDL_GAMECONTROLLER_IGNORE_DEVICES")==steamList&&sdlValue(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK)=="(unset)");
 set_env("WWHD_DECK_GYRO",nullptr);input::prepare_deck_gyro(true);
 assert(sdlValue("SDL_GAMECONTROLLER_IGNORE_DEVICES")=="0x28de/0x1142,0x054c/0x0ce6");
 assert(std::string(SDL_getenv_unsafe("SDL_GAMECONTROLLER_IGNORE_DEVICES"))=="0x28de/0x1142,0x054c/0x0ce6");  // SDL reads it there too
 assert(sdlValue(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK)=="1");
 assert(logCount("taken off Steam's controller ignore list")==1);
 SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK,"0",SDL_HINT_OVERRIDE);  // no real Deck in this test
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS));
 input::init();
 auto m=input_map::Mapping::defaults();m.background_controllers=true;input_map::set_current(m,false);  // a hidden window has no focus
 auto* tv=SDL_CreateWindow("TV",32,32,SDL_WINDOW_HIDDEN);assert(tv);input::set_prompt_window(tv);
 motion::Settings gyro;gyro.source=motion::kController;motion::set_settings(gyro);
 // the two devices
 static std::atomic<int> deckSensors{-1};static std::atomic<Uint16> deckMotor{0},steamMotor{0};
 SDL_VirtualJoystickSensorDesc sensors[2]={{SDL_SENSOR_GYRO,250.f},{SDL_SENSOR_ACCEL,250.f}};
 auto attachDeck=[&]{
  SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
  d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.name="Steam Deck";
  d.vendor_id=0x28DE;d.product_id=0x1205;d.nsensors=2;d.sensors=sensors;
  d.SetSensorsEnabled=[](void*,bool on){deckSensors=on;return true;};
  d.Rumble=[](void*,Uint16 low,Uint16){deckMotor=low;return true;};
  const SDL_JoystickID id=SDL_AttachVirtualJoystick(&d);assert(id);return id;};
 auto attachSteam=[&]{
  SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
  d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.name="Steam Virtual Gamepad";
  d.vendor_id=0x28DE;d.product_id=0x11FF;
  d.Rumble=[](void*,Uint16 low,Uint16){steamMotor=low;return true;};
  const SDL_JoystickID id=SDL_AttachVirtualJoystick(&d);assert(id);return id;};
 auto poll=[&]{SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();return input::read();};
 auto listed=[&](SDL_JoystickID id){for(auto& c:input::controllers())if(c.id==id)return true;return false;};
 auto pressedA=[&]{float v[input_map::kPadCount];input::controller_values(v);return v[input_map::kPadA]>0.5f;};
 // the Deck first (as at boot), then Steam's virtual pad: the Deck turns sensor-only
 const SDL_JoystickID deckId=attachDeck();poll();
 auto* deck=SDL_OpenJoystick(deckId);assert(deck);
 assert(listed(deckId)&&deckSensors==1);  // alone it is the normal controller, its sensors on
 SDL_JoystickID steamId=attachSteam();poll();poll();
 auto* steam=SDL_OpenJoystick(steamId);assert(steam);
 assert(listed(steamId)&&!listed(deckId)&&input::controllers().size()==1);
 assert(logCount("becomes a sensor-only device")==1&&logCount("built-in controller opened for its gyro only")==1);
 assert(deckSensors==1);  // opened again as a sensor-only device: its sensors on
 // buttons: the Deck's never reach the game (Steam's virtual pad already has them)
 auto press=[&](SDL_Joystick* j,SDL_GamepadButton b,bool down){assert(SDL_SetJoystickVirtualButton(j,b,down));return poll();};
 auto p=press(deck,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(!pressedA()&&p.buttons==0);
 assert(SDL_SetJoystickVirtualAxis(deck,SDL_GAMEPAD_AXIS_LEFTX,32767)&&SDL_SetJoystickVirtualAxis(deck,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,32767));
 p=poll();assert(p.lx==0&&p.buttons==0);
 assert(SDL_SetJoystickVirtualAxis(deck,SDL_GAMEPAD_AXIS_LEFTX,0)&&SDL_SetJoystickVirtualAxis(deck,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,0));
 press(deck,SDL_GAMEPAD_BUTTON_SOUTH,false);
 p=press(steam,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(pressedA()&&p.buttons!=0);
 // the same physical press arrives on both (Steam passes it on): one press, not two
 p=press(deck,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(pressedA()&&p.buttons!=0);
 press(steam,SDL_GAMEPAD_BUTTON_SOUTH,false);p=press(deck,SDL_GAMEPAD_BUTTON_SOUTH,false);assert(!pressedA()&&p.buttons==0);
 // rumble: Steam's virtual pad only
 const uint8_t on[15]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
 rumble::set_enabled(true);rumble::gamepad_pattern(0,on,120);poll();
 assert(steamMotor==0xFFFF&&deckMotor==0);
 rumble::gamepad_stop(0);poll();assert(steamMotor==0);
 // the gyro: the Deck's samples drive Controller gyro (Steam's virtual pad has none); one line says so
 const float rest[3]={0,0,0},turn[3]={0,1.f,0},g[3]={0,9.81f,0};
 Uint64 t=1000000;
 for(int i=0;i<200;i++){
  SDL_SendJoystickVirtualSensorData(deck,SDL_SENSOR_ACCEL,t,g,3);
  SDL_SendJoystickVirtualSensorData(deck,SDL_SENSOR_GYRO,t,i<150?rest:turn,3);t+=4000000;
  poll();
 }
 printf("#566 gyro status: %s\n",motion::status().c_str());
 assert(motion::status().rfind("Receiving motion",0)==0);
 assert(logCount("Controller gyro reads the built-in controller")==1);
 assert(motion::gyro_controllers()==1);
 // Steam Input goes away (Steam closed): the Deck is the normal controller again, its buttons count
 SDL_CloseJoystick(steam);SDL_DetachVirtualJoystick(steamId);poll();poll();
 assert(listed(deckId)&&input::controllers().size()==1&&logCount("becomes the normal controller")==1);
 p=press(deck,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(pressedA()&&p.buttons!=0);press(deck,SDL_GAMEPAD_BUTTON_SOUTH,false);
 // and back
 steamId=attachSteam();poll();poll();steam=SDL_OpenJoystick(steamId);assert(steam);
 assert(listed(steamId)&&!listed(deckId)&&logCount("becomes a sensor-only device")==2);
 p=press(deck,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(!pressedA()&&p.buttons==0);press(deck,SDL_GAMEPAD_BUTTON_SOUTH,false);
 // no fallback line: the Deck showed up
 assert(logCount("did not show up")==0);
 // WWHD_DECK_GYRO=0 (the behaviour before #566): a Deck that SDL sees is a controller like any other
 set_env("WWHD_DECK_GYRO","0");input::prepare_deck_gyro(true);
 SDL_CloseJoystick(deck);SDL_DetachVirtualJoystick(deckId);poll();
 const SDL_JoystickID deck2=attachDeck();poll();poll();deck=SDL_OpenJoystick(deck2);assert(deck);
 assert(listed(deck2)&&listed(steamId)&&input::controllers().size()==2);
 p=press(deck,SDL_GAMEPAD_BUTTON_SOUTH,true);assert(pressedA());press(deck,SDL_GAMEPAD_BUTTON_SOUTH,false);
 set_env("WWHD_DECK_GYRO",nullptr);
 SDL_CloseJoystick(deck);SDL_DetachVirtualJoystick(deck2);SDL_CloseJoystick(steam);SDL_DetachVirtualJoystick(steamId);poll();
 motion::set_settings(motion::Settings{});input::set_prompt_window(nullptr);SDL_DestroyWindow(tv);
 SDL_Quit();keepLog=false;
 puts("input_sdl_test --deck-gyro: Steam's ignore list without the Deck (others kept), the Deck sensor-only next to Steam Input's virtual pad "
      "(no buttons, sticks, triggers or rumble from it, not listed), its gyro drives Controller gyro, normal controller without Steam Input, WWHD_DECK_GYRO=0 as before: passed");
 return 0;
}
// Issue #757: Steam's menus over the game in Gaming Mode (Steam Deck). gamescope keeps the game window
// focused while the Steam menu, the Quick Access menu or the overlay has the input; it says so on its root
// window (GAMESCOPE_FOCUSED_APP / GAMESCOPE_FOCUSED_APP_GFX, platform/steam_overlay.h). The controllers
// pause then like in the background (with Controller input in the background off), held inputs are let go,
// and the press still held when the menu closes stays Steam's until released.
// Issue #757 follow-up: in Steam's Gaming Mode the Home / Guide button is Steam's (Steam on a Steam Deck) and
// Steam lets it through to the game, where it opened Settings over Steam's menu. Controls > "Home / Guide
// button" (Automatic) sets it aside there; Gaming Mode is the environment gaming_mode.h reads (simulated).
// the phone GamePad (remote_pad.h), stubbed: what input_sdl.cpp asks of it
namespace remote_pad {
Pad g_stub;bool g_host_stub=false;float g_rumble_stub=-1;
void set_host_supported(){g_host_stub=true;}
void start_from_env(){}
Pad pad(){return g_stub;}
void pad_values(const Input& in,float* v){std::fill(v,v+input_map::kPadCount,0.f);if(in.buttons&kA)v[input_map::kPadA]=1;}
void rumble(float level){g_rumble_stub=level;}
}
static int phone_test(){
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS));
 input::init();input_map::set_current(input_map::Mapping::defaults(),false);
#ifdef _WIN32
 assert(!remote_pad::g_host_stub);  // the Windows server is a stub, so the option stays off there
#else
 assert(remote_pad::g_host_stub);
#endif
 auto pump=[]{input::update();return input::read();};
 auto phone=[]{for(auto& c:input::controllers())if(c.id==remote_pad::kDeviceId)return std::optional<input::ControllerInfo>(c);return std::optional<input::ControllerInfo>();};
 auto s=pump();assert(!phone()&&!s.touch&&s.buttons==0);
 assert(remote_pad::g_rumble_stub==0.f);  // driven every update (still: the game asked for nothing)
 auto& p=remote_pad::g_stub;
 p.connected=true;p.input.controller=true;p.input.buttons=remote_pad::kA;
 p.input.touch=true;p.input.tx=.25f;p.input.ty=.75f;
 p.info.name="Test Pad";p.info.faces={"Button A","Button B","Button X","Button Y"};
 s=pump();
 const auto c=phone();
 assert(c&&c->name==remote_pad::kControllerName&&c->values.size()==size_t(input_map::kPadCount)&&c->values[input_map::kPadA]==1.f);
 assert(s.buttons==input::kB);  // the bottom face button, by position (the shared bindings)
 assert(s.touch&&s.tx==.25f&&s.ty==.75f);
 // the setup offer: on the first press after it connects, once per connection, while it is due
 assert((setupOffers==std::vector<std::string>{remote_pad::kControllerName}));
 p.input.buttons=0;pump();p.input.buttons=remote_pad::kA;pump();assert(setupOffers.size()==1);
 auto reconnect=[&]{const auto kept=p;p=remote_pad::Pad{};s=pump();assert(!phone()&&!s.touch&&s.buttons==0);p=kept;};
 reconnect();p.input.buttons=0;pump();assert(setupOffers.size()==1);p.input.buttons=remote_pad::kA;pump();assert(setupOffers.size()==2);
 auto m=input_map::Mapping::defaults();m.setup_declined={input_map::controller_key("",remote_pad::kControllerName)};input_map::set_current(m,false);
 reconnect();s=pump();assert(setupOffers.size()==2&&s.buttons==input::kB);
 input_map::set_current(input_map::Mapping::defaults(),false);
 // Steam's menu has the input (Gaming Mode), background option off: the phone's buttons, touch, rumble and
 // gyro let go (its samples come from the server thread: fed here as remote_pad.cpp does)
 const uint8_t on[15]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
 rumble::set_enabled(true);rumble::gamepad_pattern(0,on,120);
 motion::Settings gyro;gyro.source=motion::kDevice;motion::set_settings(gyro);
 auto turned=[t=uint64_t(0)]()mutable{motion::vpad(false);
  for(int i=0;i<10;i++){const float g[3]={0,3,0},a[3]={0,9.81f,0};motion::remote_sample(t+=10000000,g,a,0);}
  const auto v=motion::vpad(false);return v.gyro.x!=0||v.gyro.y!=0||v.gyro.z!=0;};
 pump();assert(turned()&&remote_pad::g_rumble_stub>0);
 steam_overlay::test_set_focus(steam_overlay::Focus{true,769,769});s=pump();
 assert(phone()&&phone()->values[input_map::kPadA]==0.f&&s.buttons==0&&!s.touch);
 assert(!turned());assert(remote_pad::g_rumble_stub==0.f);
 steam_overlay::test_set_focus(steam_overlay::Focus{});p.input.buttons=0;pump();p.input.buttons=remote_pad::kA;s=pump();
 assert(phone()->values[input_map::kPadA]==1.f&&s.buttons==input::kB&&s.touch);
 assert(turned()&&remote_pad::g_rumble_stub>0);
 m=input_map::Mapping::defaults();m.background_controllers=true;input_map::set_current(m,false);
 steam_overlay::test_set_focus(steam_overlay::Focus{true,769,769});s=pump();assert(s.buttons==input::kB&&s.touch);
 assert(turned()&&remote_pad::g_rumble_stub>0);
 steam_overlay::test_set_focus(steam_overlay::Focus{});input_map::set_current(input_map::Mapping::defaults(),false);
 rumble::gamepad_stop(0);pump();rumble::reset();motion::set_settings(motion::Settings{});
 p=remote_pad::Pad{};s=pump();
 assert(!phone()&&!s.touch&&s.buttons==0);
 puts("phone GamePad: listed, buttons, touch, rumble, the setup offer once per connection, paused under Steam's menu (gyro and rumble too)");
 return 0;
}
static int home_button_test(){
 for(const char* v:{"XDG_CURRENT_DESKTOP","WAYLAND_DISPLAY","GAMESCOPE_WAYLAND_DISPLAY","WINE_HOST_XDG_CURRENT_DESKTOP"})set_env(v,nullptr);
 const auto userDir=std::filesystem::temp_directory_path()/"wwhd-input-sdl-test-757-home";
 std::filesystem::create_directories(userDir);set_env("WWHD_USER_DIR",userDir.string().c_str());
 keepLog=true;logLines.clear();
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS));
 input::init();input_map::set_current(input_map::Mapping::defaults(),false);
 SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
 d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.name="Steam Virtual Gamepad";
 d.vendor_id=0x28DE;d.product_id=0x11FF;
 const SDL_JoystickID id=SDL_AttachVirtualJoystick(&d);assert(id);
 auto pump=[&]{SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();return input::read();};
 pump();auto* pad=SDL_OpenJoystick(id);assert(pad);pump();
 auto button=[&](SDL_GamepadButton b,bool down){assert(SDL_SetJoystickVirtualButton(pad,b,down));return pump();};
 auto home=[&]{float v[input_map::kPadCount];input::host_controller_values(v);return v[input_map::kPadHome];};
 // a Home press (down, then up): whether it changed the menu
 auto press=[&]{const bool before=overlayOpen;button(SDL_GAMEPAD_BUTTON_GUIDE,true);const bool held=home()>0.5f;
  button(SDL_GAMEPAD_BUTTON_GUIDE,false);return std::make_pair(overlayOpen!=before,held);};
 using H=input_map::Mapping::HomeButton;
 auto choose=[](H h){auto m=input_map::Mapping::defaults();m.home_button=h;input_map::set_current(m,false);};
 // a desktop (Automatic): Home opens and closes Settings, as before
 overlayOpen=false;
 auto r=press();assert(r.first&&r.second&&overlayOpen);r=press();assert(r.first&&!overlayOpen);
 assert(logCount("Home / Guide button")==0);  // nothing to say on a desktop
 // Steam's Gaming Mode (Automatic): the button is set aside, the menu stays closed, the game doesn't see it
 set_env("XDG_CURRENT_DESKTOP","gamescope");
 r=press();assert(!r.first&&!r.second&&!overlayOpen);
 assert(logCount("Home / Guide button ignored")==1&&logCount("Steam's Gaming Mode")==1);
 r=press();assert(!r.first&&logCount("Home / Guide button ignored")==1);  // logged once
 // Settings is still there: held Select (View) opens it, a press closes it
 button(SDL_GAMEPAD_BUTTON_BACK,true);shortcutClock+=0.6;pump();assert(overlayOpen);
 button(SDL_GAMEPAD_BUTTON_BACK,false);button(SDL_GAMEPAD_BUTTON_BACK,true);assert(!overlayOpen);
 button(SDL_GAMEPAD_BUTTON_BACK,false);shortcutClock+=0.2;pump();
 // Proton in Gaming Mode: Wine's prefixed desktop name or gamescope's Wayland display alone count too
 set_env("XDG_CURRENT_DESKTOP",nullptr);set_env("GAMESCOPE_WAYLAND_DISPLAY","gamescope-0");
 r=press();assert(!r.first&&!r.second);
 // On: read in Gaming Mode too
 choose(H::kOn);
 r=press();assert(r.first&&r.second&&overlayOpen);r=press();assert(r.first&&!overlayOpen);
 assert(logCount("Home / Guide button read (On)")==1);
 // Off: never read, on a desktop either
 set_env("GAMESCOPE_WAYLAND_DISPLAY",nullptr);choose(H::kOff);
 r=press();assert(!r.first&&!r.second&&!overlayOpen);
 // Automatic on the desktop again: read
 choose(H::kAuto);
 r=press();assert(r.first&&r.second&&overlayOpen);r=press();assert(r.first&&!overlayOpen);
 SDL_CloseJoystick(pad);assert(SDL_DetachVirtualJoystick(id));pump();
 input_map::set_current(input_map::Mapping::defaults(),false);
 std::error_code ec;std::filesystem::remove_all(userDir,ec);
 puts("Home / Guide button: read on a desktop, set aside in Steam's Gaming Mode (Automatic), On / Off, held Select still opens Settings: passed");
 return 0;
}
static int steam_overlay_test(){
 using steam_overlay::Focus;using steam_overlay::steam_has_input;
 // the decision (steam_overlay.h)
 constexpr uint32_t game=3127458921u;  // a non-Steam shortcut's app id
 static_assert(!steam_has_input(Focus{}));                                      // not gamescope
 static_assert(!steam_has_input(Focus{true,0,0}));                              // gamescope, nothing focused yet / nested without Steam
 static_assert(!steam_has_input(Focus{true,game,game}));                        // the game has the input
 static_assert(steam_has_input(Focus{true,769,769}));                           // the Steam menu / Home: Steam's window in front
 static_assert(steam_has_input(Focus{true,769,game}));                          // Quick Access menu / overlay over the game
 static_assert(steam_has_input(Focus{true,0,game}));                            // an overlay window without an app id has the input
 static_assert(!steam_has_input(Focus{false,769,game}));                        // not a gamescope root: ignored
 // the rule (window_focus.h): Steam's menu counts as the background
 using window_focus::Front;
 static_assert(window_focus::controllers(Front::TV,false,false)&&!window_focus::controllers(Front::TV,false,true));
 static_assert(!window_focus::controllers(Front::GamePad,false,true)&&!window_focus::controllers(Front::NoWindows,false,true));
 static_assert(window_focus::controllers(Front::TV,true,true)&&window_focus::controllers(Front::None,true,true));  // option on: keeps playing
 static_assert(window_focus::controllers(Front::TV,false));  // the two-argument form as before (#406)
 // gamescope's root window as properties (a mocked X server): missing, empty and set
 std::map<std::string,std::vector<uint32_t>> root;
 auto reader=[&](const char* name)->std::optional<std::vector<uint32_t>>{auto i=root.find(name);if(i==root.end())return std::nullopt;return i->second;};
 assert(!steam_overlay::read_focus(reader).gamescope);  // a desktop X server: no gamescope root
 root["GAMESCOPE_FOCUSED_APP"]={769};  // without GAMESCOPE_FOCUSABLE_APPS it is not gamescope's root (the game's own Xwayland)
 assert(!steam_has_input(steam_overlay::read_focus(reader)));
 root["GAMESCOPE_FOCUSABLE_APPS"]={769,game};root["GAMESCOPE_FOCUSED_APP"]={game};root["GAMESCOPE_FOCUSED_APP_GFX"]={game};
 Focus f=steam_overlay::read_focus(reader);assert(f.gamescope&&f.app==game&&f.app_gfx==game&&!steam_has_input(f));
 root["GAMESCOPE_FOCUSED_APP"]={769};assert(steam_has_input(steam_overlay::read_focus(reader)));         // Quick Access menu
 root["GAMESCOPE_FOCUSED_APP"]={};assert(steam_has_input(steam_overlay::read_focus(reader)));            // empty: gamescope wrote 0 items
 root["GAMESCOPE_FOCUSED_APP"]={769};root["GAMESCOPE_FOCUSED_APP_GFX"]={769};assert(steam_has_input(steam_overlay::read_focus(reader)));  // Steam menu
 root.erase("GAMESCOPE_FOCUSED_APP");root.erase("GAMESCOPE_FOCUSED_APP_GFX");assert(!steam_has_input(steam_overlay::read_focus(reader)));  // gamescope without Steam (nested)
 // where to look, and when
 assert((steam_overlay::candidate_displays(nullptr,":1")==std::vector<std::string>{":1",":0",":2"}));
 assert((steam_overlay::candidate_displays(":5",":0")==std::vector<std::string>{":5",":0",":1",":2"}));
 assert((steam_overlay::candidate_displays("",nullptr)==std::vector<std::string>{":0",":1",":2"}));
 assert(steam_overlay::wanted(true,nullptr)&&steam_overlay::wanted(true,"1")&&!steam_overlay::wanted(true,"0")&&!steam_overlay::wanted(true,"off"));
 assert(!steam_overlay::wanted(false,nullptr));
 // the host: a focused TV window and a controller, while gamescope's answer changes
 const auto userDir=std::filesystem::temp_directory_path()/"wwhd-input-sdl-test-757";
 std::filesystem::create_directories(userDir);set_env("WWHD_USER_DIR",userDir.string().c_str());
 keepLog=true;logLines.clear();
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS));
 input::init();input_map::set_current(input_map::Mapping::defaults(),false);
 auto* tv=SDL_CreateWindow("TV",32,32,SDL_WINDOW_HIDDEN);assert(tv);input::set_prompt_window(tv);
 static std::atomic<Uint16> motor{0};
 SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
 d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.name="Steam Virtual Gamepad";
 d.vendor_id=0x28DE;d.product_id=0x11FF;
 d.Rumble=[](void*,Uint16 low,Uint16){motor=low;return true;};
 const SDL_JoystickID id=SDL_AttachVirtualJoystick(&d);assert(id);
 auto pump=[&]{SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();return input::read();};
 pump();auto* pad=SDL_OpenJoystick(id);assert(pad);
 SDL_ShowWindow(tv);pump();assert(window_focus::front(tv,nullptr)==Front::TV);
 auto aValue=[&]{float v[input_map::kPadCount];input::controller_values(v);return v[input_map::kPadA];};
 auto button=[&](SDL_GamepadButton b,bool down){assert(SDL_SetJoystickVirtualButton(pad,b,down));return pump();};
 const Focus playing{true,game,game},qam{true,769,game},steamMenu{true,769,769};
 steam_overlay::test_set_focus(playing);
 // the game has the input: presses, sticks and rumble reach it
 auto p=button(SDL_GAMEPAD_BUTTON_SOUTH,true);assert(p.buttons!=0&&aValue()>0.5f);
 const uint8_t on[15]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
 rumble::set_enabled(true);rumble::gamepad_pattern(0,on,120);pump();assert(motor==0xFFFF);
 // the Quick Access menu opens while A is held: A lets go at once, the stick and the motor stop, one log line
 steam_overlay::test_set_focus(qam);p=pump();
 assert(p.buttons==0&&aValue()==0&&motor==0&&input::window_focused());  // the window keeps its focus (keyboard as before)
 assert(logCount("[input] Steam overlay open: controller input paused")==1);
 assert(SDL_SetJoystickVirtualAxis(pad,SDL_GAMEPAD_AXIS_LEFTX,32767));p=pump();assert(p.lx==0);
 assert(SDL_SetJoystickVirtualAxis(pad,SDL_GAMEPAD_AXIS_LEFTX,0));
 button(SDL_GAMEPAD_BUTTON_SOUTH,false);p=button(SDL_GAMEPAD_BUTTON_EAST,true);assert(p.buttons==0);  // navigating Steam's menu
 // ... and closes with B still held: B stays Steam's until it is released, then presses reach the game again
 steam_overlay::test_set_focus(playing);p=pump();
 assert(logCount("[input] Steam overlay closed: controller input resumed")==1);
 assert(p.buttons==0);p=pump();assert(p.buttons==0);
 p=button(SDL_GAMEPAD_BUTTON_EAST,false);assert(p.buttons==0);
 p=button(SDL_GAMEPAD_BUTTON_EAST,true);assert(p.buttons!=0);button(SDL_GAMEPAD_BUTTON_EAST,false);
 pump();assert(motor==0xFFFF);  // the game's rumble is back
 p=button(SDL_GAMEPAD_BUTTON_SOUTH,true);assert(p.buttons!=0&&aValue()>0.5f);button(SDL_GAMEPAD_BUTTON_SOUTH,false);
 // the Steam menu (Home button): the same
 steam_overlay::test_set_focus(steamMenu);p=button(SDL_GAMEPAD_BUTTON_SOUTH,true);assert(p.buttons==0&&aValue()==0);
 assert(logCount("Steam overlay open: controller input paused")==2);
 button(SDL_GAMEPAD_BUTTON_SOUTH,false);steam_overlay::test_set_focus(playing);pump();p=button(SDL_GAMEPAD_BUTTON_SOUTH,true);
 assert(p.buttons!=0&&logCount("Steam overlay closed: controller input resumed")==2);button(SDL_GAMEPAD_BUTTON_SOUTH,false);
 // Controller input in the background on: the controller keeps playing under Steam's menus (the option says so)
 auto m=input_map::Mapping::defaults();m.background_controllers=true;input_map::set_current(m,false);pump();
 steam_overlay::test_set_focus(qam);p=button(SDL_GAMEPAD_BUTTON_SOUTH,true);assert(p.buttons!=0);
 assert(logCount("Steam overlay open: controller input continues (Controller input in the background is on)")==1);
 button(SDL_GAMEPAD_BUTTON_SOUTH,false);steam_overlay::test_set_focus(playing);pump();
 input_map::set_current(input_map::Mapping::defaults(),false);pump();
 // no gamescope at all (desktop): nothing changes
 steam_overlay::test_set_focus(Focus{});p=button(SDL_GAMEPAD_BUTTON_SOUTH,true);assert(p.buttons!=0);button(SDL_GAMEPAD_BUTTON_SOUTH,false);
 printf("#757 log:\n");for(auto& l:logLines)if(l.find("Steam overlay")!=std::string::npos)printf("  %s\n",l.c_str());
 rumble::gamepad_stop(0);pump();rumble::reset();
 SDL_CloseJoystick(pad);SDL_DetachVirtualJoystick(id);input::set_prompt_window(nullptr);SDL_DestroyWindow(tv);SDL_Quit();keepLog=false;
 puts("input_sdl_test --steam-overlay: gamescope's focus properties decide; Steam's menu / Quick Access menu pause the controllers "
      "(held inputs let go, rumble stops, the press that closed it stays Steam's), resume after; background option and desktops as before: passed");
 return 0;
}
int main(int argc,char** argv){
 use_test_user_folder("input_sdl_test");
 // Physical controllers stay out (a plugged-in WUP-028 reaches SDL through libusb): only the virtual pads count.
 for(const char* backend:{SDL_HINT_JOYSTICK_HIDAPI,SDL_HINT_JOYSTICK_RAWINPUT,SDL_HINT_XINPUT_ENABLED,SDL_HINT_JOYSTICK_WGI,
  SDL_HINT_JOYSTICK_GAMEINPUT,SDL_HINT_JOYSTICK_DIRECTINPUT,SDL_HINT_JOYSTICK_MFI,SDL_HINT_JOYSTICK_IOKIT})SDL_SetHint(backend,"0");
 if(argc>1&&std::string(argv[1])=="--gamecube")return gamecube_preset();
 if(argc>1&&std::string(argv[1])=="--gamecube-auto")return gamecube_auto_prompts();
 if(argc>1&&std::string(argv[1])=="--menu-matrix")return menu_matrix();
 if(argc>1&&std::string(argv[1])=="--background")return background_controllers();
 if(argc>1&&std::string(argv[1])=="--one-controller")return one_controller();
 if(argc>1&&std::string(argv[1])=="--focus")return focus_rule();
 if(argc>1&&std::string(argv[1])=="--deck-gyro")return deck_gyro();
 if(argc>1&&std::string(argv[1])=="--steam-overlay")return steam_overlay_test();
 if(argc>1&&std::string(argv[1])=="--home-button")return home_button_test();
 if(argc>1&&std::string(argv[1])=="--phone")return phone_test();
 SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");
 assert(SDL_Init(SDL_INIT_EVENTS|SDL_INIT_VIDEO));
 SDL_Event device{};device.type=SDL_EVENT_AUDIO_DEVICE_REMOVED;device.adevice.recording=false;
 input::handle_event(device);assert(audioResets==1);
 device.adevice.recording=true;input::handle_event(device);assert(audioResets==1);
 device.adevice.recording=false;device.type=SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED;input::handle_event(device);assert(audioResets==2);
 input::init();input_map::set_current(input_map::Mapping::defaults(),false);
 auto key=[](SDL_Scancode code,bool down){SDL_Event e{};e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.scancode=code;input::handle_event(e);};
 key(SDL_SCANCODE_K,true);assert(input::read().buttons&input::kA);
 key(SDL_SCANCODE_K,false);assert(!(input::read().buttons&input::kA));
 key(SDL_SCANCODE_W,true);assert(input::read().ly==1);
 key(SDL_SCANCODE_D,true);assert(input::read().lx>0.7f&&input::read().lx<0.71f);
 key(SDL_SCANCODE_LSHIFT,true);assert(input::read().buttons&input::kZL);
 assert(input::read().lx>0.7f&&input::read().lx<0.71f);  // issue #626: Left Shift is ZL, not the slow walk (unbound)
 {
  // issue #626: the slow walk held on its key: the full-tilt keyboard diagonal walks at the share (30 %)
  auto slow=input_map::Mapping::defaults();slow.keys[input_map::kSlowWalk]={input_map::key_from_id("G"),input_map::kNoKey};
  input_map::set_current(slow,false);assert(input_map::slow_walk_share()==0.3f);
  key(SDL_SCANCODE_G,true);auto p=input::read();
  assert(std::abs(std::sqrt(p.lx*p.lx+p.ly*p.ly)-0.3f)<1e-4f&&std::abs(p.lx-p.ly)<1e-6f&&(p.virt&input::kVirtSlowWalk));
  slow.slow_walk_share=0.6f;input_map::set_current(slow,false);p=input::read();
  assert(std::abs(std::sqrt(p.lx*p.lx+p.ly*p.ly)-0.6f)<1e-4f);
  key(SDL_SCANCODE_G,false);p=input::read();assert(std::abs(std::sqrt(p.lx*p.lx+p.ly*p.ly)-1.0f)<1e-4f);
  input_map::set_current(input_map::Mapping::defaults(),false);
 }
 const int resetsBeforeFocus=lockOnResets;
 quickUsePending=true;const int focusResets=quickUseResets;
 SDL_Event focus{};focus.type=SDL_EVENT_WINDOW_FOCUS_LOST;input::handle_event(focus);assert(input::read().buttons==0&&input::read().lx==0);
 assert(lockOnResets==resetsBeforeFocus+1);
 assert(quickUseResets>focusResets&&!quickUsePending);
 auto map=input_map::Mapping::defaults();map.keys[input_map::kA]={input_map::key_from_id("J"),input_map::kNoKey};map.keys[input_map::kB]={input_map::kNoKey,input_map::kNoKey};input_map::set_current(map,false);
 key(SDL_SCANCODE_J,true);assert(input::read().buttons==input::kA);
 input::set_touch(true,0.25f,0.75f);auto pad=input::read();assert(pad.touch&&pad.tx==0.25f&&pad.ty==0.75f);
 // A tap on Android's second screen between game reads reaches VPAD once. Other polls can't take it.
 input::end_gamepad_touch();
 assert(!input::read().touch);
 pad=input::read_vpad();assert(pad.touch&&pad.tx==0.25f&&pad.ty==0.75f);
 assert(!input::read_vpad().touch);
 // A sampled drag ends immediately, and a cancelled or interrupted tap leaves nothing behind.
 input::set_touch(true,0.1f,0.2f);assert(input::read_vpad().touch);
 input::set_touch(true,0.3f,0.4f);input::end_gamepad_touch();assert(!input::read_vpad().touch);
 input::set_touch(true,0.1f,0.2f);input::set_touch(false,0,0);assert(!input::read_vpad().touch);
 input::set_pro_controller(true);assert(input::pro_controller());input::set_pro_controller(false);
 bool held[256];input::held_keys(held);assert(held[input_map::key_from_id("J")]);
 quickUsePending=true;const int releaseResets=quickUseResets;
 input::set_touch(true,0.1f,0.2f);input::end_gamepad_touch();
 input::release_keys();input::held_keys(held);assert(!held[input_map::key_from_id("J")]);
 assert(quickUseResets>releaseResets&&!quickUsePending);
 assert(!input::read_vpad().touch);
 // The quick-use filter sees the final mapped pad and can synthesize a button only for gameplay.
 key(SDL_SCANCODE_J,true);quickUsePending=true;auto quickPad=input::read();
 assert(quickUseSample.buttons==input::kA&&(quickPad.buttons&(input::kA|input::kX))==(input::kA|input::kX));
 int filters=quickUseFilters,resets=quickUseResets;quickUsePending=true;overlayOpen=true;
 assert(input::read().buttons==0&&quickUseFilters==filters&&quickUseResets>resets&&!quickUsePending);
 overlayOpen=false;assert(!(input::read().buttons&input::kX));
 quickUsePending=true;filters=quickUseFilters;resets=quickUseResets;promptShown=true;
 assert(input::read().buttons==0&&quickUseFilters==filters&&quickUseResets>resets&&!quickUsePending);
 promptShown=false;assert(!(input::read().buttons&input::kX));input::release_keys();
 input::update();float values[input_map::kPadCount];input::controller_values(values);assert(values[input_map::kPadA]==0);
 // Hidden dummy-driver windows exercise routing without a renderer or GPU.
 auto* game=SDL_CreateWindow("Game",32,32,SDL_WINDOW_HIDDEN);
 auto* controls=SDL_CreateWindow("Controls",32,32,SDL_WINDOW_HIDDEN);
 assert(game&&controls);input::set_prompt_window(game);
 auto* drc=SDL_CreateWindow("GamePad",32,32,SDL_WINDOW_HIDDEN);assert(drc);input::set_gamepad_window(drc);
 // Mouse binding routing, using the real camera capture boundary without a game/GPU.
 mods::mouse_init(game); mouseCamera=true;
 auto mouseMap=input_map::Mapping::defaults();
 mouseMap.keys[input_map::kB]={input_map::kMouse1,input_map::kNoKey};
 mouseMap.keys[input_map::kR]={input_map::kMouse3,input_map::kNoKey};
 mouseMap.keys[input_map::kX]={input_map::kWheelUp,input_map::kNoKey};
 mouseMap.keys[input_map::kY]={input_map::kMouse4,input_map::kNoKey};
 input_map::set_current(mouseMap,false);
 auto click=[&](SDL_Window* w,Uint8 b,bool down,SDL_MouseID device=1){SDL_Event e{};e.type=down?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP;e.button.windowID=SDL_GetWindowID(w);e.button.which=device;e.button.button=b;input::handle_event(e);};
 auto wheel=[&](){SDL_Event e{};e.type=SDL_EVENT_MOUSE_WHEEL;e.wheel.windowID=SDL_GetWindowID(game);e.wheel.y=1;input::handle_event(e);};
 click(game,SDL_BUTTON_LEFT,true);assert(mods::mouse_captured());assert(!(input::read().buttons&input::kB));
 click(game,SDL_BUTTON_LEFT,false);click(game,SDL_BUTTON_LEFT,true);assert(input::read().buttons&input::kB);
 overlayOpen=true;input::release_keys();assert(input::read().buttons==0);
 overlayOpen=false;assert(input::read().buttons==0); // held press remains gated
 click(game,SDL_BUTTON_X1,true,2);assert(input::read().buttons==input::kY);
 click(game,SDL_BUTTON_X1,false,2);click(game,SDL_BUTTON_LEFT,false);
 click(controls,SDL_BUTTON_LEFT,true);assert(input::read().buttons==0);click(controls,SDL_BUTTON_LEFT,false);
 input::set_touch(true,0.25f,0.75f);click(drc,SDL_BUTTON_LEFT,true);
 auto touched=input::read();assert(touched.buttons==0 && touched.touch && touched.tx==0.25f);
 click(drc,SDL_BUTTON_LEFT,false);input::set_touch(false,0,0);
 click(game,SDL_BUTTON_MIDDLE,true);assert(mods::mouse_captured());assert(input::read().buttons==input::kR);click(game,SDL_BUTTON_MIDDLE,false);
 wheelOption=true;wheel();assert(input::read().buttons==0);
 wheelOption=false;wheel();assert(input::read().buttons==input::kX);assert(input::read().buttons==0);
 promptShown=true;click(game,SDL_BUTTON_LEFT,true);assert(input::read().buttons==0);
 promptShown=false;assert(input::read().buttons==0);click(game,SDL_BUTTON_LEFT,false);
 mods::mouse_release();mods::update_mouse();assert(!mods::mouse_captured());
 click(game,SDL_BUTTON_X1,true);assert(input::read().buttons==0);click(game,SDL_BUTTON_X1,false);
 // Esc with the mouse captured only frees it (mouse_sdl.cpp, before the overlay sees keys); the next Esc
 // reaches the overlay, where it is the default Settings key.
 auto escape=[&](bool down){SDL_Event e{};e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.windowID=SDL_GetWindowID(game);
  e.key.scancode=SDL_SCANCODE_ESCAPE;e.key.down=down;input::handle_event(e);};
 assert(input_map::shortcut_for_key(input_map::current(),kVK_Escape,0)==input_map::kSettings);
 click(game,SDL_BUTTON_LEFT,true);click(game,SDL_BUTTON_LEFT,false);assert(mods::mouse_captured());
 const int escapesBefore=escapeKeys;
 escape(true);assert(!mods::mouse_captured()&&escapeKeys==escapesBefore);
 escape(false);escape(true);assert(escapeKeys==escapesBefore+2);escape(false);
 {bool held[256];input::held_keys(held);assert(!held[kVK_Escape]);}
 mouseCamera=false;input_map::set_current(map,false);SDL_DestroyWindow(drc);input::set_gamepad_window(nullptr);
 // Touch-emulated pointers keep their source through the overlay boundary; a real mouse restores hover.
 overlayOpen=true;
 for(SDL_MouseID id : {SDL_TOUCH_MOUSEID, SDL_MouseID(1)}) {
  SDL_Event e{};e.type=SDL_EVENT_MOUSE_MOTION;e.motion.windowID=SDL_GetWindowID(game);e.motion.which=id;
  int before=pointerEvents;input::handle_event(e);
  assert(pointerEvents==before+1 && lastPointerTouch==(id==SDL_TOUCH_MOUSEID));
  e={};e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.windowID=SDL_GetWindowID(game);
  e.button.which=id;e.button.button=SDL_BUTTON_LEFT;
  before=pointerEvents;input::handle_event(e);
  assert(pointerEvents==before+2 && lastPointerTouch==(id==SDL_TOUCH_MOUSEID));
 }
 overlayOpen=false;
 auto stateKey=[&](int slot,SDL_Keymod mod,bool repeat=false,SDL_Window* window=nullptr,Uint32 type=SDL_EVENT_KEY_DOWN){
  SDL_Event e{};e.type=type;e.key.scancode=SDL_Scancode(SDL_SCANCODE_F1+slot-1);
  e.key.windowID=SDL_GetWindowID(window?window:game);e.key.mod=mod;e.key.repeat=repeat;input::handle_event(e);
 };
 for(int slot=1;slot<=5;++slot){
  if(slot>1){stateKey(slot,SDL_KMOD_NONE);assert(loadedSlot==slot&&loadRequests==slot-1);}
  stateKey(slot,SDL_KMOD_LSHIFT);assert(savedSlot==slot&&saveRequests==2*slot-1);
  stateKey(slot,SDL_KMOD_RSHIFT);assert(savedSlot==slot&&saveRequests==2*slot);
 }
 const int saves=saveRequests,loads=loadRequests;
 stateKey(1,SDL_KMOD_LSHIFT,true);stateKey(1,SDL_KMOD_NONE,false,controls);
 stateKey(1,SDL_KMOD_LSHIFT,false,nullptr,SDL_EVENT_KEY_UP);
 input::set_prompt_window(nullptr);stateKey(1,SDL_KMOD_NONE);
 assert(saveRequests==saves&&loadRequests==loads);
 input::set_prompt_window(game);input::release_keys();
 for(int slot=1;slot<=5;++slot)stateKey(slot,SDL_KMOD_NONE,true);
 input::held_keys(held);
 for(const char* id:{"F1","F2","F3","F4","F5"})assert(!held[input_map::key_from_id(id)]);
 auto graphicsEvent=[&](SDL_Scancode code,SDL_Window* window, bool repeat=false, Uint32 type=SDL_EVENT_KEY_DOWN,SDL_Keymod mod=SDL_KMOD_NONE){SDL_Event e{};e.type=type;e.key.scancode=code;e.key.windowID=SDL_GetWindowID(window);e.key.repeat=repeat;e.key.mod=mod;input::handle_event(e);};
 for(auto code:{SDL_SCANCODE_R,SDL_SCANCODE_O,SDL_SCANCODE_M,SDL_SCANCODE_N,SDL_SCANCODE_8,SDL_SCANCODE_6}){
  int before=graphicsRequests;graphicsEvent(code,game);assert(graphicsRequests==before+1);
  graphicsEvent(code,game,true);graphicsEvent(code,game,false,SDL_EVENT_KEY_UP);graphicsEvent(code,controls);graphicsEvent(code,game,false,SDL_EVENT_KEY_DOWN,SDL_KMOD_CTRL);assert(graphicsRequests==before+1);
 }
 assert(graphicsKey=='6');
 {int before=graphicsRequests;graphicsEvent(SDL_SCANCODE_7,game);assert(graphicsRequests==before);}  // key 7 (True 60) is retired
 input::release_keys();
 // Screenshot (F10 by default): one per press, never a held game key; rebinding moves it
 graphicsEvent(SDL_SCANCODE_F10,game);graphicsEvent(SDL_SCANCODE_F10,game,true);assert(shots==1);
 input::held_keys(held);assert(!held[input_map::key_from_id("F10")]);
 graphicsEvent(SDL_SCANCODE_F10,game,false,SDL_EVENT_KEY_UP);
 {auto m=input_map::current();m.keys[input_map::kScreenshot]={input_map::key_from_id("F9"),input_map::kNoKey};input_map::set_current(m,false);
  graphicsEvent(SDL_SCANCODE_F10,game);assert(shots==1);graphicsEvent(SDL_SCANCODE_F9,game);assert(shots==2);
  m.keys[input_map::kScreenshot]={input_map::key_from_id("F10"),input_map::kNoKey};input_map::set_current(m,false);input::release_keys();}
 set_env("WWHD_NO_HOST_INPUT","1");graphicsEvent(SDL_SCANCODE_R,game);assert(graphicsRequests==6);set_env("WWHD_NO_HOST_INPUT",nullptr);
 // the text prompt: typed text goes to it, keys of every game window to overlay::key, none to the game
 promptShown=true;input::update();
 SDL_Event typed{};typed.type=SDL_EVENT_TEXT_INPUT;typed.text.text="Link";input::handle_event(typed);assert(promptText=="Link");
 key(SDL_SCANCODE_K,true);graphicsEvent(SDL_SCANCODE_RETURN,controls);assert(promptKeys==2);
 input::held_keys(held);assert(!held[input_map::key_from_id("K")]&&!(input::read().buttons&input::kA));
 promptShown=false;input::update();
 // the key that confirmed is still held: its repeats don't press it in the game
 graphicsEvent(SDL_SCANCODE_RETURN,game,true);input::held_keys(held);assert(!held[input_map::key_from_id("Return")]);
 graphicsEvent(SDL_SCANCODE_RETURN,game,false,SDL_EVENT_KEY_UP);
 // rumble (issue #35): a virtual controller with a motor follows the game's requests and stops on
 // every path the game cannot stop it from (option off, overlay open, no focus, quit)
 static std::atomic<Uint16> motorLow{0},motorHigh{0};static std::atomic<int> motorCalls{0};
 SDL_VirtualJoystickDesc desc;SDL_INIT_INTERFACE(&desc);
 desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;desc.naxes=SDL_GAMEPAD_AXIS_COUNT;desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;desc.name="rumble test pad";
 desc.Rumble=[](void*,Uint16 low,Uint16 high){motorLow=low;motorHigh=high;++motorCalls;return true;};
 const SDL_JoystickID padId=SDL_AttachVirtualJoystick(&desc);assert(padId);
 for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);  // SDL_EVENT_GAMEPAD_ADDED opens it
 SDL_ShowWindow(game);for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);
 const bool focused=SDL_GetKeyboardFocus()!=nullptr;  // the dummy driver may give no window the keyboard
 const uint8_t on[15]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
 rumble::set_enabled(true);rumble::gamepad_pattern(0,on,120);input::update();
 if(focused){
  assert(motorLow==0xFFFF&&motorHigh==0xFFFF);
  rumble::set_enabled(false);input::update();assert(motorLow==0);  // the option stops it at once
  rumble::set_enabled(true);input::update();assert(motorLow==0xFFFF);
  overlayOpen=true;input::update();assert(motorLow==0);overlayOpen=false;
  input::update();assert(motorLow==0xFFFF);
  rumble::gamepad_stop(0);input::update();assert(motorLow==0);
  const int calls=motorCalls;input::update();input::update();assert(motorCalls==calls);  // still: nothing more sent
  rumble::pro_motor(0,true);input::update();assert(motorLow==0xFFFF);
  SDL_HideWindow(game);for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);
  if(!SDL_GetKeyboardFocus()){input::update();assert(motorLow==0);SDL_ShowWindow(game);for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);}
  input::update();assert(motorLow==0xFFFF);
  // no update for a while (main loop stalled): the watchdog stops it, after kRumbleStallMs (300 ms) on its
  // 100 ms tick; waited for with a bound, not a fixed sleep, so a busy runner that delays the thread can't fail it
  {const Uint64 stalled=SDL_GetTicks();while(motorLow!=0&&SDL_GetTicks()-stalled<5000)SDL_Delay(10);
   assert(motorLow==0&&SDL_GetTicks()-stalled>=250);}
  rumble::pro_motor(0,true);input::update();assert(motorLow==0xFFFF);  // (the game sends it every frame)
  SDL_Event quit{};quit.type=SDL_EVENT_QUIT;SDL_PushEvent(&quit);assert(motorLow==0);  // the app ends now
  input::update();assert(motorLow==0);
 }else{
  assert(motorLow==0);puts("input_sdl_test: no window has the keyboard here, rumble checked with the motors still only");
 }
 rumble::reset();
 // Issue #40: real SDL virtual gamepads, through polling and configured bindings.
 // Dummy video keeps the test headless; enable joystick updates without focus.
 SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
 input::release_keys();input_map::set_current(input_map::Mapping::defaults(),false);
 for(const auto layout:{SDL_GAMEPAD_TYPE_XBOXONE,SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO}){
  SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
  d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
  d.vendor_id=layout==SDL_GAMEPAD_TYPE_XBOXONE?0x045e:0x057e;
  d.product_id=layout==SDL_GAMEPAD_TYPE_XBOXONE?0x02ea:0x2009;
  d.name=layout==SDL_GAMEPAD_TYPE_XBOXONE?"Xbox virtual #40":"Switch Pro virtual #40";
  auto id=SDL_AttachVirtualJoystick(&d);assert(id);
  for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);
  auto* joystick=SDL_OpenJoystick(id);assert(joystick);
  assert(SDL_GetGamepadType(SDL_GetGamepadFromID(id))==layout);
  auto poll=[&](){SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();return input::read();};
  const SDL_GamepadButton dirs[]={SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT};
  const uint32_t bits[]={input::kUp,input::kDown,input::kLeft,input::kRight};
  for(bool pro:{false,true})for(auto face:{input_map::FaceLayout::kPosition,input_map::FaceLayout::kLabels}){
   input::set_pro_controller(pro);auto m=input_map::Mapping::defaults();input_map::apply_face_layout(m,face);input_map::set_current(m,false);
   for(int i=0;i<4;++i){
    assert(SDL_SetJoystickVirtualButton(joystick,dirs[i],true));auto p=poll();assert(p.buttons==bits[i]);assert(p.lx==0&&p.ly==0);
    printf("#40 layout=%d pro=%d face=%d dpad=%d buttons=%08X left=%.3f,%.3f\n",int(layout),pro,int(face),i,p.buttons,p.lx,p.ly);
    assert(SDL_SetJoystickVirtualButton(joystick,dirs[i],false));assert(poll().buttons==0);
    for(bool right:{false,true}){
     const auto axis=right?(i<2?SDL_GAMEPAD_AXIS_RIGHTY:SDL_GAMEPAD_AXIS_RIGHTX):(i<2?SDL_GAMEPAD_AXIS_LEFTY:SDL_GAMEPAD_AXIS_LEFTX);
     assert(SDL_SetJoystickVirtualAxis(joystick,axis,(i==0||i==2)?-32768:32767));p=poll();
     const float x=i==2?-1.f:i==3?1.f:0.f,y=i==0?1.f:i==1?-1.f:0.f;
     assert(std::abs((right?p.rx:p.lx)-x)<0.001f&&std::abs((right?p.ry:p.ly)-y)<0.001f&&p.buttons==0);
     printf("#40 layout=%d pro=%d face=%d stick=%s direction=%d buttons=%08X axes=%.3f,%.3f\n",int(layout),pro,int(face),right?"right":"left",i,p.buttons,right?p.rx:p.lx,right?p.ry:p.ly);
     assert(SDL_SetJoystickVirtualAxis(joystick,axis,0));p=poll();assert(p.lx==0&&p.ly==0&&p.rx==0&&p.ry==0);
    }
   }
  }
  // Every additional SDL button reaches the same raw mapping and can drive a game input.
  const std::pair<SDL_GamepadButton,int> extra[] = {
   {SDL_GAMEPAD_BUTTON_MISC1,input_map::kPadCapture},
   {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,input_map::kPadRightPaddle1}, {SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,input_map::kPadLeftPaddle1},
   {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2,input_map::kPadRightPaddle2}, {SDL_GAMEPAD_BUTTON_LEFT_PADDLE2,input_map::kPadLeftPaddle2},
   {SDL_GAMEPAD_BUTTON_TOUCHPAD,input_map::kPadTouchpad}, {SDL_GAMEPAD_BUTTON_MISC2,input_map::kPadMisc2},
   {SDL_GAMEPAD_BUTTON_MISC3,input_map::kPadMisc3}, {SDL_GAMEPAD_BUTTON_MISC4,input_map::kPadMisc4},
   {SDL_GAMEPAD_BUTTON_MISC5,input_map::kPadMisc5}, {SDL_GAMEPAD_BUTTON_MISC6,input_map::kPadMisc6}};
  for (auto [button,bind] : extra) {
   auto m=input_map::Mapping::defaults();m.pad[input_map::kZR]=bind;input_map::set_current(m,false);
   assert(SDL_SetJoystickVirtualButton(joystick,button,true));assert(poll().buttons==input::kZR);
   float values[input_map::kPadCount]{};input::host_controller_values(values);assert(values[bind]>0.5f);
   assert(SDL_SetJoystickVirtualButton(joystick,button,false));assert(poll().buttons==0);
  }
  // Binding edits must also reach the game: route D-pad down to stick-down.
  auto rebound=input_map::Mapping::defaults();rebound.pad[input_map::kDDown]=input_map::kPadNone;
  rebound.pad[input_map::kLDown]=input_map::kPadDDown;input_map::set_current(rebound,false);
  assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_DPAD_DOWN,true));
  auto reboundState=poll();assert(reboundState.buttons==0&&reboundState.ly==-1);
  assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_DPAD_DOWN,false));poll();
  // issue #626: the slow walk on a controller input: the stick at full tilt (after dead zone and range) walks at the share
  auto slow=input_map::Mapping::defaults();slow.pad[input_map::kSlowWalk]=input_map::kPadRightPaddle1;slow.left_range=1.5f;
  input_map::set_current(slow,false);
  assert(SDL_SetJoystickVirtualAxis(joystick,SDL_GAMEPAD_AXIS_LEFTX,32767));assert(std::abs(poll().lx-1.0f)<0.001f);
  assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,true));
  auto slowState=poll();assert(std::abs(slowState.lx-0.3f)<0.001f&&slowState.ly==0&&slowState.buttons==0);
  assert(SDL_SetJoystickVirtualButton(joystick,SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,false));assert(std::abs(poll().lx-1.0f)<0.001f);
  assert(SDL_SetJoystickVirtualAxis(joystick,SDL_GAMEPAD_AXIS_LEFTX,0));poll();
  input_map::set_current(input_map::Mapping::defaults(),false);
  SDL_CloseJoystick(joystick);assert(SDL_DetachVirtualJoystick(id));poll();
 }
 // Thor/Odin's Android raw letter order, through the same narrow SDL mapping correction.
 {
  SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
  d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
  d.vendor_id=0x2020;d.product_id=0x0111;d.name="Odin Controller fixture";
  auto id=SDL_AttachVirtualJoystick(&d);assert(id);
  char* original=SDL_GetGamepadMappingForID(id);assert(original);
  const auto corrected=android_controller::mapping(0x2020,0x0111,original);SDL_free(original);
  assert(SDL_AddGamepadMapping(corrected.c_str())>=0);
  for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);
  auto* joystick=SDL_OpenJoystick(id);assert(joystick);
  auto* pad=SDL_GetGamepadFromID(id);assert(pad);
  const SDL_GamepadButton positions[]={SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_EAST,SDL_GAMEPAD_BUTTON_WEST,SDL_GAMEPAD_BUTTON_NORTH};
  const SDL_GamepadButtonLabel printed[]={SDL_GAMEPAD_BUTTON_LABEL_B,SDL_GAMEPAD_BUTTON_LABEL_A,SDL_GAMEPAD_BUTTON_LABEL_Y,SDL_GAMEPAD_BUTTON_LABEL_X};
  for(int i=0;i<4;++i)assert(SDL_GetGamepadButtonLabel(pad,positions[i])==printed[i]);
  auto poll=[&](){SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();};
  // Android BUTTON_A/B/X/Y raw indices; Nintendo labels match each game's action.
  const uint32_t bits[]={input::kA,input::kB,input::kX,input::kY};
  for(int raw=0;raw<4;++raw){
   auto m=input_map::Mapping::defaults();input_map::apply_face_layout(m,input_map::FaceLayout::kPosition);input_map::set_current(m,false);
   poll();float values[input_map::kPadCount]={};input::host_controller_values(values);
   overlay::BindingCapture capture;assert(capture.poll(values)==-1);
   assert(SDL_SetJoystickVirtualButton(joystick,raw,true));poll();
   assert(input::read().buttons==bits[raw]);
   input::host_controller_values(values);const int captured=capture.poll(values);assert(captured>0);
   input_map::set_pad_binding(m,input_map::kX,captured);input_map::set_current(m,false);poll();
   assert(input::read().buttons&input::kX);
   assert(SDL_SetJoystickVirtualButton(joystick,raw,false));poll();
  }
  SDL_CloseJoystick(joystick);assert(SDL_DetachVirtualJoystick(id));poll();
  input_map::set_current(input_map::Mapping::defaults(),false);
 }
 // issue #153: after the settings overlay or the name prompt had the input, the game gets the controllers
 // back; only an input still held from the overlay waits for its release, per device
 {
  auto attach=[](const char* name){SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
   d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
   d.vendor_id=0x045e;d.product_id=0x02ea;d.name=name;auto id=SDL_AttachVirtualJoystick(&d);assert(id);
   auto* j=SDL_OpenJoystick(id);assert(j);return std::make_pair(id,j);};
  auto [id1,pad1]=attach("Xbox virtual #153 one");
  auto [id2,pad2]=attach("Xbox virtual #153 two");
  auto poll=[&](){SDL_UpdateJoysticks();for(SDL_Event e;SDL_PollEvent(&e);)input::handle_event(e);input::update();return input::read();};
  auto btn=[&](SDL_Joystick* j,SDL_GamepadButton b,bool down){assert(SDL_SetJoystickVirtualButton(j,b,down));return poll();};
  input_map::set_current(input_map::Mapping::defaults(),false);
  // the default layout maps by position: south (Xbox A) is the Wii U's B, east its A, north its X
  const uint32_t S=input::kB,E=input::kA,N=input::kX;
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,true).buttons==S);assert(btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,false).buttons==0);
  // the reporter's pad: an input that rests above 0.3 (a trigger here; the game presses ZR above 0.5)
  // (a virtual trigger's axis spans -32768..32767: -6500 reads 0.4)
  assert(SDL_SetJoystickVirtualAxis(pad1,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,-6500));assert(poll().buttons==0);
  {float vv[input_map::kPadCount];input::host_controller_values(vv);assert(vv[input_map::kPadRT]>0.35f&&vv[input_map::kPadRT]<0.45f);}
  // F1 / Esc (keys, the overlay's own): open, close, then a press reaches the game at once
  for(int i=0;i<2;i++){
   overlayOpen=true;assert(btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,true).buttons==0);assert(btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,false).buttons==0);
   overlayOpen=false;assert(poll().buttons==0);
   assert(btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,true).buttons==S);assert(btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,false).buttons==0);
   assert(btn(pad1,SDL_GAMEPAD_BUTTON_START,true).buttons==input::kPlus);assert(btn(pad1,SDL_GAMEPAD_BUTTON_START,false).buttons==0);
  }
  // B closes the menu (the overlay's navigation) and is still held: it stays out until released, the
  // other inputs (and the other pad) reach the game meanwhile
  overlayOpen=true;btn(pad1,SDL_GAMEPAD_BUTTON_EAST,true);overlayOpen=false;
  assert(poll().buttons==0);assert(btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,true).buttons==S);
  assert(btn(pad2,SDL_GAMEPAD_BUTTON_EAST,true).buttons==(S|E));  // pad two's own east button
  btn(pad2,SDL_GAMEPAD_BUTTON_EAST,false);assert(poll().buttons==S);
  btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,false);assert(btn(pad1,SDL_GAMEPAD_BUTTON_EAST,false).buttons==0);
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_EAST,true).buttons==E);btn(pad1,SDL_GAMEPAD_BUTTON_EAST,false);
  // Home opens and closes in the input pump: the closing press is the overlay's, not the game's
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_GUIDE,true).buttons==0&&overlayOpen);btn(pad1,SDL_GAMEPAD_BUTTON_GUIDE,false);
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_GUIDE,true).buttons==0&&!overlayOpen);
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,true).buttons==S);btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,false);
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_GUIDE,false).buttons==0);
  // Select: held half a second opens, a press closes; that press (Minus in the game) waits for its release
  btn(pad2,SDL_GAMEPAD_BUTTON_BACK,true);shortcutClock+=0.6;poll();assert(overlayOpen);
  btn(pad2,SDL_GAMEPAD_BUTTON_BACK,false);assert(btn(pad2,SDL_GAMEPAD_BUTTON_BACK,true).buttons==0&&!overlayOpen);
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_START,true).buttons==input::kPlus);btn(pad1,SDL_GAMEPAD_BUTTON_START,false);
  assert(btn(pad2,SDL_GAMEPAD_BUTTON_BACK,false).buttons==0);
  // a new tap: the game's Minus comes on its release (a hold could still have opened Settings)
  assert(btn(pad2,SDL_GAMEPAD_BUTTON_BACK,true).buttons==0);
  assert(btn(pad2,SDL_GAMEPAD_BUTTON_BACK,false).buttons==input::kMinus);
  shortcutClock+=0.2;assert(poll().buttons==0);
  // a port's shortcut (overlay/extensions.h, issue #173) took LB + RB + Select: like the overlay's input, the
  // three stay from the game until each is released (and Select held does not open the menu)
  platformShortcut=true;
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,true).buttons==input::kL);
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,true).buttons==(input::kL|input::kR));
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_BACK,true).buttons==0&&platformShortcuts==1);
  shortcutClock+=0.6;assert(poll().buttons==0&&!overlayOpen&&platformShortcuts==1);
  assert(btn(pad2,SDL_GAMEPAD_BUTTON_SOUTH,true).buttons==S);btn(pad2,SDL_GAMEPAD_BUTTON_SOUTH,false);  // the other pad meanwhile
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_BACK,false).buttons==0);  // L and R still held: still kept
  btn(pad1,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,false);assert(btn(pad1,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,true).buttons==input::kL);
  btn(pad1,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,false);btn(pad1,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,false);
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_BACK,true).buttons==0);  // Select alone again: Minus on release
  assert(btn(pad1,SDL_GAMEPAD_BUTTON_BACK,false).buttons==input::kMinus);
  shortcutClock+=0.2;assert(poll().buttons==0);
  platformShortcut=false;
  // the name prompt: A / Start confirms (the prompt closes while it is held), with either pad
  for(auto [j,b,bit]:{std::make_tuple(pad1,SDL_GAMEPAD_BUTTON_SOUTH,S),std::make_tuple(pad2,SDL_GAMEPAD_BUTTON_START,uint32_t(input::kPlus))}){
   promptShown=true;poll();assert(btn(j,b,true).buttons==0);promptShown=false;
   for(int i=0;i<3;i++)assert(poll().buttons==0);  // held: not a press in the game
   assert(btn(j,b,false).buttons==0);assert(btn(j,b,true).buttons==bit);btn(j,b,false);
  }
  // Enter confirms on the keyboard: the controllers are the game's at once, Enter's repeats press nothing
  promptShown=true;poll();graphicsEvent(SDL_SCANCODE_RETURN,game);promptShown=false;graphicsEvent(SDL_SCANCODE_RETURN,game,true);
  assert(!(poll().buttons&input::kPlus));assert(btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,true).buttons==S);
  btn(pad1,SDL_GAMEPAD_BUTTON_SOUTH,false);graphicsEvent(SDL_SCANCODE_RETURN,game,false,SDL_EVENT_KEY_UP);
  graphicsEvent(SDL_SCANCODE_RETURN,game);assert(poll().buttons==input::kPlus);graphicsEvent(SDL_SCANCODE_RETURN,game,false,SDL_EVENT_KEY_UP);
  // a held stick across the close: kept until it returns, then the game's again
  overlayOpen=true;assert(SDL_SetJoystickVirtualAxis(pad2,SDL_GAMEPAD_AXIS_LEFTX,32767));assert(poll().lx==0);overlayOpen=false;
  assert(poll().lx==0);assert(SDL_SetJoystickVirtualAxis(pad2,SDL_GAMEPAD_AXIS_LEFTX,0));poll();
  assert(SDL_SetJoystickVirtualAxis(pad2,SDL_GAMEPAD_AXIS_LEFTX,32767));assert(poll().lx>0.9f);
  assert(SDL_SetJoystickVirtualAxis(pad2,SDL_GAMEPAD_AXIS_LEFTX,0));poll();
  // replug: a button held across the close on a pad that reconnects (new gate) is the game's again
  overlayOpen=true;btn(pad1,SDL_GAMEPAD_BUTTON_NORTH,true);overlayOpen=false;assert(poll().buttons==0);
  SDL_CloseJoystick(pad1);assert(SDL_DetachVirtualJoystick(id1));poll();
  auto [id3,pad3]=attach("Xbox virtual #153 one again");poll();
  assert(btn(pad3,SDL_GAMEPAD_BUTTON_NORTH,true).buttons==N);btn(pad3,SDL_GAMEPAD_BUTTON_NORTH,false);
  SDL_CloseJoystick(pad3);assert(SDL_DetachVirtualJoystick(id3));SDL_CloseJoystick(pad2);assert(SDL_DetachVirtualJoystick(id2));poll();
 }
 input::set_pro_controller(false);
 SDL_DestroyWindow(controls);SDL_DestroyWindow(game);input::set_prompt_window(nullptr);
 SDL_Quit();puts("input_sdl_test: keyboard mapping, focus, touch, Pro mode, guarded save-state shortcuts, screenshot binding, text prompt routing, rumble, overlay hand-back (#153), platform shortcut hand-back (#173) passed");
}
