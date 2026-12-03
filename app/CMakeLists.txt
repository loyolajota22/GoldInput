# Gold Input app (GINP00001): starts the keyboard-and-mouse converter, edits its settings, tests keys.
# CPU-drawn screen (src/gfx.cpp), no GPU stack.
#   app/build.sh
cmake_minimum_required(VERSION 3.20)
project(gi_app C CXX ASM)
include($ENV{PS4_KIT}/ps4-kit.cmake)

set(GI_APP_VERSION "00.10" CACHE STRING "Version shown on screen")

add_executable(gi_app src/ps4_main.cpp src/app.cpp src/gfx.cpp)
target_compile_features(gi_app PRIVATE cxx_std_20)
target_compile_definitions(gi_app PRIVATE GI_APP_VERSION="${GI_APP_VERSION}")
target_compile_options(gi_app PRIVATE -O2 -Wno-unused-function)
target_link_libraries(gi_app PRIVATE -lSceUserService -lScePad -lSceVideoOut -lSceSystemService)
# ps4-kit wraps statvfs / fstatvfs; with nothing here calling them the C library's member is never
# loaded and create-fself refuses the eboot ("missing module for symbol (fstatvfs)"): load it.
target_link_options(gi_app PRIVATE --undefined=statvfs --undefined=fstatvfs)
ps4_kit_app(gi_app)
