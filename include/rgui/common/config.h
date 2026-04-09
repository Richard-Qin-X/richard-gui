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

#ifndef RGUI_COMMON_PUBLIC_CONFIG_H_
#define RGUI_COMMON_PUBLIC_CONFIG_H_

#include <optional>
#include <string>
#include <string_view>

#include "rgui/common/types.h"

namespace rgui::common {

class IConfig {
public:
  virtual ~IConfig() = default;
  virtual std::optional<std::string> GetString(std::string_view key) const = 0;
  virtual std::optional<i32> GetInt(std::string_view key) const = 0;
  virtual std::optional<bool> GetBool(std::string_view key) const = 0;
};

class IConfigLoader {
public:
  virtual ~IConfigLoader() = default;
  virtual bool LoadFile(std::string_view path) = 0;
  virtual const IConfig& Get() const = 0;
};

} // namespace rgui::common

#endif // RGUI_COMMON_PUBLIC_CONFIG_H_
