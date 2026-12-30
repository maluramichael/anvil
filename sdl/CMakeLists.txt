# anvil::sdl: SDL2 platform layer (window, audio output, key map, game pads) and the OpenGL 3.3 parts on top of its window (re/gl/*.h). Included by the root CMakeLists.txt (ANVIL_SDL=ON).
# Needs SDL2 2.0.16 or newer: Homebrew `sdl2`, Ubuntu `libsdl2-dev`, Windows via -DSDL2_DIR=<...>/cmake.
find_package(SDL2 2.0.16 REQUIRED)

add_library(re_sdl STATIC
  audio_output.cpp
  gamepad.cpp
  gl_api.cpp
  gl_frame.cpp
  gl_program.cpp
  gl_stream_buffer.cpp
  keymap.cpp
  window.cpp)
add_library(anvil::sdl ALIAS re_sdl)
target_link_libraries(re_sdl PUBLIC anvil::core SDL2::SDL2 Threads::Threads)
anvil_warnings(re_sdl)
