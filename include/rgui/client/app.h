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

#ifndef RGUI_CLIENT_PUBLIC_APP_H_
#define RGUI_CLIENT_PUBLIC_APP_H_

#include "rgui/common/status.h"

namespace rgui::client {

class IClientRuntime;

class IApp {
public:
  virtual ~IApp() = default;

  virtual common::Status OnInit(IClientRuntime* runtime) = 0;
  virtual common::Status OnTick() = 0;
  virtual void OnShutdown() = 0;
};

} // namespace rgui::client

#endif // RGUI_CLIENT_PUBLIC_APP_H_
