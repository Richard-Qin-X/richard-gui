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

#ifndef RGUI_SERVER_PUBLIC_TASKBAR_H_
#define RGUI_SERVER_PUBLIC_TASKBAR_H_

#include <string>

#include "rgui/common/status.h"
#include "rgui/common/types.h"

namespace rgui::server {

struct TaskItem {
  common::u64 window_id = 0;
  std::string title;
  bool active = false;
  bool minimized = false;
};

class ITaskbarService {
public:
  virtual ~ITaskbarService() = default;

  virtual common::Status AddItem(const TaskItem& item) = 0;
  virtual common::Status RemoveItem(common::u64 window_id) = 0;
  virtual common::Status ActivateItem(common::u64 window_id) = 0;
  virtual common::Status ToggleMinimize(common::u64 window_id) = 0;
};

} // namespace rgui::server

#endif // RGUI_SERVER_PUBLIC_TASKBAR_H_
