# Tests für common/ im Playbook selbst (wird nicht in die Projekte kopiert):
#   cmake -S common/tests -B <ordner> -G "Visual Studio 17 2022" -A Win32 -T v141_xp
#   cmake --build <ordner> --config Release  und  <ordner>/Release/common_test.exe
cmake_minimum_required(VERSION 3.20)
project(re_common_test LANGUAGES CXX)
if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/W4 /WX /utf-8 /EHsc /Zc:threadSafeInit- /Zc:__cplusplus)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)
add_subdirectory(.. re)
add_executable(common_test test_common.cpp test_lua_host.cpp test_menu.cpp test_lobby.cpp)
target_link_libraries(common_test re_common re_lua_host re_lobby)
re_test_main(common_test PROBE vorhanden.txt)
