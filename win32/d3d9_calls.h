// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Internal to win32/present_d3d9.cpp and its tests: the calls of Direct3D 9 that tell about a missing or lost device.
#pragma once
#include <windows.h>

#include <d3d9.h>

namespace re::win32 {

struct D3d9Calls {
    IDirect3D9* (*create)();  // nullptr: no DirectX 9
    HRESULT (*state)(IDirect3DDevice9* device);
    HRESULT (*reset)(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters);
};
// Tests put their own functions here, because no test can take the device away. Returns the ones before.
D3d9Calls exchange_d3d9_calls(const D3d9Calls& replacement);

}  // namespace re::win32
