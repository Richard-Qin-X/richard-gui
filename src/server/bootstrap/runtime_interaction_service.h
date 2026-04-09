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

#ifndef RGUI_SERVER_BOOTSTRAP_RUNTIME_INTERACTION_SERVICE_H_
#define RGUI_SERVER_BOOTSTRAP_RUNTIME_INTERACTION_SERVICE_H_

#include <memory>
#include <optional>
#include <vector>

#include "client_connection.h"
#include "runtime_pointer_target_resolver.h"
#include "runtime_client_messenger.h"
#include "runtime_window_action_service.h"
#include "rgui/backend/input_backend.h"
#include "rgui/ipc/protocol_v1.h"
#include "rgui/server/compositor.h"
#include "rgui/server/session.h"
#include "rgui/server/window_chrome_geometry.h"
#include "rgui/server/window_manager.h"

namespace rgui::server {

class RuntimeInteractionService {
public:
  struct Config {
    IWindowManager* window_manager = nullptr;
    ICompositor* compositor = nullptr;
    IResourceLimiter* resource_limiter = nullptr;
    std::vector<ClientConnection>* clients = nullptr;
    common::FrameBufferDesc mode{};
    WindowChromeLayout chrome_layout{};
    bool taskbar_enabled = false;
    common::i32 taskbar_height = 28;
  };

  explicit RuntimeInteractionService(const Config& config);

  common::Status SendTaskbarStateToClient(const ClientConnection& client);
  common::Status BroadcastTaskbarState();

  common::Rect LocalSurfaceRectToScreen(const common::Rect& window_bounds,
                                        const common::Rect& local_rect) const;

  common::Status FocusWindowAndMarkDamage(common::u64 window_id);
  common::Status RestoreWindowAndMarkDamage(common::u64 window_id);
  common::Status ToggleWindowMinimizedAndMarkDamage(common::u64 window_id);
  common::Status DestroyClientWindow(ClientConnection& client, common::u64 window_id);

  common::Status DispatchPointerMove(common::Point pointer);
  common::Status DispatchPointerButton(common::Point pointer, bool pressed);
  common::Status DispatchKeyEvent(const backend::InputEvent& key_event);

  bool BeginDrag(common::Point position);
  void EndDrag();
  common::Status UpdateDraggedWindow(common::Point position);
  void NotifyWindowDestroyed(common::u64 window_id);

  common::Status RequestAppClose(common::u64 app_id, common::u64 window_id,
                                 common::u32 reason);

private:
  static common::Rect UnionRect(const common::Rect& a, const common::Rect& b);

  IWindowManager* window_manager_ = nullptr;
  ICompositor* compositor_ = nullptr;
  IResourceLimiter* resource_limiter_ = nullptr;

  common::FrameBufferDesc mode_{};
  bool taskbar_enabled_ = false;
  common::i32 taskbar_height_ = 28;

  RuntimePointerTargetResolver pointer_target_resolver_;
  std::unique_ptr<RuntimeClientMessenger> client_messenger_;
  std::unique_ptr<RuntimeWindowActionService> window_action_service_;
  WindowChromeLayout chrome_layout_{};

  std::optional<common::u64> dragging_window_id_;
  std::optional<ipc::v1::InputEvent> last_pointer_move_;
  common::i32 drag_offset_x_ = 0;
  common::i32 drag_offset_y_ = 0;
};

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_RUNTIME_INTERACTION_SERVICE_H_