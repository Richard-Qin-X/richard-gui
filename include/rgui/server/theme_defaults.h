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

#ifndef RGUI_SERVER_THEME_DEFAULTS_H_
#define RGUI_SERVER_THEME_DEFAULTS_H_

#include <string>

#include "rgui/common/types.h"

namespace rgui::server {

struct ThemeRenderDefaults {
  common::i32 text_scale = 2;
  common::i32 text_left_margin = 14;
  common::i32 text_top_margin = 10;
  common::i32 body_top_offset = 22;
  common::i32 body_line_spacing = 8;
  common::i32 minimize_button_gap = 2;
  common::i32 default_font_size = 12;
  common::i32 default_font_weight = 400;
};

struct ThemeDefaultAssets {
  std::string theme_name;
  std::string theme_version;
  std::string font_family;
  std::string font_fallback;
  std::string window_title;
  std::string window_intro_line;
  std::string window_license_line;
  ThemeRenderDefaults render{};
};

ThemeDefaultAssets LoadThemeDefaultAssets();

} // namespace rgui::server

#endif // RGUI_SERVER_THEME_DEFAULTS_H_
