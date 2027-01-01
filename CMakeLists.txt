# anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#
# Use from a game with FetchContent, always on a fixed tag (never on master):
#   include(FetchContent)
#   FetchContent_Declare(anvil GIT_REPOSITORY https://github.com/maluramichael/anvil.git GIT_TAG v0.57.0)
#   FetchContent_MakeAvailable(anvil)
#   target_link_libraries(<target> PRIVATE anvil::core)
# Live development next to a game, without a tag: -DFETCHCONTENT_SOURCE_DIR_ANVIL=<path to this checkout>.
#
# Targets (the old names re_common, re_lobby, re_lua_host, re_sdl keep working):
#   anvil::core    headers:
#                  audio_options (what a game sets on its sound output)
#                  audio_output (re::AudioOutput: anvil::win32 on Windows, anvil::sdl elsewhere; link that target)
#                  background
#                  bytes (checked reading of little-endian data)
#                  com_ptr
#                  clock (milliseconds, monotonic seconds, sleep, process id)
#                  ci_path (file names in any upper and lower case on Linux)
#                  deflate (writes zlib streams without zlib)
#                  file (files and folders, UTF-8 paths, the program folder, mapped and random access reading)
#                  frustum (clip planes and conservative sphere and AABB tests, header only)
#                  gamepad (state of a game pad as XInput numbers it, dead zone, newly pressed buttons)
#                  inflate (deflate and zlib streams without zlib, CRC-32, Adler-32)
#                  ini (settings file that keeps what it does not know, typed values)
#                  input_log
#                  key_names (virtual-key code to name and back)
#                  leak_check
#                  lock
#                  log
#                  mem_limit
#                  menu
#                  menu_standard (standard tabs and shared rows of the menu, header only)
#                  os (the types, key codes and calls of <windows.h> everywhere, the command line in UTF-8)
#                  perf
#                  png (reads and writes PNG pictures without libpng)
#                  scale
#                  settings_keys (keys, values and defaults of the settings every game has, header only)
#                  sha256 (SHA-256 of bytes and of a file)
#                  sim_math (angle functions with the same bits on Windows, macOS and Linux)
#                  strings (trim, lower, iequals)
#                  test framework
#                  timeline
#                  user_dir (where files go when the program folder cannot be written)
#                  utf8 (code points of UTF-8 and back, header only)
#                  video_recorder
#                  viewport
#                  vk
#                  window (re::Window: anvil::win32 on Windows, anvil::sdl elsewhere; link that target)
#                  window_types (modes, options, OpenGL context and input events of the window classes)
#                  wire (bytes of network datagrams and clean_name, never throws)
#   anvil::audio   WAV files with PCM and IMA ADPCM, streaming and whole (re/wave.h), the software mixer for
#                  clips and streams (re/mixer.h) and sound that another thread hands over (re/pcm_feed.h), only built
#                  when linked
#   anvil::text    text in a font of the system (re/system_font.h) with GDI on Windows, Core Text on macOS, fontconfig and
#                  FreeType on Linux (ANVIL_TEXT=ON), only built when linked
#   anvil::launcher  launcher core without a look: model, ini, game folder, start, mods, zip, test switches
#                  (re/launcher/*.h, docs/launcher.md), only built when linked; the standard pages, the
#                  shared settings and their checks: re/launcher/standard.h
#   anvil::launcher_ui  the view of the launcher in the design "Big Box" and its window (re/launcher/box_view.h); the
#                  window needs ANVIL_SDL=ON outside Windows. anvil_embed() puts pictures into the exe.
#   anvil::lobby   lobby core and server frame (re/lobby.h, re/lobby_server.h), build without CMake: see src/lobby_server.cpp
#                  the packets of the games (re/lobby_protocol.h, header only)
#                  and the sender of the anonymous match report (re/match_sender.h, docs/match-report.md)
#   anvil::lua     Lua 5.4 host for mods (re/lua_host.h, re/mod_manifest.h), only built when linked
#   anvil::mp3     MP3 decoder and ID3 tags without a codec of the system (re/mp3.h), only built when linked
#   anvil::vorbis  Ogg Vorbis decoder without a codec of the system, also for the sound of .ogv films, as a stream for the
#                  mixer and as a whole clip (re/vorbis.h), only built when linked; brings anvil::audio
#   anvil::mpeg1   MPEG-1 video and MP2 audio (re/mpeg1.h), only built when linked
#   anvil::video   Smacker films, picture and sound (re/smacker.h), only built when linked
#   anvil::setup   the installer of a game: files, links, Apps entry, uninstall, its window and command line (re/setup.h,
#                  docs/setup.md). anvil_add_setup() builds the setup exe. Windows only, except full_path and places_for;
#                  only built when linked
#   anvil::sdl     SDL2 platform layer (ANVIL_SDL=ON): window, audio output, key map, game pads (re/sdl/*.h),
#                  OpenGL 3.3 functions, shader program, frame and stream buffer (re/gl/*.h)
#   anvil::win32   Windows platform layer (only on Windows, XP and up): window with a software picture or OpenGL and full
#                  screen (re/win32/window.h), a software picture through Direct3D 9 (re/win32/present_d3d9.h), sound output on
#                  DirectSound (re/win32/audio_output.h) and game pads through XInput (re/win32/gamepad.h), only built when linked
# Test frame: re_test_main(<target> <NAME> <data file> [data dir]) (src/test_main.cpp on Windows, src/test_main_posix.cpp elsewhere).
cmake_minimum_required(VERSION 3.20)
project(anvil VERSION 0.60.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(ANVIL_IS_ROOT TRUE)
else()
  set(ANVIL_IS_ROOT FALSE)
endif()
option(ANVIL_BUILD_TESTS "Build the tests (anvil_test)" ${ANVIL_IS_ROOT})
option(ANVIL_SAMPLES "Build the samples (samples/launcher, samples/setup, samples/window)" ${ANVIL_IS_ROOT})
option(ANVIL_SDL "Build anvil::sdl (needs SDL2 2.0.16 or newer)" OFF)
option(ANVIL_TEXT "Build anvil::text (Windows and Linux; Linux needs fontconfig and FreeType)" OFF)
option(ANVIL_WERROR "Treat warnings in anvil's own targets as errors" ${ANVIL_IS_ROOT})

if(ANVIL_IS_ROOT)
  if(NOT CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 17)
  endif()
  include(CTest)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
  if(MSVC)
    # Same switches as the games (XP target: -T v141_xp -A Win32).
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/EHsc /Zc:threadSafeInit- /Zc:__cplusplus)
    add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)
  endif()
endif()

find_package(Threads REQUIRED)

# Warnings for anvil's own targets only, never for the game that includes it.
function(anvil_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /utf-8)
    if(ANVIL_WERROR)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra)
    if(ANVIL_WERROR)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()
endfunction()

add_library(re_common STATIC
  src/clock.cpp
  src/deflate.cpp
  src/file.cpp
  src/inflate.cpp
  src/ini.cpp
  src/key_names.cpp
  src/launcher/command.cpp  # re/launcher/command.h: anvil::setup quotes with it too
  src/log.cpp
  src/mod_manifest.cpp
  src/os.cpp
  src/perf.cpp
  src/png.cpp
  src/sha256.cpp
  src/user_dir.cpp
  src/video_recorder.cpp
  src/viewport.cpp
  src/window_placement.cpp)
# MappedFile and RandomAccessFile of re/file.h.
if(WIN32)
  target_sources(re_common PRIVATE src/file_map_win32.cpp)
else()
  target_sources(re_common PRIVATE src/file_map_posix.cpp)
endif()
add_library(anvil::core ALIAS re_common)
target_include_directories(re_common PUBLIC include)
target_compile_definitions(re_common PRIVATE _CRT_SECURE_NO_WARNINGS)  # fopen, getenv
if(WIN32)
  target_link_libraries(re_common PUBLIC shell32)  # re/os.h: CommandLineToArgvW
endif()
anvil_warnings(re_common)

# Lua host for mods: target_link_libraries(<target> PRIVATE anvil::lua). Without that neither Lua nor the host is built
# (EXCLUDE_FROM_ALL). Whoever links names the Lua license (third_party/lua/LICENSE) in NOTICE or THIRD_PARTY.md.
add_subdirectory(third_party/lua EXCLUDE_FROM_ALL)
add_library(re_lua_host STATIC EXCLUDE_FROM_ALL src/lua_host.cpp)
add_library(anvil::lua ALIAS re_lua_host)
target_include_directories(re_lua_host PUBLIC include)
target_link_libraries(re_lua_host PUBLIC re_common PRIVATE re_lua)
anvil_warnings(re_lua_host)

# Text in a font of the system (re/system_font.h): target_link_libraries(<target> PRIVATE anvil::text). Linux, Windows and macOS.
if(ANVIL_TEXT AND WIN32)
  add_library(re_text STATIC EXCLUDE_FROM_ALL src/text/system_font_gdi.cpp)
  target_compile_definitions(re_text PRIVATE _CRT_SECURE_NO_WARNINGS)  # _wfopen, _wgetenv in src/win_text.h
  target_link_libraries(re_text PRIVATE gdi32)
elseif(ANVIL_TEXT AND APPLE)
  add_library(re_text STATIC EXCLUDE_FROM_ALL src/text/system_font_coretext.cpp)
  target_link_libraries(re_text PRIVATE "-framework CoreText" "-framework CoreGraphics" "-framework CoreFoundation")
elseif(ANVIL_TEXT AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(PkgConfig REQUIRED)
  # GLOBAL: a game that links re_text from its own folder has to see the imported target.
  pkg_check_modules(re_fonts REQUIRED IMPORTED_TARGET GLOBAL fontconfig freetype2)
  add_library(re_text STATIC EXCLUDE_FROM_ALL src/text/system_font_freetype.cpp)
  target_link_libraries(re_text PRIVATE PkgConfig::re_fonts)
endif()
if(TARGET re_text)
  add_library(anvil::text ALIAS re_text)
  target_include_directories(re_text PUBLIC include)
  target_link_libraries(re_text PUBLIC re_common)
  anvil_warnings(re_text)
endif()

# Launcher core (re/launcher/launcher.h): the game derives from re::launcher::Launcher, a view draws the model.
add_library(re_launcher STATIC EXCLUDE_FROM_ALL
  src/launcher/launcher.cpp
  src/launcher/model.cpp
  src/launcher/mods.cpp
  src/launcher/standard.cpp
  src/launcher/standard_settings.cpp
  src/launcher/system.cpp
  src/launcher/texts.cpp
  src/launcher/zip.cpp)
add_library(anvil::launcher ALIAS re_launcher)
target_include_directories(re_launcher PUBLIC include)
target_compile_definitions(re_launcher PRIVATE _CRT_SECURE_NO_WARNINGS)  # _wfopen, _wgetenv
target_link_libraries(re_launcher PUBLIC re_common)
if(WIN32)
  target_link_libraries(re_launcher PUBLIC shell32 advapi32)
endif()
anvil_warnings(re_launcher)

# Installer (re/setup.h, docs/setup.md): anvil_add_setup(<target> ...) builds the setup program of a game. install(),
# uninstall() and run() need Windows.
include(cmake/setup.cmake)
add_library(re_setup STATIC EXCLUDE_FROM_ALL
  src/setup/install.cpp
  src/setup/options.cpp
  src/setup/paths.cpp
  src/setup/rollback.cpp)
add_library(anvil::setup ALIAS re_setup)
target_compile_definitions(re_setup PRIVATE _CRT_SECURE_NO_WARNINGS)  # _wfopen, _wgetenv, getenv
target_link_libraries(re_setup PUBLIC re_common)
if(WIN32)
  target_sources(re_setup PRIVATE
    src/setup/dialog_win32.cpp
    src/setup/install_win32.cpp
    src/setup/run_win32.cpp)
  target_link_libraries(re_setup PUBLIC shell32 ole32 uuid advapi32 user32 gdi32 comctl32 comdlg32)
endif()
anvil_warnings(re_setup)

# MP3 (re/mp3.h): target_link_libraries(<target> PRIVATE anvil::mp3).
add_library(re_mp3 STATIC EXCLUDE_FROM_ALL
  src/mp3_decoder.cpp
  src/mp3_tags.cpp)
add_library(anvil::mp3 ALIAS re_mp3)
target_include_directories(re_mp3 PUBLIC include)
target_include_directories(re_mp3 SYSTEM PRIVATE third_party/dr_libs)
anvil_warnings(re_mp3)

# MPEG-1 films (re/mpeg1.h): target_link_libraries(<target> PRIVATE anvil::mpeg1).
add_library(re_mpeg1 STATIC EXCLUDE_FROM_ALL src/mpeg1.cpp)
add_library(anvil::mpeg1 ALIAS re_mpeg1)
target_include_directories(re_mpeg1 PUBLIC include)
target_include_directories(re_mpeg1 SYSTEM PRIVATE third_party)
anvil_warnings(re_mpeg1)
if(MSVC)
  # v141 reports C4706 in pl_mpeg.h although src/mpeg1.cpp includes it at warning level 0.
  target_compile_options(re_mpeg1 PRIVATE /wd4706)
endif()

# WAV files (re/wave.h), the software mixer (re/mixer.h) and sound from another thread for it (re/pcm_feed.h):
# target_link_libraries(<target> PRIVATE anvil::audio). No system library.
add_library(re_audio STATIC EXCLUDE_FROM_ALL
  src/mixer.cpp
  src/pcm_feed.cpp
  src/wave.cpp)
add_library(anvil::audio ALIAS re_audio)
target_link_libraries(re_audio PUBLIC re_common Threads::Threads)  # re/lock.h: std::mutex outside Windows
if(NOT MSVC)
  # As in the games: no fused multiply-add, the mixed samples are the same as in the Windows build.
  set_source_files_properties(src/mixer.cpp PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif()
anvil_warnings(re_audio)

# Ogg Vorbis (re/vorbis.h): target_link_libraries(<target> PRIVATE anvil::vorbis). No system library. A game that still
# compiles its own stb_vorbis.c has its functions twice and does not link.
add_library(re_vorbis STATIC EXCLUDE_FROM_ALL src/vorbis.cpp)
add_library(anvil::vorbis ALIAS re_vorbis)
target_link_libraries(re_vorbis PUBLIC re_audio)
target_include_directories(re_vorbis SYSTEM PRIVATE third_party/stb)
anvil_warnings(re_vorbis)

# Films (re/smacker.h): target_link_libraries(<target> PRIVATE anvil::video). No system library.
add_library(re_video STATIC EXCLUDE_FROM_ALL src/smacker.cpp)
add_library(anvil::video ALIAS re_video)
target_link_libraries(re_video PUBLIC re_common)
anvil_warnings(re_video)

# Lobby core (re/lobby.h) and server frame (re/lobby_server.h): the game supplies only its protocol.
# Without CMake (Docker, Makefile): compile src/lobby_server.cpp with -I<anvil>/include, one translation unit.
add_library(re_lobby STATIC EXCLUDE_FROM_ALL src/lobby_server.cpp)
add_library(anvil::lobby ALIAS re_lobby)
target_include_directories(re_lobby PUBLIC include)
target_compile_definitions(re_lobby PRIVATE _CRT_SECURE_NO_WARNINGS)  # getenv
target_link_libraries(re_lobby PUBLIC Threads::Threads)
if(WIN32)
  target_link_libraries(re_lobby PUBLIC ws2_32)
endif()
anvil_warnings(re_lobby)

if(ANVIL_SDL)
  add_subdirectory(sdl)
endif()
if(WIN32)
  add_subdirectory(win32)
endif()

# Launcher view (re/launcher/box_view.h): target_link_libraries(<target> PRIVATE anvil::launcher_ui). Whoever links names
# the licences of Archivo (third_party/archivo/OFL.txt, ships with the launcher) in NOTICE or THIRD_PARTY.md.
include(cmake/embed.cmake)
add_library(re_launcher_ui STATIC EXCLUDE_FROM_ALL
  src/launcher_ui/box_draw.cpp
  src/launcher_ui/box_view.cpp
  src/launcher_ui/canvas.cpp
  src/launcher_ui/png.cpp)
add_library(anvil::launcher_ui ALIAS re_launcher_ui)
target_include_directories(re_launcher_ui PUBLIC include)
foreach(cut regular semibold bold black narrow-bold narrow-extrabold)
  string(REPLACE "-" "_" symbol "anvil_font_${cut}")
  anvil_embed(re_launcher_ui ${symbol} third_party/archivo/archivo-${cut}.ttf)
endforeach()
target_link_libraries(re_launcher_ui PUBLIC re_launcher Threads::Threads)
if(WIN32)
  target_sources(re_launcher_ui PRIVATE src/launcher_ui/window_win32.cpp)
  target_link_libraries(re_launcher_ui PUBLIC gdi32 comdlg32 ole32 shell32 user32)
elseif(TARGET re_sdl)
  target_sources(re_launcher_ui PRIVATE src/launcher_ui/window_sdl.cpp)
  target_link_libraries(re_launcher_ui PUBLIC re_sdl)
else()
  target_sources(re_launcher_ui PRIVATE src/launcher_ui/window_none.cpp)
endif()
anvil_warnings(re_launcher_ui)

# Attach the test frame to a test program:  re_test_main(sacred_test SACRED PAK/texture.pak [data dir])
function(re_test_main target name data_file)
  if(WIN32)
    set(frame ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/test_main.cpp)
  else()
    set(frame ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src/test_main_posix.cpp)
    find_package(Threads REQUIRED)
    target_link_libraries(${target} PRIVATE Threads::Threads)
  endif()
  target_sources(${target} PRIVATE ${frame})
  target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/include)
  target_compile_definitions(${target} PRIVATE RE_TEST_NAME="${name}" RE_TEST_DATA_FILE="${data_file}"
    _CRT_SECURE_NO_WARNINGS)
  if(ARGC GREATER 3)
    target_compile_definitions(${target} PRIVATE RE_TEST_DATA_DIR="${ARGV3}")
  endif()
endfunction()

if(ANVIL_SAMPLES OR ANVIL_BUILD_TESTS)
  add_subdirectory(samples/launcher)  # the picture tests draw it
  if(WIN32)
    add_subdirectory(samples/setup)  # test_setup_run.cpp installs with it
  endif()
endif()
if(ANVIL_SAMPLES AND (TARGET re_win32 OR TARGET re_sdl))
  add_subdirectory(samples/window)
endif()
if(ANVIL_BUILD_TESTS)
  add_subdirectory(tests)
endif()
