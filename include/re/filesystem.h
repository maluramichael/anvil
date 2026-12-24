#pragma once
// re::fs: std::filesystem from C++17 on, the backport ghc::filesystem (third_party/backports) in C++14. Only its
// declarations are included here, src/filesystem.cpp in anvil::core has the code: no windows.h comes along.
#if __cplusplus >= 201703L || (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L)
#include <filesystem>
namespace re {
namespace fs = std::filesystem;
}  // namespace re
#else
#include "ghc/fs_fwd.hpp"
namespace re {
namespace fs = ghc::filesystem;
}  // namespace re
#endif
