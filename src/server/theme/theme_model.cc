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

#include "rgui/server/theme_model.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>

#include "rgui/server/theme_path.h"

namespace rgui::server {

namespace {

std::string Trim(std::string value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) {
    return "";
  }
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

std::string StripInlineComment(const std::string& line) {
  bool in_quote = false;
  for (std::size_t i = 0; i < line.size(); ++i) {
    if (line[i] == '"') {
      in_quote = !in_quote;
      continue;
    }
    if (!in_quote && line[i] == '#') {
      return line.substr(0, i);
    }
  }
  return line;
}

std::optional<common::u32> ParseHexColor(std::string value) {
  value = Trim(value);
  if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
    value = value.substr(1, value.size() - 2);
  }
  if (value.empty() || value.front() != '#') {
    return std::nullopt;
  }

  const std::string hex = value.substr(1);
  if (hex.size() != 6 && hex.size() != 8) {
    return std::nullopt;
  }

  char* end = nullptr;
  const unsigned long parsed = std::strtoul(hex.c_str(), &end, 16);
  if (end == nullptr || *end != '\0') {
    return std::nullopt;
  }

  if (hex.size() == 6) {
    return static_cast<common::u32>(0xFF000000UL | parsed);
  }
  return static_cast<common::u32>(parsed);
}

std::optional<common::i32> ParseInt(std::string value) {
  value = Trim(value);
  if (value.empty()) {
    return std::nullopt;
  }
  char* end = nullptr;
  const long parsed = std::strtol(value.c_str(), &end, 10);
  if (end == nullptr || *end != '\0') {
    return std::nullopt;
  }
  return static_cast<common::i32>(parsed);
}

std::optional<bool> ParseBool(std::string value) {
  value = Trim(value);
  if (value == "true") {
    return true;
  }
  if (value == "false") {
    return false;
  }
  return std::nullopt;
}

std::string ParseString(std::string value) {
  value = Trim(value);
  if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
    return value.substr(1, value.size() - 2);
  }
  return value;
}

void ApplyPaletteColor(ThemeConfig* theme, const std::string& key, common::u32 color) {
  if (theme == nullptr) {
    return;
  }

  if (key == "desktop") {
    theme->palette.desktop = color;
  } else if (key == "window_face") {
    theme->palette.window_face = color;
  } else if (key == "window_text") {
    theme->palette.window_text = color;
  } else if (key == "window_frame") {
    theme->palette.window_frame = color;
  } else if (key == "active_title_start") {
    theme->palette.active_title_start = color;
  } else if (key == "active_title_end") {
    theme->palette.active_title_end = color;
  } else if (key == "inactive_title_start") {
    theme->palette.inactive_title_start = color;
  } else if (key == "inactive_title_end") {
    theme->palette.inactive_title_end = color;
  } else if (key == "active_title_text") {
    theme->palette.active_title_text = color;
  } else if (key == "inactive_title_text") {
    theme->palette.inactive_title_text = color;
  } else if (key == "button_face") {
    theme->palette.button_face = color;
  } else if (key == "button_text") {
    theme->palette.button_text = color;
  } else if (key == "button_disabled_text") {
    theme->palette.button_disabled_text = color;
  } else if (key == "button_highlight") {
    theme->palette.button_highlight = color;
  } else if (key == "button_shadow") {
    theme->palette.button_shadow = color;
  } else if (key == "button_dark_shadow") {
    theme->palette.button_dark_shadow = color;
  } else if (key == "menu_face") {
    theme->palette.menu_face = color;
  } else if (key == "menu_text") {
    theme->palette.menu_text = color;
  } else if (key == "menu_hot_track") {
    theme->palette.menu_hot_track = color;
  } else if (key == "menu_hot_text") {
    theme->palette.menu_hot_text = color;
  } else if (key == "selection_bg") {
    theme->palette.selection_bg = color;
  } else if (key == "selection_text") {
    theme->palette.selection_text = color;
  } else if (key == "tooltip_bg") {
    theme->palette.tooltip_bg = color;
  } else if (key == "tooltip_text") {
    theme->palette.tooltip_text = color;
  } else if (key == "cursor") {
    theme->palette.cursor = color;
  }
}

void ApplyThemeKey(ThemeConfig* theme, const std::string& section, const std::string& key,
                   const std::string& value) {
  if (theme == nullptr) {
    return;
  }

  if (section == "palette") {
    const auto color = ParseHexColor(value);
    if (color.has_value()) {
      ApplyPaletteColor(theme, key, *color);
    }
    return;
  }

  if (section == "meta") {
    if (key == "name") {
      theme->meta.name = ParseString(value);
    } else if (key == "version") {
      theme->meta.version = ParseString(value);
    } else if (key == "description") {
      theme->meta.description = ParseString(value);
    }
    return;
  }

  if (section == "metrics") {
    const auto v = ParseInt(value);
    if (!v.has_value()) {
      return;
    }
    if (key == "border_px") theme->metrics.border_px = *v;
    else if (key == "frame_thickness_px") theme->metrics.frame_thickness_px = *v;
    else if (key == "bevel_outer_px") theme->metrics.bevel_outer_px = *v;
    else if (key == "bevel_inner_px") theme->metrics.bevel_inner_px = *v;
    else if (key == "titlebar_height_px") theme->metrics.titlebar_height_px = *v;
    else if (key == "control_height_px") theme->metrics.control_height_px = *v;
    else if (key == "button_min_width_px") theme->metrics.button_min_width_px = *v;
    else if (key == "icon_size_px") theme->metrics.icon_size_px = *v;
    else if (key == "resize_grip_size_px") theme->metrics.resize_grip_size_px = *v;
    else if (key == "taskbar_height_px") theme->metrics.taskbar_height_px = *v;
    else if (key == "menu_item_height_px") theme->metrics.menu_item_height_px = *v;
    return;
  }

  if (section == "window") {
    if (key == "show_gradient_title") {
      const auto v = ParseBool(value);
      if (v.has_value()) theme->window.show_gradient_title = *v;
    } else if (key == "use_double_bevel") {
      const auto v = ParseBool(value);
      if (v.has_value()) theme->window.use_double_bevel = *v;
    } else if (key == "caption_button_size_px") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->window.caption_button_size_px = *v;
    } else if (key == "caption_button_gap_px") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->window.caption_button_gap_px = *v;
    } else if (key == "padding_px") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->window.padding_px = *v;
    }
    return;
  }

  if (section == "button") {
    if (key == "pressed_offset_px") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->button.pressed_offset_px = *v;
    } else if (key == "focus_rect_inset_px") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->button.focus_rect_inset_px = *v;
    } else if (key == "use_dither_fill") {
      const auto v = ParseBool(value);
      if (v.has_value()) theme->button.use_dither_fill = *v;
    }
    return;
  }

  if (section == "taskbar") {
    if (key == "position") {
      theme->taskbar.position = ParseString(value);
    } else if (key == "show_start_button") {
      const auto v = ParseBool(value);
      if (v.has_value()) theme->taskbar.show_start_button = *v;
    } else if (key == "start_button_label") {
      theme->taskbar.start_button_label = ParseString(value);
    } else if (key == "show_clock") {
      const auto v = ParseBool(value);
      if (v.has_value()) theme->taskbar.show_clock = *v;
    } else if (key == "task_button_min_width_px") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->taskbar.task_button_min_width_px = *v;
    } else if (key == "task_button_max_width_px") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->taskbar.task_button_max_width_px = *v;
    }
    return;
  }

  if (section == "menu") {
    if (key == "show_left_gutter") {
      const auto v = ParseBool(value);
      if (v.has_value()) theme->menu.show_left_gutter = *v;
    } else if (key == "separator_height_px") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->menu.separator_height_px = *v;
    }
    return;
  }

  if (section == "font") {
    if (key == "family") {
      theme->font.family = ParseString(value);
    } else if (key == "fallback") {
      theme->font.fallback = ParseString(value);
    } else if (key == "size_px") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->font.size_px = *v;
    } else if (key == "weight") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->font.weight = *v;
    }
    return;
  }

  if (section == "cursor") {
    if (key == "name") {
      theme->cursor.name = ParseString(value);
    } else if (key == "hotspot_x") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->cursor.hotspot_x = *v;
    } else if (key == "hotspot_y") {
      const auto v = ParseInt(value);
      if (v.has_value()) theme->cursor.hotspot_y = *v;
    }
  }
}

bool LoadThemeFromToml(const std::string& path, ThemeConfig* theme) {
  if (theme == nullptr) {
    return false;
  }

  std::ifstream in(path);
  if (!in.is_open()) {
    return false;
  }

  std::string section;
  std::string line;
  while (std::getline(in, line)) {
    const std::string no_comment = StripInlineComment(line);
    const std::string trimmed = Trim(no_comment);
    if (trimmed.empty()) {
      continue;
    }
    if (trimmed.front() == '[' && trimmed.back() == ']') {
      section = Trim(trimmed.substr(1, trimmed.size() - 2));
      continue;
    }
    if (section.empty()) {
      continue;
    }

    const auto eq = trimmed.find('=');
    if (eq == std::string::npos) {
      continue;
    }

    const std::string key = Trim(trimmed.substr(0, eq));
    const std::string value = Trim(trimmed.substr(eq + 1));
    ApplyThemeKey(theme, section, key, value);
  }

  return true;
}

ThemeConfig BuildThemeConfigFromDefaults(const ThemeDefaultAssets& defaults) {
  ThemeConfig theme{};
  theme.meta.name = defaults.theme_name;
  theme.meta.version = defaults.theme_version;
  theme.font.family = defaults.font_family;
  theme.font.fallback = defaults.font_fallback;
  theme.font.size_px = defaults.render.default_font_size;
  theme.font.weight = defaults.render.default_font_weight;
  return theme;
}

} // namespace

ThemeConfig LoadServerThemeConfig(const ThemeDefaultAssets& defaults) {
  ThemeConfig theme = BuildThemeConfigFromDefaults(defaults);

  const std::optional<std::string> path = ResolveServerThemePath();
  if (path.has_value()) {
    (void)LoadThemeFromToml(*path, &theme);
  }

  return theme;
}

} // namespace rgui::server
