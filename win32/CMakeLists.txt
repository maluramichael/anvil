# anvil::win32: Windows platform layer (window, Direct3D 9 presenter, sound output, game pad), Windows XP and up. Included by the root CMakeLists.txt on Windows.
add_library(re_win32 STATIC EXCLUDE_FROM_ALL
  audio_output.cpp
  gamepad.cpp
  gdi_picture.cpp
  present_d3d9.cpp
  window.cpp
  window_gl.cpp)
add_library(anvil::win32 ALIAS re_win32)
target_compile_definitions(re_win32 PRIVATE _CRT_SECURE_NO_WARNINGS)  # getenv
target_link_libraries(re_win32 PUBLIC re_common dsound winmm user32 gdi32)
anvil_warnings(re_win32)
