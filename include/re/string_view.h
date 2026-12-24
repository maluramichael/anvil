#pragma once
// re::string_view: std::string_view from C++17 on, the backport string-view-lite (third_party/backports) in C++14.
// Code for both: std::string(view) instead of an implicit conversion, append(view.data(), view.size()) instead of +=.
#include <string>

#include "nonstd/string_view.hpp"

namespace re {

using nonstd::string_view;
using nonstd::wstring_view;

}  // namespace re
