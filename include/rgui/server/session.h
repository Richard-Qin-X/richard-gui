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

#ifndef RGUI_SERVER_PUBLIC_SESSION_H_
#define RGUI_SERVER_PUBLIC_SESSION_H_

#include <memory>
#include <string>
#include <string_view>

#include "rgui/common/status.h"
#include "rgui/common/types.h"

namespace rgui::server {

struct SessionInfo {
  common::u64 app_id = 0;
  common::u32 pid = 0;
  common::u32 uid = 0;
  std::string app_name;
};

class ISessionRegistry {
public:
  virtual ~ISessionRegistry() = default;

  virtual common::u64 AddSession(const SessionInfo& info) = 0;
  virtual common::Status RemoveSession(common::u64 app_id) = 0;
  virtual bool Exists(common::u64 app_id) const = 0;
};

class IResourceLimiter {
public:
  virtual ~IResourceLimiter() = default;

  virtual common::Status TryConsumeWindow(common::u64 app_id) = 0;
  virtual common::Status TryConsumeShmBytes(common::u64 app_id, common::u64 bytes) = 0;
  virtual common::Status TryConsumeMessage(common::u64 app_id) = 0;
  virtual void ReleaseWindow(common::u64 app_id) = 0;
  virtual void ReleaseShmBytes(common::u64 app_id, common::u64 bytes) = 0;
};

std::unique_ptr<ISessionRegistry> CreateSessionRegistry();
std::unique_ptr<IResourceLimiter> CreateResourceLimiter(common::u32 max_windows_per_app = 16,
                                                        common::u64 max_shm_bytes_per_app =
                                                            128ULL * 1024ULL * 1024ULL,
                                                        common::u32 max_messages_per_second = 2000);

} // namespace rgui::server

#endif // RGUI_SERVER_PUBLIC_SESSION_H_
