#include "test_input.h"
#include "file_select_quit.h"
#include "platform/process_peak_rss.h"
#include "platform/present_observer.h"
#ifdef __ANDROID__
#include <jni.h>
#include "phone_rumble.h"
#include "overlay/hostui.h"
#include "quest_theater.h"
#endif
#include "gfx/display_modes.h"
#include "android_controller.h"
#include "../mods/fast_forward.h"
#include "../mods/mods.h"
#ifdef WWHD_HAS_VULKAN
#include "gfx/vulkan/stutter_trace.h"
#include "gfx/vulkan/headstart.h"
namespace gx2 { void checkpoint_vulkan_caches(); void checkpoint_present_observer(); }
#endif
// SDL3 keyboard/gamepad input. Stable key IDs preserve existing controls.json mappings.
#include "input_sdl.h"
#include "overlay_trace_sdl.h"
#include "overlay/window_target.h"
#include "gfx/display_modes.h"
#include "keycodes.h"
#include "mouse_sdl.h"
#include "window_focus.h"
#include "pad_choice.h"
#include "gaming_mode.h"
#include "steam_overlay.h"
#include "../input.h"
#include "../audio_out.h"
#include "../input_map.h"
#include "../mouse_bindings.h"
#include "../mods/mods.h"
#include "../motion/deck_gyro.h"
#include "../motion/motion.h"
#include "../rumble.h"
#include "../remote_pad/remote_pad.h"
#include "../runtime.h"
#include "../savestate.h"
#include "../game_hooks.h"
#include "../screenshot.h"
#include "../gfx/renderer.h"
#include "../gfx/vulkan/settings.h"
#include "../overlay/hostui.h"
#include "../overlay/overlay.h"
#include "../overlay/release_gate.h"
#include "../overlay/text_entry.h"
#include "../fixed_seed.h"
#include "../dsweep.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cfloat>
#include "../menu_pointer.h"
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>
namespace render { uint64_t frame_count(); }
namespace gfxvk { bool graphics_hotkey(char key, bool activate); }
namespace gfx { void display_plus_pressed(); }  // display_modes.cpp: the GamePad screen while paused
namespace mods { void filter_pad(input::PadState&); }
namespace input {
static std::mutex g_mu;
static MouseBindings g_mouse_bindings;
static menu_pointer::FocusClick g_focus_click;  // main thread
// a press of a bound mouse button that pressed no game button: said once per reason (#844)
static void note_ignored_mouse(int button,const char* why){
 static std::set<std::string> told;
 if(why&&told.insert(why).second)LOG("[input] mouse button %d is bound but pressed nothing: %s (said once)",button+1,why);
}
void release_mouse_bindings() { std::lock_guard lk(g_mu); g_mouse_bindings.consume(); }
void mouse_binding_button(uint64_t device, int button, bool down, bool eligible) {
    std::lock_guard lk(g_mu); g_mouse_bindings.button(device, button, down, eligible);
}
void mouse_binding_wheel(float delta, bool eligible) {
    std::lock_guard lk(g_mu); g_mouse_bindings.wheel(delta, eligible);
}
static bool g_keys[256]={},g_script_keys[256]={};
static std::atomic<bool> g_gameplay_focus{false},g_window_focus{false};
bool gameplay_focused(){return g_gameplay_focus.load(std::memory_order_relaxed);}
bool window_focused(){return g_window_focus.load(std::memory_order_relaxed);}
// ---- controllers and the focus (issues #267, #406) ------------------------------------------------
// Controllers drive the game while the TV window or the GamePad window has the focus, and with Controls >
// "Controller input in the background" on also while another app is in front (window_focus.h). Keyboard
// and mouse are released on focus loss either way (handle_event, mouse_sdl.cpp).
// Desktop: SDL reads the controllers always (SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS on) and the rule
// above is applied here, from the window system's answer: SDL's own filter follows its keyboard focus,
// which on Windows can stay empty after a click moved the focus from the TV window to the GamePad window
// (issue #406: the controller stopped until the TV window was clicked again).
// Android: the app is in front or paused; SDL's own filter stays, the option does nothing.
bool background_controllers(){
#ifdef __ANDROID__
 return false;
#else
 return input_map::background_controllers();
#endif
}
static SDL_Window* g_prompt_window=nullptr;
static SDL_Window* g_gamepad_window=nullptr;
static std::atomic<window_focus::Front> g_front{window_focus::Front::None};  // main thread writes (update_front)
static void update_front(){
#ifdef __ANDROID__
 g_front.store(SDL_GetKeyboardFocus()?window_focus::Front::TV:window_focus::Front::None,std::memory_order_relaxed);
#else
 g_front.store(window_focus::front(g_prompt_window,g_gamepad_window),std::memory_order_relaxed);
#endif
}
static void apply_background_hint(){
 static int applied=-1;
 const bool on=background_controllers();
 if(applied==(int)on)return;
#ifdef __ANDROID__
 const char* hint="0";
#else
 const char* hint="1";  // the focus rule is applied by controllers_live(), not by SDL
#endif
 if(applied<0&&!SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,hint))LOG("[input] background controller hint: %s",SDL_GetError());
 if(applied>=0||on)LOG("[input] controller input in the background: %s",on?"on":"off");
 applied=on;
}
// Steam's menu, Quick Access menu or overlay has the input (Gaming Mode, steam_overlay.h, issue #757): read
// once per poll by update_steam_menu(), so a poll sees one answer
static std::atomic<bool> g_steam_menu{false};
#ifdef __ANDROID__
static void update_steam_menu(){}
#else
static void update_steam_menu(){
 const bool open=steam_overlay::open();
 if(open==g_steam_menu.load(std::memory_order_relaxed))return;
 g_steam_menu.store(open,std::memory_order_relaxed);
 if(background_controllers())LOG("[input] Steam overlay %s: controller input continues (Controller input in the background is on)",open?"open":"closed");
 else LOG("[input] Steam overlay %s: controller input %s",open?"open":"closed",open?"paused":"resumed");
}
#endif
// the controllers reach the game now: a game window has the focus and Steam's menus do not have the input,
// or the background option is on
// issue #757: the controller's Home / Guide button as an input (Controls > Home / Guide button). In Steam's
// Gaming Mode it is Steam's button (Steam on a Steam Deck), and Steam lets it through to the game too: read,
// it opened Settings over Steam's own menu. Automatic sets it aside there; one log line per change.
static bool read_home_button(input_map::Mapping::HomeButton choice){
 const bool gaming=gaming_mode::active(),read=input_map::home_button_read(choice,gaming);
 static int last=-1;
 if(last!=(int)read&&(last>=0||!read))
  LOG("[input] Home / Guide button %s (%s%s)",read?"read":"ignored: Settings opens with hold Select or Esc / F1",
      choice==input_map::Mapping::HomeButton::kAuto?"Automatic":choice==input_map::Mapping::HomeButton::kOn?"On":"Off",
      choice==input_map::Mapping::HomeButton::kAuto?(gaming?", Steam's Gaming Mode":", not Gaming Mode"):"");
 last=read;
 return read;
}
// Steam's menu has the input and the background option is off: every controller pauses, the phone's too
static bool steam_menu_paused(){return g_steam_menu.load(std::memory_order_relaxed)&&!background_controllers();}
static bool controllers_live(){return window_focus::controllers(g_front.load(std::memory_order_relaxed),background_controllers(),g_steam_menu.load(std::memory_order_relaxed),pad_choice::restricted());}
// controller buttons, sticks and motion samples as SDL delivers them: desktop through controllers_live()
// (SDL reads them in the background there); Android as before, SDL's own filter only
#ifdef __ANDROID__
static bool controller_values_live(){return true;}
#else
static bool controller_values_live(){return controllers_live();}
#endif
static PadState g_pad;
static float g_values[input_map::kPadCount]={};
static bool g_touch=false,g_touch_unread=false;static float g_tx=0,g_ty=0;
static std::map<SDL_JoystickID,SDL_Gamepad*> g_controllers;
static overlay::DeviceGates<SDL_JoystickID> g_gates;  // update(): one per device, see overlay/release_gate.h
static std::vector<SDL_JoystickID> g_order;  // connect order: the oldest still present is dominant
static std::set<SDL_JoystickID> g_rumble_controllers;  // the ones that have a rumble motor
// Steam Deck (motion/deck_gyro.h, issue #566): the built-in controller, opened for its gyro only while
// Steam Input's virtual pad is connected. Never in g_controllers: no buttons, sticks, triggers, rumble,
// prompts or Controller details from it. Under g_pads_mu (declared below) like g_controllers.
static std::map<SDL_JoystickID,SDL_Gamepad*> g_sensor_only;
static bool g_deck_gyro=false;           // prepare_deck_gyro: a Steam Deck, WWHD_DECK_GYRO not 0
static bool g_deck_reported=false;       // the one fallback line was logged
static SDL_JoystickID g_active_pad=0;    // update(): the controller in use (main thread)
// One chosen controller for this copy (pad_choice.h): the selector is the main thread's
static bool pad_mine(SDL_JoystickID id){return pad_choice::process().selector.uses(id);}
static std::atomic<bool> g_phone_mine{true};  // the phone GamePad's touch screen (read(), any thread)
// Only the integration fixture opts synthetic WUP-028 identity in; touch pads stay excluded.
#ifdef WWHD_TEST_VIRTUAL_GAMEPAD_DETECTION
static bool test_virtual_gamepad_detection(){return getenv("WWHD_TEST_VIRTUAL_GAMEPAD_DETECTION")!=nullptr;}
#else
static bool test_virtual_gamepad_detection(){return false;}
#endif
// per-controller bindings (input_map profiles) and Controller details: what identifies each pad
struct PadIdentity { std::string guid, name; bool is_virtual = false; input::ControllerInfo info; };
static std::map<SDL_JoystickID,input_map::StartGate> g_start_gates;
static std::map<SDL_JoystickID,PadIdentity> g_ident;  // under g_pads_mu
static std::vector<input::ControllerInfo> g_infos;    // the latest poll, under g_mu
static std::atomic<uint32_t> g_touch_virt{0};         // the on-screen Jump / Moon jump buttons
static std::set<SDL_JoystickID> g_offer_pending;      // new controllers: the setup is offered on their first press
#ifdef __ANDROID__
// Android: TouchControls announced a real game controller (ControllerHintPolicy): only then is a pad
// offered the setup (a keyboard with d-pad keys that SDL lists as a gamepad never is)
static std::atomic<bool> g_controller_announced{false};
extern "C" JNIEXPORT void JNICALL Java_org_wwhdrecomp_wwhd_TouchControls_nativeControllerSetupOffer(JNIEnv*, jclass) {
 g_controller_announced=true;
}
#endif
static void update_overlay_window(SDL_Window* focus);
void set_gamepad_window(SDL_Window* window){g_gamepad_window=window;update_overlay_window(SDL_GetKeyboardFocus());}
static bool game_window(SDL_WindowID id){return (g_prompt_window&&id==SDL_GetWindowID(g_prompt_window))||(g_gamepad_window&&id==SDL_GetWindowID(g_gamepad_window));}
static const char* window_name(SDL_WindowID id){return g_prompt_window&&id==SDL_GetWindowID(g_prompt_window)?"TV":g_gamepad_window&&id==SDL_GetWindowID(g_gamepad_window)?"GamePad":"other";}
static std::function<void(bool,std::u16string)> g_pending,g_done;
static std::u16string g_initial,g_text;
static int g_max_len=0,g_pending_max_len=0;
static std::string g_previous_title;
void set_prompt_window(SDL_Window* window){g_prompt_window=window;update_overlay_window(SDL_GetKeyboardFocus());}
static void update_overlay_window(SDL_Window* focus) {
 using namespace overlay::window_target;
 static const bool follow = gamescope_session();
 if(!follow)return; // desktop/macOS keep the original TV destination and avoid window queries
 auto visible=[](SDL_Window* w){
  if(!w || (SDL_GetWindowFlags(w)&(SDL_WINDOW_HIDDEN|SDL_WINDOW_MINIMIZED)))return false;
  int width=0,height=0;SDL_GetWindowSizeInPixels(w,&width,&height);
  return width>=16 && height>=16; // overlay::frame cannot draw below this size
 };
 const Window focused=focus==g_prompt_window&&focus?Window::TV:focus==g_gamepad_window&&focus?Window::GamePad:Window::None;
 const Window target=choose(follow,g_gamepad_window&&gfx::drc_window_wanted(),focused,visible(g_prompt_window),visible(g_gamepad_window));
 selected.store(target);
 if(target==Window::None && overlay::is_open())overlay::set_open(false);
}
bool text_prompt_active(){return (bool)g_done;}
static int keycode(SDL_Scancode code) {
 switch(code) {
 case SDL_SCANCODE_A: return kVK_ANSI_A;
 case SDL_SCANCODE_B: return kVK_ANSI_B;
 case SDL_SCANCODE_C: return kVK_ANSI_C;
 case SDL_SCANCODE_D: return kVK_ANSI_D;
 case SDL_SCANCODE_E: return kVK_ANSI_E;
 case SDL_SCANCODE_F: return kVK_ANSI_F;
 case SDL_SCANCODE_G: return kVK_ANSI_G;
 case SDL_SCANCODE_H: return kVK_ANSI_H;
 case SDL_SCANCODE_I: return kVK_ANSI_I;
 case SDL_SCANCODE_J: return kVK_ANSI_J;
 case SDL_SCANCODE_K: return kVK_ANSI_K;
 case SDL_SCANCODE_L: return kVK_ANSI_L;
 case SDL_SCANCODE_M: return kVK_ANSI_M;
 case SDL_SCANCODE_N: return kVK_ANSI_N;
 case SDL_SCANCODE_O: return kVK_ANSI_O;
 case SDL_SCANCODE_P: return kVK_ANSI_P;
 case SDL_SCANCODE_Q: return kVK_ANSI_Q;
 case SDL_SCANCODE_R: return kVK_ANSI_R;
 case SDL_SCANCODE_S: return kVK_ANSI_S;
 case SDL_SCANCODE_T: return kVK_ANSI_T;
 case SDL_SCANCODE_U: return kVK_ANSI_U;
 case SDL_SCANCODE_V: return kVK_ANSI_V;
 case SDL_SCANCODE_W: return kVK_ANSI_W;
 case SDL_SCANCODE_X: return kVK_ANSI_X;
 case SDL_SCANCODE_Y: return kVK_ANSI_Y;
 case SDL_SCANCODE_Z: return kVK_ANSI_Z;
 case SDL_SCANCODE_0: return kVK_ANSI_0;
 case SDL_SCANCODE_1: return kVK_ANSI_1;
 case SDL_SCANCODE_2: return kVK_ANSI_2;
 case SDL_SCANCODE_3: return kVK_ANSI_3;
 case SDL_SCANCODE_4: return kVK_ANSI_4;
 case SDL_SCANCODE_5: return kVK_ANSI_5;
 case SDL_SCANCODE_6: return kVK_ANSI_6;
 case SDL_SCANCODE_7: return kVK_ANSI_7;
 case SDL_SCANCODE_8: return kVK_ANSI_8;
 case SDL_SCANCODE_9: return kVK_ANSI_9;
 case SDL_SCANCODE_MINUS: return kVK_ANSI_Minus;
 case SDL_SCANCODE_EQUALS: return kVK_ANSI_Equal;
 case SDL_SCANCODE_LEFTBRACKET: return kVK_ANSI_LeftBracket;
 case SDL_SCANCODE_RIGHTBRACKET: return kVK_ANSI_RightBracket;
 case SDL_SCANCODE_BACKSLASH: return kVK_ANSI_Backslash;
 case SDL_SCANCODE_SEMICOLON: return kVK_ANSI_Semicolon;
 case SDL_SCANCODE_APOSTROPHE: return kVK_ANSI_Quote;
 case SDL_SCANCODE_COMMA: return kVK_ANSI_Comma;
 case SDL_SCANCODE_PERIOD: return kVK_ANSI_Period;
 case SDL_SCANCODE_SLASH: return kVK_ANSI_Slash;
 case SDL_SCANCODE_GRAVE: return kVK_ANSI_Grave;
 case SDL_SCANCODE_NONUSBACKSLASH: return kVK_ISO_Section;
 case SDL_SCANCODE_SPACE: return kVK_Space;
 case SDL_SCANCODE_RETURN: return kVK_Return;
 case SDL_SCANCODE_TAB: return kVK_Tab;
 case SDL_SCANCODE_BACKSPACE: return kVK_Delete;
 case SDL_SCANCODE_DELETE: return kVK_ForwardDelete;
 case SDL_SCANCODE_ESCAPE: return kVK_Escape;
 case SDL_SCANCODE_LSHIFT: return kVK_Shift;
 case SDL_SCANCODE_RSHIFT: return kVK_RightShift;
 case SDL_SCANCODE_LCTRL: return kVK_Control;
 case SDL_SCANCODE_RCTRL: return kVK_RightControl;
 case SDL_SCANCODE_LALT: return kVK_Option;
 case SDL_SCANCODE_RALT: return kVK_RightOption;
 case SDL_SCANCODE_LGUI: return kVK_Command;
 case SDL_SCANCODE_RGUI: return kVK_RightCommand;
 case SDL_SCANCODE_CAPSLOCK: return kVK_CapsLock;
 case SDL_SCANCODE_UP: return kVK_UpArrow;
 case SDL_SCANCODE_DOWN: return kVK_DownArrow;
 case SDL_SCANCODE_LEFT: return kVK_LeftArrow;
 case SDL_SCANCODE_RIGHT: return kVK_RightArrow;
 case SDL_SCANCODE_HOME: return kVK_Home;
 case SDL_SCANCODE_END: return kVK_End;
 case SDL_SCANCODE_PAGEUP: return kVK_PageUp;
 case SDL_SCANCODE_PAGEDOWN: return kVK_PageDown;
 case SDL_SCANCODE_KP_DECIMAL: return kVK_ANSI_KeypadDecimal;
 case SDL_SCANCODE_KP_PERIOD: return kVK_ANSI_KeypadDecimal;
 case SDL_SCANCODE_KP_MULTIPLY: return kVK_ANSI_KeypadMultiply;
 case SDL_SCANCODE_KP_PLUS: return kVK_ANSI_KeypadPlus;
 case SDL_SCANCODE_KP_MINUS: return kVK_ANSI_KeypadMinus;
 case SDL_SCANCODE_KP_DIVIDE: return kVK_ANSI_KeypadDivide;
 case SDL_SCANCODE_KP_ENTER: return kVK_ANSI_KeypadEnter;
 case SDL_SCANCODE_KP_EQUALS: return kVK_ANSI_KeypadEquals;
 case SDL_SCANCODE_NUMLOCKCLEAR: return kVK_ANSI_KeypadClear;
 case SDL_SCANCODE_F1: return kVK_F1;
 case SDL_SCANCODE_F2: return kVK_F2;
 case SDL_SCANCODE_F3: return kVK_F3;
 case SDL_SCANCODE_F4: return kVK_F4;
 case SDL_SCANCODE_F5: return kVK_F5;
 case SDL_SCANCODE_F6: return kVK_F6;
 case SDL_SCANCODE_F7: return kVK_F7;
 case SDL_SCANCODE_F8: return kVK_F8;
 case SDL_SCANCODE_F9: return kVK_F9;
 case SDL_SCANCODE_F10: return kVK_F10;
 case SDL_SCANCODE_F11: return kVK_F11;
 case SDL_SCANCODE_F12: return kVK_F12;
 case SDL_SCANCODE_F13: return kVK_F13;
 case SDL_SCANCODE_F14: return kVK_F14;
 case SDL_SCANCODE_F15: return kVK_F15;
 case SDL_SCANCODE_F16: return kVK_F16;
 case SDL_SCANCODE_KP_0: return kVK_ANSI_Keypad0;
 case SDL_SCANCODE_KP_1: return kVK_ANSI_Keypad1;
 case SDL_SCANCODE_KP_2: return kVK_ANSI_Keypad2;
 case SDL_SCANCODE_KP_3: return kVK_ANSI_Keypad3;
 case SDL_SCANCODE_KP_4: return kVK_ANSI_Keypad4;
 case SDL_SCANCODE_KP_5: return kVK_ANSI_Keypad5;
 case SDL_SCANCODE_KP_6: return kVK_ANSI_Keypad6;
 case SDL_SCANCODE_KP_7: return kVK_ANSI_Keypad7;
 case SDL_SCANCODE_KP_8: return kVK_ANSI_Keypad8;
 case SDL_SCANCODE_KP_9: return kVK_ANSI_Keypad9;
 default:return -1;
 }
}
void set_touch(bool down,float x,float y){
 std::lock_guard lk(g_mu);
 if(!down||!g_touch)g_touch_unread=down;  // a move updates the position without starting another tap
 g_touch=down;g_tx=x;g_ty=y;
}
void end_gamepad_touch(){
 std::lock_guard lk(g_mu);
 g_touch=false;  // keep an unread press and its last position until the next live VPAD sample
}
void set_touch_virtual(uint32_t bits){g_touch_virt.store(bits,std::memory_order_relaxed);}
std::vector<ControllerInfo> controllers(){std::lock_guard lk(g_mu);return g_infos;}
void release_keys(){mods::fast_forward_reset();mods::lock_on_reset();mods::quick_use_reset();std::lock_guard lk(g_mu);g_mouse_bindings.consume();memset(g_keys,0,sizeof g_keys);g_touch=g_touch_unread=false;}
void held_keys(bool* keys){std::lock_guard lk(g_mu);for(int i=0;i<256;i++)keys[i]=g_keys[i]||g_script_keys[i];}
void controller_values(float* out){std::lock_guard lk(g_mu);std::copy(std::begin(g_values),std::end(g_values),out);}
void host_controller_values(float* out){controller_values(out);}
// settings overlay (overlay/overlay.h): keys from both game windows; pointer from the selected overlay window. True = the overlay took
// the event (F1, or anything while it is open).
static int overlay_mods(SDL_Keymod m){
 return (m&SDL_KMOD_SHIFT?overlay::kShift:0)|(m&SDL_KMOD_CTRL?overlay::kCtrl:0)|(m&SDL_KMOD_ALT?overlay::kAlt:0)|(m&SDL_KMOD_GUI?overlay::kSuper:0);
}
static bool overlay_event(const SDL_Event& event){
 if(!g_prompt_window)return false;
 const auto target=overlay::window_target::selected.load();
 SDL_Window* pointer=target==overlay::window_target::Window::GamePad?g_gamepad_window:
                     target==overlay::window_target::Window::TV?g_prompt_window:nullptr;
 const SDL_WindowID pointerId=pointer?SDL_GetWindowID(pointer):0;
 switch(event.type){
 case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:{
  if(!game_window(event.key.windowID))return false;
  int code=keycode(event.key.scancode);
  // paste in an overlay text field: Dear ImGui reads the clipboard text the host passes here
  if(event.type==SDL_EVENT_KEY_DOWN&&event.key.scancode==SDL_SCANCODE_V&&(event.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))&&overlay::wants_text()){
   char* clip=SDL_GetClipboardText();overlay::set_clipboard_text(clip?clip:"");SDL_free(clip);
  }
  return code>=0&&overlay::key(code,event.type==SDL_EVENT_KEY_DOWN,event.key.repeat,overlay_mods(event.key.mod), {event.key.windowID,event.key.timestamp,window_name(event.key.windowID)});
 }
 case SDL_EVENT_TEXT_INPUT: return overlay::text(event.text.text);  // typed into an overlay text field
 case SDL_EVENT_MOUSE_MOTION:{
  if(!pointer || event.motion.windowID!=pointerId)return false;
  int w=1,h=1;SDL_GetWindowSize(pointer,&w,&h);
  return overlay::mouse_move(event.motion.x/std::max(1,w),event.motion.y/std::max(1,h), event.motion.which == SDL_TOUCH_MOUSEID);
 }
 case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:{
  if(!pointer || event.button.windowID!=pointerId)return false;
  int b=event.button.button==SDL_BUTTON_LEFT?0:event.button.button==SDL_BUTTON_RIGHT?1:event.button.button==SDL_BUTTON_MIDDLE?2:event.button.button==SDL_BUTTON_X1?3:event.button.button==SDL_BUTTON_X2?4:-1;
  if(b<0)return overlay::captures();
  int w=1,h=1;SDL_GetWindowSize(pointer,&w,&h);
  overlay::mouse_move(event.button.x/std::max(1,w),event.button.y/std::max(1,h), event.button.which == SDL_TOUCH_MOUSEID);
  return overlay::mouse_button(b,event.type==SDL_EVENT_MOUSE_BUTTON_DOWN, event.button.which == SDL_TOUCH_MOUSEID);
 }
 case SDL_EVENT_MOUSE_WHEEL:{
  if(!pointer || event.wheel.windowID!=pointerId)return false;
  float y=event.wheel.y,x=event.wheel.x;if(event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED){x=-x;y=-y;}
  return overlay::mouse_wheel(x,y);
 }
 case SDL_EVENT_WINDOW_MOUSE_LEAVE:
  if(pointer && event.window.windowID==pointerId)overlay::mouse_move(-FLT_MAX,-FLT_MAX);
  return false;
 case SDL_EVENT_WINDOW_MOUSE_ENTER:{
  if(!pointer || event.window.windowID!=pointerId)return false;
  float x,y;SDL_GetMouseState(&x,&y);
  int w=1,h=1;SDL_GetWindowSize(pointer,&w,&h);
  overlay::mouse_move(x/std::max(1,w),y/std::max(1,h));
  return false;
 }
 default:return false;
 }
}
static PadState keyboard_state(bool host){bool keys[256];for(int i=0;i<256;i++)keys[i]=(host&&g_keys[i])||g_script_keys[i];return g_mouse_bindings.read(input_map::current(), host && mods::mouse_bindings_on() && !overlay::captures() && !g_done, keys, screenshot::key_down, !mods::mouse_wheel_owned());}
// ---- rumble -----------------------------------------------------------------------------------
// The game's requests (VPADControlMotor / WPADControlMotor in runtime/src/hle) are kept by
// rumble.h; update() sets the motors from them on the main thread, with the rest of the input. A
// running motor is sent again every update with a short duration, so it never outlasts the
// requests by more than kRumbleRefreshMs; should the main loop stall (SDL ends a rumble only while
// it pumps events), a watchdog thread stops the motors after kRumbleStallMs.
// The motors are still while the option is off, the settings overlay is open (the game sees no
// input then), neither the TV nor the GamePad window has the focus (the controllers are idle then; with
// "Controller input in the background" on they keep running there, as the game plays on), and
// from the moment the process ends (quit, exit, crash): it ends without SDL_Quit, and XInput and
// HIDAPI controllers keep the last motor level they were sent after it.
constexpr Uint32 kRumbleRefreshMs=150,kRumbleStallMs=300;
static std::mutex g_pads_mu;  // g_controllers, g_rumble_*: the watchdog and exit paths run on other threads
static std::map<SDL_JoystickID,Uint16> g_rumble_sent;  // the level each controller runs at
static std::atomic<bool> g_rumble_quit{false};
static std::atomic<Uint64> g_rumble_update_ms{0};  // SDL_GetTicks of the latest update
static void rumble_all_locked(Uint16 level,Uint32 ms){
 // after SDL_Quit (a host that shuts SDL down, the tests) the gamepads are gone: an atexit or the
 // watchdog must not touch them (SDL 3.4 frees them; it crashed input_sdl_test at exit on Linux)
 if(!SDL_WasInit(SDL_INIT_GAMEPAD))return;
 for(auto id:g_rumble_controllers){
  auto i=g_controllers.find(id);
  if(i==g_controllers.end()||!SDL_GamepadConnected(i->second))continue;
  Uint16& sent=g_rumble_sent[id];
  // only the chosen controller's motor runs (level 0 also comes from the watchdog and exit threads,
  // which never ask the selector)
  const Uint16 own=level&&!pad_mine(id)?0:level;
  if(own||sent)SDL_RumbleGamepad(i->second,own,own,own?ms:0);
  if(rumble::log_enabled()&&own!=sent)LOG("[rumble] host: controller %u motor %.2f",(unsigned)id,own/65535.0);
  sent=own;
 }
}
#ifdef __ANDROID__
static void phone_rumble_level(Uint16 level) {
 static phone_rumble::Refresh refresh;
 if(!refresh.send(level,SDL_GetTicks()))return;
 auto* env=static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
 if(!env)return;
 jobject activity=static_cast<jobject>(SDL_GetAndroidActivity());
 if(!activity)return;
 jclass cls=env->GetObjectClass(activity);
 if(cls){
  if(jmethodID method=env->GetStaticMethodID(cls,"phoneRumble","(I)V"))env->CallStaticVoidMethod(cls,method,(jint)level);
  env->DeleteLocalRef(cls);
 }
 if(env->ExceptionCheck())env->ExceptionClear();
 env->DeleteLocalRef(activity);
}
#endif
static void apply_rumble(){
 g_rumble_update_ms=SDL_GetTicks();
#ifdef __ANDROID__
 const auto mode=phone_rumble::choice.load();
 // Avoid the touch-visibility clock query for phone-off/controller-only play.
 const bool touch=phone_rumble::touch_selected(mode!=phone_rumble::kOff && gfx::g_touch_controls,
                  phone_rumble::last_input_touch.load()) && gfx::touch_buttons_visible();
 const bool phone=phone_rumble::allowed(mode,touch,!g_rumble_controllers.empty());
 if(!phone)phone_rumble_level(0);
 if((g_rumble_controllers.empty()&&!phone)||g_rumble_quit)return;
#else
 if(g_rumble_controllers.empty()||g_rumble_quit)return;  // no controller with a motor: nothing to do
#endif
 // the share of "on" over the next host frame (the motor spins up and down slower than that)
 float level=rumble::host_level(1000000/60);
 if(overlay::is_open()||!controllers_live())level=0;  // the game cannot stop it from here
#ifdef __ANDROID__
 if(phone)phone_rumble_level((Uint16)(std::clamp(level,0.f,1.f)*0xFFFFu));
#endif
 std::lock_guard lk(g_pads_mu);
 g_rumble_update_ms=SDL_GetTicks();  // with the motors, under the lock: the watchdog decides on both at once
#ifdef __ANDROID__
 if(!phone_rumble::controller_allowed(mode))level=0;  // Rumble on: This device
#endif
 rumble_all_locked((Uint16)(std::clamp(level,0.f,1.f)*0xFFFFu),kRumbleRefreshMs);
}
static void rumble_watchdog(){
 while(!g_rumble_quit){
  SDL_Delay(100);
  if(SDL_GetTicks()-g_rumble_update_ms<kRumbleStallMs)continue;
  std::lock_guard lk(g_pads_mu);
  // again under the lock: an update may have run between the check above and here, and the level it
  // just sent must stand (stopping it raced the update: input_sdl_test on a busy Windows runner)
  if(SDL_GetTicks()-g_rumble_update_ms<kRumbleStallMs)continue;
  if(std::any_of(g_rumble_sent.begin(),g_rumble_sent.end(),[](auto& s){return s.second!=0;})){
   LOG("[rumble] the main loop stalls: motors stopped");
   rumble_all_locked(0,0);  // the next update runs them again
  }
 }
}
void stop_rumble_now(){
 g_rumble_quit=true;
 // crash handler: never wait for a thread that may be gone
 std::unique_lock lk(g_pads_mu,std::try_to_lock);
 if(lk.owns_lock())rumble_all_locked(0,0);
}
// SDL_EVENT_QUIT and closing the TV window end the process at once (std::_Exit in the renderer's
// loop): an event watch sees them as they arrive, before the loop does
static bool rumble_quit_watch(void*,SDL_Event* event){
 if(event->type==SDL_EVENT_QUIT||event->type==SDL_EVENT_TERMINATING||
    (event->type==SDL_EVENT_WINDOW_CLOSE_REQUESTED&&g_prompt_window&&event->window.windowID==SDL_GetWindowID(g_prompt_window)))
  stop_rumble_now();
 return true;
}
bool has_rumble(){return true;}
// ---- motion sensors (motion/motion.h) ------------------------------------------------------------
// Controllers with a gyro and an accelerometer (DualSense, DualShock 4, Switch Pro, Joy-Con, Steam Deck,
// ...) send both through SDL; the sensors run only while the gyro source is "controller" (they cost
// battery and bandwidth). A gyro sample goes to motion.h with the latest accelerometer sample.
static bool g_sensors_on=false;
static std::map<SDL_JoystickID,std::array<float,3>> g_accel;
// gyro watchdog: when a controller's sensors fall silent while the game window has the focus (SDL only sends
// controller events to a focused window), they are switched off and on again, which also makes SDL send a
// controller its sensor setup again (Bluetooth reconnects, another program reconfiguring it)
static std::map<SDL_JoystickID,uint64_t> g_sensor_seen,g_sensor_kick;  // SDL_GetTicks() of the last sample / re-enable
static bool has_motion(SDL_Gamepad* pad){return SDL_GamepadHasSensor(pad,SDL_SENSOR_GYRO)&&SDL_GamepadHasSensor(pad,SDL_SENSOR_ACCEL);}
static void set_sensors_locked(SDL_Gamepad* pad,bool on){
 if(!has_motion(pad))return;
 const bool g=SDL_SetGamepadSensorEnabled(pad,SDL_SENSOR_GYRO,on),a=SDL_SetGamepadSensorEnabled(pad,SDL_SENSOR_ACCEL,on);
 if(on&&!(g&&a))LOG("[gyro] %s: turning its motion sensors on failed: %s",SDL_GetGamepadName(pad),SDL_GetError());
 if(on)g_sensor_seen[SDL_GetGamepadID(pad)]=SDL_GetTicks();
}
// the controllers and the sensor-only devices (g_pads_mu held)
static std::vector<std::pair<SDL_JoystickID,SDL_Gamepad*>> motion_pads_locked(){
 std::vector<std::pair<SDL_JoystickID,SDL_Gamepad*>> v;
 for(auto [id,pad]:g_controllers)if(pad_mine(id))v.emplace_back(id,pad);
 v.insert(v.end(),g_sensor_only.begin(),g_sensor_only.end());
 return v;
}
// Steam Deck: the sensors are only sent while something switched them on (motion/deck_gyro.h, issue #1127)
static void feed_deck_imu_locked(const std::vector<std::pair<SDL_JoystickID,SDL_Gamepad*>>& pads){
 if(!g_deck_gyro)return;
 static const bool off=[]{const char* e=getenv("WWHD_DECK_IMU");return e&&!strcmp(e,"0");}();
 static uint64_t sent=0;
 const uint64_t now=SDL_GetTicks();
 if(off||!deck_gyro::imu_report_due(now,sent))return;
 for(auto [id,pad]:pads){
  if(!SDL_GamepadConnected(pad)||!has_motion(pad)||!deck_gyro::is_deck_controller(SDL_GetGamepadVendor(pad),SDL_GetGamepadProduct(pad)))continue;
  sent=now;
  const char* path=SDL_GetGamepadPath(pad);
  SDL_hid_device* dev=path?SDL_hid_open_path(path):nullptr;
  const auto report=deck_gyro::imu_on_report();
  const bool ok=dev&&SDL_hid_send_feature_report(dev,report.data(),report.size())==(int)report.size();
  if(dev)SDL_hid_close(dev);
  static int logged=-1;
  if(logged!=(int)ok){
   logged=ok;
   if(ok)LOG("[gyro] Steam Deck: switching the built-in controller's motion sensors on, every second while in use (WWHD_DECK_IMU=0 turns this off)");
   else LOG("[gyro] Steam Deck: could not switch the built-in controller's motion sensors on (%s)",SDL_GetError());
  }
 }
}
static void update_sensors(){
 const bool want=motion::wants_controller_sensors();
 std::lock_guard lk(g_pads_mu);
 const auto pads=motion_pads_locked();
 int n=0;for(auto [id,pad]:pads)if(SDL_GamepadConnected(pad)&&has_motion(pad))n++;
 motion::set_gyro_controllers(n);
 static bool focused=true;
 const bool focus=controllers_live();  // (the background option: SDL keeps sending samples there)
 if(focus!=focused){
  focused=focus;
  if(focus)for(auto& [id,t]:g_sensor_seen)t=SDL_GetTicks();  // events were paused: a fresh start for the watchdog
  if(g_sensors_on)LOG("[gyro] %s",focus?"controller events reach the game again":"the game window lost the focus (or Steam's menu is open): controller motion pauses until it is back");
 }
 if(want&&focus&&!getenv("WWHD_NO_HOST_INPUT"))feed_deck_imu_locked(pads);
 if(want==g_sensors_on){
  if(!want||!focus||getenv("WWHD_NO_HOST_INPUT"))return;
  const uint64_t now=SDL_GetTicks();
  for(auto [id,pad]:pads){
   if(!SDL_GamepadConnected(pad)||!has_motion(pad))continue;
   uint64_t& seen=g_sensor_seen[id];uint64_t& kick=g_sensor_kick[id];
   if(now-seen<2000||now-kick<5000)continue;
   if(seen>=kick)LOG("[gyro] %s: no motion samples for %.1f s, turning its sensors off and on again (every 5 s until they come)",SDL_GetGamepadName(pad),(now-seen)/1000.0);
   kick=now;
   const uint64_t before=seen;set_sensors_locked(pad,false);set_sensors_locked(pad,true);seen=before;
  }
  return;
 }
 g_sensors_on=want;g_accel.clear();
 for(auto [id,pad]:pads)set_sensors_locked(pad,want);
 if(want)LOG("[gyro] controller motion sensors on (%d controller(s) with a gyro)",n);
}
// a sensor-only Deck controller's gyro: only while the controller in use has none of its own (two gyros
// would fight over the aim); one line says which device delivers the gyro whenever that changes
static bool sensor_only_feeds(SDL_JoystickID which){
 if(!g_sensor_only.contains(which))return true;
 bool known=false,motion=false;const char* name=nullptr;
 if(auto i=g_controllers.find(g_active_pad);g_active_pad&&i!=g_controllers.end()){known=true;motion=has_motion(i->second);name=SDL_GetGamepadName(i->second);}
 const bool feeds=deck_gyro::sensor_only_feeds(known,motion);
 static int logged=-1;
 if(logged!=(int)feeds){
  logged=feeds;
  if(feeds)LOG("[gyro] Steam Deck: Controller gyro reads the built-in controller (id %u, sensors only; the buttons come from %s)",
               (unsigned)which,known?(name?name:"the controller in use"):"Steam Input's virtual pad");
  else LOG("[gyro] Steam Deck: Controller gyro reads %s (it has its own gyro); the built-in controller's is left out",name?name:"the controller in use");
 }
 return feeds;
}
static void sensor_event(const SDL_GamepadSensorEvent& e){
 if(e.sensor==SDL_SENSOR_ACCEL){g_accel[e.which]={e.data[0],e.data[1],e.data[2]};return;}
 if(e.sensor!=SDL_SENSOR_GYRO)return;
 if(!pad_mine(e.which)&&!g_sensor_only.contains(e.which))return;
 if(!sensor_only_feeds(e.which))return;
 auto a=g_accel.find(e.which);if(a==g_accel.end())return;
 motion::controller_sample((uint64_t)e.which,e.sensor_timestamp,e.data,a->second.data());
}
#ifdef __ANDROID__
// The device sensors are independent of gamepads. SDL reports natural-screen axes;
// remap them to the shown screen, then to the existing flat-controller fusion frame.
// No sensor subsystem/handles are opened on the default Off path.
static SDL_Sensor* g_device_gyro=nullptr;
static SDL_Sensor* g_device_accel=nullptr;
static bool g_device_attempted=false,g_device_subsystem=false,g_device_foreground=true,g_device_accel_seen=false;
static std::array<float,3> g_device_acceleration{};
static int g_device_rotation=-1;
static int orientation_quarters(SDL_DisplayOrientation orientation){
 switch(orientation){
 case SDL_ORIENTATION_PORTRAIT:return 0;
 case SDL_ORIENTATION_LANDSCAPE:return 1;
 case SDL_ORIENTATION_PORTRAIT_FLIPPED:return 2;
 case SDL_ORIENTATION_LANDSCAPE_FLIPPED:return 3;
 default:return -1;
 }
}
static void close_device_sensors(){
 if(g_device_gyro)SDL_CloseSensor(g_device_gyro);
 if(g_device_accel)SDL_CloseSensor(g_device_accel);
 g_device_gyro=g_device_accel=nullptr;
 if(g_device_subsystem)SDL_QuitSubSystem(SDL_INIT_SENSOR);
 g_device_subsystem=false;g_device_accel_seen=false;g_device_rotation=-1;
 motion::device_reset();
}
static void update_device_sensors(){
 SDL_Window* focused=motion::wants_device_sensors()?SDL_GetKeyboardFocus():nullptr;
 const bool want=focused&&g_device_foreground&&
                 !getenv("WWHD_NO_HOST_INPUT")&&!overlay::blocks_input();
 if(!want){
  if(g_device_attempted){close_device_sensors();g_device_attempted=false;}
  return;
 }
 if(!g_device_attempted){
  g_device_attempted=true;
  g_device_subsystem=SDL_InitSubSystem(SDL_INIT_SENSOR);
  if(g_device_subsystem){
   int count=0;auto* ids=SDL_GetSensors(&count);
   for(int i=0;i<count;i++){
    const auto type=SDL_GetSensorTypeForID(ids[i]);
    if(type==SDL_SENSOR_GYRO&&!g_device_gyro)g_device_gyro=SDL_OpenSensor(ids[i]);
    if(type==SDL_SENSOR_ACCEL&&!g_device_accel)g_device_accel=SDL_OpenSensor(ids[i]);
   }
   SDL_free(ids);
  }
  const bool available=g_device_gyro&&g_device_accel;
  motion::set_device_sensors_available(available);
  if(!available){LOG("[gyro] this device has no usable gyro/accelerometer pair: %s",SDL_GetError());close_device_sensors();return;}
  LOG("[gyro] this device's motion sensors on");
 }
 if(!g_device_gyro||!g_device_accel)return;
 auto display=SDL_GetDisplayForWindow(focused);
 if(!display)display=SDL_GetPrimaryDisplay();
 const int natural=orientation_quarters(SDL_GetNaturalDisplayOrientation(display));
 const int current=orientation_quarters(SDL_GetCurrentDisplayOrientation(display));
 const int rotation=natural<0||current<0?-1:(current-natural+4)%4;
 if(rotation!=g_device_rotation){
  // A bias/gravity estimate in the old axes cannot be carried into the new ones.
  // Leave the virtual GamePad pose alone, discard pending turns and await fresh acceleration.
  motion::device_reset();g_device_accel_seen=false;g_device_rotation=rotation;
 }
}
static void device_sensor_event(const SDL_SensorEvent& e){
 if(!g_device_gyro||!g_device_accel||g_device_rotation<0||!g_device_foreground||
    !SDL_GetKeyboardFocus()||overlay::blocks_input()||getenv("WWHD_NO_HOST_INPUT")||!motion::wants_device_sensors())return;
 if(e.which==SDL_GetSensorID(g_device_accel)){
  std::copy_n(e.data,3,g_device_acceleration.begin());g_device_accel_seen=true;return;
 }
 if(e.which!=SDL_GetSensorID(g_device_gyro)||!g_device_accel_seen)return;
 const auto g=motion::device_to_sdl({e.data[0],e.data[1],e.data[2]},g_device_rotation);
 const auto a=motion::device_to_sdl({g_device_acceleration[0],g_device_acceleration[1],g_device_acceleration[2]},g_device_rotation);
 const float gyro[3]={g.x,g.y,g.z},accel[3]={a.x,a.y,a.z};
 motion::device_sample(e.sensor_timestamp,gyro,accel);
}
#endif
// What a pad has printed on its face buttons, in the order kPadA, kPadB, kPadX, kPadY: south, east,
// west, north
static void pad_labels(SDL_Gamepad* pad,input_map::FaceLabel out[4]){
 using FL=input_map::FaceLabel;
 auto label=[&](SDL_GamepadButton b)->FL{
  switch(SDL_GetGamepadButtonLabel(pad,b)){
  case SDL_GAMEPAD_BUTTON_LABEL_A:return FL::kA;
  case SDL_GAMEPAD_BUTTON_LABEL_B:return FL::kB;
  case SDL_GAMEPAD_BUTTON_LABEL_X:return FL::kX;
  case SDL_GAMEPAD_BUTTON_LABEL_Y:return FL::kY;
  case SDL_GAMEPAD_BUTTON_LABEL_CROSS:return FL::kCross;
  case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:return FL::kCircle;
  case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:return FL::kSquare;
  case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:return FL::kTriangle;
  default:return FL::kUnknown;}};
 out[0]=label(SDL_GAMEPAD_BUTTON_SOUTH);out[1]=label(SDL_GAMEPAD_BUTTON_EAST);
 out[2]=label(SDL_GAMEPAD_BUTTON_WEST);out[3]=label(SDL_GAMEPAD_BUTTON_NORTH);
}
static bool pad_gamecube(SDL_Gamepad* pad){
 return input_map::is_gamecube(SDL_GetGamepadType(pad)==SDL_GAMEPAD_TYPE_GAMECUBE,SDL_GetGamepadVendor(pad),SDL_GetGamepadProduct(pad));
}
// What the dominant pad (first connected still present) has printed on its face buttons (issue #78's
// Automatic preset)
static void dominant_labels(input_map::FaceLabel out[4]){
 using FL=input_map::FaceLabel;
 for(int i=0;i<4;i++)out[i]=FL::kUnknown;
 std::lock_guard lk(g_pads_mu);
 for(SDL_JoystickID id:g_order){
  if(!pad_mine(id))continue;
  if(SDL_IsJoystickVirtual(id)&&!test_virtual_gamepad_detection())continue;  // #88's on-screen pad is not a pad to follow for labels
  auto i=g_controllers.find(id);if(i==g_controllers.end())continue;
  SDL_Gamepad* pad=i->second;
#ifdef __ANDROID__
  // Android keyboards with D-pad keys can be exposed by SDL as gamepads (qwerty2).
  // They have no complete face cluster and must not decide another pad's labels.
  if(!SDL_GamepadHasButton(pad,SDL_GAMEPAD_BUTTON_SOUTH) || !SDL_GamepadHasButton(pad,SDL_GAMEPAD_BUTTON_EAST) ||
     !SDL_GamepadHasButton(pad,SDL_GAMEPAD_BUTTON_WEST) || !SDL_GamepadHasButton(pad,SDL_GAMEPAD_BUTTON_NORTH))continue;
#endif
  pad_labels(pad,out);
  return;  // one pad decides, the first connected
 }
}
// outside g_pads_mu: input_map may write controls.json
static void note_dominant_labels(){
 input_map::FaceLabel labels[4];dominant_labels(labels);input_map::note_face_labels(labels);
 struct Candidate {std::string guid,name;bool detected,pc;};
 std::vector<Candidate> candidates;bool detected=false;
 {
  std::lock_guard lk(g_pads_mu);
  for(auto id:g_order){
   if(!pad_mine(id))continue;
   if(SDL_IsJoystickVirtual(id)&&!test_virtual_gamepad_detection())continue;
   auto it=g_controllers.find(id);if(it==g_controllers.end())continue;
   auto* pad=it->second;
   const bool type=SDL_GetGamepadType(pad)==SDL_GAMEPAD_TYPE_GAMECUBE;
   const bool gc=pad_gamecube(pad);
   if(candidates.empty())detected=gc;
   // SDL's GameCube type uses AXBY positions. Older PC database entries use ABXY.
   const bool pc=!type && !(SDL_GetGamepadVendor(pad)==0x057e && SDL_GetGamepadProduct(pad)==0x0337);
   if(auto who=g_ident.find(id);who!=g_ident.end())candidates.push_back({who->second.guid,who->second.name,gc,pc});
  }
 }
 input_map::note_gamecube(detected);
 auto m=input_map::current();
 bool changed=false;
 for(const auto& c:candidates)changed|=input_map::auto_gamecube(m,c.guid,c.name,c.detected,c.pc);
 if(changed)input_map::set_current(m);
}
// ---- Steam Deck: the built-in controller next to Steam Input (motion/deck_gyro.h, issue #566) ----
void prepare_deck_gyro(bool steam_deck){
 const char* env=getenv("WWHD_DECK_GYRO");
 g_deck_gyro=deck_gyro::enabled(steam_deck,env);
 if(!g_deck_gyro){
  if(steam_deck)LOG("[gyro] Steam Deck: the built-in controller's gyro next to Steam Input is off (WWHD_DECK_GYRO=%s)",env?env:"");
  return;
 }
 auto read_file=[](const std::string& path){
  std::string out;
  if(FILE* f=fopen(path.c_str(),"rb")){char b[4096];size_t n;while((n=fread(b,1,sizeof b,f))>0)out.append(b,n);fclose(f);}
  return out;};
 const auto p=deck_gyro::prepare(true,[](const char* name){return (const char*)getenv(name);},read_file);
 for(const auto& [name,value]:p.set){
  // SDL reads these as hints (an override hint wins over the environment) and, for the ignore lists, also
  // straight from the C library's environment (SDL_getenv_unsafe): SDL_setenv_unsafe sets that one and
  // SDL's own copy, the hint the rest
  SDL_setenv_unsafe(name.c_str(),value.c_str(),1);
  SDL_SetHintWithPriority(name.c_str(),value.c_str(),SDL_HINT_OVERRIDE);
 }
 LOG("[gyro] Steam Deck: the built-in controller may open next to Steam Input's virtual pad for its gyro (%s; SDL's HIDAPI "
     "Steam Deck driver on; WWHD_DECK_GYRO=0 turns this off)",p.was_ignored?"taken off Steam's controller ignore list":"Steam did not hide it");
}
// every connected gamepad, but `gone` (being removed)
static std::vector<deck_gyro::Pad> present_pads(SDL_JoystickID gone=0){
 std::vector<deck_gyro::Pad> v;
 int n=0;SDL_JoystickID* ids=SDL_GetGamepads(&n);
 for(int i=0;i<n;i++)if(ids[i]!=gone)v.push_back({(uint32_t)ids[i],SDL_GetGamepadVendorForID(ids[i]),SDL_GetGamepadProductForID(ids[i])});
 SDL_free(ids);
 return v;
}
static deck_gyro::Role deck_role(SDL_JoystickID id,SDL_JoystickID gone=0){
 if(!g_deck_gyro)return deck_gyro::Role::kController;
 const deck_gyro::Pad pad{(uint32_t)id,SDL_GetGamepadVendorForID(id),SDL_GetGamepadProductForID(id)};
 return deck_gyro::role(true,pad,present_pads(gone));
}
// g_pads_mu held
static void open_sensor_only_locked(SDL_JoystickID id){
 SDL_Gamepad* pad=SDL_OpenGamepad(id);
 if(!pad){
  LOG("[gyro] Steam Deck: opening the built-in controller for its gyro failed (%s): Controller gyro as before (Steam Input's virtual pad has no gyro)",SDL_GetError());
  g_deck_reported=true;return;
 }
 g_sensor_only[id]=pad;g_deck_reported=true;
 const bool motion=has_motion(pad);
 LOG("[gyro] Steam Deck: built-in controller opened for its gyro only (id %u%s); its buttons stay with Steam Input's virtual pad",
     (unsigned)id,motion?"":", but SDL reports no gyro and accelerometer for it: Controller gyro as before");
 if(g_sensors_on)set_sensors_locked(pad,true);
}
static void open_controller(SDL_JoystickID id);
static void close_controller(SDL_JoystickID id);
// after a controller came or went: a Deck controller that should change its role (Steam's virtual pad
// came or went) is closed and opened again in the new one
static void rebalance_deck(SDL_JoystickID gone=0){
 if(!g_deck_gyro)return;
 std::vector<SDL_JoystickID> flip;
 {std::lock_guard lk(g_pads_mu);
  for(const auto& p:present_pads(gone)){
   const bool sensor=deck_role(p.id,gone)==deck_gyro::Role::kSensorOnly;
   if((sensor&&g_controllers.contains(p.id))||(!sensor&&g_sensor_only.contains(p.id)))flip.push_back(p.id);
  }}
 for(SDL_JoystickID id:flip){
  LOG("[gyro] Steam Deck: the built-in controller becomes %s",deck_role(id,gone)==deck_gyro::Role::kSensorOnly?
      "a sensor-only device (Steam Input's virtual pad connected)":"the normal controller (no Steam Input virtual pad)");
  close_controller(id);open_controller(id);
 }
}
// one line when Steam Input's virtual pad is there but the Deck's controller never shows up (5 s)
static void deck_watch(){
 if(!g_deck_gyro||g_deck_reported)return;
 static uint64_t since=0;
 bool steam=false;
 {std::lock_guard lk(g_pads_mu);
  if(!g_sensor_only.empty()){g_deck_reported=true;return;}
  for(auto [id,pad]:g_controllers)if(deck_gyro::is_steam_virtual_pad(SDL_GetGamepadVendor(pad),SDL_GetGamepadProduct(pad)))steam=true;}
 if(!steam){since=0;return;}
 if(!since)since=SDL_GetTicks();
 if(SDL_GetTicks()-since<5000)return;
 g_deck_reported=true;
 LOG("[gyro] Steam Deck: the built-in controller did not show up next to Steam Input's virtual pad: Controller gyro has no "
     "sensors to read (as before #566); Steam's gyro to mouse (Gyro source: Mouse) or a Cemuhook server still work");
}
static void open_controller(SDL_JoystickID id){
#ifdef __ANDROID__
 if(!SDL_IsJoystickVirtual(id))phone_rumble::last_input_touch=false;
#endif
 std::lock_guard lk(g_pads_mu);
 if(g_controllers.contains(id)||g_sensor_only.contains(id))return;
 if(deck_role(id)==deck_gyro::Role::kSensorOnly){open_sensor_only_locked(id);return;}
#ifdef __ANDROID__
 if(android_controller::corrected(SDL_GetGamepadVendorForID(id),SDL_GetGamepadProductForID(id))) {
  const bool odin=android_controller::odin(SDL_GetGamepadVendorForID(id),SDL_GetGamepadProductForID(id));
  const char* device=odin?"Odin":"RG DDS";
  if(char* original=SDL_GetGamepadMappingForID(id)) {
   LOG("[input] %s SDL mapping before correction: %s",device,original);
   const auto corrected=android_controller::mapping(SDL_GetGamepadVendorForID(id),SDL_GetGamepadProductForID(id),original);
   if(SDL_AddGamepadMapping(corrected.c_str())>=0)LOG(odin?"[input] applied Odin 2020:0111 Nintendo face-position mapping"
                                                         :"[input] applied RG DDS 484B:1101 explicit mapping (#1098)");
   else LOG("[input] %s mapping correction failed: %s",device,SDL_GetError());
   SDL_free(original);
  }
 }
#endif
 if(auto* pad=SDL_OpenGamepad(id)){g_controllers[id]=pad;g_order.push_back(id);
  // every connected device is listed: the host combines all of them (strongest input wins), so a
  // second device (e.g. Steam Input's virtual pad next to the physical one) shows up in bug reports
  const char* name=SDL_GetGamepadName(pad);
  LOG("[input] controller connected: %s (id %u, vendor %04X, product %04X, type %d)",name?name:"?",(unsigned)id,
      SDL_GetGamepadVendor(pad),SDL_GetGamepadProduct(pad),(int)SDL_GetGamepadType(pad));
#ifdef __ANDROID__
  char* mapping=SDL_GetGamepadMapping(pad);
  LOG("[input] SDL controller face labels: id=%u south=%d east=%d west=%d north=%d mapping=%s",(unsigned)id,
      (int)SDL_GetGamepadButtonLabel(pad,SDL_GAMEPAD_BUTTON_SOUTH),
      (int)SDL_GetGamepadButtonLabel(pad,SDL_GAMEPAD_BUTTON_EAST),
      (int)SDL_GetGamepadButtonLabel(pad,SDL_GAMEPAD_BUTTON_WEST),
      (int)SDL_GetGamepadButtonLabel(pad,SDL_GAMEPAD_BUTTON_NORTH),mapping?mapping:"?");
  SDL_free(mapping);
#endif
  // asking for a rumble of zero intensity also tells us whether the controller has a motor
  if(SDL_RumbleGamepad(pad,0,0,0))g_rumble_controllers.insert(id);
  if(g_sensors_on)set_sensors_locked(pad,true);
  PadIdentity& who=g_ident[id];
  char guid[33]={};SDL_GUIDToString(SDL_GetGamepadGUIDForID(id),guid,sizeof guid);
  who.guid=guid;who.name=name?name:"";who.is_virtual=SDL_IsJoystickVirtual(id);
  input::ControllerInfo& c=who.info;
  c.id=id;c.guid=who.guid;c.name=who.name;c.is_virtual=who.is_virtual;
  c.vendor=SDL_GetGamepadVendor(pad);c.product=SDL_GetGamepadProduct(pad);c.version=SDL_GetGamepadProductVersion(pad);
  if(const char* t=SDL_GetGamepadStringForType(SDL_GetGamepadType(pad)))c.type=t;
  if(const char* p=SDL_GetGamepadPath(pad))c.path=p;
  if(const char* sn=SDL_GetGamepadSerial(pad))c.serial=sn;
  const SDL_PropertiesID props=SDL_GetGamepadProperties(pad);
  c.rumble=SDL_GetBooleanProperty(props,SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN,false)||g_rumble_controllers.contains(id);
  c.trigger_rumble=SDL_GetBooleanProperty(props,SDL_PROP_GAMEPAD_CAP_TRIGGER_RUMBLE_BOOLEAN,false);
  c.led=SDL_GetBooleanProperty(props,SDL_PROP_GAMEPAD_CAP_RGB_LED_BOOLEAN,false)||SDL_GetBooleanProperty(props,SDL_PROP_GAMEPAD_CAP_MONO_LED_BOOLEAN,false);
  c.gyro=SDL_GamepadHasSensor(pad,SDL_SENSOR_GYRO);c.accel=SDL_GamepadHasSensor(pad,SDL_SENSOR_ACCEL);
  if(SDL_Joystick* j=SDL_GetGamepadJoystick(pad)){c.buttons=SDL_GetNumJoystickButtons(j);c.axes=SDL_GetNumJoystickAxes(j);c.hats=SDL_GetNumJoystickHats(j);}
  c.touchpads=SDL_GetNumGamepadTouchpads(pad);
  auto label=[&](SDL_GamepadButton b)->uint8_t{
   switch(SDL_GetGamepadButtonLabel(pad,b)){
   case SDL_GAMEPAD_BUTTON_LABEL_A:return (uint8_t)input_map::FaceLabel::kA;
   case SDL_GAMEPAD_BUTTON_LABEL_B:return (uint8_t)input_map::FaceLabel::kB;
   case SDL_GAMEPAD_BUTTON_LABEL_X:return (uint8_t)input_map::FaceLabel::kX;
   case SDL_GAMEPAD_BUTTON_LABEL_Y:return (uint8_t)input_map::FaceLabel::kY;
   case SDL_GAMEPAD_BUTTON_LABEL_CROSS:return (uint8_t)input_map::FaceLabel::kCross;
   case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:return (uint8_t)input_map::FaceLabel::kCircle;
   case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:return (uint8_t)input_map::FaceLabel::kSquare;
   case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:return (uint8_t)input_map::FaceLabel::kTriangle;
   default:return 0;}};
  c.labels[0]=label(SDL_GAMEPAD_BUTTON_SOUTH);c.labels[1]=label(SDL_GAMEPAD_BUTTON_EAST);
  c.labels[2]=label(SDL_GAMEPAD_BUTTON_WEST);c.labels[3]=label(SDL_GAMEPAD_BUTTON_NORTH);
  // a new controller (no bindings of its own, not declined) is offered the setup when it is first used
  if(!who.is_virtual&&input_map::setup_offer_due(input_map::current(),who.guid,who.name,false))g_offer_pending.insert(id);
  LOG("[input] controller %s: guid %s%s",who.name.c_str(),guid,input_map::profile_index(input_map::current(),who.guid,who.name)>=0?", its own bindings":"");}
}
static void close_controller(SDL_JoystickID id){
 {std::lock_guard lk(g_pads_mu);
  if(auto s=g_sensor_only.find(id);s!=g_sensor_only.end()){SDL_CloseGamepad(s->second);g_sensor_only.erase(s);LOG("[gyro] Steam Deck: built-in controller (sensors only) closed: id %u",(unsigned)id);}
  auto i=g_controllers.find(id);if(i!=g_controllers.end()){SDL_CloseGamepad(i->second);g_controllers.erase(i);LOG("[input] controller disconnected: id %u",(unsigned)id);}
  std::erase(g_order,id);
  g_rumble_controllers.erase(id);g_rumble_sent.erase(id);g_accel.erase(id);g_start_gates.erase(id);g_ident.erase(id);g_offer_pending.erase(id);
  g_sensor_seen.erase(id);g_sensor_kick.erase(id);}
 motion::controller_gone(id);
 note_dominant_labels();  // the dominant pad may have changed
}
#ifdef __ANDROID__
extern "C" JNIEXPORT void JNICALL Java_org_libsdl_app_SDLControllerManager_nativeRequestDeviceRefresh(JNIEnv* env, jclass type) {
 static std::atomic<bool> queued{false};
 if(queued.exchange(true))return;
 auto global=(jclass)env->NewGlobalRef(type);
 if(!global){queued=false;return;}
 hostui::post([global] {
  queued=false;
  auto* env=(JNIEnv*)SDL_GetAndroidJNIEnv();
  // Match SDL's existing lock order. Calling Java's synchronized enumeration
  // from the UI listener directly could deadlock against SDL's input pump.
  SDL_LockJoysticks();
  const auto method=env->GetStaticMethodID(global,"pollInputDevices","()V");
  if(method)env->CallStaticVoidMethod(global,method);
  const bool failed=env->ExceptionCheck();
  if(failed)env->ExceptionClear();
  SDL_UnlockJoysticks();
  env->DeleteGlobalRef(global);
  if(failed){LOG("[input] Android controller refresh failed");return;}
  int count=0;auto* ids=SDL_GetGamepads(&count);
  for(int i=0;i<count;++i)open_controller(ids[i]);
  SDL_free(ids);note_dominant_labels();
 });
}
#endif
void init(){
 wwhd_trace::sink = [](const char* line) { LOG("[overlay-trace] %s",line); };
 if(!wwhd_trace::handoff()) LOG("[overlay] diagnostic mouse handoff disabled (WWHD_OVERLAY_MOUSE_HANDOFF=0)");
 input_map::load_startup();
#if !defined(__ANDROID__) && !defined(_WIN32)
 remote_pad::set_host_supported();
 remote_pad::start_from_env();
#endif
 apply_background_hint();  // before the controllers open (SDL also follows a later change)
 // WWHD_NO_GAMEPAD only hides the GamePad screen window; WWHD_NO_CONTROLLERS turns off host controllers
 if(!getenv("WWHD_NO_CONTROLLERS")) {
  if(!SDL_InitSubSystem(SDL_INIT_GAMEPAD)){LOG("[input] SDL gamepad initialization: %s",SDL_GetError());return;}
  int count=0;auto* ids=SDL_GetGamepads(&count);for(int i=0;i<count;i++)open_controller(ids[i]);SDL_free(ids);
  rebalance_deck();
  note_dominant_labels();  // before the first read, so Automatic is settled at startup
  SDL_AddEventWatch(rumble_quit_watch,nullptr);
  atexit(stop_rumble_now);  // std::exit: the game's exit(), its main thread returned
  std::thread(rumble_watchdog).detach();
#ifndef __ANDROID__
  steam_overlay::start();  // Gaming Mode only (gamescope): Steam's menus over the game pause the controllers
#endif
 }
}
static std::string utf8(const std::u16string& text){
 std::string out;
 for(size_t i=0;i<text.size();i++){
  uint32_t c=text[i];if(c>=0xD800&&c<=0xDBFF&&i+1<text.size()&&text[i+1]>=0xDC00&&text[i+1]<=0xDFFF)c=0x10000+((c-0xD800)<<10)+(text[++i]-0xDC00);
  if(c<0x80)out.push_back((char)c);
  else if(c<0x800){out.push_back((char)(0xC0|(c>>6)));out.push_back((char)(0x80|(c&63)));}
  else if(c<0x10000){out.push_back((char)(0xE0|(c>>12)));out.push_back((char)(0x80|((c>>6)&63)));out.push_back((char)(0x80|(c&63)));}
  else{out.push_back((char)(0xF0|(c>>18)));out.push_back((char)(0x80|((c>>12)&63)));out.push_back((char)(0x80|((c>>6)&63)));out.push_back((char)(0x80|(c&63)));}
 }return out;
}
// The game's other windows (the GamePad window, where "Use the GamePad to input" invites a click) take
// the typing too: text input only on the TV window lost every key typed after clicking the GamePad.
static std::vector<std::pair<SDL_Window*,std::string>> g_other_titles;
static void other_windows_text_input(bool on){
 if(on){g_other_titles.clear();int n=0;if(SDL_Window** ws=SDL_GetWindows(&n)){for(int i=0;i<n;i++)if(ws[i]!=g_prompt_window){g_other_titles.push_back({ws[i],SDL_GetWindowTitle(ws[i])});SDL_StartTextInput(ws[i]);}SDL_free(ws);}}
 else{for(auto& [w,t]:g_other_titles){SDL_StopTextInput(w);SDL_SetWindowTitle(w,t.c_str());}g_other_titles.clear();}
}
static void show_prompt(){
 const std::string title="Enter text (Enter confirms, Escape cancels): "+utf8(g_text);
 if(g_prompt_window)SDL_SetWindowTitle(g_prompt_window,title.c_str());
 for(auto& [w,t]:g_other_titles)SDL_SetWindowTitle(w,title.c_str());
}
// std::exchange, not std::move: libc++ leaves a moved-from std::function set, which kept the
// prompt "active" after the first text (keys swallowed, later prompts never opened).
static void finish_prompt(bool ok){
 auto done=std::exchange(g_done,nullptr);auto text=std::move(g_text);
 if(g_prompt_window){SDL_StopTextInput(g_prompt_window);SDL_SetWindowTitle(g_prompt_window,g_previous_title.c_str());}
 other_windows_text_input(false);
 release_keys();if(done)done(ok,std::move(text));
}
// Some controllers (GameSir) also register a virtual touch screen and a keyboard with Android and
// send touches and keys for their buttons (mapping modes of the maker's app). Touches only count
// from touch devices that are not a connected controller.
bool touch_from_controller(SDL_TouchID id){
#ifdef __ANDROID__
 static std::map<SDL_TouchID,bool> known;
 if(auto it=known.find(id);it!=known.end())return it->second;
 const char* name=SDL_GetTouchDeviceName(id);bool fromPad=false;
 if(name)for(auto [pid,pad]:g_controllers)if(const char* pn=SDL_GetGamepadName(pad))if(*pn&&!strncmp(name,pn,strlen(pn)))fromPad=true;
 LOG("[input] touch device %s%s",name?name:"?",fromPad?": a controller's, ignored":"");
 known[id]=fromPad;return fromPad;
#else
 (void)id;return false;
#endif
}
// debug: WWHD_TEST_POST_KEYS=300:F1,410:Down,420:Return,430:K/30 (held 30 frames),500:Text=Tetra pushes key
// presses (and typed text) at TV frames into SDL's event queue, as gfx/input.mm does on macOS: they take the
// real path in hidden test runs and reach only the settings overlay and the game's text prompt.
// Mouse1..Mouse5 click in the TV window (the mouse camera captures the pointer; needs host input);
// Mouse1@0.04:0.5 clicks at that point of the TV window (0..1 from its top left; default its top left corner).
static constexpr Uint64 kTestEventTime=4242;  // timestamp that marks them
static bool test_event(const SDL_Event& e){return e.common.timestamp==kTestEventTime;}
static void post_test_keys(){
 struct Post{uint64_t frame;SDL_Scancode code;bool down;std::string text;SDL_Keymod mods=SDL_KMOD_NONE;Uint8 button=0;float fx=-1,fy=-1;};
 static std::vector<Post> posts=[]{
  std::vector<Post> v;const char* e=getenv("WWHD_TEST_POST_KEYS");
  for(const char* p=e;p&&*p;){
   char* end;uint64_t f=strtoull(p,&end,10);if(*end!=':')break;p=end+1;
   size_t len=strcspn(p,",");std::string k(p,len);p+=len+(p[len]==',');
   if(k.rfind("Text=",0)==0){v.push_back({f,SDL_SCANCODE_UNKNOWN,true,k.substr(5)});continue;}
   uint64_t hold=0;if(size_t sl=k.find('/');sl!=std::string::npos){hold=strtoull(k.c_str()+sl+1,nullptr,10);k.resize(sl);}
   SDL_Keymod mods=SDL_KMOD_NONE;
   for(;;){
    if(k.rfind("Shift+",0)==0){mods=SDL_Keymod(mods|SDL_KMOD_SHIFT);k=k.substr(6);}
    else if(k.rfind("Ctrl+",0)==0){mods=SDL_Keymod(mods|SDL_KMOD_CTRL);k=k.substr(5);}
    else if(k.rfind("Alt+",0)==0){mods=SDL_Keymod(mods|SDL_KMOD_ALT);k=k.substr(4);}
    else if(k.rfind("Cmd+",0)==0){mods=SDL_Keymod(mods|SDL_KMOD_GUI);k=k.substr(4);}
    else break;
   }
   float fx=-1,fy=-1;if(size_t at=k.find('@');at!=std::string::npos){if(sscanf(k.c_str()+at+1,"%f:%f",&fx,&fy)!=2)fx=fy=-1;k.resize(at);}
   int code=input_map::key_from_id(k);SDL_Scancode sc=SDL_SCANCODE_UNKNOWN;
   if(code>=input_map::kMouse1&&code<input_map::kMouse1+5){
    static constexpr Uint8 kButtons[]={SDL_BUTTON_LEFT,SDL_BUTTON_RIGHT,SDL_BUTTON_MIDDLE,SDL_BUTTON_X1,SDL_BUTTON_X2};
    const Uint8 button=kButtons[code-input_map::kMouse1];
    v.push_back({f,sc,true,{},mods,button,fx,fy});v.push_back({f+hold,sc,false,{},mods,button,fx,fy});continue;
   }
   for(int i=0;i<SDL_SCANCODE_COUNT&&code!=input_map::kNoKey;i++)if(keycode((SDL_Scancode)i)==code){sc=(SDL_Scancode)i;break;}
   if(sc==SDL_SCANCODE_UNKNOWN){LOG("[input] WWHD_TEST_POST_KEYS: unknown key %s",k.c_str());continue;}
   v.push_back({f,sc,true,{},mods});v.push_back({f+hold,sc,false,{},mods});
  }
  std::stable_sort(v.begin(),v.end(),[](const Post& a,const Post& b){return a.frame<b.frame;});
  return v;
 }();
 static size_t next=0;static std::deque<std::string> texts;  // SDL keeps the text pointer
 for(;next<posts.size()&&render::frame_count()>=posts[next].frame;next++){
  const Post& p=posts[next];SDL_Event e{};e.common.timestamp=kTestEventTime;
  if(!p.text.empty()){texts.push_back(p.text);e.type=SDL_EVENT_TEXT_INPUT;e.text.windowID=g_prompt_window?SDL_GetWindowID(g_prompt_window):0;e.text.text=texts.back().c_str();}
  else if(p.button){
   e.type=p.down?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP;e.button.button=p.button;e.button.down=p.down;e.button.which=1;
   e.button.windowID=g_prompt_window?SDL_GetWindowID(g_prompt_window):0;
   if(p.fx>=0&&g_prompt_window){int w=0,h=0;SDL_GetWindowSize(g_prompt_window,&w,&h);e.button.x=p.fx*float(w);e.button.y=p.fy*float(h);}
   LOG("[input] test mouse button %d %s at frame %llu (%.0f, %.0f)",p.button,p.down?"down":"up",(unsigned long long)render::frame_count(),double(e.button.x),double(e.button.y));
   SDL_PushEvent(&e);continue;
  }
  else{e.type=p.down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.scancode=p.code;e.key.down=p.down;e.key.mod=p.mods;e.key.windowID=g_prompt_window?SDL_GetWindowID(g_prompt_window):0;}
  LOG("[input] test %s %s%s at frame %llu",p.text.empty()?"key":"text",p.text.empty()?SDL_GetScancodeName(p.code):p.text.c_str(),p.text.empty()?(p.down?" down":" up"):"",(unsigned long long)render::frame_count());
  SDL_PushEvent(&e);
 }
}
// debug: WWHD_TEST_VIRTUAL_PAD=2000-2010:a,2100-2105:start attaches an SDL virtual gamepad and holds its
// buttons (SDL gamepad button names) during TV frame ranges (script frames with WWHD_TEST_FIXED_SEED, as
// WWHD_PRESS). Unlike WWHD_PRESS the presses take SDL's own
// path and the host's focus rule (window_focus.h; issue #267: a hidden run has no focus, so they reach the
// game only with controller input in the background on; issue #406: with SDL_VIDEO_DRIVER=offscreen a shown
// window takes the focus, so a shown GamePad window holds it). Just before the first range a window focus
// loss is posted for the TV window, as the window manager sends it. Needs host input (no WWHD_NO_HOST_INPUT); to leave real
// controllers out, start with SDL_JOYSTICK_HIDAPI=0 SDL_JOYSTICK_MFI=0 SDL_JOYSTICK_IOKIT=0 (macOS).
static void test_virtual_pad(){
 struct Hold{uint64_t from,to;SDL_GamepadButton button;};
 static const std::vector<Hold> holds=[]{
  std::vector<Hold> v;const char* e=getenv("WWHD_TEST_VIRTUAL_PAD");
  for(const char* p=e;p&&*p;){
   char* end;const uint64_t a=strtoull(p,&end,10);if(*end!='-')break;
   const uint64_t b=strtoull(end+1,&end,10);if(*end!=':')break;p=end+1;
   const size_t len=strcspn(p,",");const std::string name(p,len);p+=len+(p[len]==',');
   const SDL_GamepadButton button=SDL_GetGamepadButtonFromString(name.c_str());
   if(button==SDL_GAMEPAD_BUTTON_INVALID){LOG("[input] WWHD_TEST_VIRTUAL_PAD: unknown button %s",name.c_str());continue;}
   v.push_back({a,b,button});
  }
  return v;
 }();
 static SDL_Joystick* pad=nullptr;static bool failed=false;
 if(holds.empty()||failed||!SDL_WasInit(SDL_INIT_GAMEPAD))return;
 if(!pad){
  SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
  d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=SDL_GAMEPAD_AXIS_COUNT;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.name="WWHD test virtual pad";
  const SDL_JoystickID id=SDL_AttachVirtualJoystick(&d);
  pad=id?SDL_OpenJoystick(id):nullptr;
  LOG("[input] test virtual pad %u %s",(unsigned)id,pad?"attached":SDL_GetError());
  if(!pad){failed=true;return;}
 }
 const uint64_t frame=fixed_seed::script_frame(render::frame_count());  // as WWHD_PRESS (WWHD_TEST_FIXED_SEED: from the boot's anchor)
 static bool focusPosted=false;
 if(!focusPosted&&g_prompt_window&&frame+1>=holds.front().from){
  focusPosted=true;SDL_Event e{};e.type=SDL_EVENT_WINDOW_FOCUS_LOST;e.window.windowID=SDL_GetWindowID(g_prompt_window);SDL_PushEvent(&e);
  LOG("[input] test virtual pad: focus loss posted at frame %llu (a window has the keyboard: %s; controller input in the background: %s)",
      (unsigned long long)frame,SDL_GetKeyboardFocus()?"yes":"no",background_controllers()?"on":"off");
 }
 static bool held[SDL_GAMEPAD_BUTTON_COUNT]={};
 bool want[SDL_GAMEPAD_BUTTON_COUNT]={};
 for(const Hold& h:holds)if(frame>=h.from&&frame<=h.to)want[h.button]=true;
 for(int b=0;b<SDL_GAMEPAD_BUTTON_COUNT;b++)if(want[b]!=held[b]){
  held[b]=want[b];SDL_SetJoystickVirtualButton(pad,b,want[b]);
  LOG("[input] test virtual pad: %s %s at frame %llu",SDL_GetGamepadStringForButton((SDL_GamepadButton)b),want[b]?"down":"up",(unsigned long long)frame);
 }
}
// The overlay's text prompt (overlay/text_entry.h) while the menu is not over it: typed text (SDL text
// input, input method composition) and the keys of every game window. True = the prompt took the event.
static bool text_entry_event(const SDL_Event& event){
 if(!text_entry::active()||overlay::is_open())return false;
 if(getenv("WWHD_NO_HOST_INPUT")&&!test_event(event))return false;
 switch(event.type){
 case SDL_EVENT_TEXT_INPUT:text_entry::text(event.text.text);return true;
 case SDL_EVENT_TEXT_EDITING:text_entry::preedit(event.edit.text);return true;
 case SDL_EVENT_KEY_DOWN:case SDL_EVENT_KEY_UP:{
  int code=keycode(event.key.scancode);
  return code>=0&&overlay::key(code,event.type==SDL_EVENT_KEY_DOWN,event.key.repeat,overlay_mods(event.key.mod), {event.key.windowID,event.key.timestamp,window_name(event.key.windowID)});
 }
 default:return false;
 }
}
int physical_keycode(int scancode) { return keycode(static_cast<SDL_Scancode>(scancode)); }
void handle_event(const SDL_Event& event){
 // Defer focus loss until update(), after the event queue drains: a TV -> GamePad
 // handoff must move the menu rather than close it between the loss and gain events.
 if(event.type==SDL_EVENT_WINDOW_FOCUS_GAINED)
  update_overlay_window(SDL_GetWindowFromID(event.window.windowID));
 else if(event.type==SDL_EVENT_WINDOW_HIDDEN || event.type==SDL_EVENT_WINDOW_MINIMIZED ||
           event.type==SDL_EVENT_WINDOW_SHOWN || event.type==SDL_EVENT_WINDOW_RESTORED)
  update_overlay_window(SDL_GetKeyboardFocus());
#ifdef __ANDROID__
 if(event.type==SDL_EVENT_WILL_ENTER_BACKGROUND||event.type==SDL_EVENT_TERMINATING){
  g_device_foreground=false;close_device_sensors();g_device_attempted=false;
 }
 if(event.type==SDL_EVENT_DID_ENTER_FOREGROUND)g_device_foreground=true;
 if(event.type==SDL_EVENT_DISPLAY_ORIENTATION)update_device_sensors();
 if(event.type==SDL_EVENT_SENSOR_UPDATE){device_sensor_event(event.sensor);return;}
#endif
 if((event.type==SDL_EVENT_AUDIO_DEVICE_ADDED||event.type==SDL_EVENT_AUDIO_DEVICE_REMOVED||event.type==SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED)&&!event.adevice.recording)audio::flush();
#ifdef __ANDROID__
 // Showing touch buttons alone does not select phone feedback. Actual touch-pad input
 // selects it; physical-controller or keyboard input deselects the phone again.
 if(event.type==SDL_EVENT_KEY_DOWN ||
    (event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN && !SDL_IsJoystickVirtual(event.gbutton.which)) ||
    (event.type==SDL_EVENT_GAMEPAD_AXIS_MOTION && std::abs(int(event.gaxis.value))>8192 && !SDL_IsJoystickVirtual(event.gaxis.which)))
  phone_rumble::last_input_touch=false;
#endif
 if (event.type==SDL_EVENT_MOUSE_REMOVED) {
  std::lock_guard lk(g_mu);g_mouse_bindings.remove_device(event.mdevice.which);
 }
 if (!getenv("WWHD_NO_HOST_INPUT")) {
  // captured, or released for a game menu the mouse can use (issue #733, menu_pointer.h)
  const bool eligible = g_prompt_window && mods::mouse_bindings_on() && !overlay::captures() && !g_done;
  if (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_UP) {
   int b=event.button.button==SDL_BUTTON_LEFT?0:event.button.button==SDL_BUTTON_RIGHT?1:event.button.button==SDL_BUTTON_MIDDLE?2:event.button.button==SDL_BUTTON_X1?3:event.button.button==SDL_BUTTON_X2?4:-1;
   const bool down=event.type==SDL_EVENT_MOUSE_BUTTON_DOWN;
   const bool tv=g_prompt_window&&event.button.windowID==SDL_GetWindowID(g_prompt_window)&&event.button.which!=SDL_TOUCH_MOUSEID;
   // the click that brought the game window to the front only focuses it (menu_pointer::FocusClick, #844)
   const bool focusing=down&&tv&&g_focus_click.press(SDL_GetTicks());
   if (b>=0 && event.button.which!=SDL_TOUCH_MOUSEID && game_window(event.button.windowID) && !focusing &&
       overlay::pointer_shortcut(input_map::kMouse1+b,down)) return;
   mouse_binding_button(event.button.which,b,down,eligible && tv && !focusing);
   if (down && b>=0 && !(eligible && tv && !focusing) && !input_map::key_users(input_map::current(),input_map::kMouse1+b).empty())
    note_ignored_mouse(b,menu_pointer::ignored_mouse_press(overlay::captures()||g_done,tv,focusing,mods::mouse_bindings_on()));
  }
  if(event.type==SDL_EVENT_MOUSE_WHEEL) {
   float y=event.wheel.y; if(event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED)y=-y;
   if (y!=0 && event.wheel.which!=SDL_TOUCH_MOUSEID && game_window(event.wheel.windowID) &&
       overlay::pointer_shortcut(y>0?input_map::kWheelUp:input_map::kWheelDown,true)) return;
   mouse_binding_wheel(y,eligible && event.wheel.which != SDL_TOUCH_MOUSEID && event.wheel.windowID==SDL_GetWindowID(g_prompt_window) && !mods::mouse_wheel_owned());
  }
 }
 if(overlay::captures())mods::update_mouse();
 else if(mods::handle_mouse_event(event))return;
 if(event.type==SDL_EVENT_GAMEPAD_ADDED&&!getenv("WWHD_NO_CONTROLLERS")){open_controller(event.gdevice.which);rebalance_deck();note_dominant_labels();}
 if(event.type==SDL_EVENT_GAMEPAD_REMOVED){close_controller(event.gdevice.which);rebalance_deck(event.gdevice.which);}
 // a device SDL sees only as a joystick (no gamepad mapping) is not used; say so for bug reports (#556)
 if(event.type==SDL_EVENT_JOYSTICK_ADDED&&!SDL_IsGamepad(event.jdevice.which)){
  const char* n=SDL_GetJoystickNameForID(event.jdevice.which);
  LOG("[input] joystick without a gamepad mapping, not used: %s (vendor %04X, product %04X)",n?n:"?",
      SDL_GetJoystickVendorForID(event.jdevice.which),SDL_GetJoystickProductForID(event.jdevice.which));}
 if(event.type==SDL_EVENT_GAMEPAD_SENSOR_UPDATE){g_sensor_seen[event.gsensor.which]=SDL_GetTicks();if(!getenv("WWHD_NO_HOST_INPUT")&&!overlay::blocks_input()&&controller_values_live())sensor_event(event.gsensor);return;}
 static const bool trace=getenv("WWHD_OVERLAY_TRACE")&&std::string(getenv("WWHD_OVERLAY_TRACE"))=="1";
 if(trace&&(event.type==SDL_EVENT_WINDOW_FOCUS_LOST||event.type==SDL_EVENT_WINDOW_FOCUS_GAINED))
  LOG("[overlay] focus %s window %s id %u timestamp %llu",event.type==SDL_EVENT_WINDOW_FOCUS_LOST?"lost":"gained",window_name(event.window.windowID),event.window.windowID,(unsigned long long)event.window.timestamp);
 if(trace&&(event.type==SDL_EVENT_KEY_DOWN||event.type==SDL_EVENT_KEY_UP)&&(event.key.scancode==SDL_SCANCODE_F1||event.key.scancode==SDL_SCANCODE_ESCAPE))
  LOG("[overlay] key %s %s window %s id %u timestamp %llu repeat %d",SDL_GetScancodeName(event.key.scancode),event.type==SDL_EVENT_KEY_DOWN?"down":"up",window_name(event.key.windowID),event.key.windowID,(unsigned long long)event.key.timestamp,event.key.repeat);
 if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST){release_keys();overlay::focus_lost();g_focus_click.focus_lost();}
 if(event.type==SDL_EVENT_WINDOW_FOCUS_GAINED&&g_prompt_window&&event.window.windowID==SDL_GetWindowID(g_prompt_window))g_focus_click.focus_gained(SDL_GetTicks());
 if(text_entry_event(event))return;
 if(g_done){
  if(event.type==SDL_EVENT_KEY_DOWN){
   if(event.key.scancode==SDL_SCANCODE_RETURN){finish_prompt(true);return;}
   if(event.key.scancode==SDL_SCANCODE_ESCAPE){finish_prompt(false);return;}
   if(event.key.scancode==SDL_SCANCODE_BACKSPACE&&!g_text.empty()){char16_t c=g_text.back();g_text.pop_back();if(c>=0xDC00&&c<=0xDFFF&&!g_text.empty()&&g_text.back()>=0xD800&&g_text.back()<=0xDBFF)g_text.pop_back();show_prompt();}
  }
  if(event.type==SDL_EVENT_TEXT_INPUT){
   const unsigned char* p=(const unsigned char*)event.text.text;
   while(*p){uint32_t c=*p++;int rest=0;if(c>=0xF0){c&=7;rest=3;}else if(c>=0xE0){c&=15;rest=2;}else if(c>=0xC0){c&=31;rest=1;}while(rest--&&*p)c=(c<<6)|(*p++&63);
    size_t units=c>0xFFFF?2:1;if(g_text.size()+units>(size_t)g_max_len)break;
    if(c>0xFFFF){c-=0x10000;g_text.push_back((char16_t)(0xD800+(c>>10)));g_text.push_back((char16_t)(0xDC00+(c&1023)));}else g_text.push_back((char16_t)c);
   }show_prompt();
  }return;
 }
 if(getenv("WWHD_NO_HOST_INPUT")&&!test_event(event))return;
#ifdef __ANDROID__
 // Android's Back (the navigation bar's back button or the back gesture) opens and closes Settings, like F1 on
 // desktop: the one control every Android device has (#215). SDL passes it on as AC_BACK; backend.cpp traps it
 // so Android does not close the app. Left alone while a text prompt is open (the game's name entry).
 if((event.type==SDL_EVENT_KEY_DOWN||event.type==SDL_EVENT_KEY_UP)&&event.key.scancode==SDL_SCANCODE_AC_BACK&&
    !text_entry::active()&&!overlay::wants_text()){
  // a dialog in Settings closes first (as Esc closes it), then the menu
  if(overlay::dialog_open())overlay::key(kVK_Escape,event.type==SDL_EVENT_KEY_DOWN,event.key.repeat,0);
  else if(event.type==SDL_EVENT_KEY_DOWN&&!event.key.repeat)overlay::set_open(!overlay::is_open(),overlay::OpenReason::API);
  return;
 }
#endif
 if(overlay_event(event))return;
 if(test_event(event))return;
 #ifdef __ANDROID__
 // phones: the controller is the GamePad. Keys only type text (above): controllers such as the
 // GameSir also show up as a keyboard and would press keyboard-mapped GamePad buttons twice.
 static const bool keyboardPad=getenv("WWHD_ANDROID_KEYBOARD")!=nullptr;
 if(!keyboardPad&&(event.type==SDL_EVENT_KEY_DOWN||event.type==SDL_EVENT_KEY_UP)) {
  static std::set<std::pair<SDL_KeyboardID, SDL_Scancode>> logged;
  const auto key=std::make_pair(event.key.which,event.key.scancode);
  if(event.type==SDL_EVENT_KEY_DOWN&&!event.key.repeat&&logged.size()<512&&logged.insert(key).second)
   LOG("[input] Android key not delivered to game: keyboard=%u scancode=%d (%s) keycode=%u reason=keys-only-type-text WWHD_ANDROID_KEYBOARD=unset",
       (unsigned)event.key.which,int(event.key.scancode),SDL_GetScancodeName(event.key.scancode),(unsigned)event.key.key);
  return;
 }
 #endif
 // a repeat never presses a key: one held down while the overlay or the text prompt had the keyboard (Enter
 // that confirmed a name) stays out of the game until pressed again
 if(event.type==SDL_EVENT_KEY_DOWN||event.type==SDL_EVENT_KEY_UP){int code=keycode(event.key.scancode);if(code>=0){std::lock_guard lk(g_mu);g_keys[code]=event.type==SDL_EVENT_KEY_DOWN&&(g_keys[code]||!event.key.repeat);}}
}
constexpr SDL_JoystickID kPhonePad=0x57475031;  // "WGP1": SDL's ids count up from 1, so no pad gets it
static bool pad_button(SDL_Gamepad* pad,SDL_GamepadButton b){return SDL_GetGamepadButton(pad,b);}
static bool pad_held(SDL_Gamepad* pad){
 for(int b=0;b<SDL_GAMEPAD_BUTTON_COUNT;b++)if(pad_button(pad,(SDL_GamepadButton)b))return true;
 for(int a=0;a<SDL_GAMEPAD_AXIS_COUNT;a++)if(std::abs((int)SDL_GetGamepadAxis(pad,(SDL_GamepadAxis)a))>16000)return true;
 return false;
}
// One chosen controller (pad_choice.h): which pad this copy reads, before any is read. A change of it
// moves the sensors, the face labels and (apply_rumble) the motors with it.
static void choose_pad(const input_map::Mapping& current){
 std::vector<pad_choice::Device> present;
 {std::lock_guard lk(g_pads_mu);
  for(auto id:g_order)if(auto who=g_ident.find(id);who!=g_ident.end())
   present.push_back({(uint64_t)id,who->second.guid,who->second.name,who->second.info.serial,who->second.info.path});}
 if(const remote_pad::Pad r=remote_pad::pad();r.connected&&r.input.controller)
  present.push_back({(uint64_t)kPhonePad,"",remote_pad::kControllerName,"",""});
 auto& choice=pad_choice::update(current.only_controller,present);
 if(choice.state()==pad_choice::State::kAsk)
  for(auto [id,pad]:g_controllers)
   if(pad_button(pad,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)&&pad_button(pad,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)&&choice.claim((uint64_t)id,present))break;
 g_phone_mine.store(pad_mine(kPhonePad),std::memory_order_relaxed);
 static std::optional<uint64_t> last;
 static bool was=false;
 if(was!=choice.restricted()||last!=choice.bound()){
  was=choice.restricted();last=choice.bound();
  if(!was)LOG("[input] this game reads every controller");
  else if(last)LOG("[input] this game reads one controller (id %llu) and ignores the others, also in the background",(unsigned long long)*last);
  else LOG("[input] the controller chosen for this game is not there yet: every controller is ignored (%s)",choice.spec().name.c_str());
  {std::lock_guard lk(g_pads_mu);
   for(auto [id,pad]:g_controllers){
    const bool mine=pad_mine(id);
    if(!mine)motion::controller_gone(id);
    if(g_sensors_on)set_sensors_locked(pad,mine);
   }}
  note_dominant_labels();
 }
 if(const std::string m=pad_choice::message(SDL_GetTicks()/1000.0);!m.empty()){LOG("[input] %s",m.c_str());ss::notice(m);}
}
static bool phone_gamecube(const remote_pad::Pad& r){return input_map::gamecube_named(r.info.vendor.c_str(),r.info.category.c_str());}
static PadIdentity phone_identity(const remote_pad::Pad& r){
 PadIdentity who;who.name=remote_pad::kControllerName;
 input::ControllerInfo& c=who.info;
 c.id=remote_pad::kDeviceId;c.name=who.name;
 c.type=r.controller.empty()?"iPhone":r.controller;c.connection="wireless";c.gyro=c.accel=true;
 input_map::FaceLabel labels[4]={};
 const char* faces[4]={r.info.faces[0].c_str(),r.info.faces[1].c_str(),r.info.faces[2].c_str(),r.info.faces[3].c_str()};
 if(!r.info.name.empty())input_map::named_face_labels(r.info.vendor.c_str(),r.info.category.c_str(),faces,labels);
 for(int k=0;k<4;k++)c.labels[k]=uint8_t(labels[k]);
 return who;
}
void update(){
 update_overlay_window(SDL_GetKeyboardFocus());
 update_front();  // the game window in front (TV or GamePad), before this poll reads the controllers
 update_steam_menu();  // Steam's menus over the game (Gaming Mode): the controllers pause like in the background
 const bool own_focus=window_focus::keyboard_and_mouse(g_front.load(std::memory_order_relaxed));
 g_gameplay_focus.store(own_focus&&!text_prompt_active(),std::memory_order_relaxed);
 g_window_focus.store(own_focus,std::memory_order_relaxed);
 apply_background_hint();  // the Controls option, applied before this poll reads the controllers
 if(wwhd_trace::enabled()) {
  overlay_trace_sdl::begin(overlay::is_open());
  for(auto [id,pad]:g_controllers) overlay_trace_sdl::pad(id,pad);
 }
 mods::update_mouse();
 apply_rumble();
 // the phone GamePad's motor and gyro: away from this window, so focus does not matter; Steam's menu pauses them
 const bool phone_paused=steam_menu_paused();
 remote_pad::rumble(overlay::is_open()||phone_paused||!g_phone_mine.load()?0.f:std::clamp(rumble::host_level(1000000/60),0.f,1.f));
 motion::set_remote_paused(phone_paused);  // its samples arrive on the server thread (motion::remote_sample)
 update_sensors();
 deck_watch();
#ifdef __ANDROID__
 update_device_sensors();
#endif
 std::function<void(bool,std::u16string)> cancelled;
 {std::lock_guard lk(g_mu);if(g_pending&&!g_done){g_done=std::exchange(g_pending,nullptr);g_text=std::move(g_initial);g_max_len=g_pending_max_len;g_mouse_bindings.consume();memset(g_keys,0,sizeof g_keys);if(!g_prompt_window)g_prompt_window=SDL_GetKeyboardFocus();if(g_prompt_window){g_previous_title=SDL_GetWindowTitle(g_prompt_window);if(SDL_StartTextInput(g_prompt_window)){other_windows_text_input(true);show_prompt();LOG("[input] the game asks for text: type it in a game window (shown in the window title), Enter confirms, Escape cancels; WWHD_SWKBD_TEXT=<text> answers automatically");}else{LOG("[input] text input unavailable (%s); set WWHD_SWKBD_TEXT=<text>",SDL_GetError());cancelled=std::exchange(g_done,nullptr);}}else{LOG("[input] text input: no window to type in; set WWHD_SWKBD_TEXT=<text>");cancelled=std::exchange(g_done,nullptr);}}}
 if(cancelled)cancelled(false,{});
 // SDL text input in every game window while the overlay's text prompt shows (typed text, input methods;
 // on Android it brings up the system keyboard); the input method's candidates open over the prompt
 // (also while a text field of the settings overlay has the keyboard)
 // Not in the Quest theater: an immersive OpenXR session never shows Android's system keyboard, which
 // would still take every controller press from the on-screen keyboard (the controllers type there).
#ifdef __ANDROID__
 const bool system_keyboard=!quest_theater::active();
#else
 const bool system_keyboard=true;
#endif
 static bool entry_text=false;
 if(system_keyboard&&(text_entry::active()||overlay::wants_text())!=entry_text&&!g_done){
  entry_text=!entry_text;int n=0;
  if(SDL_Window** ws=SDL_GetWindows(&n)){
   for(int i=0;i<n;i++){
    if(!entry_text){SDL_StopTextInput(ws[i]);continue;}
    int w=1,h=1;SDL_GetWindowSize(ws[i],&w,&h);SDL_Rect area{w/2-160,h/2-60,320,30};
    SDL_SetTextInputArea(ws[i],&area,0);SDL_StartTextInput(ws[i]);
   }
   SDL_free(ws);
  }
 }
 post_test_keys();
 test_virtual_pad();
 using namespace input_map;
 // v: every device combined (strongest input wins), as the settings overlay reads it; game: the same with
 // each device's inputs that the overlay or the text prompt had and that are still held left out
 // (overlay/release_gate.h, issue #153)
 static uint32_t layout_generation=0;
 if(layout_generation!=input_map::generation()){note_dominant_labels();layout_generation=input_map::generation();}
 const input_map::Mapping current=input_map::current();
 choose_pad(current);
 float v[kPadCount]={},game[kPadCount]={};
 const bool captured_before=overlay::captures();
 std::vector<std::pair<SDL_JoystickID,overlay::PadValues>> devices;
 // no game window in front and the background option off: the controllers are idle (window_focus.h)
 const bool live=controller_values_live();
 const bool home=read_home_button(current.home_button);
 for(auto [id,pad]:g_controllers){
  if(!SDL_GamepadConnected(pad))continue;
  std::array<float,kPadCount> d{};
  const bool mine=pad_mine(id);  // another controller than the chosen one reads as untouched
  auto put=[&](int p,float x){if(live&&mine)d[p]=std::max(d[p],x);};
  auto button=[&](SDL_GamepadButton b,int p){put(p,SDL_GetGamepadButton(pad,b)?1.f:0.f);};
  button(SDL_GAMEPAD_BUTTON_SOUTH,kPadA);button(SDL_GAMEPAD_BUTTON_EAST,kPadB);button(SDL_GAMEPAD_BUTTON_WEST,kPadX);button(SDL_GAMEPAD_BUTTON_NORTH,kPadY);
  button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,kPadLB);button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,kPadRB);
  button(SDL_GAMEPAD_BUTTON_START,kPadMenu);button(SDL_GAMEPAD_BUTTON_BACK,kPadOptions);if(home)button(SDL_GAMEPAD_BUTTON_GUIDE,kPadHome);
  button(SDL_GAMEPAD_BUTTON_MISC1,kPadCapture);
  button(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,kPadRightPaddle1);button(SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,kPadLeftPaddle1);
  button(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2,kPadRightPaddle2);button(SDL_GAMEPAD_BUTTON_LEFT_PADDLE2,kPadLeftPaddle2);
  button(SDL_GAMEPAD_BUTTON_TOUCHPAD,kPadTouchpad);
  button(SDL_GAMEPAD_BUTTON_MISC2,kPadMisc2);button(SDL_GAMEPAD_BUTTON_MISC3,kPadMisc3);button(SDL_GAMEPAD_BUTTON_MISC4,kPadMisc4);
  button(SDL_GAMEPAD_BUTTON_MISC5,kPadMisc5);button(SDL_GAMEPAD_BUTTON_MISC6,kPadMisc6);
  button(SDL_GAMEPAD_BUTTON_LEFT_STICK,kPadL3);button(SDL_GAMEPAD_BUTTON_RIGHT_STICK,kPadR3);
  button(SDL_GAMEPAD_BUTTON_DPAD_UP,kPadDUp);button(SDL_GAMEPAD_BUTTON_DPAD_DOWN,kPadDDown);button(SDL_GAMEPAD_BUTTON_DPAD_LEFT,kPadDLeft);button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT,kPadDRight);
  put(kPadLT,std::max(0.f,SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)/32767.f));put(kPadRT,std::max(0.f,SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)/32767.f));
  auto stick=[&](SDL_GamepadAxis ax,SDL_GamepadAxis ay,int up,int down,int left,int right){float x=SDL_GetGamepadAxis(pad,ax)/32768.f,y=SDL_GetGamepadAxis(pad,ay)/32768.f;put(right,std::max(x,0.f));put(left,std::max(-x,0.f));put(up,std::max(-y,0.f));put(down,std::max(y,0.f));};
  stick(SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,kPadLSUp,kPadLSDown,kPadLSLeft,kPadLSRight);stick(SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY,kPadRSUp,kPadRSDown,kPadRSLeft,kPadRSRight);
  PadIdentity identity;
  {std::lock_guard lk(g_pads_mu);if(auto who=g_ident.find(id);who!=g_ident.end())identity=who->second;}
  auto view=input_map::view_for(current,input_map::profile_index(current,identity.guid,identity.name));
  if(input_map::gamecube_settings_chord(view,d.data()))d[kPadHome]=1;
  for(int p=0;p<kPadCount;p++)v[p]=std::max(v[p],d[p]);  // the shortcut below reads them ungated
  devices.emplace_back(id,d);
 }
 // the phone is played away from this window, so its pad stays live in the background (as on macOS)
 const remote_pad::Pad phone=remote_pad::pad();
 if(phone.connected&&phone.input.controller){
  overlay::PadValues d{};
  if(!steam_menu_paused()&&pad_mine(kPhonePad))remote_pad::pad_values(phone.input,d.data());
  if(const auto layout=input_map::apple_face_layout(phone.info.category.c_str(),phone.info.vendor.c_str());layout!=input_map::AppleFaceLayout::kStandard){
   const overlay::PadValues raw=d;
   for(int p=kPadA;p<=kPadY;p++)d[input_map::apple_face_input(layout,p)]=raw[p];
  }
  for(int p=0;p<kPadCount;p++)v[p]=std::max(v[p],d[p]);
  devices.emplace_back(kPhonePad,d);
 }
 // the phone has no SDL added event: its setup offer is due from when its controller appears
 static bool phone_listed=false;
 if(const bool listed=phone.connected&&phone.input.controller;listed!=phone_listed){
  phone_listed=listed;
  std::lock_guard lk(g_pads_mu);
  if(listed&&input_map::setup_offer_due(current,"",remote_pad::kControllerName,false))g_offer_pending.insert(kPhonePad);
  else g_offer_pending.erase(kPhonePad);
 }
 // who is who (per-controller bindings, Controller details, the setup offer)
 std::vector<PadIdentity> idents;
 {std::lock_guard lk(g_pads_mu);
  for(auto& [id,d]:devices){
   if(id==kPhonePad){idents.push_back(phone_identity(phone));continue;}
   auto i=g_ident.find(id);idents.push_back(i!=g_ident.end()?i->second:PadIdentity{});}}
 // Home / Select open and close the menu here (independent of the frame rate): the press that does is
 // the overlay's, so the gates count this poll as captured when the menu was open before or is after;
 // so does a poll whose input a platform shortcut took (overlay/extensions.h)
 overlay::poll_controller_shortcuts(v);
 // the first poll after Steam's menu closed (issue #757): what the controller still holds then (B that
 // closed the Quick Access menu) was Steam's, so it stays from the game until released (release_gate.h)
 static bool steam_menu_before=false;
 const bool steam_menu_now=steam_menu_paused();
 const bool steam_menu_closed=steam_menu_before&&!steam_menu_now;
 steam_menu_before=steam_menu_now;
 const bool captured=captured_before||overlay::captures()||overlay::shortcut_took_input()||steam_menu_closed;
 std::vector<overlay::PadValues> gated;
 g_gates.combine(devices,captured,v,game,&gated);  // a reconnected pad (new id) gets a new gate
 input_map::consume_shortcut_buttons(current,v,game);
 overlay::hold_select_for_settings(~0ull,game);
 input::PadState state;
 if(current.controllers.empty()&&!current.preset.saved&&!current.preset.gamecube){
  state=input_map::controller_state(current,game);  // one set of bindings for all: as before
 }else{
  // each controller through its own bindings (a profile for its GUID / name, else the shared ones)
  for(size_t i=0;i<gated.size();i++){
   input_map::consume_shortcut_buttons(current,v,gated[i].data());
   overlay::hold_select_for_settings(uint64_t(devices[i].first),gated[i].data());
   auto& gate=g_start_gates[devices[i].first];
   if(captured)gate={};
   state=input_map::combine(state,gate.read(input_map::view_for(current,input_map::profile_index(current,idents[i].guid,idents[i].name)),gated[i].data()));
  }
 }
 // the controller in use (the overlay's confirm / back buttons follow its bindings), the setup offer on
 // a new controller's first press, and the list for Controller details
 SDL_JoystickID& active=g_active_pad;
 std::vector<input::ControllerInfo> infos;
 for(size_t i=0;i<devices.size();i++){
  const SDL_JoystickID id=devices[i].first;
  bool pressed=false;
  for(int p=1;p<kPadCount;p++)pressed|=devices[i].second[p]>0.6f;
  // (the phone's labels may arrive or change while it is in use: unchanged values are no-ops)
  if((pressed&&!idents[i].is_virtual&&id!=active)||(id==kPhonePad&&id==active)){
   active=id;
   // Automatic prompts follow this pad's labels and GameCube identity (issue #459)
   input_map::FaceLabel labels[4]={};bool gc=false;
   {std::lock_guard lk(g_pads_mu);if(auto it=g_controllers.find(id);it!=g_controllers.end()){pad_labels(it->second,labels);gc=pad_gamecube(it->second);}}
   if(id==kPhonePad){for(int k=0;k<4;k++)labels[k]=input_map::FaceLabel(idents[i].info.labels[k]);gc=phone_gamecube(phone);}
   input_map::set_active_controller(idents[i].guid,idents[i].name,input_map::pad_family_from_labels(labels),gc);
  }
  if(pressed){
   bool offer=false;
   {std::lock_guard lk(g_pads_mu);offer=g_offer_pending.erase(id)>0;}
#ifdef __ANDROID__
   if(offer&&!g_controller_announced.load())offer=false;
#endif
   if(offer&&input_map::setup_offer_due(input_map::current(),idents[i].guid,idents[i].name,idents[i].is_virtual))
    overlay::offer_controller_setup(idents[i].guid,idents[i].name);
  }
  input::ControllerInfo c=idents[i].info;
  c.active=id==active;
  c.ignored=!pad_mine(id);
  c.values.assign(devices[i].second.begin(),devices[i].second.end());
  {std::lock_guard lk(g_pads_mu);
   if(auto it=g_controllers.find(id);it!=g_controllers.end()){
    c.held=pad_held(it->second);
    int pct=-1;
    switch(SDL_GetGamepadPowerInfo(it->second,&pct)){
    case SDL_POWERSTATE_ON_BATTERY:c.power="on battery";break;
    case SDL_POWERSTATE_NO_BATTERY:c.power="wired, no battery";break;
    case SDL_POWERSTATE_CHARGING:c.power="charging";break;
    case SDL_POWERSTATE_CHARGED:c.power="charged";break;
    default:c.power="unknown";break;}
    c.battery=pct;
    switch(SDL_GetGamepadConnectionState(it->second)){
    case SDL_JOYSTICK_CONNECTION_WIRED:c.connection="wired";break;
    case SDL_JOYSTICK_CONNECTION_WIRELESS:c.connection="wireless";break;
    default:c.connection="unknown";break;}
   }}
  infos.push_back(std::move(c));
 }
#ifdef __ANDROID__
 // Automatic gyro: this device's sensors while the player plays by touch (motion.h)
 motion::set_touch_play(phone_rumble::last_input_touch.load()&&gfx::g_touch_controls&&gfx::touch_buttons_visible());
#endif
 // + went down: the view may switch to the GamePad screen while the game is paused
 // (not while the settings overlay or the text prompt takes the buttons: Start acts there)
 {static bool plus=false;const bool now=(state.buttons&input::kPlus)!=0;if(now&&!plus&&!overlay::blocks_input())gfx::display_plus_pressed();plus=now;}
 std::lock_guard lk(g_mu);std::copy(std::begin(v),std::end(v),g_values);g_pad=state;g_infos=std::move(infos);
 if(!overlay::blocks_input()&&!getenv("WWHD_NO_HOST_INPUT")){motion::poll_recalibrate(game,g_keys);screenshot::poll_controller(game);}
}
void prompt_text(const std::u16string& initial,int max_len,std::function<void(bool,std::u16string)> done){std::lock_guard lk(g_mu);g_initial=initial;g_pending_max_len=std::max(0,max_len);if(g_initial.size()>(size_t)g_pending_max_len)g_initial.resize(g_pending_max_len);g_pending=std::move(done);}
// debug: WWHD_PRESS=1000-1010:8000,1500-1505:0008 holds VPAD buttons (hex) during TV frame ranges
struct Press { uint64_t from, to; uint32_t bits; };
static std::vector<Press> scripted() {
    std::vector<Press> v;
    if (const char* e = getenv("WWHD_PRESS")) {
        unsigned long long a, b; unsigned bits; int n;
        while (sscanf(e, "%llu-%llu:%x%n", &a, &b, &bits, &n) == 3) {
            v.push_back({a, b, bits});
            e += n;
            if (*e != ',') break;
            e++;
        }
    }
    return v;
}

// debug: WWHD_KEYS=1200-1210:K,1300-1305:LeftShift+J holds keyboard keys (input_map key names)
// during TV frame ranges. Unlike WWHD_PRESS they go through the controls mapping, so a test can
// check a remapped controls file (also with WWHD_NO_HOST_INPUT=1).
struct KeyPress { uint64_t from, to; std::vector<int> codes; };
static std::vector<KeyPress> scripted_keys() {
    std::vector<KeyPress> v;
    if (const char* e = getenv("WWHD_KEYS")) {
        unsigned long long a, b; int n;
        while (sscanf(e, "%llu-%llu:%n", &a, &b, &n) == 2) {
            e += n;
            KeyPress kp{a, b, {}};
            for (;;) {
                size_t len = strcspn(e, "+,");
                int code = input_map::key_from_id(std::string(e, len));
                if (code == input_map::kNoKey) LOG("[input] WWHD_KEYS: unknown key %.*s", (int)len, e);
                else kp.codes.push_back(code);
                e += len;
                if (*e != '+') break;
                e++;
            }
            v.push_back(kp);
            if (*e != ',') break;
            e++;
        }
    }
    return v;
}

// debug: WWHD_STICK=9400-9600:0:1,... holds the left stick at (x, y) during TV frame ranges
// (WWHD_RSTICK: the same for the right stick)
struct Stick { uint64_t from, to; float x, y; };
static std::vector<Stick> scripted_stick(const char* var = "WWHD_STICK") {
    std::vector<Stick> v;
    if (const char* e = getenv(var)) {
        unsigned long long a, b; float x, y; int n;
        while (sscanf(e, "%llu-%llu:%f:%f%n", &a, &b, &x, &y, &n) == 4) {
            v.push_back({a, b, x, y});
            e += n;
            if (*e != ',') break;
            e++;
        }
    }
    return v;
}

// debug: timed test scenario, in real seconds from TV frame WWHD_TEST_ORIGIN (so a 30 fps and a 60 fps
// run get the same input at the same real time):
//   WWHD_TEST_STICK=2-5:0:1,...   left stick (x, y) from 2 s to 5 s
//   WWHD_TEST_RSTICK=2-5:1:0,...  right stick
//   WWHD_TEST_PRESS=3-3.1:8000    buttons (hex)
//   WWHD_TEST_MODE=1@0.5          60 fps mode at 0.5 s (0 off, 1 interpolation; 2, the retired True 60, = 1 at 60 fps)
//   WWHD_TEST_END=12              writes the file "test_done" at 12 s (the test script stops the game)
//   WWHD_TEST_PRO=2.5             the keyboard/controller act as a Pro Controller from 2.5 s (as the player's choice)
namespace {
struct TimedStick { double from, to; float x, y; };
struct TimedPress { double from, to; uint32_t bits; };
struct Scenario {
    uint64_t origin = 0;
    std::vector<TimedStick> sticks, rsticks;
    std::vector<TimedPress> presses;
    int mode = -1;
    double mode_at = 0, end = 0, pro_at = -1;
    Scenario() {
        if (const char* e = getenv("WWHD_TEST_ORIGIN")) origin = strtoull(e, nullptr, 10);
        auto timed_sticks = [](const char* e, std::vector<TimedStick>& out) {
            double a, b; float x, y; int n;
            while (e && sscanf(e, "%lf-%lf:%f:%f%n", &a, &b, &x, &y, &n) == 4) {
                out.push_back({a, b, x, y});
                e += n;
                if (*e != ',') break;
                e++;
            }
        };
        timed_sticks(getenv("WWHD_TEST_STICK"), sticks);
        timed_sticks(getenv("WWHD_TEST_RSTICK"), rsticks);
        if (const char* e = getenv("WWHD_TEST_PRESS")) {
            double a, b; unsigned bits; int n;
            while (sscanf(e, "%lf-%lf:%x%n", &a, &b, &bits, &n) == 3) {
                presses.push_back({a, b, bits});
                e += n;
                if (*e != ',') break;
                e++;
            }
        }
        if (const char* e = getenv("WWHD_TEST_MODE")) sscanf(e, "%d@%lf", &mode, &mode_at);
        if (const char* e = getenv("WWHD_TEST_END")) end = atof(e);
        if (const char* e = getenv("WWHD_TEST_PRO")) pro_at = atof(e);
    }
};
}  // namespace
}  // namespace input
namespace interp { void set_mode(int m); uint64_t logic_steps(); double input_step_offset(); }
namespace test_aids { void set_origin_step(uint64_t s); void tick(double t, bool ended); }
namespace t60 { void test_scenario_time(double t); }
namespace ss { void test_origin_reseed(); uint64_t test_scenario_paused(uint64_t now); }
namespace input {
static void apply_scenario(PadState& s) {
    static Scenario sc;
    // WWHD_TEST_ORIGIN_LOAD=n: the scenario starts n logic steps after the last save-state load (a
    // load completes asynchronously, so a fixed frame can fall a step apart between two runs)
    static const char* ol = getenv("WWHD_TEST_ORIGIN_LOAD");
    uint64_t ol_step = 0;
    // (the clock is the number of Link's executes since the load, game_hooks::link_steps: the
    // pass at which a load lands differs between runs, and the steps after it are the game's)
    if (ol) {
        if (!game_hooks::state_loaded()) return;
        static uint64_t found = 0;
        if (!found) {
            int64_t past = (int64_t)game_hooks::link_steps() - (int64_t)strtoull(ol, nullptr, 10);
            if (past < 0) return;
            found = interp::logic_steps() - (uint64_t)past;  // the logic step at which the count reached it
        }
        ol_step = found;
        sc.origin = 1;
    }
    if (!sc.origin || (!ol && fixed_seed::script_frame(render::frame_count()) < sc.origin)) return;
    // scenario time = game time: full logic steps / 30 (frame-time hitches don't shift the input)
    static const uint64_t s0 = [ol_step] {
        present_observer::scenario_origin(render::frame_count(), ol_step ? ol_step : interp::logic_steps());
        if (ol_step) {
            LOG("[test] origin at logic step %llu (load + WWHD_TEST_ORIGIN_LOAD), logic step %llu", (unsigned long long)ol_step,
                (unsigned long long)ol_step);
            test_aids::set_origin_step(ol_step);
            ss::test_origin_reseed();  // (WWHD_TEST_ORIGIN_RESEED)
            return ol_step;
        }
        LOG("[test] origin at guest time %.4f s, logic step %llu", (double)timebase::now() / timebase::kTicksPerSec,
            (unsigned long long)interp::logic_steps());
        test_aids::set_origin_step(interp::logic_steps());
        return interp::logic_steps();
    }();
    // (true 60: the frame's input read on its first step, an in-between pass, sees the same scripted time as the 30 Hz
    // game's read of that frame on its logic pass: the step clock, not record_step, which runs one frame ahead there)
    // (minus a test warp's loading frames, WWHD_TEST_LOAD_SEED_HOLD only: savestate.cpp test_scenario_paused)
    double t = (double)(interp::logic_steps() - s0 - ss::test_scenario_paused(interp::logic_steps())) / 30.0;
#if WWHD_DECOMP
    t60::test_scenario_time(t);  // (WWHD_T60_TEST_CONVERT_FROM)
#endif
    static std::atomic<bool> mode_set{false}, ended{false};
    static std::atomic<int> dbg{0};
    if (getenv("WWHD_TEST_DEBUG") && dbg++ % 30 == 0) LOG("[test] t=%.3f frame %llu", t, (unsigned long long)render::frame_count());
    static std::atomic<bool> pro_set{false};
    if (sc.pro_at >= 0 && t >= sc.pro_at && !pro_set.exchange(true)) {
        LOG("[test] t=%.3f s: Pro Controller (frame %llu)", t, (unsigned long long)render::frame_count());
        set_pro_controller(true);
    }
    if (sc.mode >= 0 && t >= sc.mode_at && !mode_set.exchange(true)) {
        LOG("[test] t=%.3f s: 60 fps mode %d", t, sc.mode);
        interp::set_mode(sc.mode);
    }
    if (sc.end > 0 && t >= sc.end && !ended.exchange(true)) {
        LOG("[test] t=%.3f s: end", t);
        #ifdef WWHD_HAS_VULKAN
        gfxvk::stutter::trace().flush();
        if (render::active() == render::Api::Vulkan) {
            gx2::checkpoint_vulkan_caches();
            gx2::checkpoint_present_observer();
        }
#endif
        process_peak_rss::write_endpoint(render::frame_count());
        // The headless harness stops the process as soon as it sees test_done.
        // Publish complete trace records before that marker, rather than losing
        // buffered Link/camera records or leaving a partial final line.
        fflush(nullptr);
        if (FILE* f = fopen("test_done", "w")) fclose(f);
    }
    test_aids::tick(t, sc.end > 0 && t >= sc.end);
    // Opt-in raw controller fixture: exercise bindings and the dead zone before guest delivery.
    static const bool controller_stick = getenv("WWHD_TEST_CONTROLLER_STICK") != nullptr;
    for (auto& p : sc.sticks)
        if (t >= p.from && t < p.to) {
            s.lx = p.x; s.ly = p.y;
            if (controller_stick) {
                float values[input_map::kPadCount]{};
                values[p.x < 0 ? input_map::kPadLSLeft : input_map::kPadLSRight] = std::fabs(p.x);
                values[p.y < 0 ? input_map::kPadLSDown : input_map::kPadLSUp] = std::fabs(p.y);
                auto mapped = input_map::controller_state(input_map::current(), values);
                s.lx = mapped.lx; s.ly = mapped.ly;
            }
        }
    for (auto& p : sc.rsticks)
        if (t >= p.from && t < p.to) { s.rx = p.x; s.ry = p.y; }
    // test aid WWHD_T60_TEST_INPUT_STEP=d (true 60 fps input; d in 30 Hz frames, 0 < d < 1):
    // the scripted presses at step resolution. Each press window starts and ends d frames before the frame boundary at
    // which it lands at 30 Hz, and a read sees the time of its own step (the frame's time + k / N for step k of N). At
    // N = 1 every read is on a frame boundary, so the presses land exactly as without the aid; at N > 1 a press reaches
    // the step it falls in (d = 0.5 at N 2: the step before the boundary).
    static const double step_early = [] {
        const char* e = getenv("WWHD_T60_TEST_INPUT_STEP");
        double d = e ? atof(e) : 0.0;
        if (d > 0.0 && d < 1.0) {
            LOG("[test] WWHD_T60_TEST_INPUT_STEP: presses %.3f frame(s) early at step resolution", d);
            return d / 30.0;
        }
        return 0.0;
    }();
    if (step_early > 0) {
        auto grid = [](double x) { return std::ceil(x * 30.0 - 1e-6) / 30.0; };  // (the frame boundary it lands on)
        const double ts = t + interp::input_step_offset() / 30.0 + 1e-9;
        for (auto& p : sc.presses)
            if (ts >= grid(p.from) - step_early && ts < grid(p.to) - step_early) s.buttons |= p.bits;
    } else {
        for (auto& p : sc.presses)
            if (t >= p.from && t < p.to) s.buttons |= p.bits;
    }
    // debug: WWHD_TEST_INPUT_LOG=<file> writes every change of the input the game reads, at scenario
    // time, as "t buttons lx ly rx ry": played live, it becomes a WWHD_TEST_* scenario that repeats it
    static FILE* input_log = [] {
        const char* path = getenv("WWHD_TEST_INPUT_LOG");
        return path ? fopen(path, "w") : nullptr;
    }();
    if (input_log) {
        static uint32_t last_buttons = 0;
        static float last[4] = {};
        const float now[4] = {s.lx, s.ly, s.rx, s.ry};
        if (s.buttons != last_buttons || memcmp(now, last, sizeof now) != 0) {
            fprintf(input_log, "%.4f %x %.9g %.9g %.9g %.9g\n", t, s.buttons, s.lx, s.ly, s.rx, s.ry);  // exact floats
            fflush(input_log);
            last_buttons = s.buttons;
            memcpy(last, now, sizeof now);
        }
    }
}

static std::atomic<bool> g_pro{getenv("WWHD_PRO_CONTROLLER") != nullptr};
bool pro_controller() { return g_pro.load(std::memory_order_relaxed); }
static std::atomic<void (*)(bool)> g_controller_listener{nullptr};
void set_controller_listener(void (*fn)(bool pro)) { g_controller_listener = fn; }
void set_pro_controller(bool on) {
    const bool was = g_pro.exchange(on);
    LOG("[input] keyboard/controller act as %s", on ? "Pro Controller" : "GamePad");
    if (was != on)
        if (auto fn = g_controller_listener.load()) fn(on);
}

static PadState read(bool live_vpad) {
    static const std::vector<Press> script = scripted();
    static const std::vector<Stick> sticks = scripted_stick();
    static const std::vector<KeyPress> keys = scripted_keys();
    static const std::vector<Stick> rsticks = scripted_stick("WWHD_RSTICK");
    std::lock_guard<std::mutex> lk(g_mu);
    // debug: WWHD_NO_HOST_INPUT=1 ignores keyboard and host controllers (scripted test runs)
    static const bool no_host = getenv("WWHD_NO_HOST_INPUT") != nullptr;
    const uint64_t frame = fixed_seed::script_frame(render::frame_count());  // (TV frame unless WWHD_TEST_FIXED_SEED)
    if (!keys.empty()) {
        memset(g_script_keys, 0, sizeof g_script_keys);
        for (auto& p : keys)
            if (frame >= p.from && frame <= p.to)
                for (int c : p.codes) if (c < 256) g_script_keys[c] = true;
    }
    PadState k = keyboard_state(!no_host), s = g_pad;
    if (no_host) s = PadState{};
    // debug: WWHD_TEST_PAD_GAME=1 also plays WWHD_TEST_PAD's held inputs into the game as one controller with
    // the shared bindings (scripted controller runs; WWHD_TEST_PAD alone reaches only the overlay)
    static const bool test_pad_game = getenv("WWHD_TEST_PAD_GAME") && getenv("WWHD_TEST_PAD");
    if (test_pad_game) {
        float v[input_map::kPadCount] = {};
        overlay::test_pad_values(v);
        s = input_map::combine(s, input_map::controller_state(input_map::current(), v));
    }
    for (auto& p : script)
        if (frame >= p.from && frame <= p.to) s.buttons |= p.bits;
    s.buttons |= dsweep::pad_buttons(frame);  // a title D-sweep (setup) passes the boot's notice screen
    for (auto& p : sticks)
        if (frame >= p.from && frame <= p.to) { s.lx = p.x; s.ly = p.y; }
    for (auto& p : rsticks)
        if (frame >= p.from && frame <= p.to) { s.rx = p.x; s.ry = p.y; }
    apply_scenario(s);
    test_input::queue().apply(s, render::frame_count());  // the world editor's press / walk_to (MCP play-testing)
    mods::aim_stick_filter(s);  // issue #666: Left stick (classic) aims in first person (controllers, not the keys)
    input_map::note_device_input(k, s);  // Automatic prompts follow the keyboard / mouse or the controller (#731)
    input_map::merge_buttons(s, k);  // buttons, virtual inputs, the menu buttons (issue #858)
    if (k.lx || k.ly) { s.lx = k.lx; s.ly = k.ly; }
    if (k.rx || k.ry) { s.rx = k.rx; s.ry = k.ry; }
    s.touch = g_touch || (live_vpad && g_touch_unread);
    if (live_vpad) g_touch_unread = false;
    s.tx = g_tx;
    s.ty = g_ty;
    // a finger on the phone GamePad's screen, unless the mouse holds the GamePad window's touch
    if (!s.touch && !no_host && !steam_menu_paused() && g_phone_mine.load(std::memory_order_relaxed)) if (const remote_pad::Pad r = remote_pad::pad(); r.connected && r.input.touch) {
        s.touch = true;
        s.tx = r.input.tx;
        s.ty = r.input.ty;
    }
    test_input::queue().apply_touch(s, render::frame_count());  // the world editor's touch (MCP play-testing)
    s.virt |= g_touch_virt.load(std::memory_order_relaxed);  // the on-screen Jump / Moon jump buttons
    input_map::apply_slow_walk(s, input_map::slow_walk_share());  // issue #626: held, the stick walks slowly
    // debug: WWHD_LOG_BUTTONS=1 logs every change of the merged button bits
    static const bool log_buttons = getenv("WWHD_LOG_BUTTONS") != nullptr;
    static uint32_t last_buttons = 0;
    if (log_buttons && s.buttons != last_buttons) {
        LOG("[input] frame %llu buttons %04X", (unsigned long long)render::frame_count(), s.buttons);
        last_buttons = s.buttons;
    }
    mods::filter_pad(s);  // gameplay mods: mouse camera, wheel -> R3
    if (overlay::blocks_input()) {
        mods::quick_use_reset();  // no pending item press survives menu/text capture
        s = PadState{};
    } else {
        mods::quick_use_filter_pad(s);  // final merged/polled pad, never overlay-owned input
    }
    file_select_quit::filter(s);
    return s;
}


PadState read(){return read(false);}
PadState read_vpad(){return read(true);}
} // namespace input
