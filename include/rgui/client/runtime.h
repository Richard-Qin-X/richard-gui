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

#ifndef RGUI_CLIENT_PUBLIC_RUNTIME_H_
#define RGUI_CLIENT_PUBLIC_RUNTIME_H_

#include <memory>
#include <string>
#include <vector>
#include <string_view>

#include "rgui/common/geometry.h"
#include "rgui/common/status.h"
#include "rgui/common/types.h"

namespace rgui::client {

enum class WindowInputEventType {
  kPointerMove = 0,
  kPointerButton,
  kKey,
};

struct WindowInputEvent {
  WindowInputEventType type = WindowInputEventType::kPointerMove;
  common::Point local{0, 0};
  common::u32 button = 0;
  common::u32 keycode = 0;
  common::u32 state = 0;
  common::u32 modifiers = 0;
};

struct TaskbarWindowInfo {
  common::u64 window_id = 0;
  bool focused = false;
  bool minimized = false;
  std::string title;
};

enum class TaskbarAction {
  kActivate = 1,
  kToggleMinimize = 2,
};

class ICanvas {
public:
  virtual ~ICanvas() = default;

  virtual common::u32 Width() const = 0;
  virtual common::u32 Height() const = 0;
  virtual common::u32 StrideBytes() const = 0;
  virtual void* Pixels() = 0;
};

class IWindow {
public:
  virtual ~IWindow() = default;

  virtual common::u64 Id() const = 0;
  virtual ICanvas* Canvas() = 0;
  virtual common::Status SetTitle(std::string_view title) = 0;
  virtual common::Status Resize(common::Size size) = 0;
  virtual common::Status CommitDamage(const common::RectList& rects) = 0;
  virtual std::vector<WindowInputEvent> ConsumeInputEvents() = 0;
};

class IClientRuntime {
public:
  virtual ~IClientRuntime() = default;

  virtual common::Status Connect(std::string_view socket_path, std::string_view app_name) = 0;
  virtual common::Status PumpOnce() = 0;

  virtual IWindow* CreateWindow(const common::Rect& bounds, common::u32 flags = 0) = 0;
  virtual common::Status DestroyWindow(common::u64 window_id) = 0;

  virtual common::Status RegisterAsTaskbar() = 0;
  virtual std::vector<TaskbarWindowInfo> ConsumeTaskbarWindows() = 0;
  virtual common::Status SendTaskbarAction(common::u64 window_id, TaskbarAction action) = 0;
};

std::unique_ptr<IClientRuntime> CreateClientRuntime();

} // namespace rgui::client

#endif // RGUI_CLIENT_PUBLIC_RUNTIME_H_
