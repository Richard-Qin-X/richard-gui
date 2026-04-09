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

#include "rgui/server/window_chrome_geometry.h"

#include <algorithm>

namespace rgui::server {

WindowChromeLayout NormalizeWindowChromeLayout(const WindowChromeLayout& layout) {
  WindowChromeLayout normalized = layout;
  normalized.border_thickness = std::max<common::i32>(1, normalized.border_thickness);
  normalized.title_bar_height = std::max<common::i32>(8, normalized.title_bar_height);
  normalized.close_button_size = std::max<common::i32>(8, normalized.close_button_size);
  normalized.close_button_padding = std::max<common::i32>(1, normalized.close_button_padding);
  normalized.minimize_button_size = std::max<common::i32>(8, normalized.minimize_button_size);
  normalized.minimize_button_padding = std::max<common::i32>(1, normalized.minimize_button_padding);
  return normalized;
}

common::Rect ComputeWindowClientRect(const common::Rect& window_bounds,
                                     const WindowChromeLayout& layout) {
  const WindowChromeLayout normalized = NormalizeWindowChromeLayout(layout);
  const common::i32 x = window_bounds.x + normalized.border_thickness;
  const common::i32 y = window_bounds.y + normalized.border_thickness + normalized.title_bar_height;
  const common::u32 width = window_bounds.width > static_cast<common::u32>(normalized.border_thickness * 2)
                                ? window_bounds.width - static_cast<common::u32>(normalized.border_thickness * 2)
                                : 0U;
  const common::u32 non_client_height =
      static_cast<common::u32>(normalized.border_thickness * 2 + normalized.title_bar_height);
  const common::u32 height = window_bounds.height > non_client_height
                                 ? window_bounds.height - non_client_height
                                 : 0U;
  return common::Rect{.x = x, .y = y, .width = width, .height = height};
}

common::Rect ComputeWindowCloseButtonRect(const common::Rect& window_bounds,
                                          const WindowChromeLayout& layout) {
  const WindowChromeLayout normalized = NormalizeWindowChromeLayout(layout);
  const common::i32 x = window_bounds.x + static_cast<common::i32>(window_bounds.width) -
                        normalized.border_thickness - normalized.close_button_padding -
                        normalized.close_button_size;
  const common::i32 y = window_bounds.y + normalized.border_thickness +
                        (normalized.title_bar_height - normalized.close_button_size) / 2;
  return common::Rect{.x = x,
                      .y = y,
                      .width = static_cast<common::u32>(normalized.close_button_size),
                      .height = static_cast<common::u32>(normalized.close_button_size)};
}

common::Rect ComputeWindowMinimizeButtonRect(const common::Rect& window_bounds,
                                             const WindowChromeLayout& layout) {
  const WindowChromeLayout normalized = NormalizeWindowChromeLayout(layout);
  const common::i32 x = window_bounds.x + static_cast<common::i32>(window_bounds.width) -
                        normalized.border_thickness - normalized.close_button_padding -
                        normalized.close_button_size - normalized.minimize_button_padding -
                        normalized.minimize_button_size;
  const common::i32 y = window_bounds.y + normalized.border_thickness +
                        (normalized.title_bar_height - normalized.minimize_button_size) / 2;
  return common::Rect{.x = x,
                      .y = y,
                      .width = static_cast<common::u32>(normalized.minimize_button_size),
                      .height = static_cast<common::u32>(normalized.minimize_button_size)};
}

common::Rect MapLocalSurfaceRectToScreen(const common::Rect& window_bounds,
                                         const common::Rect& local_rect,
                                         const WindowChromeLayout& layout) {
  const WindowChromeLayout normalized = NormalizeWindowChromeLayout(layout);
  return common::Rect{.x = window_bounds.x + normalized.border_thickness + local_rect.x,
                      .y = window_bounds.y + normalized.border_thickness +
                           normalized.title_bar_height + local_rect.y,
                      .width = local_rect.width,
                      .height = local_rect.height};
}

} // namespace rgui::server
