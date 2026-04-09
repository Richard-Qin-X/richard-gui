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

#include "client_message_handlers.h"

#include <cstring>

#include "runtime_interaction_service.h"
#include "rgui/common/window_flags.h"

namespace rgui::server {

common::Status HandleClientControlMessage(
    ClientConnection* client,
    ipc::v1::MessageType type,
    const std::vector<std::uint8_t>& payload,
    const ClientMessageDispatchContext& context,
    bool* handled) {
  if (handled == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "HandleClientControlMessage: handled is null");
  }
  *handled = false;

  if (type == ipc::v1::MessageType::kHeartbeatReq) {
    *handled = true;
    if (payload.size() != sizeof(ipc::v1::HeartbeatReq)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HEARTBEAT_REQ payload size mismatch");
    }
    return common::Status::Ok();
  }

  if (type == ipc::v1::MessageType::kPongReq) {
    *handled = true;
    if (payload.size() != sizeof(ipc::v1::PongReq)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "PONG_REQ payload size mismatch");
    }
    return common::Status::Ok();
  }

  if (type == ipc::v1::MessageType::kCloseAckReq) {
    *handled = true;
    if (payload.size() != sizeof(ipc::v1::CloseAckReq)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "CLOSE_ACK_REQ payload size mismatch");
    }

    ipc::v1::CloseAckReq req{};
    std::memcpy(&req, payload.data(), sizeof(req));
    if (req.window_id == 0) {
      return common::Status::Ok();
    }

    const common::Status destroy_status =
        context.interaction_service->DestroyClientWindow(*client, req.window_id);
    if (!destroy_status.ok()) {
      return destroy_status;
    }

    return context.interaction_service->BroadcastTaskbarState();
  }

  if (type == ipc::v1::MessageType::kTaskbarRegisterReq) {
    *handled = true;
    client->is_taskbar = true;
    return context.interaction_service->SendTaskbarStateToClient(*client);
  }

  if (type == ipc::v1::MessageType::kTaskbarActionReq) {
    *handled = true;
    if (!client->is_taskbar) {
      return common::Status(common::ErrorCode::kPermissionDenied,
                            "TASKBAR_ACTION_REQ requires taskbar registration");
    }
    if (payload.size() != sizeof(ipc::v1::TaskbarActionReq)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "TASKBAR_ACTION_REQ payload size mismatch");
    }

    ipc::v1::TaskbarActionReq req{};
    std::memcpy(&req, payload.data(), sizeof(req));
    auto snapshot = context.window_manager->GetWindow(req.window_id);
    if (!snapshot.has_value()) {
      return common::Status(common::ErrorCode::kNotFound,
                            "TASKBAR_ACTION_REQ unknown window id");
    }
    if ((snapshot->flags & (common::kWindowFlagDesktop | common::kWindowFlagTaskbar)) != 0U) {
      return common::Status::Ok();
    }

    common::Status action_status = common::Status::Ok();
    if (req.action == ipc::v1::TaskbarActionType::kToggleMinimize) {
      action_status =
          context.interaction_service->ToggleWindowMinimizedAndMarkDamage(req.window_id);
    } else {
      action_status = context.interaction_service->RestoreWindowAndMarkDamage(req.window_id);
      if (action_status.ok()) {
        action_status = context.interaction_service->FocusWindowAndMarkDamage(req.window_id);
      }
    }
    if (!action_status.ok()) {
      return action_status;
    }

    return context.interaction_service->BroadcastTaskbarState();
  }

  return common::Status::Ok();
}

} // namespace rgui::server
