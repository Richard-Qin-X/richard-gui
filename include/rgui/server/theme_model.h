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

#ifndef RGUI_SERVER_THEME_MODEL_H_
#define RGUI_SERVER_THEME_MODEL_H_

#include <string>

#include "rgui/common/types.h"
#include "rgui/server/theme_defaults.h"

namespace rgui::server {

struct ThemeMeta {
  std::string name;
  std::string version;
  std::string description;
};

struct ThemePalette {
  common::u32 desktop = 0xFF008080U;
  common::u32 window_face = 0xFFC0C0C0U;
  common::u32 window_text = 0xFF000000U;
  common::u32 window_frame = 0xFF000000U;
  common::u32 active_title_start = 0xFF0A246AU;
  common::u32 active_title_end = 0xFF1F61C5U;
  common::u32 active_title_text = 0xFFFFFFFFU;
  common::u32 inactive_title_start = 0xFF7A7A7AU;
  common::u32 inactive_title_end = 0xFF9E9E9EU;
  common::u32 inactive_title_text = 0xFFEAEAEAU;
  common::u32 button_face = 0xFFC0C0C0U;
  common::u32 button_text = 0xFF000000U;
  common::u32 button_disabled_text = 0xFF808080U;
  common::u32 button_highlight = 0xFFFFFFFFU;
  common::u32 button_shadow = 0xFF808080U;
  common::u32 button_dark_shadow = 0xFF404040U;
  common::u32 menu_face = 0xFFC0C0C0U;
  common::u32 menu_text = 0xFF000000U;
  common::u32 menu_hot_track = 0xFF000080U;
  common::u32 menu_hot_text = 0xFFFFFFFFU;
  common::u32 selection_bg = 0xFF000080U;
  common::u32 selection_text = 0xFFFFFFFFU;
  common::u32 tooltip_bg = 0xFFFFFFE1U;
  common::u32 tooltip_text = 0xFF000000U;
  common::u32 cursor = 0xFFFFFFFFU;
};

struct ThemeMetrics {
  common::i32 border_px = 1;
  common::i32 frame_thickness_px = 3;
  common::i32 bevel_outer_px = 1;
  common::i32 bevel_inner_px = 1;
  common::i32 titlebar_height_px = 18;
  common::i32 control_height_px = 20;
  common::i32 button_min_width_px = 68;
  common::i32 icon_size_px = 16;
  common::i32 resize_grip_size_px = 16;
  common::i32 taskbar_height_px = 28;
  common::i32 menu_item_height_px = 20;
};

struct ThemeWindow {
  bool show_gradient_title = true;
  bool use_double_bevel = true;
  common::i32 caption_button_size_px = 14;
  common::i32 caption_button_gap_px = 2;
  common::i32 padding_px = 6;
};

struct ThemeButton {
  common::i32 pressed_offset_px = 1;
  common::i32 focus_rect_inset_px = 3;
  bool use_dither_fill = false;
};

struct ThemeTaskbar {
  std::string position = "bottom";
  bool show_start_button = true;
  std::string start_button_label = "Start";
  bool show_clock = false;
  common::i32 task_button_min_width_px = 120;
  common::i32 task_button_max_width_px = 220;
};

struct ThemeMenu {
  bool show_left_gutter = false;
  common::i32 separator_height_px = 2;
};

struct ThemeFont {
  std::string family;
  std::string fallback;
  common::i32 size_px = 12;
  common::i32 weight = 400;
};

struct ThemeCursor {
  std::string name = "classic_arrow";
  common::i32 hotspot_x = 0;
  common::i32 hotspot_y = 0;
};

struct ThemeConfig {
  ThemeMeta meta{};
  ThemePalette palette{};
  ThemeMetrics metrics{};
  ThemeWindow window{};
  ThemeButton button{};
  ThemeTaskbar taskbar{};
  ThemeMenu menu{};
  ThemeFont font{};
  ThemeCursor cursor{};
};

ThemeConfig LoadServerThemeConfig(const ThemeDefaultAssets& defaults);

} // namespace rgui::server

#endif // RGUI_SERVER_THEME_MODEL_H_
