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

#include "rgui/apps/session_programs.h"

#include <cstdlib>

#include "rgui/common/runtime_paths.h"

namespace rgui::apps {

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

std::string ResolveProgramPath(const char* explicit_env,
                               std::string_view bin_dir,
                               std::string_view default_name) {
  const char* explicit_path = std::getenv(explicit_env);
  if (explicit_path != nullptr && explicit_path[0] != '\0') {
    return std::string(explicit_path);
  }
  if (!bin_dir.empty()) {
    return JoinPath(bin_dir, default_name);
  }

  const std::string executable_dir = common::ResolveExecutableDirectory();
  if (!executable_dir.empty()) {
    return JoinPath(executable_dir, default_name);
  }

  return std::string(default_name);
}

} // namespace

SessionProgramPaths ResolveSessionProgramPaths() {
  const char* bin_dir_env = std::getenv("RGUI_SESSION_BIN_DIR");
  const std::string_view bin_dir =
      (bin_dir_env != nullptr && bin_dir_env[0] != '\0') ? std::string_view(bin_dir_env)
                                                          : std::string_view();

  SessionProgramPaths paths{};
  paths.background = ResolveProgramPath("RGUI_BACKGROUND_EXECUTABLE",
                                        bin_dir,
                                        "rgui_demo_background");
  paths.taskbar = ResolveProgramPath("RGUI_TASKBAR_EXECUTABLE",
                                     bin_dir,
                                     "rgui_demo_taskbar");
  paths.welcome = ResolveProgramPath("RGUI_WELCOME_EXECUTABLE",
                                     bin_dir,
                                     "rgui_demo_welcome");
  paths.terminal = ResolveProgramPath("RGUI_TERMINAL_EXECUTABLE",
                                      bin_dir,
                                      "rgui_demo_terminal");
  paths.paint = ResolveProgramPath("RGUI_PAINT_EXECUTABLE",
                                   bin_dir,
                                   "rgui_demo_paint");
  return paths;
}

} // namespace rgui::apps