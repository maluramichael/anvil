// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The setup program: its window, the silent run and the log. The window itself is in setup.rc, dialog_win32.cpp adds
// the controls that only some games need.
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "../win_text.h"
#include "com_scope.h"
#include "dialog.h"
#include "parts.h"
#include "re/background.h"
#include "re/file.h"
#include "re/os.h"
#include "re/png.h"
#include "re/setup.h"
#include "re/strings.h"
#include "resource.h"

namespace re::setup {
namespace {

using re::detail::narrow;
using re::detail::widen;

constexpr UINT_PTR kTestTimer = 1;
constexpr UINT kTestDelayMs = 300;  // until the controls have drawn themselves
constexpr DWORD kProgressMs = 50;   // between two looks at a long step

Blob resource(int id) {
    const HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RT_RCDATA
    const HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
    if (!loaded) return {};
    return {LockResource(loaded), SizeofResource(nullptr, found)};
}

std::string item_text(HWND window, int id) {
    const HWND item = GetDlgItem(window, id);
    std::wstring text(static_cast<size_t>(GetWindowTextLengthW(item)) + 1, L'\0');
    text.resize(static_cast<size_t>(GetWindowTextW(item, &text[0], static_cast<int>(text.size()))));
    return trim(narrow(text));
}

void set_item_text(HWND window, int id, const std::string& text) {
    SetDlgItemTextW(window, id, widen(text).c_str());
}

const std::string& or_default(const std::string& text, const std::string& fallback) {
    return text.empty() ? fallback : text;
}

// The client area, also of a window that is covered or outside of all screens.
bool save_picture(HWND window, const std::string& path) {
    RECT area = {};
    GetClientRect(window, &area);
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = area.right;
    info.bmiHeader.biHeight = -area.bottom;  // the first row on top
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    const HDC canvas = CreateCompatibleDC(nullptr);
    const HBITMAP bitmap = CreateDIBSection(canvas, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    bool ok = false;
    if (bitmap) {
        const HGDIOBJ before = SelectObject(canvas, bitmap);
        ok = PrintWindow(window, canvas, PW_CLIENTONLY) != FALSE;
        GdiFlush();
        ok = ok && write_png(path, static_cast<const uint32_t*>(pixels), area.right, area.bottom);
        SelectObject(canvas, before);
        DeleteObject(bitmap);
    }
    DeleteDC(canvas);
    return ok;
}

class Setup {
public:
    Setup(HINSTANCE instance, const Spec& spec, detail::Options options)
        : instance_(instance),
          spec_(spec),
          options_(std::move(options)),
          title_(spec.display_name + " " + spec.version + " Setup") {
        wchar_t temp[MAX_PATH] = {};
        if (GetTempPathW(MAX_PATH, temp)) log_ = join_path(narrow(temp), spec.name + "-setup.log");
        const bool named = !spec.background_env.empty();
        // For the hooks of the game too, they ask re::background_mode.
        if (named && options_.background) _putenv_s(spec.background_env.c_str(), "1");
        background_ = options_.background || (named && background_mode(spec.background_env.c_str()));
    }

    int run() {
        note(title_ + " started");
        for (const std::string& arg : options_.ignored) note("Unknown switch: " + arg);
        const int code = run_mode();
        note("Done, exit code " + std::to_string(code));
        return code;
    }

    // After an uninstall by the installed copy: the places it has to delete itself from.
    bool own_copy_left() const { return own_copy_left_; }
    const Places& uninstalled() const { return uninstalled_; }

private:
    int run_mode() {
        std::string error;
        if (!options_.without_value.empty())
            error = options_.without_value + " needs a value.";
        else if (!options_.uninstall)
            error = detail::choose_options(spec_, &options_.choice);
        if (!error.empty()) {
            if (options_.silent)
                note(error);
            else
                tell(nullptr, error, MB_OK | MB_ICONERROR, IDOK);
            return detail::kFailed;
        }
        if (options_.silent) return options_.uninstall ? uninstall_now(nullptr) : install_silent();
        if (options_.uninstall) {  // the button of the Windows settings
            ask_and_uninstall(nullptr);
            return code_;
        }
        return show_window();
    }

    void note(const std::string& line) const {
        FILE* file = log_.empty() ? nullptr : re::detail::open_file(log_, "ab");
        if (!file) return;
        SYSTEMTIME t = {};
        GetLocalTime(&t);
        std::fprintf(file, "%04u-%02u-%02u %02u:%02u:%02u %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                     t.wSecond, line.c_str());
        std::fclose(file);
    }

    // In background mode nobody is there to click: the answer is unattended.
    int tell(HWND owner, const std::string& text, UINT flags, int unattended) const {
        note(text);
        return background_ ? unattended : MessageBoxW(owner, widen(text).c_str(), widen(title_).c_str(), flags);
    }

    std::string game_of_last_time(const Places& places) const {
        return spec_.game_value.empty() ? "" : detail::registry_text(places.apps_key, spec_.game_value);
    }

    // Where the last installation is. Uninstall goes there, whatever the window says about the next one.
    Places installed() const { return places_for(spec_, options_.uninstall ? options_.dir : "", options_.test_root); }

    std::string game_note(const std::string& game, const GameCheck& found) const {
        return (spec_.game_is_file ? "Game file \"" : "Game folder \"") + game + "\": " + found.text;
    }

    int install_silent() {
        const Places places = places_for(spec_, options_.dir, options_.test_root);
        std::string& game = options_.choice.game;
        if (game.empty() && spec_.silent_uses_likely) game = detail::find_game(spec_, game_of_last_time(places));
        const GameCheck found = detail::check_game(spec_, game);
        note(game_note(game, found));
        if (found.state == GameState::Missing) return detail::kNoGame;
        if (found.state == GameState::Unknown && !options_.choice.force) return detail::kUnknownVersion;
        return install_now(nullptr, places);
    }

    // Both return the exit code and say in a message box what went wrong if there is a window or a player.
    int install_now(HWND window, const Places& places) {
        note("Installing to " + places.install_dir + ", game " + options_.choice.game);
        for (const auto& [name, value] : options_.choice.extra) note(name + " " + value);
        std::string error;
        const auto work = [&] {
            const Progress progress{
                [this](uint64_t done, uint64_t total, const std::string& what) { step_reports(done, total, what); },
                [this] { return cancelled_.load(); }};
            return install(spec_, places, options_.choice, resource, &error, progress);
        };
        bool ok = false;
        if (window && spec_.long_step) {
            ok = work_beside(window, work);
        } else {
            const HCURSOR before = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514)));  // IDC_WAIT
            ok = work();
            SetCursor(before);
        }
        return finish(window, ok, "Installed", error);
    }

    // Runs work on a thread of its own while the window stays alive and answers to Cancel only.
    template <typename Work>
    bool work_beside(HWND window, const Work& work) {
        bool ok = false;
        std::atomic<bool> ended{false};
        cancelled_ = false;
        step_ = {};
        set_working(window, true);
        std::thread thread([&] {
            const detail::ComScope com;  // for the hook, it may want the shell
            ok = work();
            ended = true;
        });
        while (!ended) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, kProgressMs, QS_ALLINPUT);
            MSG message = {};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (IsDialogMessageW(window, &message)) continue;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            show_step(window);
        }
        thread.join();
        set_working(window, false);
        return ok;
    }

    // Everything but Cancel is off: the thread reads what the fields have set.
    void set_working(HWND window, bool working) {
        working_ = working;
        for (const int id :
             {IDC_GAME, IDC_GAME_BROWSE, IDC_TARGET, IDC_TARGET_BROWSE, IDC_DESKTOP, IDC_UNINSTALL, IDOK})
            EnableWindow(GetDlgItem(window, id), !working);
        for (size_t i = 0; i < spec_.options.size(); ++i)
            EnableWindow(GetDlgItem(window, detail::option_id(i)), !working);
        set_item_text(window, IDCANCEL, working ? "&Cancel" : "&Close");
        set_item_text(window, IDC_STATUS, "");
        ShowWindow(GetDlgItem(window, IDC_PROGRESS), working ? SW_SHOWNA : SW_HIDE);
        // The button that had the focus is off now, and the keyboard would be dead.
        if (!background_) SetFocus(GetDlgItem(window, working ? IDCANCEL : IDOK));
    }

    // On the thread of the step, which may report every block it copies: the log gets a line for every tenth.
    void step_reports(uint64_t done, uint64_t total, const std::string& what) {
        const int percent = total ? static_cast<int>(std::min(1.0, double(done) / double(total)) * 100) : 0;
        bool news = false;
        {
            const std::lock_guard<std::mutex> lock(step_mutex_);
            news = what != step_.what || percent / 10 != step_.percent / 10;
            step_ = {what, percent};
        }
        if (news) note(what + " " + std::to_string(percent) + " %");
    }

    void show_step(HWND window) {
        Step step;
        {
            const std::lock_guard<std::mutex> lock(step_mutex_);
            step = step_;
        }
        if (cancelled_) step.what = "Cancelling...";
        SendDlgItemMessageW(window, IDC_PROGRESS, PBM_SETPOS, static_cast<WPARAM>(step.percent), 0);
        if (item_text(window, IDC_STATUS) != trim(step.what)) set_item_text(window, IDC_STATUS, step.what);
    }

    int uninstall_now(HWND window) {
        uninstalled_ = installed();
        note("Uninstalling from " + uninstalled_.install_dir);
        std::string error;
        const bool ok = uninstall(spec_, uninstalled_, &own_copy_left_, &error);
        return finish(window, ok, "Uninstalled", error);
    }

    int finish(HWND window, bool ok, const std::string& done, const std::string& error) {
        code_ = ok ? detail::kDone : detail::kFailed;
        if (ok || options_.silent)
            note(ok ? done : error);
        else
            tell(window, error, MB_OK | MB_ICONERROR, IDOK);
        return code_;
    }

    void ask_and_uninstall(HWND window) {
        const std::string question = "Remove " + spec_.display_name + " from " + installed().install_dir + "?\n\n" +
                                     or_default(spec_.texts.kept, "Settings and saved games are kept.") +
                                     " The original game is not touched.";
        // Yes also in background mode: whoever starts that with /uninstall wants it.
        if (tell(window, question, MB_YESNO | MB_ICONQUESTION, IDYES) != IDYES) return;
        if (uninstall_now(window) != detail::kDone) return;
        tell(window, spec_.display_name + " has been removed.", MB_OK | MB_ICONINFORMATION, IDOK);
        if (window) DestroyWindow(window);
    }

    void on_install(HWND window) {
        Choice& choice = options_.choice;
        choice.game = detail::clean_folder(item_text(window, IDC_GAME));
        choice.desktop = IsDlgButtonChecked(window, IDC_DESKTOP) == BST_CHECKED;
        detail::read_options(window, spec_, &choice);
        const GameCheck found = detail::check_game(spec_, choice.game);
        note(game_note(choice.game, found));
        if (found.state == GameState::Missing) return;
        const bool force = choice.force;
        if (found.state == GameState::Unknown && !force) {
            const std::string question = "This version of the game is unknown to " + spec_.display_name +
                                         ". It may not start.\n\nInstall anyway?";
            if (tell(window, question, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2, IDNO) != IDYES) return;
            choice.force = true;
        }
        const Places places = places_for(spec_, item_text(window, IDC_TARGET), options_.test_root);
        const int code = install_now(window, places);
        choice.force = force;  // the yes was for this folder only
        refresh(window);
        if (code != detail::kDone) return;
        const std::string done = spec_.display_name + " " + spec_.version +
                                 " is installed. Start it from the Start menu.\n\nOpen the launcher now?";
        if (tell(window, done, MB_YESNO | MB_ICONINFORMATION, IDNO) != IDYES) return;
        ShellExecuteW(window, nullptr, widen(join_path(places.install_dir, spec_.launcher)).c_str(), nullptr,
                      widen(places.install_dir).c_str(), SW_SHOWNORMAL);
        DestroyWindow(window);
    }

    void fill(HWND window) {
        SetWindowTextW(window, widen(title_).c_str());
        for (const bool big : {false, true}) {
            const HANDLE icon = LoadImageW(instance_, MAKEINTRESOURCEW(IDI_SETUP), IMAGE_ICON,
                                           GetSystemMetrics(big ? SM_CXICON : SM_CXSMICON),
                                           GetSystemMetrics(big ? SM_CYICON : SM_CYSMICON), LR_SHARED);
            if (icon) SendMessageW(window, WM_SETICON, big ? ICON_BIG : ICON_SMALL, reinterpret_cast<LPARAM>(icon));
        }
        const Places places = places_for(spec_, options_.dir, options_.test_root);
        const std::string& given = options_.choice.game;
        set_item_text(window, IDC_INTRO, spec_.texts.intro);
        set_item_text(window, IDC_GAME_LABEL,
                      or_default(spec_.texts.game_label, spec_.game_is_file ? "Game file:" : "Game folder:"));
        set_item_text(window, IDC_GAME, given.empty() ? detail::find_game(spec_, game_of_last_time(places)) : given);
        set_item_text(window, IDC_TARGET, places.install_dir);
        CheckDlgButton(window, IDC_DESKTOP, BST_CHECKED);
        detail::add_options(window, spec_, options_.choice);
        if (spec_.long_step) detail::add_progress_bar(window, spec_);
        refresh(window);
    }

    void refresh(HWND window) const {
        const GameCheck found = detail::check_game(spec_, detail::clean_folder(item_text(window, IDC_GAME)));
        const bool there = file_exists(join_path(installed().install_dir, spec_.uninstaller));
        set_item_text(window, IDC_STATUS, found.text);
        set_item_text(window, IDOK, there ? "&Update" : "&Install");
        EnableWindow(GetDlgItem(window, IDOK), found.state != GameState::Missing);
        EnableWindow(GetDlgItem(window, IDC_UNINSTALL), there);
    }

    void on_browse_target(HWND window) const {
        std::string dir = detail::browse_folder(window, "Choose where to install " + spec_.display_name);
        if (dir.empty()) return;
        // Into a folder of its own, "D:\Games" is full of others.
        if (!iequals(file_name(dir), spec_.name)) dir = join_path(dir, spec_.name);
        set_item_text(window, IDC_TARGET, dir);
    }

    std::string browse_game(HWND window) const {
        const std::string& title = spec_.texts.browse_title;
        if (spec_.game_is_file)
            return detail::browse_file(window, or_default(title, "Choose the game file"), spec_.game_file_filter);
        return detail::browse_folder(window, or_default(title, "Choose the game folder"));
    }

    void on_command(HWND window, int id, int event) {
        if (working_) {
            if (id == IDCANCEL) cancelled_ = true;
            return;
        }
        switch (id) {
            case IDC_GAME:
                if (event == EN_CHANGE) refresh(window);
                break;
            case IDC_GAME_BROWSE: {
                const std::string game = browse_game(window);
                if (!game.empty()) set_item_text(window, IDC_GAME, game);
                break;
            }
            case IDC_TARGET_BROWSE:
                on_browse_target(window);
                break;
            case IDOK:
                on_install(window);
                break;
            case IDC_UNINSTALL:
                ask_and_uninstall(window);
                break;
            case IDCANCEL:
                DestroyWindow(window);
                break;
            default:
                break;
        }
    }

    void on_test_timer(HWND window) {
        if (working_) return;  // the timer comes again
        KillTimer(window, kTestTimer);
        if (!options_.shot.empty() && !save_picture(window, options_.shot)) {
            note("Could not write the picture " + options_.shot);
            code_ = detail::kFailed;
        }
        if (options_.quit) DestroyWindow(window);
    }

    static INT_PTR CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_INITDIALOG) {
            auto* setup = reinterpret_cast<Setup*>(lparam);
            setup->fill(window);
            // Only now: filling the fields sends change messages, and each would check the game folder again.
            SetWindowLongPtrW(window, DWLP_USER, lparam);
            return setup->background_ ? FALSE : TRUE;  // FALSE: Windows does not give it the focus
        }
        auto* setup = reinterpret_cast<Setup*>(GetWindowLongPtrW(window, DWLP_USER));
        if (!setup) return FALSE;
        if (message == WM_COMMAND)
            setup->on_command(window, LOWORD(wparam), HIWORD(wparam));
        else if (message == WM_TIMER && wparam == kTestTimer)
            setup->on_test_timer(window);
        else if (message == WM_DESTROY)
            PostQuitMessage(0);
        else
            return FALSE;
        return TRUE;
    }

    int show_window() {
        const HWND window = CreateDialogParamW(instance_, MAKEINTRESOURCEW(IDD_SETUP), nullptr, window_proc,
                                               reinterpret_cast<LPARAM>(this));
        if (!window) {
            note("No window, error " + std::to_string(GetLastError()));
            return detail::kFailed;
        }
        if (background_) {
            // Not ShowWindow: its first call follows the wish of whoever started the program.
            SetWindowPos(window, HWND_BOTTOM, kBackgroundPos, kBackgroundPos, 0, 0,
                         SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        } else {
            ShowWindow(window, SW_SHOWNORMAL);
        }
        if (options_.quit || !options_.shot.empty()) SetTimer(window, kTestTimer, kTestDelayMs, nullptr);
        MSG message = {};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (IsDialogMessageW(window, &message)) continue;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return code_;
    }

    HINSTANCE instance_;
    const Spec& spec_;
    detail::Options options_;
    std::string title_, log_;
    bool background_ = false;
    int code_ = detail::kDone;  // of the last attempt; a window that is closed without one gives 0
    bool own_copy_left_ = false;
    Places uninstalled_;

    struct Step {
        std::string what;
        int percent = -1;  // nothing reported yet
    };
    bool working_ = false;  // a long step runs beside the window
    std::atomic<bool> cancelled_{false};
    std::mutex step_mutex_;
    Step step_;
};

}  // namespace

int run(HINSTANCE instance, const Spec& spec) {
    SetErrorMode(SEM_FAILCRITICALERRORS);  // no "insert a disk" when a hook looks into an empty drive
    const detail::ComScope com;
    InitCommonControls();
    Setup setup(instance, spec, detail::parse_options(command_line(), spec));
    const int code = setup.run();
    if (setup.own_copy_left()) remove_own_copy(setup.uninstalled());
    return code;
}

}  // namespace re::setup
