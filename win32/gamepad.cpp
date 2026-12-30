// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/win32/gamepad.h"

#include <windows.h>

#include <cstdint>
#include <initializer_list>

#include "re/background.h"

namespace re::win32 {

namespace {

constexpr int kUsers = 4;  // XUSER_MAX_COUNT
constexpr DWORD kEmptySeatPause = 1000;

// XINPUT_STATE of xinput.h, which the XP toolset does not have
struct XInputState {
    DWORD packet;
    std::uint16_t buttons;
    std::uint8_t left_trigger, right_trigger;
    std::int16_t left_x, left_y, right_x, right_y;
};

using GetState = DWORD(WINAPI*)(DWORD, XInputState*);

// nullptr if the system has no XInput. The DLL stays loaded until the program ends.
GetState load_get_state() {
    for (const wchar_t* name : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
        if (HMODULE library = LoadLibraryW(name))
            return reinterpret_cast<GetState>(GetProcAddress(library, "XInputGetState"));
    }
    return nullptr;
}

}  // namespace

GamepadState read_gamepad(int seat, void* focus_hwnd, const char* background_env) {
    if (seat < 0 || seat >= kUsers || re::background_mode(background_env)) return {};
    if (focus_hwnd && GetForegroundWindow() != focus_hwnd) return {};
    static const GetState get_state = load_get_state();
    static bool empty[kUsers] = {};
    static DWORD asked[kUsers] = {};
    if (!get_state || (empty[seat] && GetTickCount() - asked[seat] < kEmptySeatPause)) return {};
    XInputState x{};
    empty[seat] = get_state(static_cast<DWORD>(seat), &x) != ERROR_SUCCESS;
    asked[seat] = GetTickCount();
    if (empty[seat]) return {};
    return {true, x.buttons, x.left_trigger, x.right_trigger, x.left_x, x.left_y, x.right_x, x.right_y};
}

}  // namespace re::win32
