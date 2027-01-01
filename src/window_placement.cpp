// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/window_placement.h"

#include <algorithm>
#include <cstdint>
#include <limits>

#include "re/ini.h"

namespace re {
namespace {

constexpr char kSection[] = "game-window";

bool valid(Rect bounds) {
    return bounds.left < bounds.right && bounds.top < bounds.bottom;
}

std::int64_t extent(int start, int end) {
    return std::int64_t(end) - start;
}

double overlap(Rect a, Rect b) {
    const auto w = extent(std::max(a.left, b.left), std::min(a.right, b.right));
    const auto h = extent(std::max(a.top, b.top), std::min(a.bottom, b.bottom));
    return w > 0 && h > 0 ? double(w) * double(h) : 0;
}

int fit_axis(int work_start, int work_end, int start, std::int64_t size, bool center) {
    const auto max_start = std::max<std::int64_t>(work_start, std::int64_t(work_end) - size);
    if (center) return int(work_start + (max_start - work_start) / 2);
    return int(std::max<std::int64_t>(work_start, std::min<std::int64_t>(start, max_start)));
}

}  // namespace

WindowPlacement restore_window_placement(WindowPlacement saved, const std::vector<WindowScreen>& screens,
                                         Rect explicit_size, Rect fallback_size) {
    const WindowScreen* target = nullptr;
    double best = 0;
    for (const WindowScreen& screen : screens) {
        if (!valid(screen.work) || screen.dpi <= 0) continue;
        const double area = overlap(saved.bounds, screen.work);
        if (!target || area > best) {
            target = &screen;
            best = area;
        }
    }
    if (!target) return {};

    const Rect work = target->work;
    const bool override_size = valid(explicit_size);
    Rect bounds = saved.position_only ? fallback_size : saved.bounds;
    if (override_size) bounds = explicit_size;
    const int from_dpi = (override_size || saved.position_only) ? target->dpi : std::max(1, saved.dpi);
    const auto fit_size = [&](int start, int end, int work_start, int work_end) {
        if (override_size) return std::min(extent(start, end), extent(work_start, std::numeric_limits<int>::max()));
        const auto scaled = (extent(start, end) * target->dpi + from_dpi / 2) / from_dpi;
        return std::max<std::int64_t>(1, std::min(scaled, extent(work_start, work_end)));
    };
    const auto w = fit_size(bounds.left, bounds.right, work.left, work.right);
    const auto h = fit_size(bounds.top, bounds.bottom, work.top, work.bottom);
    const int x = fit_axis(work.left, work.right, saved.bounds.left, w, best == 0);
    const int y = fit_axis(work.top, work.bottom, saved.bounds.top, h, best == 0);
    return {{x, y, int(x + w), int(y + h)}, target->dpi, saved.maximized && !override_size};
}

WindowPlacementFile::WindowPlacementFile(const char* path, bool enabled) : path_(enabled && path ? path : "") {}

std::optional<WindowPlacement> WindowPlacementFile::saved() const {
    IniFile ini;
    if (!enabled() || !ini.load(path_)) return std::nullopt;
    constexpr int missing = std::numeric_limits<int>::min();
    const int left = ini.get_int(kSection, "left", missing), top = ini.get_int(kSection, "top", missing);
    const Rect normal{left, top, ini.get_int(kSection, "right", missing), ini.get_int(kSection, "bottom", missing)};
    const int dpi = ini.get_int(kSection, "dpi", 0);
    const int x = ini.get_int(kSection, "position_left", left), y = ini.get_int(kSection, "position_top", top);
    if (x == missing || y == missing) return std::nullopt;
    const auto at = [](int start, std::int64_t size) {
        return int(std::min(std::int64_t(std::numeric_limits<int>::max()), start + size));
    };
    if (valid(normal) && dpi > 0) {
        return WindowPlacement{{x, y, at(x, extent(left, normal.right)), at(y, extent(top, normal.bottom))},
                               dpi,
                               ini.get_bool(kSection, "maximized", false)};
    }
    if (left != missing || top != missing) return std::nullopt;  // malformed legacy geometry
    return WindowPlacement{{x, y, at(x, 1), at(y, 1)}, 96, false, true};
}

void WindowPlacementFile::remember(WindowPlacement placement, WindowMode mode, bool fixed_size) {
    if (!enabled() || mode != WindowMode::Windowed || !valid(placement.bounds) || placement.dpi <= 0) return;
    last_windowed_ = placement;
    if (!fixed_size) last_automatic_ = placement;
}

bool WindowPlacementFile::save() const noexcept {
    if (!last_windowed_) return true;
    try {
        IniFile ini;
        ini.load(path_);
        ini.set_int(kSection, "position_left", last_windowed_->bounds.left);
        ini.set_int(kSection, "position_top", last_windowed_->bounds.top);
        if (last_automatic_) {
            const auto& placement = *last_automatic_;
            ini.set_int(kSection, "left", placement.bounds.left);
            ini.set_int(kSection, "top", placement.bounds.top);
            ini.set_int(kSection, "right", placement.bounds.right);
            ini.set_int(kSection, "bottom", placement.bounds.bottom);
            ini.set_int(kSection, "dpi", placement.dpi);
            ini.set_bool(kSection, "maximized", placement.maximized);
        }
        return ini.save(path_);
    } catch (...) {
        return false;
    }
}

}  // namespace re
