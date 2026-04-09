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

#ifndef RGUI_SERVER_PUBLIC_SERVER_RUNTIME_H_
#define RGUI_SERVER_PUBLIC_SERVER_RUNTIME_H_

#include <memory>

#include "rgui/common/status.h"

namespace rgui::server {

class IServerRuntime {
public:
  virtual ~IServerRuntime() = default;

  virtual common::Status Init() = 0;
  virtual common::Status Run() = 0;
  virtual void RequestStop() = 0;
  virtual void Shutdown() = 0;
};

std::unique_ptr<IServerRuntime> CreateServerRuntime();

} // namespace rgui::server

#endif // RGUI_SERVER_PUBLIC_SERVER_RUNTIME_H_
