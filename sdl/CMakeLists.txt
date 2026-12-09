# anvil::sdl: SDL2 platform layer (window, audio output, key map). Included by the root CMakeLists.txt (ANVIL_SDL=ON).
# Needs SDL2 2.0.16 or newer: Homebrew `sdl2`, Ubuntu `libsdl2-dev`, Windows via -DSDL2_DIR=<...>/cmake.
find_package(SDL2 2.0.16 REQUIRED)

add_library(re_sdl STATIC window.cpp audio_output.cpp keymap.cpp)
add_library(anvil::sdl ALIAS re_sdl)
target_link_libraries(re_sdl PUBLIC anvil::core SDL2::SDL2 Threads::Threads)
anvil_warnings(re_sdl)
