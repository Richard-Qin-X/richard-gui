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

#include "rgui/common/runtime_paths.h"

#include <array>
#include <cstdlib>
#include <fstream>
#include <limits.h>
#include <string_view>

#include <sys/types.h>
#include <unistd.h>

namespace rgui::common {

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

std::string DirnameOf(std::string path) {
  if (path.empty()) {
    return std::string();
  }

  const std::size_t slash = path.find_last_of('/');
  if (slash == std::string::npos) {
    return std::string();
  }
  if (slash == 0) {
    return std::string("/");
  }
  return path.substr(0, slash);
}

bool IsDirectoryAccessible(const std::string& path) {
  if (path.empty()) {
    return false;
  }
  std::ifstream probe(path);
  if (probe.is_open()) {
    return true;
  }
  return ::access(path.c_str(), F_OK) == 0;
}

} // namespace

std::string ResolveExecutableDirectory() {
  std::array<char, PATH_MAX> buffer{};
  const ssize_t len = ::readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
  if (len <= 0) {
    return std::string();
  }
  buffer[static_cast<std::size_t>(len)] = '\0';
  return DirnameOf(std::string(buffer.data()));
}

std::string ResolveRuntimeDirectory() {
  const char* xdg_runtime = std::getenv("XDG_RUNTIME_DIR");
  if (xdg_runtime != nullptr && xdg_runtime[0] != '\0') {
    return std::string(xdg_runtime);
  }

  const uid_t uid = ::getuid();
  const std::string run_user_dir = JoinPath("/run/user", std::to_string(uid));
  if (IsDirectoryAccessible(run_user_dir)) {
    return run_user_dir;
  }

  const std::string executable_dir = ResolveExecutableDirectory();
  if (!executable_dir.empty()) {
    return executable_dir;
  }

  return std::string("/run");
}

std::string ResolveIpcSocketPath() {
  const char* env_path = std::getenv("RGUI_SOCKET_PATH");
  if (env_path != nullptr && env_path[0] != '\0') {
    return std::string(env_path);
  }

  return JoinPath(ResolveRuntimeDirectory(), "rgui-ipc-v1.sock");
}

} // namespace rgui::common
