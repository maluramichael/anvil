# A window with a software picture in all display modes (only when anvil is the root project):
#   cmake -S . -B build && cmake --build build --config Release
#   build/samples/window/Release/window-sample             (without a multi config generator: build/samples/window)
add_executable(window-sample main.cpp)
target_link_libraries(window-sample PRIVATE re_common $<IF:$<BOOL:${WIN32}>,re_win32,re_sdl>)
anvil_warnings(window-sample)
