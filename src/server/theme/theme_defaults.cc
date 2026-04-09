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

#include "rgui/server/theme_defaults.h"

#include <cstdlib>

namespace rgui::server {

namespace {

std::string ResolveStringEnvOrDefault(const char* env_name, const char* fallback) {
  const char* value = std::getenv(env_name);
  if (value != nullptr && value[0] != '\0') {
    return std::string(value);
  }
  return std::string(fallback);
}

} // namespace

ThemeDefaultAssets LoadThemeDefaultAssets() {
  ThemeDefaultAssets assets{};
  assets.theme_name = ResolveStringEnvOrDefault("RGUI_THEME_NAME", "win98-classic");
  assets.theme_version = ResolveStringEnvOrDefault("RGUI_THEME_VERSION", "1.0.0");
  assets.font_family = ResolveStringEnvOrDefault("RGUI_THEME_FONT_FAMILY", "MS Sans Serif");
  assets.font_fallback = ResolveStringEnvOrDefault("RGUI_THEME_FONT_FALLBACK", "Tahoma");
  assets.window_title = ResolveStringEnvOrDefault("RGUI_DEFAULT_WINDOW_TITLE", "RGUI");
  assets.window_intro_line =
      ResolveStringEnvOrDefault("RGUI_DEFAULT_WINDOW_INTRO", "MINIMAL WINDOW");
  assets.window_license_line =
      ResolveStringEnvOrDefault("RGUI_DEFAULT_WINDOW_LICENSE", "GPL V3");

  assets.render.text_scale = 2;
  assets.render.text_left_margin = 14;
  assets.render.text_top_margin = 10;
  assets.render.body_top_offset = 22;
  assets.render.body_line_spacing = 8;
  assets.render.minimize_button_gap = 2;
  assets.render.default_font_size = 12;
  assets.render.default_font_weight = 400;
  return assets;
}

} // namespace rgui::server
