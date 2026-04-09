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

#include "rgui/server/theme_layout.h"

#include <algorithm>
#include <cctype>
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

std::optional<std::int32_t> ParseInt(const std::string& value) {
  const std::string trimmed = Trim(value);
  if (trimmed.empty()) {
    return std::nullopt;
  }
  char* end = nullptr;
  const long parsed = std::strtol(trimmed.c_str(), &end, 10);
  if (end == nullptr || *end != '\0') {
    return std::nullopt;
  }
  return static_cast<std::int32_t>(parsed);
}

std::string ToLower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

std::optional<bool> ParseBool(const std::string& value) {
  const std::string lowered = ToLower(Trim(value));
  if (lowered == "true" || lowered == "1" || lowered == "on") {
    return true;
  }
  if (lowered == "false" || lowered == "0" || lowered == "off") {
    return false;
  }
  return std::nullopt;
}

bool LoadThemeToml(const std::string& path, ServerThemeLayout* layout) {
  if (layout == nullptr) {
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

    const auto eq = trimmed.find('=');
    if (eq == std::string::npos) {
      continue;
    }

    const std::string key = Trim(trimmed.substr(0, eq));
    const std::string value = Trim(trimmed.substr(eq + 1));

    if (section == "metrics") {
      const auto parsed = ParseInt(value);
      if (!parsed.has_value()) {
        continue;
      }
      if (key == "frame_thickness_px") {
        layout->window_border_thickness = std::max<std::int32_t>(1, *parsed);
      } else if (key == "titlebar_height_px") {
        layout->window_title_bar_height = std::max<std::int32_t>(8, *parsed);
      } else if (key == "taskbar_height_px") {
        layout->taskbar_height = std::max<std::int32_t>(0, *parsed);
      }
      continue;
    }

    if (section == "window") {
      const auto parsed = ParseInt(value);
      if (!parsed.has_value()) {
        continue;
      }
      if (key == "caption_button_size_px") {
        layout->caption_button_size = std::max<std::int32_t>(8, *parsed);
      } else if (key == "caption_button_gap_px") {
        layout->caption_button_gap = std::max<std::int32_t>(1, *parsed);
      }
      continue;
    }

    if (section == "taskbar" && key == "enabled") {
      const auto parsed = ParseBool(value);
      if (parsed.has_value()) {
        layout->taskbar_enabled = *parsed;
      }
    }
  }

  if (layout->taskbar_height <= 0) {
    layout->taskbar_enabled = false;
  }

  return true;
}

} // namespace

ServerThemeLayout LoadServerThemeLayout() {
  ServerThemeLayout layout{};
  const auto theme_path = ResolveServerThemePath();
  if (!theme_path.has_value()) {
    return layout;
  }
  (void)LoadThemeToml(*theme_path, &layout);
  return layout;
}

} // namespace rgui::server
