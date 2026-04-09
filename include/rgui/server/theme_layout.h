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

#ifndef RGUI_SERVER_THEME_LAYOUT_H_
#define RGUI_SERVER_THEME_LAYOUT_H_

#include <cstdint>

namespace rgui::server {

struct ServerThemeLayout {
  std::int32_t window_border_thickness = 2;
  std::int32_t window_title_bar_height = 24;
  std::int32_t caption_button_size = 14;
  std::int32_t caption_button_gap = 2;
  bool taskbar_enabled = false;
  std::int32_t taskbar_height = 28;
};

ServerThemeLayout LoadServerThemeLayout();

} // namespace rgui::server

#endif // RGUI_SERVER_THEME_LAYOUT_H_
