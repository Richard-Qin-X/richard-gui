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

#ifndef RGUI_SERVER_PUBLIC_WINDOW_MANAGER_H_
#define RGUI_SERVER_PUBLIC_WINDOW_MANAGER_H_

#include <memory>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "rgui/common/geometry.h"
#include "rgui/common/pixel.h"
#include "rgui/common/status.h"
#include "rgui/common/types.h"

namespace rgui::server {

struct WindowCreateOptions {
  common::Rect bounds;
  common::u32 min_width = 64;
  common::u32 min_height = 64;
  common::u32 flags = 0;
};

struct WindowSnapshot {
  common::u64 window_id = 0;
  common::u64 app_id = 0;
  common::Rect bounds;
  common::u32 flags = 0;
  bool focused = false;
  bool minimized = false;
  std::string title;
  std::string intro_line;
  std::string license_line;
  common::u32 surface_width = 0;
  common::u32 surface_height = 0;
  common::u32 surface_stride_bytes = 0;
  common::PixelFormat surface_format = common::PixelFormat::kArgb8888;
  bool has_surface_content = false;
};

struct WindowSurfaceDesc {
  common::u32 width = 0;
  common::u32 height = 0;
  common::u32 stride_bytes = 0;
  common::PixelFormat format = common::PixelFormat::kArgb8888;
};

enum class WindowInputEventType {
  kPointerMove = 0,
  kPointerButton,
};

struct WindowInputEvent {
  WindowInputEventType type = WindowInputEventType::kPointerMove;
  common::Point local{0, 0};
  common::u32 button = 0;
  common::u32 state = 0;
};

class IWindowManager {
public:
  virtual ~IWindowManager() = default;

  virtual common::u64 CreateWindow(common::u64 app_id, const WindowCreateOptions& opts) = 0;
  virtual common::Status DestroyWindow(common::u64 window_id) = 0;
  virtual common::Status MoveWindow(common::u64 window_id, common::Point top_left) = 0;
  virtual common::Status ResizeWindow(common::u64 window_id, common::Size size) = 0;
  virtual common::Status UpdateWindowContent(common::u64 window_id, std::string_view title,
                                             std::string_view intro_line,
                                             std::string_view license_line) = 0;
  virtual common::Status ConfigureWindowSurface(common::u64 window_id,
                                                const WindowSurfaceDesc& desc) = 0;
  virtual common::Status BindWindowSurfaceMemory(common::u64 window_id,
                                                 const void* pixels,
                                                 std::size_t bytes) = 0;
  virtual common::Status CommitWindowSurface(common::u64 window_id, const void* pixels,
                                             std::size_t bytes,
                                             const common::RectList& damage_rects) = 0;
  virtual common::RectList ConsumeWindowSurfaceDamage(common::u64 window_id) = 0;
  virtual common::Status PushInputEvent(common::u64 window_id,
                                        const WindowInputEvent& event) = 0;
  virtual std::vector<WindowInputEvent> ConsumeInputEvents(common::u64 window_id) = 0;

  virtual common::Status FocusWindow(common::u64 window_id) = 0;
  virtual common::Status SetWindowMinimized(common::u64 window_id, bool minimized) = 0;
  virtual common::Status ToggleWindowMinimized(common::u64 window_id) = 0;
  virtual std::optional<common::u64> FocusedWindow() const = 0;
  virtual std::optional<common::u64> HitTest(common::Point screen_point) const = 0;
  virtual std::optional<WindowSnapshot> GetWindow(common::u64 window_id) const = 0;
  virtual std::optional<WindowSurfaceDesc> GetWindowSurfaceDesc(common::u64 window_id) const = 0;
  virtual const std::uint8_t* GetWindowSurfaceData(common::u64 window_id) const = 0;
  virtual std::size_t GetWindowSurfaceByteSize(common::u64 window_id) const = 0;
  virtual std::vector<WindowSnapshot> ListWindows() const = 0;
};

std::unique_ptr<IWindowManager> CreateWindowManager();

} // namespace rgui::server

#endif // RGUI_SERVER_PUBLIC_WINDOW_MANAGER_H_
