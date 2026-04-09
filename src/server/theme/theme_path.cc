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

#include "rgui/server/theme_path.h"

#include <array>
#include <cstdlib>
#include <fstream>
#include <string_view>

#include "rgui/common/runtime_paths.h"

namespace rgui::server {

namespace {

std::string JoinPath(std::string_view parent, std::string_view child) {
  if (parent.empty()) {
    return std::string(child);
  }
  if (parent.back() == '/') {
    return std::string(parent) + std::string(child);
  }
  return std::string(parent) + "/" + std::string(child);
}

std::optional<std::string> ProbePath(const std::string& path) {
  std::ifstream probe(path);
  if (probe.is_open()) {
    return path;
  }
  return std::nullopt;
}

} // namespace

std::optional<std::string> ResolveServerThemePath() {
  const char* explicit_theme_path = std::getenv("RGUI_THEME_PATH");
  if (explicit_theme_path != nullptr && explicit_theme_path[0] != '\0') {
    return std::string(explicit_theme_path);
  }

  const char* theme_dir = std::getenv("RGUI_THEME_DIR");
  if (theme_dir != nullptr && theme_dir[0] != '\0') {
    const std::optional<std::string> in_theme_dir =
        ProbePath(JoinPath(theme_dir, "theme.toml"));
    if (in_theme_dir.has_value()) {
      return in_theme_dir;
    }
  }

  const std::string executable_dir = common::ResolveExecutableDirectory();
  if (!executable_dir.empty()) {
    const std::array<std::string, 3> executable_candidates = {
        JoinPath(executable_dir, "../assets/themes/win98/theme.toml"),
        JoinPath(executable_dir, "assets/themes/win98/theme.toml"),
        JoinPath(executable_dir, "../share/rgui/themes/win98/theme.toml"),
    };
    for (const std::string& candidate : executable_candidates) {
      const std::optional<std::string> found = ProbePath(candidate);
      if (found.has_value()) {
        return found;
      }
    }
  }

  const std::array<const char*, 2> source_tree_candidates = {
      "./assets/themes/win98/theme.toml",
      "../assets/themes/win98/theme.toml",
  };
  for (const char* candidate : source_tree_candidates) {
    const std::optional<std::string> found = ProbePath(candidate);
    if (found.has_value()) {
      return found;
    }
  }

  return std::nullopt;
}

} // namespace rgui::server
