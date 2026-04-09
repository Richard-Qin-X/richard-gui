/*
 * Richard GUI - A minimal multi-process GUI stack for native Linux.
 * Copyright (C) 2026  Richard Qin
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "runtime_pointer_target_resolver.h"

#include "rgui/common/window_flags.h"

namespace rgui::server {

RuntimePointerTargetResolver::RuntimePointerTargetResolver(const Config& config)
    : window_manager_(config.window_manager),
      chrome_layout_(NormalizeWindowChromeLayout(config.chrome_layout)) {}

std::optional<RuntimePointerTarget> RuntimePointerTargetResolver::Resolve(
    common::Point pointer) const {
  if (window_manager_ == nullptr) {
    return std::nullopt;
  }

  const auto hit = window_manager_->HitTest(pointer);
  if (!hit.has_value()) {
    return std::nullopt;
  }

  const auto snapshot = window_manager_->GetWindow(*hit);
  if (!snapshot.has_value()) {
    return std::nullopt;
  }

  RuntimePointerTarget target{};
  target.window_id = snapshot->window_id;
  target.app_id = snapshot->app_id;
  target.window_flags = snapshot->flags;
  target.window_bounds = snapshot->bounds;
  const bool has_chrome =
      (snapshot->flags & (common::kWindowFlagDesktop | common::kWindowFlagTaskbar)) == 0U;
  target.client_bounds = has_chrome
                             ? ComputeWindowClientRect(snapshot->bounds, chrome_layout_)
                             : snapshot->bounds;
  target.in_client = target.client_bounds.Contains(pointer);
  target.client_local = common::Point{.x = pointer.x - target.client_bounds.x,
                                      .y = pointer.y - target.client_bounds.y};

  if (has_chrome) {
    const WindowChromeLayout normalized = NormalizeWindowChromeLayout(chrome_layout_);
    const common::i32 title_top = snapshot->bounds.y + normalized.border_thickness;
    const common::i32 title_bottom = title_top + normalized.title_bar_height;
    target.in_title_bar =
        (pointer.x >= snapshot->bounds.x) &&
        (pointer.x < snapshot->bounds.x + static_cast<common::i32>(snapshot->bounds.width)) &&
        (pointer.y >= title_top) && (pointer.y < title_bottom);
    target.in_close_button =
        ComputeWindowCloseButtonRect(snapshot->bounds, chrome_layout_).Contains(pointer);
    target.in_minimize_button =
        ComputeWindowMinimizeButtonRect(snapshot->bounds, chrome_layout_).Contains(pointer);
  }

  target.minimized = snapshot->minimized;
  return target;
}

} // namespace rgui::server
