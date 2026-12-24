// The code behind re/filesystem.h in C++14; empty from C++17 on, where std::filesystem does the work.
#if !(__cplusplus >= 201703L || (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L))
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "ghc/fs_impl.hpp"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#endif
