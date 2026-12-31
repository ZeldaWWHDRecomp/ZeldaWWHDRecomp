// What the settings overlay needs from the host (window system) it runs in. Two implementations:
//   AppKit host (macOS, Metal and Vulkan): gfx/overlay_appkit.mm, on top of menu.mm and display.mm
//   SDL host (Vulkan-only builds: Windows, Linux, macOS test builds): gfx/vulkan/overlay_sdl.cpp
// Reads may come from any thread; changes are made on the main thread (post()), as the menus do.
#pragma once
#include <functional>
#include <string>

namespace hostui {

void choose_game_source(bool folder, std::function<void(std::string)> chosen);
void choose_mod_source(bool folder, std::function<void(std::string)> chosen);
void choose_save_folder(std::function<void(std::string)> chosen);  // Settings > Saves > Save folder (not on Android)
// any file or folder (the world editor's model import and export): `extension` limits files ("glb"; empty: any)
void choose_file(const char* title, const char* extension, bool folder, std::function<void(std::string)> chosen);
void post(std::function<void()> fn);  // run on the main thread (soon, in order)

// persistent settings: display.plist (AppKit) or <config dir>/settings.ini (SDL host). Test runs
// (WWHD_NO_HOST_INPUT) neither read nor write the user's file.
bool get(const char* key, std::string& value);
void set(const char* key, const std::string& value);

// graphics options that the host keeps (and saves) itself
float res_scale();                 // internal resolution (as the menu shows it)
void set_res_scale(float s);
void graphics_changed();           // an option changed: the AppKit host saves its options and refreshes the title
int scale_filter();                // 0 smooth, 1 sharp, 2 integer
void set_scale_filter(int f);
bool scale_filter_available();
#ifdef __ANDROID__
bool displays_swapped();
void set_displays_swapped(bool swapped);
#endif

// display
bool fullscreen();
void set_fullscreen(bool on);
int drc_modes();                   // GamePad screen modes (gfx/display_modes.h): 4 (window, picture-in-picture,
                                   // auto, off), 5 (and GamePad only) or 0
bool drc_mode_offered(int m);      // the host can show this mode (Android also offers released displays)
int drc_mode();
void set_drc_mode(int m);
int pip_anchor();                  // gfx::PipAnchor
void save_pip_position();
void set_pip_anchor(int c);
float pip_size();                  // fraction of the TV picture's width
void set_pip_size(float s);
float pip_opacity();
void set_pip_opacity(float o);
bool drc_available();              // there is a GamePad screen to show or hide
bool drc_shown();
void show_drc(bool on);
void set_pro_controller(bool on);  // Input: keyboard and controllers act as a Pro Controller (or the GamePad)

// "Play on this computer" (mods/coop_local.cpp), desktop; main thread
int screen_count();
int window_screen();               // the screen the TV window is on (the same numbering in every process)
// the TV window borderless on its half of a screen (platform/local_coop_plan.h layout and slot); layout -1: back as before
void split_window(int layout, int slot, int screen);
void set_drc_mode_for_session(int m);  // as set_drc_mode, not saved
void copy_graphics_options(const std::string& user_dir);  // the host's own graphics options, for another user folder

const char* name();                // "AppKit" or "SDL"
void set_clipboard(const std::string& text);  // main thread: put text on the system clipboard
bool can_open_folder();            // open_folder works on this host (not on Android)
void open_folder(const std::string& path);    // main thread: show a folder in the file manager (Finder, Explorer, ...)
// main thread: Settings > Quit Game, answered: end the game the way closing the TV window does (SDL host:
// SDL_EVENT_QUIT; Android also closes the app's task) or the app menu's Quit (AppKit host)
void quit();

// SDL host only (gfx/vulkan/overlay_sdl.cpp, called by its main loop)
void run_posted();                 // the functions post()ed since the last call
int startup_drc_mode();            // SDL: resolve saved choices/defaults before creating windows
void load_saved_options();         // start-up: graphics and GamePad screen options saved in settings.ini
void toggle_drc();                 // Ctrl+G: show / hide the GamePad screen in the current mode
void drc_window_closed();          // the GamePad window's close button (window mode: hidden until shown again)
void tv_fullscreen_changed();      // the TV window may have entered or left full screen (remembered, as on macOS)
bool quit_from_menu();             // quit() asked for the end (the renderer's quit: Android ends the task too)

}  // namespace hostui
