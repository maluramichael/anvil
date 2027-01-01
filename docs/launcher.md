# Launcher core (`anvil::launcher`)

Everything a game launcher does except its look (that is [the view](launcher-ui.md)). The game derives from `re::launcher::Launcher`, describes its
settings as data and overrides the steps it wants to change. A view implements `re::launcher::View` and draws the
model. The core includes no window header and knows no game. Builds for Windows (XP and up), Linux and macOS.

No game keeps its own copy of launcher logic. A function only one game needs stays in that game and hooks in.

```cmake
target_link_libraries(mygame-launcher PRIVATE anvil::launcher)
```

```cpp
#include "re/launcher/launcher.h"
using namespace re::launcher;

class MyLauncher : public Launcher {
public:
    using Launcher::Launcher;

    void declare() override {
        add_ini({"game", "mygame.ini"});
        model.add_page("video", "Video");
        model.add("", Kind::Path, "game_dir", "Game folder").stored("game", "game", "folder").as_switch("-data");
        model.add("video", Kind::Choice, "renderer", "Renderer")
            .with_choices({{"auto", "Automatic", ""}, {"d3d9", "Direct3D 9", ""}})
            .with_default("auto")
            .stored("game", "display", "renderer");
        model.add("video", Kind::Check, "intro", "Skip intro").with_default("1").stored("game", "game", "skip_intro");
    }

    FolderState check_folder(const std::string& folder) override {
        const std::string missing = missing_file(folder, {"data/main.pak"});
        if (!missing.empty()) return {false, Severity::Error, tr("Files missing: %1", {missing})};
        return Launcher::check_folder(folder);
    }
};

MyLauncher launcher({"mygame", "My Game", "1.0", "MYGAME", {"mygame"}}, view);
launcher.start(executable_dir(), process_arguments(argc, argv));
if (const auto code = launcher.run_switches()) return *code;  // unattended: no window
// show the window
```

## Model

Pages hold controls, a control may belong to a named group. Page `""` is the frame around the tabs. A page marked
`developer` is for tools a view may hide. `visible_pages()` drops empty ones.

| Kind | Value | Notes |
|---|---|---|
| `Check` | the stored word | `with_words("yes", "no")` for other words than `1`/`0`; [reads all of them](#shared-settings) |
| `Choice` | value of a choice | `editable` for free text (resolutions). An unknown value from the file stays as an extra entry |
| `Slider`, `Number` | number | `with_range`, `whole`; comma and point are accepted |
| `Text` | text | `max_length`, `forbidden` |
| `Path` | path | folder, file to open or file to save, with a filter |
| `Keys` | key names | `separator`, `max_keys`, `key_names`, `mouse` (also `MouseLeft`, `MouseRight`, `MouseMiddle`); capturing moves a key within its `key_set`, and `key_conflicts()` reports existing duplicates |
| `List` | selected row | rows are the choices; the control with id `mods` is the mod list |
| `Button` | none | `pressed()` hook; `long_running` runs on a worker thread with `Progress`; with `url` it opens that web page |
| `Progress`, `Message` | `0..1`, text | the game writes `Control::value` |

`Launcher::add_match_report` adds the tick box, the example and the link of the [match report](match-report.md).

Per control: default, help, `with_check` (own validation), `disabled_when` (returns the reason), `shown_when`,
`passed_when`, `read_only`. A disabled control is neither validated nor passed to the engine.

**Stored** (`stored(ini, section, key)`, `stored_size(ini, section, width, height)`) and **passed**
(`as_switch`, `as_flag`) are independent: both, one or neither. A control that is passed but not stored is a
one-time switch and is never remembered.

| Switch | Call | Result |
|---|---|---|
| value | `as_switch("-res")` | `-res 800x600`; empty and `arg.none` pass nothing; a choice may pass another word |
| bare value | `as_switch("")` | the value alone; `arg.prefix = "@"` for list files |
| flag | `as_flag({"-fullscreen"}, {"-window"})` | one of the two |
| on/off | `as_flag({"-traffic", "1"}, {"-traffic", "0"})` | |
| list | `as_switch("-level", Form::Each)` | `-level a -level b` |
| more switches | `as_switch("", Form::Raw)` | split like a command line, then quoted again |

`uncovered_switches()` and `uncovered_keys()` let a game's test fail when the engine gains a switch or ini key that
has no control. The test names the developer switches that stay on the command line on purpose.

## A setting that was renamed

A player who updates keeps what was chosen: the control names its older names, all in the same ini file.

```cpp
// [video] Fullscreen=1 becomes [display] window = fullscreen; a value that is not in the map is taken as it is.
model.add("picture", Kind::Choice, "window", "Window")
    .with_choices({{"window", "Window"}, {"fullscreen", "Full screen"}})
    .stored("game", "display", "window")
    .formerly("video", "Fullscreen", {{"1", "fullscreen"}, {"0", "window"}});

// MusicVolume=0.7 becomes music = 70. The number is scaled to the maximum of the slider and rounded.
model.add("sound", Kind::Slider, "music", "Music")
    .with_range(0, 100)
    .stored("game", "audio", "music")
    .formerly_scaled("sound", "MusicVolume", 1);

// One old value "1280x720" or "1280,720", or two old keys, become width and height.
model.add("picture", Kind::Choice, "size", "Resolution")
    .stored_size("game", "display", "width", "height")
    .formerly_joined("video", "Resolution")
    .formerly_pair("video", "ResX", "ResY");
```

- **Reading**: `read_value` is asked for the name of today first, then for the older ones in the order given. If both are
  in the file, the name of today wins. An old value that is no number or no size counts as missing.
- **Saving**: the next save (also the one before Play) writes the new line and removes the old ones, although the person
  changed nothing; `changed()` stays false and nobody is asked about unsaved changes. A line that is the name of another
  control today is never removed.
- **Only the case differs** (`VSync`, now `vsync`): `IniFile` finds both, so the line stays where it is and only its
  spelling changes. As long as it has another spelling than the name of today, its value is an old one and is converted.
  This needs the sections of the file: a launcher that reads a file without regard to them gets the value unconverted.
- The launcher moves the value only when it saves. The engine reads the file itself and has to know the new name as well.

## Standard pages

`re/launcher/standard.h` holds the pages every launcher shares. The view takes title, short line and order from it.

| Id | Title | Rank | For |
|---|---|---|---|
| `game` | Game | 0 | players |
| `settings` | Settings | 1 | players: the single page of a game with few settings |
| `picture` | Picture | 2 | players |
| `sound` | Sound | 3 | players |
| `controls` | Controls | 4 | players |
| `online` | Online | 5 | players |
| `mods` | Mods | 8 | players |
| `cheats` | Cheats | 9 | |
| `workshop` | Workshop | 10 | developers |

`add_standard_page(model, id)` declares one with its title and developer flag. A page of the game's own goes in front of
Mods on screen. A game puts this sentence into its launcher test:

```cpp
re::test::check(re::launcher::standard_problems(model).empty(), "the standard pages");
```

A finding is: a page outside the table, another title, another order, `settings` beside `picture`, `sound` or
`controls`, the control `cheats` on another page than `game`, a page `cheats` or `workshop`. `own_pages` names the pages
the game has for a reason (a second player), they are not reported as unknown, `cheats` or `workshop`. The list of rules
is final, a later check is a function of its own, so raising the tag never turns a game's test red.

## Shared settings

The settings every game has are added by functions of `re/launcher/standard.h`, so key, values and label are the same
everywhere. `re/settings_keys.h` (in `anvil::core`, namespace `re::settings`) holds the names and defaults as constants
for the engine and the menu in the game.

| Setting | Function | Ini key | Values | Default | Label | Page |
|---|---|---|---|---|---|---|
| window mode | `add_window_mode(model, ini, section, exclusive)` | `window` | `windowed`, `borderless`, with `exclusive` also `fullscreen` | `borderless` | Window mode | picture |
| window size | `add_window_size(model, ini, section)` | `width`, `height` | numbers, 0 and 0 = automatic | 0, 0 | Window size | picture |
| fixed zoom | `add_zoom(model, ini, section)` | `zoom` | `auto`, `1x`, `2x`, `3x`, `4x` | `auto` | Zoom | picture |
| whole pixel scale | `add_integer_scale(model, ini, section)` | `integer_scale` | `0`, `1` | `0` | Sharp pixels | picture |
| borders | `add_borders(model, ini, section)` | `borders` | `blur`, `black` | `blur` | Borders | picture |
| renderer | `add_renderer(model, ini, section, values)` | `renderer` | the list of the game in its order, lower case | the first one | Renderer | picture |
| vertical sync | `add_vsync(model, ini, section)` | `vsync` | `0`, `1` | `1` | Vertical sync | picture |
| volume | `add_volume(model, ini, section, channel)` | `master_volume`, `music_volume`, `sfx_volume`, `voice_volume` | 0 to 100 | 100 | Volume, Music, Effects, Voices | sound |
| skip intro | `add_skip_intro(model, ini, section)` | `skip_intro` | `0`, `1` | `1` | Skip the intro | game |
| cheats | `add_cheats(model, ini, section)` | `cheats` | `0`, `1` | `0` | Cheats | game |
| menu key | `add_menu_key(model, ini, section)` | `menu_key` | a name of `re/key_names.h` | `F10` | Menu key | controls |
| unfocused input | `add_unfocused_input(model, ini, section, supported)` | `unfocused_input` | `0`, `1` | `0` | Play without window focus | controls |
| close on play | `add_close_on_play(model, ini, section)` | `close_on_play` | `0`, `1` | `1` | Close the launcher when the game starts | game |

- The id of the control is the key, for the size it is `window_size`. The section is the choice of the game.
- The last parameter is the default of the game, if it wants another one (the size has two: width and height).
- Declare the pages first. A launcher with the single page `settings` gets the controls of picture, sound and controls there.
- The functions that add controls unconditionally return the `Control&` for what is special in a game: group, start switch, `disabled_when`, more sizes.

Capturing a key in the launcher or in-game menu moves it from its previous action. Each player can have a separate
`key_set` on their controls and menu entries. Keep the menu shortcut under the standard `menu_key` id so it stays
reserved. Games that allow several actions on one key can set `Model::exclusive_keys = false` and
`Menu::set_exclusive_keys(false)` in their respective setup. Existing duplicates load unchanged and show a warning.

An explicitly unbound action is saved as `none`. Use `re::is_no_key` when reading a binding that falls back to defaults
on invalid input. `re::keys_from_list` reads `none` as an empty list. A missing INI entry still selects the default.

A game that stored the setting under another name adds that name, one example per kind:

```cpp
using re::settings::Volume;
add_window_mode(model, "game", "display", true).formerly("video", "Fullscreen", {{"1", "fullscreen"}, {"0", "windowed"}});
add_volume(model, "game", "sound", Volume::Music).formerly_scaled("sound", "volume_music", 1);
add_window_size(model, "game", "display").formerly_joined("video", "resolution").formerly_pair("video", "ResX", "ResY");
```

**The words of a check.** A file may say `1`, `yes`, `on`, `true` or `0`, `no`, `off`, `false` in any case, every check
reads them. The line stays as it is until the person changes the check, then the check's own word is written (`1` or `0`).
The engine has to read the same words: `re::settings::parse_switch` does. A game whose engine knows only `yes` switches to
it before it takes a shared check, else a saved `1` is off.

**The check for a game's test**, from the version on that brings its names to the standard:

```cpp
re::test::check(re::launcher::setting_problems(model).empty(), "the shared settings");
```

A finding is: a control with the id of a shared setting that is stored under another key or has other values, and any
control stored under an old spelling (`window_mode`, `VSync`, `volume_music`, ..., the list is `kOldKeys` in
`re/settings_keys.h`). `setting_problems(model, {"volume_music"})` names the keys a game keeps on purpose, because they
are settings of the original: controls stored under them are not looked at. `standard_problems` knows nothing of this.

## Standard tabs

The menu in the game (F10, `re/menu.h`) has the same tabs in every game. `re/menu_standard.h` (header only, in
`anvil::core`, namespace `re::menu`) holds their names, in the order on screen: `Game`, `Picture`, `Sound`, `Controls`,
`Saves`, `Cheats`. A tab a game has no rows for is left out. Teleporter rows are in `Cheats`, a language row is in
`Game`, `Saves` exists only where the game can save at any time.

| Function | Tab | Rows |
|---|---|---|
| `window_entries(section, exclusive)` | Picture | `window`, `integer_scale`, `borders` |
| `window_size_entry(section)` | Picture | `window_size`, stored as `width` and `height` |
| `zoom_entry(section)` | Picture | `zoom` |
| `volume_entries(section, {"master", "music", "sfx", "voice"})` | Sound | one per channel, 0 to 100 in steps of 5 |
| `skip_intro_entry(section)` | Game | `skip_intro` |
| `menu_key_entry(section)` | Controls | `menu_key`, default F10 |
| `add_unfocused_input_entry(entries, section, supported)` | Controls | `unfocused_input`, default off |

Add the Window size row when the game uses the launcher's `width` and `height`. Pass them in
`WindowOptions::window_size` at startup and pass the Automatic fallback dimensions to the window constructor.
Use the same INI section in `add_window_size` and `window_size_entry`. The presets are shared and a custom launcher
size appears as an extra menu choice.

Bind the two menu hooks to the window:

```cpp
hooks.apply_window_size = [&](re::WindowSize size) { return window.set_window_size(size); };
hooks.window_size_unavailable = [&] { return window.window_size_unavailable(); };
```

After pumping window events, call `menu.set_window_size({})` and save the menu settings if
`window.take_window_size_reset()` returns true. This records Automatic after dragging the frame.
The chosen size describes the client in physical pixels. Fullscreen defers the choice until the window returns.
If a choice cannot fit, the menu shows a message and the window keeps its previous size. Automatic restores
the remembered dimensions. A fixed-size run remembers only the position.

Add the Zoom control and row when the game reads `zoom`. Label `zoom` as “Zoom” and `auto` as “Automatic” in the
menu's `Hooks::label`. Read the ini with `re::settings::zoom_factor` and apply the index from `Hooks::changed` right
away. The software window's third `set_presentation` argument and `D3d9PresentOptions::zoom` take that index.
Custom renderers can use `re::fit_zoom` or `re::fit_view` with physical drawable dimensions for both drawing and
pointer mapping. At Automatic the existing fit and Sharp pixels setting apply. A fixed choice uses a whole factor
up to the selected value and fits fractionally if the drawable is smaller than the source.

Id, ini key and words are those of the table above, the id is also the label key. The rows of the performance display
come from `re::perf::menu_entries(re::menu::kTabPicture, section)`. The menu shows the tabs in the order their first
rows were added.

A game puts this sentence into its menu test:

```cpp
re::test::check(re::menu::standard_problems(entries.data(), entries.size()).empty(), "the standard tabs");
```

A finding is: a tab outside the six, another order, a row whose id or ini key is an old spelling (`kOldKeys`). Developer
rows are not looked at. A third argument names ids and keys the game keeps on purpose, the settings of the original, the
same list as for `setting_problems`. The list of rules is final, a later check is a function of its own.

## Playing without window focus

Use the game backend's `Window::supports_unfocused_input()` for both Controls entries. On Win32, load
`settings::kUnfocusedInputKey` and pass it to `Window::set_unfocused_input` at startup and when the menu changes it.
Allow the simulation to continue on focus loss when enabled. Query `gameplay_key_down(vk, {menu, quick_save, quick_load})`
only for current gameplay bindings, passing the actual shortcut key codes. Use `read_gameplay_gamepad` for bound
gameplay actions. Dispatch shortcuts and menu navigation through the existing window events and the focus-gated
controller read. Mark test and automation windows with `WindowOptions::visible = false` or the background mode.

Native Windows, including XP, can read the held bit with [GetAsyncKeyState][async-key] for a specified key on the active
desktop. The normal window message stream is independent of these reads. The existing XInput reader supports XP with
the XInput 1.3 runtime. Keyboard and pad reads are separate from typed text and input logs.

SDL2's [keyboard state][sdl-keys] comes from its own events. SDL2 can [enable background controller events][sdl-pads],
but that only covers controllers. macOS restricts global keyboard access through [Input Monitoring][mac-input].
Wayland sends keyboard input to the [focused surface][wayland-input]. X11 offers [QueryKeymap][x11-input] for the X
server's full keyboard state, which would require a separate native path. The shared toggle is therefore available on
native Win32 and hidden on SDL, including on macOS and Linux.

[async-key]: https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getasynckeystate
[sdl-keys]: https://wiki.libsdl.org/SDL2/SDL_GetKeyboardState
[sdl-pads]: https://wiki.libsdl.org/SDL2/SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS
[mac-input]: https://support.apple.com/guide/mac-help/mchl4cedafb6/mac
[wayland-input]: https://cgit.freedesktop.org/wayland/wayland/tree/protocol/wayland.xml
[x11-input]: https://xorg.freedesktop.org/releases/current/doc/xproto/x11protocol.html

## Behaviour

- **Ini files**: `IniSpec::beside_only` for a file the engine reads beside the program only (no copy in the user
  folder), `IniSpec::read_unattended` for the launcher's own file, which unattended runs read and never write (the
  game folder a setup stored).
- **Flat ini files** (the engine ignores sections, the last line wins): override `read_value` and `write_value` and
  hand `IniFile::text()` to the engine's own reader and writer, then `IniFile::parse` the result.
- **Ini**: only changed values are written into a freshly read file, so comments, foreign keys, order, line ends
  and BOM stay, and what the game wrote meanwhile stays too. UTF-8, or the ANSI code page per file
  (`IniSpec::ansi`); a UTF-16 LE file with its mark (what the Windows profile functions write) stays UTF-16. Written to a temporary file and renamed. If the program folder cannot be written, the file
  goes to the user folder.
- **Game folder**: `-data`, else the stored folder, else `folder_candidates()` and the launcher's folder, the first
  that passes `check_folder()`. A found folder is remembered with the first save, a `-data` folder is not.
  Helpers: `find_nocase`, `missing_file`, `gog_path`, `setup_entry`, `registry_value`, `steam_game`.
- **Start**: the engine beside the launcher, working folder the launcher's, no console window. A failed start is
  reported with the system's reason, a game that ends at once with a sentence
  ([below](#when-the-game-ends-at-once)). In background mode Play waits (5 minutes at most) and returns the engine's
  exit code.
- **Mods**: folders with `mod.ini`, order and on/off in `load_order.txt` (top line wins, `# folder` is off).
  Missing folders and mods that need a newer engine or script API are marked. File conflicts by default. The list
  shows version, author, folder, needed engine and Lua API, and below it what the upper of two mods replaces
  (a `ModConflict` without a loser is a note shown as it is). "Refresh" reads the mods folder again.
- **Zip install**: every name is checked before anything is written (no absolute paths, `..`, drive letters,
  device names), symlinks are skipped, every CRC is checked first, existing mods are only replaced after a yes.
  `install_mod(zip, &progress)` reports per file and can be cancelled before anything is written.
- **Languages**: `texts` maps the English string to a translation; German for the core's messages is built in.
  Views pass labels through `launcher.texts()`.
- **Unattended**: with `-background` (or `<PREFIX>_BACKGROUND=1`, handed on to the engine) no dialog opens and no
  ini or load order is read or written, except the file named with `-ini` and files with `read_unattended`.

## Where files go

`re/user_dir.h` (in `anvil::core`, so the game itself needs no launcher) says where settings and the log go when the
program folder cannot be written: installed under Program Files, a read-only medium. **Launcher and game pass the same
id, `Info::id`**, so both mean the same folder.

| Function | Gives |
|---|---|
| `re::user_dir(id)` | `%APPDATA%\id`, `~/Library/Application Support/id`, elsewhere `$XDG_CONFIG_HOME/id` or `~/.config/id` |
| `re::dir_writable(dir)` | whether a file can be created there (it tries) |
| `re::data_dir(id, program_dir)` | the folder to **write** to: `program_dir`, else the user folder, which is created then |
| `re::data_file(id, program_dir, name)` | the file to **read**: the one in the user folder if it exists, else the one beside the program |
| `re::choose_data_dir(program_dir, user_folder, writable)` | the rule behind `data_dir`, without touching the disk |

A file in the user folder keeps winning when the program folder can be written again. So a program that changes a file
writes it back to where `data_file` found it, as `Launcher::save` does, and takes `data_dir` when that fails or the file
is new.

Only for files that would lie beside the program and cannot. Saves that already have a place in a user folder stay
there, whatever folder that is: such a game passes that folder itself, and nothing of the players is moved.

## When the game ends at once

After Play the launcher watches the game for ten seconds (`kStartWatchMs`) before it closes itself. The window goes on
working meanwhile, and the game is never ended by the watch.

- The game ends in that time with an exit code other than 0: the launcher stays open and says "The game ended right
  after the start. The log says why: ..." with the button "Open the log". `engine_exit_code()` returns the code.
- `Info::log_file` names the log: an absolute path, or a name that is looked up with `re::data_file`. If it is empty, the
  sentence is only "The game ended right after the start."
- The game ends with 0 or still runs: the launcher closes if `close_after_play()` says so. It stays open if the person
  changed something in it meanwhile or an action still runs.
- Play pressed again in that time starts no second game, unless the launcher stays open after Play anyway.

Unattended runs wait for the game as before. `-play` without `-background` opens no window and does not watch.

A game that overrides `run_engine` hands on `Run::watch` and `RunResult::ended`, else the launcher closes at once.

## Switches of every launcher

| Switch | Effect |
|---|---|
| `-background` | no dialogs, no user settings |
| `-shot FILE` | picture of the window, implies `-background` |
| `-quit [SECONDS]` | end (after the seconds, the view's job), implies `-background` |
| `-play` | press Play |
| `-save` | press Save |
| `-set ID=VALUE` | set a control; ID may also be `section.key`, a switch name or `mods/FOLDER` |
| `-set -NAME[=VALUE]` | a switch without a control: `-NAME [VALUE]` goes to the engine |
| `-tab PAGE`, `-select ROW` | open a page (id or number), select a row (read by the view) |
| `-dump FILE` | write the engine's command line, implies `-background` |
| `-data FOLDER`, `-ini FILE`, `-install ZIP` | game folder, settings file, install a mod |
| switches of controls | preset the control (`-window`, `-speed 2`, ...) |

**Developer switches without a control.** `-set -level=m01 -set -autopilot` starts the engine with `-level m01
-autopilot` after the launcher's own arguments, in the order given. Nothing is stored. A name that a control has sets
that control; a name without `-` that nothing has is still an error.

Controls on a page with `developer` are for one start: a value an older version stored for them is not read, the line in
the file stays.

Exit codes: 0 ok, 1 failed, 2 bad arguments, 3 no usable game data.

## Hooks

| Override | To |
|---|---|
| `declare` | register ini files, pages, controls, texts; `use_mods` |
| `launcher_switch` | own command line switches (before the ini files are read) |
| `ini_path`, `ini_allowed` | put or skip settings files |
| `read_value`, `write_value` | other formats in a file (several keys for one control) |
| `folder_candidates`, `find_folder`, `check_folder` | where the game is and whether it is usable |
| `loaded` | fill lists from the game folder, import old settings or the registry |
| `changed`, `pressed` | react to a control or a button |
| `validate`, `play_blocker` | more checks, more reasons to grey out Play |
| `arguments`, `run_engine`, `close_after_play` | change the command line, the start, what happens after |
| `mod_conflicts` | the engine's own conflict rules |
| `title_picture` | picture cut from the player's data |
| `save`, `play`, `may_close` | wrap or replace the whole step |

## The view's part

The view draws `model` and `mods`, calls `set`, `press`, `save`, `play`, `may_close` and `install_mod`, and
implements `View`: `refresh`, `show`, `message`, `ask`, `pick`, `screenshot`, `close`. Layout, fonts, colours, icon,
key capture and the worker thread for `long_running` buttons are its job. `offer` (a message with a button) is optional,
the default shows the plain sentence. A view that calls `Launcher::tick()` from its loop sets `start_watch_ms`; without
that the launcher closes right after Play. anvil ships one: [launcher-ui.md](launcher-ui.md).
`status()` is the line under Play, `command_preview()` the command line.

## Coverage of the existing launchers

Taken from an inventory of twelve fan engines: restta, sacredgold, silver, nfsu, gruntz, evermore, slavezero,
funkflitzer, futurecop, startopia, freelancer (launchers) and roborumble (none yet).

| Function | Core or hook | Used by |
|---|---|---|
| Tabs, groups, checkbox, list, editable list, number, slider, text, path, button | `Model` | all |
| Developer and tool pages | `Page::developer`, controls without `stored` | most |
| Key bindings, menu key | `Kind::Keys`, `key_conflicts`; capture is the view's | freelancer, slavezero, nfsu, futurecop, sacredgold |
| One control, several ini keys | `stored_size`, `stored`, `read_value`, `write_value` | restta, silver, slavezero |
| Read and write the game's ini, keep foreign lines | `IniFile`, `add_ini` | all |
| Separate `launcher.ini`, two game ini files | several `add_ini` | most; gruntz |
| Settings in the user folder, other settings file | built-in fallback, `-ini`, `ini_path`, `launcher_switch` | restta, nfsu, sacredgold |
| Import from the original's registry | `loaded`, `registry_value` | restta |
| Game folder: stored, setup entry, GOG, Steam, registry, own folder | `find_folder`, `folder_candidates`, helpers | all |
| Game data is a file, not a folder | `game_dir` as `OpenFile`, `check_folder` without the base call | evermore |
| Required files, unknown version warning, unreadable path | `check_folder`, `missing_file`, `Severity::Warning`, `Info::ansi_paths`; hashing is the game's | all; sacredgold, silver, gruntz, evermore |
| Controls greyed by a fact or an option, with a reason | `disabled_when` | sacredgold, gruntz, roborumble |
| Lists filled from the game folder (tracks, cars, languages, films) | `loaded`, `Control::choices` | nfsu, evermore |
| Value checks with the field opened | `validate`, `with_check`, `View::show` | all |
| Save, Play, Exit, ask about changes, reset to defaults | `save`, `play`, `may_close`, `reset_defaults` | all |
| Close after Play, or not | `close_after_play`, control `close_on_play` | sacredgold |
| Start the engine, report failure, wait in background | `play`, `run_engine` | all |
| Own build of the command line (original mode, extra switches) | `arguments`, `passed_when`, `Form::Raw` | sacredgold, gruntz, evermore, funkflitzer, futurecop |
| Command line preview, dump | `command_preview`, `-dump` | nfsu, sacredgold |
| List of places to jump to, "Try it", double click | `Kind::List`, `pressed`, `play(extra)` | sacredgold |
| Check the installation and show the report | `Button`, `run` with `capture`, `Message` | freelancer |
| Long job with progress and cancel (copy CD music) | `long_running`, `Progress` | funkflitzer |
| Mods: list, order, on/off, install, conflicts, open folder, refresh | `Mods`, `use_mods`, `mod_conflicts`, `open_path` | sacredgold, silver, restta |
| Start state editor, viewers, autopilot and showcase pages | ordinary controls of the game | silver, freelancer, most |
| Launcher and game language | `texts`, a `Choice` of the game | startopia, restta |
| Title picture from game data, version in the title | `title_picture`, `Info` | sacredgold |
| Automation switches | built in (table above), `launcher_switch` | all |
| Smallest launcher (few settings, no mods) | empty pages disappear | roborumble |

Not in the core because no launcher has it: updates, server list, gamepad setup.
