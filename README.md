# anvil

[![Support me on Ko-fi](https://malura.de/assets/badge/kofi.svg)](https://malura.de/go/kofi?ref=anvil)
[![Check out my page](https://malura.de/assets/badge/malura.svg)](https://malura.de/go/site?ref=anvil)
[![Join the Discord](https://malura.de/assets/badge/discord.svg)](https://malura.de/go/discord?ref=anvil)

Shared code for the `re-*` projects, our unofficial fan-made engines for old games: logging, a small test framework, screen scaling, a timeline, input
recording, video recording through ffmpeg, an in-game menu skeleton, a performance display, an SDL2 window and audio layer,
sound output on DirectSound, a launcher core and its view, an installer, a Lua host for mods, a lobby server core and an opt-in anonymous match report.
C++17, Apache-2.0.

It is built for fan engines of old PC games, so it keeps the Windows XP target (Visual Studio 2022 with `v141_xp`,
Win32) working, and builds the same code on Linux and macOS.

anvil is an unofficial fan project like the engines that use it, not affiliated with or endorsed by the original developers
or publishers of the games. All game names and trademarks belong to their owners. It is new C++ code and contains no game
data; each engine reads the player's own copy of its game.

The games that use it, what works in which one and what is planned: [roadmap of all games](https://github.com/maluramichael/re-games).

| Target | What it is |
|---|---|
| `anvil::core` | `re/audio_options.h` (`AudioOutputOptions`, `Silence`: what a game sets on its sound output) |
|  | `re/audio_output.h` (`re::AudioOutput`: the one of `anvil::win32` on Windows, of `anvil::sdl` elsewhere, link that target) |
|  | `re/background.h` |
|  | `re/bytes.h` (`ByteView`, `ByteReader`: reading little-endian data, every read checked) |
|  | `re/clock.h` (`tick_ms`, `now_seconds`, `high_res_counter`, `sleep_ms`, `process_id`) |
|  | `re/com_ptr.h` (move-only owner of a COM object) |
|  | `re/ci_path.h` (a game file in any upper and lower case on Linux) |
|  | `re/deflate.h` (writes zlib streams without zlib) |
|  | `re/file.h` (files and folders with UTF-8 paths, search without regard to case, load, copy and remove, paths as game files write them, the program folder, `MappedFile` and `RandomAccessFile`) |
|  | `re/gamepad.h` (`GamepadState` in the numbers of XInput, `stick` with a dead zone, `pressed`) |
|  | `re/inflate.h` (deflate and zlib streams without zlib, CRC-32, Adler-32) |
|  | `re/ini.h` (`IniFile`: a settings file that keeps comments, unknown keys, order and encoding; typed values, `IniRules` per game) |
|  | `re/input_log.h` |
|  | `re/key_names.h` (`key_name`, `key_from_name`: virtual-key codes as ini files and menus write them) |
|  | `re/leak_check.h` |
|  | `re/lock.h` (`Lock`, `LockGuard`: a critical section on Windows) |
|  | `re/log.h` |
|  | `re/mem_limit.h` |
|  | `re/menu.h` (the F10 menu: rows, tabs, values and saving, key rows with one or several keys; links `anvil::core`) |
|  | `re/menu_standard.h` (the standard tabs of that menu, the rows the games share and a check) |
|  | `re/os.h` (`<windows.h>` on Windows, elsewhere `DWORD`, `RECT`, the `VK_` codes and a few calls; `re::command_line()`: the arguments in UTF-8) |
|  | `re/perf.h` (frames per second, frame time and latency as a small picture over the window, see below) |
|  | `re/png.h` (`decode_png`, `png_size`: every PNG colour type, depth and Adam7; `encode_png`, `encode_png_rgb`, `encode_png_rgba`, `write_png`: RGB and RGBA; without libpng) |
|  | `re/settings_keys.h` (ini keys, values and defaults of the settings every game has, `parse_switch` for yes and no) |
|  | `re/sha256.h` (`sha256_hex`, `sha256_file`: SHA-256 of bytes and of a file, without a library of the system) |
|  | `re/scale.h` |
|  | `re/sim_math.h` (angle functions with the same bits on Windows, macOS and Linux) |
|  | `re/strings.h` (`trim`, `lower`, `iequals`) |
|  | `re/test.h` (test framework) |
|  | `re/timeline.h` |
|  | `re/user_dir.h` (`user_dir`, `dir_writable`, `data_dir`, `data_file`: where settings and the log go when the program folder cannot be written, the same folder for launcher and game) |
|  | `re/video_recorder.h` (MP4 of a run through ffmpeg, picture and mixer sound) |
|  | `re/frustum.h` (sphere and AABB culling, row or column vectors and either clip-depth convention) |
|  | `re/viewport.h` (fit and blurred backdrop, no SDL) |
|  | `re/utf8.h` (`code_points`, `next_code_point`, `append_utf8`, header only) |
|  | `re/vk.h` (virtual-key codes, `re::Rect`) |
|  | `re/window.h` (`re::Window`: the one of `anvil::win32` on Windows, of `anvil::sdl` elsewhere, link that target) |
|  | `re/window_types.h` (window modes and options, `GlConfig` for an OpenGL context, input events, display modes; no SDL, no `<windows.h>`) |
|  | `re/wire.h` (`re::net::WireWriter`, `WireReader`, `clean_name`: bytes of network datagrams, never throws) |
| `anvil::audio` | `re/wave.h` (WAV with PCM and IMA ADPCM, mono or stereo: `WaveInfo`, streaming `WaveDecoder`, `decode_wave`, `encode_wav`, one `ImaState` for every ADPCM container) |
|  | `re/mixer.h` (software mixer for clips and `PcmSource` streams with optional intros, per-voice controls, category volumes, voice limits, peaks and a mix hook; no device needed) |
|  | `re/pcm_feed.h` (`PcmFeed`: a stream that another thread fills, such as the sound of a film; counts what was played and every gap) |
| `anvil::text` | `re/system_font.h` (`re::SystemFont`: text in a font of the system, width and coverage pixel by pixel). Windows (GDI), macOS (Core Text) and Linux (fontconfig and FreeType), `-DANVIL_TEXT=ON`. |
| `anvil::video` | `re/smacker.h` (Smacker films, SMK2 and SMK4: `parse_smacker_header`, `SmackerDecoder` frame by frame with ring frame, 8 bit indices and a palette; sound of up to seven tracks as 16 bit PCM, per frame through a callback or a whole track with `decode_audio`; `find_smacker_movies` for several films in one file) |
| `anvil::mpeg1` | `re/mpeg1.h`: MPEG-1 program streams, RGBA pictures and 16-bit stereo PCM, no system codec |
| `anvil::launcher` | `re/launcher/*.h`: everything a game launcher does except its look: settings and switches as data, ini files, game folder, start of the game, mods, zip install, languages, test switches. The game hooks in, a view draws it. See [docs/launcher.md](docs/launcher.md). |
|  | `re/launcher/standard.h`: the standard pages and the shared settings of a launcher (`add_window_mode`, `add_volume`, ...), `standard_problems` and `setting_problems`, the checks for a game's test |
| `anvil::launcher_ui` | `re/launcher/box_view.h`: the look and the window of the launcher in one design for all games: a title picture on the left, the spine of the case beside the settings. A game gives a theme and hooks. Win32 (XP and up) without SDL, SDL on Linux and macOS. Sample: `samples/launcher`. See [docs/launcher-ui.md](docs/launcher-ui.md). |
| `anvil::setup` | `re/setup.h`: the installer of a game: a `Spec` as data, `run` with one window for all games, silent switches and exit codes, on request a file instead of a folder, choices, a long step with progress and Cancel, below it `install` and `uninstall` for the signed-in user (files, links, Apps entry, game folder in ini files), a test root apart from the real profile. `anvil_add_setup` packs engine, launcher and licences into the setup exe. Windows (XP and up); `full_path` and `places_for` everywhere. Samples: `samples/setup`. See [docs/setup.md](docs/setup.md). |
| `anvil::lobby` | `re/lobby.h` and `re/lobby_server.h`: session registry, rate limits, UDP server frame, optional HTTP port (`/health`, `/metrics`, `/hosts`). The game only supplies its packet protocol. `re/match_report.h`, `re/match_sender.h`: the [anonymous match report](docs/match-report.md), only with consent. |
|  | `re/lobby_protocol.h` (the packets between host, player and lobby server, header only: a game gives its `ProtocolSpec` with magic, version and port, older programs without the later fields stay readable) |
| `anvil::sdl` | `re/sdl/window.h`, `re/sdl/audio_output.h`, `re/sdl/keymap.h`, `re/sdl/gamepad.h` (`re::sdl::Gamepads`: two seats, plug in and out at any time): SDL2 platform layer (`-DANVIL_SDL=ON`, SDL2 2.0.16 or newer). `re::sdl::Window` shows an ARGB image (whole-number scaling, blurred borders, Alt/Cmd+Enter full screen, high DPI), keeps key and mouse state and reports wheel, typed text, +/- presses and size changes. On request (`re::WindowOptions::events`) `take_events()` gives all input as one ordered list. With a `re::sdl::GlConfig` the same window has an OpenGL context (3.3 core by default) and the game draws itself; `re::sdl::AudioOutput` pulls 16-bit stereo frames from a callback and runs silently without a device or on request; `re::sdl::vk_from_key` maps SDL keys to `re::Vk`. `re/gl/*.h` holds what every OpenGL 3.3 backend needs: the function table (`re::gl::Api`), a shader program with the error text of the driver, a frame with row 0 on top that is read back or shown in the window, and a buffer for vertices that are new every frame. |
| `anvil::win32` | `re/win32/window.h`, `re/win32/audio_output.h`, `re/win32/gamepad.h` (`read_gamepad`: XInput loaded at run time): Windows platform layer, Windows XP and up. `re::win32::Window` has the interface of `re::sdl::Window`: it shows an ARGB image with GDI (whole-number scaling, blurred borders, performance display), has an OpenGL context with a `re::GlConfig` (`opengl32.dll` loaded at run time) or the game draws into the `HWND` itself; window, borderless and exclusive full screen with a display mode that fits the picture (sample: `samples/window`), Alt+Enter, keys, mouse and text as one ordered event list, background mode off screen, a hook that sees every message inside the window procedure. `re::win32::AudioOutput` has the interface of `re::sdl::AudioOutput` on DirectSound 8: a thread pulls 16-bit stereo frames from a callback and mixes `ahead_ms` ahead, without a device it pulls at the pace of the clock. |
|  | `re/win32/present_d3d9.h` (`re::win32::D3d9Presenter`: shows a software picture through Direct3D 9, scaled by the graphics card, with vertical sync, an overlay, blurred borders and read back; `d3d9.dll` loaded at run time, a lost device comes back by itself, without a device `ok()` is false and the game calls `present` of the window) |
| `anvil::mp3` | `re/mp3.h`: MP3 to 16 bit stereo while it plays, title and artist from ID3v1 and ID3v2 (UTF-8). Works on bytes in memory, needs no codec of the system. |
| `anvil::vorbis` | `re/vorbis.h`: Ogg Vorbis to 16 bit, mono or stereo, with exact seeking: `VorbisDecoder`, `VorbisStream` for the mixer, `decode_vorbis` for a whole `SoundClip`. Also reads the sound of an Ogg film (`.ogv`). Works on bytes in memory, needs no codec of the system. Brings `anvil::audio`. |
| `anvil::lua` | `re/lua_host.h`, `re/mod_manifest.h`: sandboxed Lua 5.4 (bundled, unchanged) for mods |

## Rules for the code

They hold for anvil and for the fan engines, for people and for AI agents: [50 C++ mistakes and how to avoid
them](docs/cpp-rules.md) and [clean code](docs/clean-code.md) (structure, names, comments, language).

## Use it

Pin a tag, never a branch:

```cmake
include(FetchContent)
FetchContent_Declare(anvil GIT_REPOSITORY https://github.com/maluramichael/anvil.git GIT_TAG v0.55.1)
FetchContent_MakeAvailable(anvil)
target_link_libraries(mygame PRIVATE anvil::core)
```

To develop against a local checkout without changing the tag: `-DFETCHCONTENT_SOURCE_DIR_ANVIL=<path to anvil>`.

Win32 and SDL game windows can remember their normal size, position, and maximized state between runs. Set
`re::WindowOptions::placement_file` to an INI path in the game's writable settings directory and keep it separate
from settings the game rewrites from memory. Set `explicit_size` when the constructor size comes from the launcher
or command line. In that case the saved position still applies and the supplied size opens unmaximized.
Background, hidden, and tiled windows skip placement persistence. Fullscreen leaves the last windowed placement
available for the next run. On SDL, restoring a position depends on the window manager accepting placement requests.

Test programs use `re_test_main(<target> <NAME> <data file> [data dir])`, which attaches the Windows frame
(`src/test_main.cpp`) or the POSIX one (`src/test_main_posix.cpp`).
`<test> [data dir] [filter]` runs the cases whose name contains the filter, `=name` exactly one, and prints the time of
each case and the slowest at the end. `<test> --list` prints the names, for a runner that starts them in parallel.

The lobby server also builds without CMake: compile `src/lobby_server.cpp` with `-I<anvil>/include` and link
statically (`-static`, `-pthread` not needed on musl).

### Mixer voice controls

- `SoundParams::start_seconds` starts a clip partway through. A looping clip wraps the offset. A non-looping clip
  returns handle `0` at or past its end. Negative and non-finite offsets start at zero.
- `SoundParams::speed` and `Mixer::set_speed(handle, factor)` work on clips and streams. `1.0` plays at the source rate,
  `2.0` plays twice as fast, and the factor carries across an intro. Non-positive and non-finite factors use `1.0`.
- `Mixer::set_paused(handle, paused)` keeps the voice registered and its cursor stationary. Category hold is independent.
  `Mixer::position_frames(handle)` reports fractional source frames within the current part or loop round, or `-1` for
  a missing handle.
- `Mixer::set_mix_hook` receives the mutable stereo sum and a read-only mono buffer for `SoundParams::send` voices before
  master volume and 16-bit clipping. The hook runs under the mixer lock on every render, including silent blocks, and
  must not call the mixer or throw. Pass an empty hook to disable it.

## Build and test

```sh
cmake -S . -B build && cmake --build build && ctest --test-dir build -j 8 --output-on-failure
```

ctest runs every case of `anvil_test` as a test of its own (`cmake/test_cases.cmake`), side by side with `-j`; cases
that share folders, ports or the screen wait for each other. While working, only the cases of the changed part:
`ctest --test-dir build -j 8 --output-on-failure -R "^(inflate|deflate)_"` (the Visual Studio build needs `-C Debug`).
The games run all cases in one process: `anvil_test` without arguments in `build/tests` does the same and finds a case
that leaves state behind for a later one. The CI runs both.
`uv run --no-project python -I tools/affected.py` lists the cases your change can break, each with its reason, `--run`
builds and runs them through ctest (`--explain <case>`, `--full`; how it chooses: the head of
[tools/affected.py](tools/affected.py)); `.githooks/pre-push` runs the cheapest 90 s of
them before a push on Windows, its head says how to switch it on.

`anvil::text` (`-DANVIL_TEXT=ON`, Linux) needs `libfontconfig1-dev` and `libfreetype-dev`.

The SDL layer (`-DANVIL_SDL=ON`) needs `libsdl2-dev` (Ubuntu) or `sdl2` (Homebrew). Its tests run on the SDL dummy
drivers (`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`, no screen or sound card needed) and set them themselves. The
OpenGL tests, also those of the Win32 window, need the real video driver and keep their window hidden. `ANVIL_TEST_GL=1` makes a missing OpenGL a failure
and also runs the test that shows a window (Linux: under `xvfb-run`).

### Performance display

Off, one line (`60 fps  12 ms`) or detailed (frame time curve, worst 1 %, latency per player, packets). Ctrl+F11
cycles. The game reports each presented frame and draws the picture on top of its window, never into its own frame, so
screenshots and recordings stay clean.

```cpp
re::perf::Display perf;
perf.set_level(re::perf::level_from(value_of_performance_display));
perf.set_allowed(!test_run);
window.set_overlay(&perf);  // re::Window draws it; other renderers draw perf.image() themselves
while (window.pump_messages()) {
    perf.frame();
    window.present(pixels, width, height);
}
```

The F10 menu takes `re::perf::menu_entries(tab, section)`, the launcher
`re::launcher::add_performance_display(model, page, ini, section)`.

![The three levels](docs/performance-display.png)

### OpenGL window

```cpp
re::sdl::Window window("My game", 1280, 720, re::sdl::GlConfig{});
const re::gl::Api gl;  // the functions of OpenGL 3.3 core, gl.glDrawArrays(...)
re::gl::Frame frame(gl, window.width(), window.height());  // real pixels
while (window.pump_messages()) {
    if (window.take_resized()) frame.resize(window.width(), window.height());
    frame.bind();
    draw(gl);
    frame.show(window);
}
```

Without `re::gl` the game loads its functions with `re::sdl::Window::gl_proc(name)`, draws into the window and calls
`window.swap()`. `re::win32::Window` takes the same `GlConfig` and has the same functions, `re/gl` itself is only in
`anvil::sdl` so far. `tests/test_gl.cpp` shows a triangle, a texture and the stream buffer.

Windows XP target: `cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -T v141_xp`.
`sh tests/lobby_linux.sh` builds the lobby server statically in Alpine and runs it in a `FROM scratch` image (needs Docker).

Namespace `re`, headers `re/...`. No API above Windows XP is imported on Windows.

## Releasing

Tags are `vMAJOR.MINOR.PATCH`. A tag is set only on a commit of `master` with green CI. The next tag is the highest
existing tag on any remote plus one minor (plus one patch for a fix without a new header). `master` and the tag are
pushed to every remote of the checkout, the games fetch from GitHub.

## License

Apache-2.0, see `LICENSE` and `NOTICE`. `third_party/lua` is Lua 5.4.9 (MIT), `third_party/archivo` the Archivo fonts
(SIL Open Font License 1.1), `third_party/stb` stb_truetype (public domain) and stb_vorbis (public domain or MIT),
`third_party/dr_libs` dr_mp3 (public domain or MIT-0).


### MPEG-1 films

Link `anvil::mpeg1` and construct `re::Mpeg1Decoder` from the film bytes. Pull RGBA pictures with
`next_frame()` and 16-bit stereo PCM with `next_audio()`. Each view has a timestamp on a shared timeline.
Use `width()`, `height()` and the picture's byte stride to upload the image. Schedule the first audio block
at its timestamp and consume the later blocks at `sample_rate()`. Video-only files have a sample rate of zero.

The decoder accepts MPEG-1 program streams up to 64 MiB with video stream E0 and optional MPEG-1 Layer II
audio C0. The video format and MP2 bitrate, channel mode and sample rate stay constant within a film. It uses
the first available presentation timestamp of each track for their start offset and then advances by decoded
frame or sample count. Midstream timestamp discontinuities are outside this model. Use trusted film assets:
the wrapper checks packet sizes and stream headers, and PL_MPEG may silently ignore damaged compressed data.

The fixture `tests/data/mpeg1-test.mpg` is a synthetic test pattern and a 440 Hz test tone. To regenerate it:

```sh
ffmpeg -f lavfi -i 'testsrc2=size=64x48:rate=25:duration=0.4' \
  -itsoffset 0.08 -f lavfi -i 'sine=frequency=440:sample_rate=44100:duration=0.32' \
  -map 0:v -map 1:a -c:v mpeg1video -bf 2 -g 12 -c:a mp2 -b:a 64k -f mpeg tests/data/mpeg1-test.mpg
```
