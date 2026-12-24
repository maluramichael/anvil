#pragma once
// re::optional: std::optional from C++17 on, the backport optional-lite (third_party/backports) in C++14.
#include "nonstd/optional.hpp"

namespace re {

using nonstd::make_optional;
using nonstd::nullopt;
using nonstd::nullopt_t;
using nonstd::optional;

}  // namespace re
