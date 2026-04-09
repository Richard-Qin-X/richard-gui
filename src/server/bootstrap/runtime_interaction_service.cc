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

#include "runtime_interaction_service.h"

#include <algorithm>

#include "runtime_input_event_mapper.h"
#include "runtime_client_messenger.h"
#include "rgui/common/window_flags.h"

namespace rgui::server {

RuntimeInteractionService::RuntimeInteractionService(const Config& config)
    : window_manager_(config.window_manager),
      compositor_(config.compositor),
      resource_limiter_(config.resource_limiter),
      mode_(config.mode),
      taskbar_enabled_(config.taskbar_enabled),
      taskbar_height_(config.taskbar_height),
      pointer_target_resolver_(RuntimePointerTargetResolver::Config{
          .window_manager = config.window_manager,
          .chrome_layout = config.chrome_layout}),
      client_messenger_(std::make_unique<RuntimeClientMessenger>(
          RuntimeClientMessenger::Config{.window_manager = config.window_manager,
                                         .clients = config.clients})) {
  chrome_layout_ = NormalizeWindowChromeLayout(config.chrome_layout);

  RuntimeWindowActionService::Config action_config{};
  action_config.window_manager = window_manager_;
  action_config.compositor = compositor_;
  action_config.resource_limiter = resource_limiter_;
  action_config.client_messenger = client_messenger_.get();
  action_config.mode = mode_;
  action_config.window_border_thickness = chrome_layout_.border_thickness;
  action_config.window_title_bar_height = chrome_layout_.title_bar_height;
  action_config.taskbar_enabled = taskbar_enabled_;
  action_config.taskbar_height = taskbar_height_;
  window_action_service_ = std::make_unique<RuntimeWindowActionService>(action_config);
}

common::Status RuntimeInteractionService::SendTaskbarStateToClient(
    const ClientConnection& client) {
  if (!client_messenger_) {
    return common::Status(common::ErrorCode::kBadState,
                          "SendTaskbarStateToClient: messenger is not ready");
  }
  return client_messenger_->SendTaskbarStateToClient(client);
}

common::Status RuntimeInteractionService::BroadcastTaskbarState() {
  if (!client_messenger_) {
    return common::Status(common::ErrorCode::kBadState,
                          "BroadcastTaskbarState: messenger is not ready");
  }
  return client_messenger_->BroadcastTaskbarState();
}

common::Rect RuntimeInteractionService::LocalSurfaceRectToScreen(
    const common::Rect& window_bounds, const common::Rect& local_rect) const {
  return MapLocalSurfaceRectToScreen(window_bounds, local_rect, chrome_layout_);
}

common::Rect RuntimeInteractionService::UnionRect(const common::Rect& a,
                                                  const common::Rect& b) {
  const common::i32 left = std::min(a.x, b.x);
  const common::i32 top = std::min(a.y, b.y);
  const common::i32 right =
      std::max(a.x + static_cast<common::i32>(a.width),
               b.x + static_cast<common::i32>(b.width));
  const common::i32 bottom =
      std::max(a.y + static_cast<common::i32>(a.height),
               b.y + static_cast<common::i32>(b.height));
  if (right <= left || bottom <= top) {
    return common::Rect{};
  }

  return common::Rect{.x = left,
                      .y = top,
                      .width = static_cast<common::u32>(right - left),
                      .height = static_cast<common::u32>(bottom - top)};
}

common::Status RuntimeInteractionService::FocusWindowAndMarkDamage(common::u64 window_id) {
  if (!window_action_service_) {
    return common::Status(common::ErrorCode::kBadState,
                          "FocusWindowAndMarkDamage: runtime not ready");
  }
  return window_action_service_->FocusWindowAndMarkDamage(window_id);
}

common::Status RuntimeInteractionService::RestoreWindowAndMarkDamage(common::u64 window_id) {
  if (!window_action_service_) {
    return common::Status(common::ErrorCode::kBadState,
                          "RestoreWindowAndMarkDamage: runtime not ready");
  }
  return window_action_service_->RestoreWindowAndMarkDamage(window_id);
}

common::Status RuntimeInteractionService::ToggleWindowMinimizedAndMarkDamage(
    common::u64 window_id) {
  if (!window_action_service_) {
    return common::Status(common::ErrorCode::kBadState,
                          "ToggleWindowMinimizedAndMarkDamage: runtime not ready");
  }
  return window_action_service_->ToggleWindowMinimizedAndMarkDamage(window_id);
}

common::Status RuntimeInteractionService::DestroyClientWindow(ClientConnection& client,
                                                              common::u64 window_id) {
  if (!window_action_service_) {
    return common::Status(common::ErrorCode::kBadState,
                          "DestroyClientWindow: runtime not ready");
  }

  const common::Status destroy_status =
      window_action_service_->DestroyClientWindow(client, window_id);
  NotifyWindowDestroyed(window_id);
  return destroy_status;
}

common::Status RuntimeInteractionService::RequestAppClose(common::u64 app_id,
                                                          common::u64 window_id,
                                                          common::u32 reason) {
  if (!client_messenger_) {
    return common::Status(common::ErrorCode::kBadState,
                          "RequestAppClose: messenger is not ready");
  }
  return client_messenger_->RequestAppClose(app_id, window_id, reason);
}

bool RuntimeInteractionService::BeginDrag(common::Point position) {
  const auto target = pointer_target_resolver_.Resolve(position);
  if (!target.has_value() || !target->in_title_bar || target->in_close_button ||
      target->in_minimize_button) {
    return false;
  }

  if (window_manager_ && compositor_) {
    (void)FocusWindowAndMarkDamage(target->window_id);
  }
  dragging_window_id_ = target->window_id;
  drag_offset_x_ = position.x - target->window_bounds.x;
  drag_offset_y_ = position.y - target->window_bounds.y;
  return true;
}

void RuntimeInteractionService::EndDrag() {
  dragging_window_id_.reset();
}

void RuntimeInteractionService::NotifyWindowDestroyed(common::u64 window_id) {
  if (dragging_window_id_.has_value() && *dragging_window_id_ == window_id) {
    dragging_window_id_.reset();
  }
}

common::Status RuntimeInteractionService::UpdateDraggedWindow(common::Point position) {
  if (!window_manager_ || !compositor_ || !dragging_window_id_.has_value()) {
    return common::Status::Ok();
  }

  const auto snapshot = window_manager_->GetWindow(*dragging_window_id_);
  if (!snapshot.has_value()) {
    dragging_window_id_.reset();
    return common::Status::Ok();
  }

  const common::Rect old_window = snapshot->bounds;
  common::Rect next_window = old_window;
  next_window.x = position.x - drag_offset_x_;
  next_window.y = position.y - drag_offset_y_;

  if (next_window.x == old_window.x && next_window.y == old_window.y) {
    return common::Status::Ok();
  }

  const common::Status move_status = window_manager_->MoveWindow(
      snapshot->window_id, {.x = next_window.x, .y = next_window.y});
  if (!move_status.ok()) {
    return move_status;
  }

  common::RectList damage{UnionRect(old_window, next_window)};
  return compositor_->MarkDamage(snapshot->window_id, damage);
}

common::Status RuntimeInteractionService::DispatchPointerButton(common::Point pointer,
                                                                bool pressed) {
  const auto target = pointer_target_resolver_.Resolve(pointer);
  if (!target.has_value()) {
    return common::Status::Ok();
  }

  if (pressed && target->in_close_button) {
    return RequestAppClose(target->app_id,
                           target->window_id,
                           static_cast<common::u32>(ipc::v1::CloseReason::kUserRequested));
  }

  if (pressed && target->in_minimize_button) {
    const common::Status status = ToggleWindowMinimizedAndMarkDamage(target->window_id);
    if (!status.ok()) {
      return status;
    }
    return BroadcastTaskbarState();
  }

  if (pressed && taskbar_enabled_ && target->minimized && target->in_title_bar) {
    const common::Status status = RestoreWindowAndMarkDamage(target->window_id);
    if (!status.ok()) {
      return status;
    }
    return BroadcastTaskbarState();
  }

  const common::Status focus_status = FocusWindowAndMarkDamage(target->window_id);
  if (!focus_status.ok()) {
    return focus_status;
  }

  if (!target->in_client) {
    return common::Status::Ok();
  }

  const ipc::v1::InputEvent event = BuildPointerButtonEvent(*target, pressed);
  if (!client_messenger_) {
    return common::Status(common::ErrorCode::kBadState,
                          "DispatchPointerButton: messenger is not ready");
  }
  return client_messenger_->SendInputEventToApp(target->app_id, event);
}

common::Status RuntimeInteractionService::DispatchPointerMove(common::Point pointer) {
  if (dragging_window_id_.has_value()) {
    return UpdateDraggedWindow(pointer);
  }

  const auto target = pointer_target_resolver_.Resolve(pointer);
  if (!target.has_value() || !target->in_client) {
    return common::Status::Ok();
  }

  if ((target->window_flags &
       (common::kWindowFlagDesktop | common::kWindowFlagTaskbar)) != 0U) {
    return common::Status::Ok();
  }

  if (last_pointer_move_.has_value() &&
      last_pointer_move_->window_id == target->window_id &&
      last_pointer_move_->local_x == target->client_local.x &&
      last_pointer_move_->local_y == target->client_local.y) {
    return common::Status::Ok();
  }

  const ipc::v1::InputEvent event = BuildPointerMoveEvent(*target);
  if (!client_messenger_) {
    return common::Status(common::ErrorCode::kBadState,
                          "DispatchPointerMove: messenger is not ready");
  }
  const common::Status send_status =
      client_messenger_->SendInputEventToApp(target->app_id, event);
  if (send_status.ok()) {
    last_pointer_move_ = event;
  }
  return send_status;
}

common::Status RuntimeInteractionService::DispatchKeyEvent(
    const backend::InputEvent& key_event) {
  if (!window_manager_) {
    return common::Status::Ok();
  }

  const auto focused = window_manager_->FocusedWindow();
  if (!focused.has_value()) {
    return common::Status::Ok();
  }

  const auto snapshot = window_manager_->GetWindow(*focused);
  if (!snapshot.has_value()) {
    return common::Status::Ok();
  }

  const ipc::v1::InputEvent event = BuildKeyEvent(snapshot->window_id, key_event);
  if (!client_messenger_) {
    return common::Status(common::ErrorCode::kBadState,
                          "DispatchKeyEvent: messenger is not ready");
  }
  return client_messenger_->SendInputEventToApp(snapshot->app_id, event);
}

} // namespace rgui::server
