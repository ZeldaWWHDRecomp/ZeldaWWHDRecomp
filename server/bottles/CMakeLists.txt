# wwhd-bottle-server: the Tingle Bottle server (docs/tingle-bottles-hosting.md).
# Builds on its own (cmake -S server/bottles -B build) or as part of the game's build.
cmake_minimum_required(VERSION 3.20)
project(wwhd_bottle_server C CXX)
if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 20)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(WWHD_BOTTLES_SANITIZE "build the server and its test with ASan/UBSan" OFF)
if(WWHD_BOTTLES_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()
set(_root ${CMAKE_CURRENT_SOURCE_DIR}/../..)
if(NOT TARGET wwhd_online_proto)
  add_subdirectory(${_root}/runtime/src/online/proto ${CMAKE_CURRENT_BINARY_DIR}/proto)
endif()
find_package(Threads REQUIRED)
# the wire form, the connection and the client side: the game links this too
add_library(wwhd_bottles_core STATIC
  ${_root}/runtime/src/bottles/post.cpp
  ${_root}/runtime/src/bottles/link.cpp
  ${_root}/runtime/src/bottles/client.cpp)
target_link_libraries(wwhd_bottles_core PUBLIC wwhd_online_proto Threads::Threads)
if(NOT MSVC)  # stb_image's arithmetic on a damaged picture overflows signed int: defined to wrap
  set_source_files_properties(${_root}/runtime/src/bottles/post.cpp PROPERTIES COMPILE_OPTIONS -fwrapv)
endif()
if(WIN32)
  target_link_libraries(wwhd_bottles_core PUBLIC ws2_32)
endif()
add_library(wwhd_bottle_server_core STATIC server.cpp)
target_link_libraries(wwhd_bottle_server_core PUBLIC wwhd_bottles_core)
add_executable(wwhd-bottle-server main.cpp)
target_link_libraries(wwhd-bottle-server PRIVATE wwhd_bottle_server_core)
# Windows: the UTF-8 manifest, so that non-ASCII text and paths given to `add` work
include(${_root}/cmake/WindowsResources.cmake)
wwhd_windows_resources(wwhd-bottle-server "Wind Waker HD Tingle Bottle server" "wwhd-bottle-server.exe" console)
enable_testing()
add_executable(wwhd_bottles_test tests/bottles_test.cpp)
target_link_libraries(wwhd_bottles_test PRIVATE wwhd_bottle_server_core)
add_test(NAME bottles COMMAND wwhd_bottles_test ${CMAKE_CURRENT_BINARY_DIR})
