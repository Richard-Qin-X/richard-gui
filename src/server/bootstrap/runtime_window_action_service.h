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

#ifndef RGUI_SERVER_BOOTSTRAP_RUNTIME_WINDOW_ACTION_SERVICE_H_
#define RGUI_SERVER_BOOTSTRAP_RUNTIME_WINDOW_ACTION_SERVICE_H_

#include "client_connection.h"
#include "runtime_client_messenger.h"
#include "rgui/server/compositor.h"
#include "rgui/server/session.h"
#include "rgui/server/window_manager.h"

namespace rgui::server {

class RuntimeWindowActionService {
public:
  struct Config {
    IWindowManager* window_manager = nullptr;
    ICompositor* compositor = nullptr;
    IResourceLimiter* resource_limiter = nullptr;
    RuntimeClientMessenger* client_messenger = nullptr;
    common::FrameBufferDesc mode{};
    common::i32 window_border_thickness = 2;
    common::i32 window_title_bar_height = 24;
    bool taskbar_enabled = false;
    common::i32 taskbar_height = 28;
  };

  explicit RuntimeWindowActionService(const Config& config);

  common::Status FocusWindowAndMarkDamage(common::u64 window_id) const;
  common::Status RestoreWindowAndMarkDamage(common::u64 window_id) const;
  common::Status ToggleWindowMinimizedAndMarkDamage(common::u64 window_id) const;
  common::Status DestroyClientWindow(ClientConnection& client, common::u64 window_id) const;

private:
  common::Status BroadcastTaskbarState() const;
  static common::Rect UnionRect(const common::Rect& a, const common::Rect& b);

  IWindowManager* window_manager_ = nullptr;
  ICompositor* compositor_ = nullptr;
  IResourceLimiter* resource_limiter_ = nullptr;
  RuntimeClientMessenger* client_messenger_ = nullptr;

  common::FrameBufferDesc mode_{};
  common::i32 window_border_thickness_ = 2;
  common::i32 window_title_bar_height_ = 24;
  bool taskbar_enabled_ = false;
  common::i32 taskbar_height_ = 28;
};

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_RUNTIME_WINDOW_ACTION_SERVICE_H_
