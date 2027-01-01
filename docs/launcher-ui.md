# Launcher view (`anvil::launcher_ui`)

The look and the window of the launcher: on the main view a title picture from edge to edge on the left, on a page of
settings only the spine of the game's case. A click on the spine, "Back" and Esc lead back. It draws the model of the [launcher core](launcher.md). A game gives a theme (data) and hooks (code) and draws nothing
itself. Windows (XP and up) uses plain Win32, Linux and macOS use SDL (`-DANVIL_SDL=ON`).

The sample `samples/launcher/` (the invented game "Lantern Harbor") uses every control once. Start a game's launcher as
a copy of it.

## A game's launcher in five steps

**1. Link it.**

```cmake
add_executable(mygame-launcher WIN32 launcher/main.cpp launcher/mygame.cpp)
target_link_libraries(mygame-launcher PRIVATE anvil::launcher_ui)
anvil_embed(mygame-launcher mygame_title launcher/title.png)  # pictures live inside the exe
anvil_embed(mygame-launcher mygame_lettering launcher/lettering.png)
anvil_embed(mygame-launcher mygame_spine launcher/spine.png)
anvil_embed(mygame-launcher mygame_icon launcher/icon.png)
```

**2. Describe the settings** in a class derived from `re::launcher::Launcher`, one control per setting or start switch
([launcher core](launcher.md)). Use the fixed page ids, they give name, picture and order:

| id | page | for |
|---|---|---|
| `game` | Game | how it plays, language, saving |
| `settings` | Settings | only page of a game with few settings |
| `picture` | Picture | window, size, detail |
| `sound` | Sound | volumes |
| `controls` | Controls | keys, mouse, controller |
| `online` | Online | lobby, servers |
| `mods` | Mods | `use_mods` and a `Kind::List` control with id `mods` |
| `cheats` | Cheats | only for a launcher whose game has no F10 menu yet. Otherwise one check "Cheats" on the page `game`, which shows the tab Cheats of the F10 menu |
| `workshop` | Workshop | start switches, shows the command line. Not for a released launcher: developer switches (direct start, autopilot, screenshots) stay on the command line |

A page without a visible control disappears. A page with another id gets your title and stands before Mods. Controls of
page `""` (the game folder first of all) appear below the pieces on the main view.

**3. Give the theme.**

```cpp
re::launcher::ui::Theme theme() {
    re::launcher::ui::Theme t;
    t.main = re::launcher::ui::rgb(0x2F7D6D);  // dark, light, on_main, hot, table, play, on_play
    re::launcher::ui::decode_png(mygame_title, mygame_title_size, &t.title);
    re::launcher::ui::decode_png(mygame_lettering, mygame_lettering_size, &t.lettering);
    re::launcher::ui::decode_png(mygame_spine, mygame_spine_size, &t.spine);
    re::launcher::ui::decode_png(mygame_icon, mygame_icon_size, &t.icon);
    return t;
}
```

| Field | What it is |
|---|---|
| `title` | left side of the main view, portrait 0.85 wide per high, about 940x1110: a screenshot or a picture composed from the game's own art, without the name. Nothing important in the top fifth (lettering) and bottom right (Play); `title_focus_x/y` says what stays when cropped |
| `lettering` | the game's name with transparent background; without it the name is set in type |
| `spine` | the name in one line for the spine, transparent, cropped tight; without it `lettering` is used |
| `icon` | window |
| colours | see `theme.h`; `theme_problems()` names pairs that are too hard to read, test it |
| `name`, `version`, `folder_hint`, `piece_lines` | a few words |

A picture read from the player's data at run time comes from the hook `Launcher::title_picture()`.

**4. Write `main`.**

```cpp
int WinMain(...) {  // main() on Linux and macOS
    re::launcher::ui::BoxView view(theme());
    MyLauncher launcher(my_info(), view);
    return re::launcher::ui::run(launcher, view, argc, argv);
}
```

**5. Test it** without a window: `mygame-launcher -shot main.png`, `-tab picture -shot picture.png`, `-size 640x480`,
`-scale 2`. In a test, create the view and the launcher, `attach`, `start` with `-background`, then drive `key`,
`pointer` and `text` and compare `render()`; `tests/test_launcher_ui.cpp` shows how.

## Key names

The window names keys its own way (`A`, `7`, `F5`, `Space`, `Ctrl`, `PageUp`, `Num1`, `MouseRight`). A binding with
`key_names` stores the listed spelling, compared without regard to case. If the engine spells a key differently,
override `BoxView::key_name`:

```cpp
class MyView : public re::launcher::ui::BoxView {
    using BoxView::BoxView;
    std::string key_name(const re::launcher::ui::KeyInput& k) const override {
        return k.name == "Ctrl" ? "CONTROL" : k.name == "MouseRight" ? "RIGHT_MOUSE" : k.name;
    }
};
```

Mouse buttons only bind where the control says `mouse = true`: a click on the waiting key cap binds the left button, a
right or middle click anywhere binds that one. Press a key already on the action to remove it, or click the × beside
the binding. Esc cancels capture. Backspace and Delete can both be bound.

An engine with chords like `Shift+W` sets `chords = true` on the control: a pressed Shift or Ctrl then waits for the
key that comes with it, and `key_name` puts the name together from `KeyInput::shift`, `ctrl` and the key.

An engine that stores Windows key codes uses `KeyInput::code` instead of the name: the name of a punctuation key
depends on the keyboard layout, the code does not. It is 0 in the SDL window.

## A control of the game's own

Declare a normal control, then give the view something that draws it in its place:

```cpp
class LampColour : public re::launcher::ui::CustomControl {
    float height(Painter&, float width) override;
    void draw(Painter&, const Rect& area, const Control&, const ControlState&) override;
    std::optional<std::string> key(const Control&, Key) override;                    // the new value
    std::optional<std::string> click(const Control&, Point, const Rect&) override;   // the new value
};
view.add_custom("lamp", std::make_shared<LampColour>());
```

Use the theme's colours and show hover, focus, pressed and disabled as `ControlState` says.

## Long actions

A button with `long_running` runs `pressed()` on a worker thread. Read what you need from the model at the start,
report through `Progress`, check `cancelled()`, and write results into the model in `finished()`. While it runs, only
its own button (now "Stop") reacts.

## What the view does by itself

- Under the pieces it says whether the game is there. What `check_folder` says beyond the plain "Ready to play."
  (the version found, a warning about an unknown one) stands there too.
- A message stands in the foot between the buttons, a long one above the foot; it never covers a button.
- Layout for large windows and for up to 820 wide, down to 640x480; high DPI; motion off in unattended runs, when the
  system asks for it and on slow machines.
- Keyboard: arrows, Tab, Enter, Space, Esc, PgUp/PgDn (pages), Ctrl+F (search all pages), Ctrl+Enter (Play),
  Shift+Up/Down (move a mod), Backspace (clear a key).
- Controller: D-pad or left stick, A, B, LB/RB, Start. The hints name the device used last.
- Mouse: hover and pressed states, sliders, mods and the scroll bar by drag, wheel. Events only change the state, the
  next frame shows them all: do not call `render()` per event in a window of your own.
- Disabled controls take the focus and say why, a wrong value turns Play off and names it.
- Questions, problems and messages of the core; German texts built in (game labels go into `texts`).
- The window opens as it was closed: size and maximized state are kept in `launcher-window.ini` in the user folder
  (Windows `%APPDATA%\<Info::id>`), at any scaling of the screen. The game does nothing for it. A screen too small for
  the size makes the window smaller and leaves the stored size alone. Unattended runs and runs with `-size` neither read
  nor write it.
- On Windows the window comes up above all others, also when another program started it in between (a path clicked in a
  terminal).
- Switches: the core's, plus `-size WxH` and `-scale N`.

## Limits

- No screen reader support and no on-screen keyboard.
- The controller needs XInput on Windows.
- One window, no multi monitor handling: it opens in the middle of the main screen, its place is not kept.

## Licences

Whoever links `anvil::launcher_ui` ships the licence of the Archivo fonts, `third_party/archivo/OFL.txt`, and names it in
their NOTICE. stb_truetype is public domain.
