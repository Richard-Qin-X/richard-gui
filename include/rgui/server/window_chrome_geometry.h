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

#ifndef RGUI_SERVER_WINDOW_CHROME_GEOMETRY_H_
#define RGUI_SERVER_WINDOW_CHROME_GEOMETRY_H_

#include "rgui/common/geometry.h"
#include "rgui/common/types.h"

namespace rgui::server {

struct WindowChromeLayout {
  common::i32 border_thickness = 2;
  common::i32 title_bar_height = 24;
  common::i32 close_button_size = 14;
  common::i32 close_button_padding = 2;
  common::i32 minimize_button_size = 14;
  common::i32 minimize_button_padding = 2;
};

WindowChromeLayout NormalizeWindowChromeLayout(const WindowChromeLayout& layout);

common::Rect ComputeWindowClientRect(const common::Rect& window_bounds,
                                     const WindowChromeLayout& layout);

common::Rect ComputeWindowCloseButtonRect(const common::Rect& window_bounds,
                                          const WindowChromeLayout& layout);

common::Rect ComputeWindowMinimizeButtonRect(const common::Rect& window_bounds,
                                             const WindowChromeLayout& layout);

common::Rect MapLocalSurfaceRectToScreen(const common::Rect& window_bounds,
                                         const common::Rect& local_rect,
                                         const WindowChromeLayout& layout);

} // namespace rgui::server

#endif // RGUI_SERVER_WINDOW_CHROME_GEOMETRY_H_
