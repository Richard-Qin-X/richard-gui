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

#ifndef RGUI_SERVER_PUBLIC_COMPOSITOR_H_
#define RGUI_SERVER_PUBLIC_COMPOSITOR_H_

#include <cstddef>
#include <memory>

#include "rgui/common/geometry.h"
#include "rgui/common/pixel.h"
#include "rgui/common/status.h"
#include "rgui/common/types.h"
#include "rgui/server/window_chrome_geometry.h"
#include "rgui/server/window_manager.h"

namespace rgui::server {

class ICompositor {
public:
  virtual ~ICompositor() = default;

  virtual common::Status Configure(const common::FrameBufferDesc& mode) = 0;
  virtual common::Status AttachWindowManager(const IWindowManager* window_manager) = 0;
  virtual common::Status SetWindowChromeLayout(const WindowChromeLayout& layout) = 0;
  virtual common::Status SetCursorPosition(common::Point position) = 0;
  virtual common::Status MarkDamage(common::u64 window_id, const common::RectList& rects) = 0;
  virtual bool HasPendingDamage() const = 0;
  virtual common::Status ComposeFrame() = 0;
  virtual common::RectList ConsumeDamage() = 0;
  virtual const void* FrameData() const = 0;
  virtual std::size_t FrameBytes() const = 0;
  virtual common::FrameBufferDesc CurrentMode() const = 0;
};

class IInputRouter {
public:
  virtual ~IInputRouter() = default;

  virtual common::Status DispatchPointerMove(common::u64 ts_ns, common::i32 x, common::i32 y) = 0;
  virtual common::Status DispatchPointerButton(common::u64 ts_ns, common::u32 button,
                                               common::u32 state, common::i32 x, common::i32 y) = 0;
  virtual common::Status DispatchKey(common::u64 ts_ns, common::u32 keycode, common::u32 state,
                                     common::u32 modifiers) = 0;
};

std::unique_ptr<ICompositor> CreateCompositor();

} // namespace rgui::server

#endif // RGUI_SERVER_PUBLIC_COMPOSITOR_H_
