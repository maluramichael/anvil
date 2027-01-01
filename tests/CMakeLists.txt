# Tests for anvil (only when anvil is the root project):
#   cmake -S . -B build && cmake --build build && build/tests/anvil_test
# With -DANVIL_SDL=ON the SDL layer is tested too, with the dummy drivers (no screen, no sound card needed):
#   SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ctest --test-dir build
# The OpenGL tests use the real video driver with a hidden window; ANVIL_TEST_GL=1 requires OpenGL and shows a window.
# Windows XP target: cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -T v141_xp
add_executable(anvil_test
  test_common.cpp
  test_key_names.cpp
  test_bytes.cpp
  test_clock_os.cpp
  test_deflate.cpp
  test_file.cpp
  test_file_map.cpp
  test_frustum.cpp
  test_gamepad.cpp
  test_inflate.cpp
  test_ini.cpp
  test_launcher.cpp
  test_launcher_formerly.cpp
  test_launcher_standard.cpp
  test_launcher_start.cpp
  test_launcher_ui.cpp
  test_lobby.cpp
  test_lobby_protocol.cpp
  test_lua_host.cpp
  test_match_report.cpp
  test_menu.cpp
  test_menu_standard.cpp
  test_mixer.cpp
  test_mp3.cpp
  test_mpeg1.cpp
  test_perf.cpp
  test_png.cpp
  test_setup.cpp
  test_setup_run.cpp
  test_sha256.cpp
  test_sim_math.cpp
  test_smacker.cpp
  test_unfocused_input.cpp
  test_user_dir.cpp
  test_utf8.cpp
  test_video_recorder.cpp
  test_viewport.cpp
  test_vorbis.cpp
  test_window_placement.cpp
  test_wave.cpp
  test_wire.cpp)
target_link_libraries(anvil_test PRIVATE
  anvil_lantern
  re_audio
  re_common
  re_launcher
  re_lobby
  re_lua_host
  re_mp3
  anvil::mpeg1
  re_setup
  re_video
  re_vorbis)
# The "game" that test_launcher_start.cpp starts.
add_executable(anvil_test_game launcher_start_game.cpp)
target_include_directories(anvil_test_game PRIVATE ../include)
target_link_libraries(anvil_test_game PRIVATE re_common)
anvil_warnings(anvil_test_game)
add_dependencies(anvil_test anvil_test_game)
target_compile_definitions(anvil_test PRIVATE ANVIL_TEST_GAME_DIR="$<TARGET_FILE_DIR:anvil_test_game>")
# The setup program that test_setup.cpp installs and uninstalls.
if(WIN32)
  add_executable(anvil_test_setup setup_program.cpp)
  target_link_libraries(anvil_test_setup PRIVATE re_setup)
  anvil_warnings(anvil_test_setup)
  add_dependencies(anvil_test anvil_test_setup)
  target_compile_definitions(anvil_test PRIVATE ANVIL_TEST_SETUP="$<TARGET_FILE:anvil_test_setup>")
  # The whole setup programs, test_setup_run.cpp runs the first and test_setup.cpp the second.
  add_dependencies(anvil_test lantern_setup ferry_setup)
  target_compile_definitions(anvil_test PRIVATE ANVIL_TEST_LANTERN_SETUP="$<TARGET_FILE:lantern_setup>"
    ANVIL_TEST_FERRY_SETUP="$<TARGET_FILE:ferry_setup>"
    ANVIL_TEST_LANTERN_ENGINE="$<TARGET_FILE:lantern-engine>")
endif()
# The pictures of the launcher view; ANVIL_UPDATE_PICTURES=1 writes them anew.
target_compile_definitions(anvil_test PRIVATE ANVIL_TEST_PICTURES="${CMAKE_CURRENT_SOURCE_DIR}/pictures"
  ANVIL_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
if(TARGET re_sdl)
  target_sources(anvil_test PRIVATE
    test_gl.cpp
    test_sdl_keymap.cpp
    test_sdl_window.cpp)
  target_link_libraries(anvil_test PRIVATE re_sdl)
  target_compile_definitions(anvil_test PRIVATE ANVIL_TEST_SDL)
endif()
if(TARGET re_text)
  target_sources(anvil_test PRIVATE test_text.cpp)
  target_link_libraries(anvil_test PRIVATE re_text)
endif()
if(TARGET re_win32)
  target_sources(anvil_test PRIVATE
    test_audio_output.cpp
    test_present_d3d9.cpp
    test_win32_window.cpp)
  # The tests of the window also look at its inner parts and drive samples/window.
  target_include_directories(anvil_test PRIVATE ../win32 ../samples)
  target_link_libraries(anvil_test PRIVATE re_win32)
endif()
if(NOT MSVC)
  # As in the games: no fused multiply-add, it rounds differently from the Windows build.
  set_source_files_properties(test_sim_math.cpp PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif()
anvil_warnings(anvil_test)
re_test_main(anvil_test PROBE vorhanden.txt)
# ctest: one test per case, read from `anvil_test --list` when ctest starts (cmake/test_cases.cmake). `ctest -j 8` runs
# them side by side, `-R inflate_` runs some. The whole program in one process stays `anvil_test` without arguments
# (the CI runs it too). A build with one configuration has one program and ignores `ctest -C`, as add_test does.
get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(multi_config)
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/anvil_test_exe_$<CONFIG>.cmake"
    CONTENT "set(ANVIL_TEST_EXE \"$<TARGET_FILE:anvil_test>\")\n")
  set(exe_file "${CMAKE_CURRENT_BINARY_DIR}/anvil_test_exe_\${config}.cmake")
  set(config_code "set(config \"\${CTEST_CONFIGURATION_TYPE}\")\n")
else()
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/anvil_test_exe.cmake"
    CONTENT "set(ANVIL_TEST_EXE \"$<TARGET_FILE:anvil_test>\")\n")
  set(exe_file "${CMAKE_CURRENT_BINARY_DIR}/anvil_test_exe.cmake")
  set(config_code "set(config \"${CMAKE_BUILD_TYPE}\")\n")
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/anvil_test_cases.cmake"
  "${config_code}"
  "set(ANVIL_TEST_EXE \"\")\n"
  "include(\"${exe_file}\" OPTIONAL)\n"
  "set(ANVIL_TEST_DIR \"${CMAKE_CURRENT_BINARY_DIR}\")\n"
  "include(\"${PROJECT_SOURCE_DIR}/cmake/test_cases.cmake\")\n")
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${CMAKE_CURRENT_BINARY_DIR}/anvil_test_cases.cmake")
