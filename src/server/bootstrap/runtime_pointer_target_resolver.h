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

#ifndef RGUI_SERVER_BOOTSTRAP_RUNTIME_POINTER_TARGET_RESOLVER_H_
#define RGUI_SERVER_BOOTSTRAP_RUNTIME_POINTER_TARGET_RESOLVER_H_

#include <optional>

#include "rgui/server/window_chrome_geometry.h"
#include "rgui/server/window_manager.h"

namespace rgui::server {

struct RuntimePointerTarget {
  common::u64 window_id = 0;
  common::u64 app_id = 0;
  common::u32 window_flags = 0;
  common::Rect window_bounds{};
  common::Rect client_bounds{};
  common::Point client_local{0, 0};
  bool in_title_bar = false;
  bool in_client = false;
  bool in_close_button = false;
  bool in_minimize_button = false;
  bool minimized = false;
};

class RuntimePointerTargetResolver {
public:
  struct Config {
    const IWindowManager* window_manager = nullptr;
    WindowChromeLayout chrome_layout{};
  };

  explicit RuntimePointerTargetResolver(const Config& config);

  std::optional<RuntimePointerTarget> Resolve(common::Point pointer) const;

private:
  const IWindowManager* window_manager_ = nullptr;
  WindowChromeLayout chrome_layout_{};
};

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_RUNTIME_POINTER_TARGET_RESOLVER_H_
