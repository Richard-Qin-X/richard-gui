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

#ifndef RGUI_TESTS_UNIT_SERVER_RUNTIME_TEST_COMMON_H_
#define RGUI_TESTS_UNIT_SERVER_RUNTIME_TEST_COMMON_H_

#include <iostream>
#include <string_view>

#include "rgui/server/session.h"

namespace rgui::tests::server {

inline bool CheckCondition(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "[FAIL] " << message << "\n";
    return false;
  }
  return true;
}

inline rgui::server::SessionInfo MakeSessionInfo(common::u32 pid, common::u32 uid,
                                                 std::string_view app_name) {
  rgui::server::SessionInfo info{};
  info.pid = pid;
  info.uid = uid;
  info.app_name = std::string(app_name);
  return info;
}

} // namespace rgui::tests::server

#endif // RGUI_TESTS_UNIT_SERVER_RUNTIME_TEST_COMMON_H_
