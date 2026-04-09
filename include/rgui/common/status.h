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

#ifndef RGUI_COMMON_PUBLIC_STATUS_H_
#define RGUI_COMMON_PUBLIC_STATUS_H_

#include <string>
#include <string_view>

namespace rgui::common {

enum class ErrorCode {
  kOk = 0,
  kInvalidArgument,
  kBadState,
  kNotFound,
  kPermissionDenied,
  kResourceExhausted,
  kProtocolError,
  kTimeout,
  kInternal,
};

class Status {
public:
  Status() = default;
  Status(ErrorCode code, std::string_view message);

  static Status Ok();

  bool ok() const;
  ErrorCode code() const;
  std::string_view message() const;

private:
  ErrorCode code_ = ErrorCode::kOk;
  std::string message_;
};

} // namespace rgui::common

#endif // RGUI_COMMON_PUBLIC_STATUS_H_
