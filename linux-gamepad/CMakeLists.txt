# wwhd-gamepad: a Linux handheld (Steam Deck, ROG Ally) as the Wii U GamePad of the game on another computer
# (issue #1082). A project of its own, so a handheld builds it with only a compiler and SDL3:
#   cmake -S linux-gamepad -B <dir> -G Ninja && cmake --build <dir> && ctest --test-dir <dir>
# The game's build includes it with -DWWHD_GAMEPAD_CLIENT=ON (the default off Windows), so its tests run in ctest.
cmake_minimum_required(VERSION 3.20)
project(wwhd_gamepad CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)

set(WWHD_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
# the protocol and the hex helpers come from the game's own code, compiled as they are
add_library(gamepad_core STATIC src/link.cpp src/text.cpp src/pairing_store.cpp src/deck_hid.cpp src/pad_state.cpp src/layout.cpp src/video.cpp
            ${WWHD_ROOT}/runtime/src/remote_pad/protocol.cpp ${WWHD_ROOT}/runtime/src/remote_pad/pairing.cpp)
target_include_directories(gamepad_core PUBLIC src ${WWHD_ROOT}/runtime/src)
target_link_libraries(gamepad_core PUBLIC Threads::Threads)
target_compile_options(gamepad_core PRIVATE -Wall -Wextra)

enable_testing()
add_executable(gamepad_core_test tests/core_test.cpp)
target_link_libraries(gamepad_core_test PRIVATE gamepad_core)
target_compile_options(gamepad_core_test PRIVATE -UNDEBUG)
add_test(NAME gamepad_core COMMAND gamepad_core_test)
# the link against the game's real server over loopback UDP
add_executable(gamepad_link_test tests/link_test.cpp ${WWHD_ROOT}/runtime/src/remote_pad/server.cpp)
target_link_libraries(gamepad_link_test PRIVATE gamepad_core)
target_compile_options(gamepad_link_test PRIVATE -UNDEBUG)
add_test(NAME gamepad_link COMMAND gamepad_link_test)
add_executable(gamepad_video_test tests/video_test.cpp)
target_link_libraries(gamepad_video_test PRIVATE gamepad_core)
target_compile_options(gamepad_video_test PRIVATE -UNDEBUG)
add_test(NAME gamepad_video COMMAND gamepad_video_test)
set_tests_properties(gamepad_core gamepad_link gamepad_video PROPERTIES TIMEOUT 60)

if(NOT TARGET SDL3::SDL3)
  find_package(SDL3 CONFIG QUIET)
endif()
if(TARGET SDL3::SDL3)
  add_executable(wwhd-gamepad src/main.cpp)
  target_link_libraries(wwhd-gamepad PRIVATE gamepad_core SDL3::SDL3)
  target_compile_options(wwhd-gamepad PRIVATE -Wall -Wextra)
else()
  message(STATUS "wwhd-gamepad: no SDL3, only the core and its tests")
endif()
