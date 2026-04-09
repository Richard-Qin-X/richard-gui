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

#ifndef RGUI_COMMON_PUBLIC_LOG_H_
#define RGUI_COMMON_PUBLIC_LOG_H_

#include <string_view>

namespace rgui::common {

enum class LogLevel {
  kError = 0,
  kWarn,
  kInfo,
  kDebug,
};

class ILogger {
public:
  virtual ~ILogger() = default;
  virtual void Write(LogLevel level, std::string_view tag, std::string_view message) = 0;
};

} // namespace rgui::common

#endif // RGUI_COMMON_PUBLIC_LOG_H_
