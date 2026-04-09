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

#include "client_message_dispatch.h"

#include <cstring>
#include <string>
#include <vector>

#include "client_message_handlers.h"
#include "ipc_runtime_utils.h"

namespace rgui::server {

common::Status DispatchClientMessage(ClientConnection* client,
                                     ipc::v1::MessageType type,
                                     const std::vector<std::uint8_t>& payload,
                                     const ClientMessageDispatchContext& context) {
  if (client == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "DispatchClientMessage: client is null");
  }
  if (context.window_manager == nullptr || context.compositor == nullptr ||
      context.session_registry == nullptr || context.resource_limiter == nullptr ||
      context.interaction_service == nullptr) {
    return common::Status(common::ErrorCode::kBadState,
                          "DispatchClientMessage: runtime services are not ready");
  }

  if (type == ipc::v1::MessageType::kHelloReq) {
    if (payload.size() != sizeof(ipc::v1::HelloReq)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HELLO_REQ payload size mismatch");
    }
    if (client->app_id == 0) {
      ipc::v1::HelloReq req{};
      std::memcpy(&req, payload.data(), sizeof(req));
      SessionInfo info{};
      info.app_id = 0;
      info.app_name =
          std::string(req.app_name.data(), strnlen(req.app_name.data(), req.app_name.size()));
      client->app_id = context.session_registry->AddSession(info);
    }
    ipc::v1::HelloAck ack{};
    ack.app_id = client->app_id;
    std::vector<std::uint8_t> ack_payload(sizeof(ack), 0);
    std::memcpy(ack_payload.data(), &ack, sizeof(ack));
    return SendFrame(client->fd, ipc::v1::MessageType::kHelloAck, ack_payload);
  }

  if (client->app_id == 0) {
    return common::Status(common::ErrorCode::kPermissionDenied,
                          "client has not completed HELLO");
  }

  bool handled = false;

  common::Status status =
      HandleClientControlMessage(client, type, payload, context, &handled);
  if (!status.ok()) {
    return status;
  }
  if (handled) {
    return common::Status::Ok();
  }

  status = HandleClientWindowMessage(client, type, payload, context, &handled);
  if (!status.ok()) {
    return status;
  }
  if (handled) {
    return common::Status::Ok();
  }

  status = HandleClientSurfaceMessage(client, type, payload, context, &handled);
  if (!status.ok()) {
    return status;
  }
  if (handled) {
    return common::Status::Ok();
  }

  return common::Status::Ok();
}

} // namespace rgui::server
