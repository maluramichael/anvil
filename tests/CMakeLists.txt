# Tests for anvil (only when anvil is the root project):
#   cmake -S . -B build && cmake --build build && build/tests/anvil_test
# Windows XP target: cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -T v141_xp
add_executable(anvil_test test_common.cpp test_lua_host.cpp test_menu.cpp test_lobby.cpp)
target_link_libraries(anvil_test PRIVATE re_common re_lua_host re_lobby)
anvil_warnings(anvil_test)
re_test_main(anvil_test PROBE vorhanden.txt)
add_test(NAME anvil_test COMMAND anvil_test)
