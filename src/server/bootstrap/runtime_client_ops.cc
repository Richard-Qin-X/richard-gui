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

#include "runtime_client_ops.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include <sys/socket.h>
#include <unistd.h>

#include "client_liveness.h"
#include "client_message_dispatch.h"
#include "ipc_runtime_utils.h"
#include "rgui/common/runtime_paths.h"
#include "rgui/ipc/protocol_v1.h"

namespace rgui::server {

namespace {

common::Status ValidateContext(const RuntimeClientOpsContext& context) {
  if (context.listen_fd == nullptr || context.socket_path == nullptr ||
      context.clients == nullptr || context.services.session_registry == nullptr ||
      context.services.resource_limiter == nullptr ||
      context.services.window_manager == nullptr ||
      context.services.compositor == nullptr ||
      context.services.interaction_service == nullptr ||
  context.liveness_policy == nullptr || context.ipc_backlog <= 0 ||
      context.next_ping_nonce == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "RuntimeClientOps: invalid null context dependency");
  }
  return common::Status::Ok();
}

common::Status BroadcastTaskbarState(RuntimeClientOpsContext* context) {
  return context->services.interaction_service->BroadcastTaskbarState();
}

common::Status HandleClientMessage(ClientConnection& client,
                                   ipc::v1::MessageType type,
                                   const std::vector<std::uint8_t>& payload,
                                   RuntimeClientOpsContext* context) {
  ClientMessageDispatchContext dispatch_context{};
  dispatch_context.session_registry = context->services.session_registry;
  dispatch_context.resource_limiter = context->services.resource_limiter;
  dispatch_context.window_manager = context->services.window_manager;
  dispatch_context.compositor = context->services.compositor;
  dispatch_context.interaction_service = context->services.interaction_service;

  return DispatchClientMessage(&client, type, payload, dispatch_context);
}

common::Status ProcessClientBuffer(ClientConnection& client,
                                   RuntimeClientOpsContext* context) {
  while (true) {
    if (client.rx_buffer.size() < sizeof(ipc::v1::MessageHeader)) {
      return common::Status::Ok();
    }

    ipc::v1::MessageHeader header{};
    std::memcpy(&header, client.rx_buffer.data(), sizeof(header));
    if (header.magic != ipc::v1::kMagic || header.version != ipc::v1::kVersion) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "ProcessClientBuffer: bad protocol header");
    }
    if (header.payload_size > ipc::v1::kMaxPayloadBytes) {
      return common::Status(common::ErrorCode::kResourceExhausted,
                            "ProcessClientBuffer: payload too large");
    }

    const std::size_t frame_size =
        sizeof(ipc::v1::MessageHeader) + static_cast<std::size_t>(header.payload_size);
    if (client.rx_buffer.size() < frame_size) {
      return common::Status::Ok();
    }

    std::vector<std::uint8_t> payload(static_cast<std::size_t>(header.payload_size), 0);
    if (header.payload_size > 0U) {
      std::memcpy(payload.data(),
                  client.rx_buffer.data() + sizeof(ipc::v1::MessageHeader),
                  static_cast<std::size_t>(header.payload_size));
    }
    client.rx_buffer.erase(client.rx_buffer.begin(),
                           client.rx_buffer.begin() + static_cast<std::ptrdiff_t>(frame_size));

    client.last_rx_time = std::chrono::steady_clock::now();
    client.ping_outstanding = false;
    client.close_request_sent = false;

    const common::Status status =
        HandleClientMessage(client, static_cast<ipc::v1::MessageType>(header.type), payload,
                            context);
    if (!status.ok()) {
      return status;
    }
  }
}

common::Status SendCloseRequestToApp(common::u64 app_id,
                                     common::u64 window_id,
                                     common::u32 reason,
                                     RuntimeClientOpsContext* context) {
  return context->services.interaction_service->RequestAppClose(app_id, window_id, reason);
}

bool ShouldDropClientByLiveness(ClientConnection& client,
                                RuntimeClientOpsContext* context) {
  const ClientLivenessPolicy& liveness = *context->liveness_policy;
  const auto now = std::chrono::steady_clock::now();
  if (EnsureClientLivenessClock(&client, now)) {
    return false;
  }

  if (ShouldForceDropClient(client, now, liveness)) {
    return true;
  }

  if (ShouldSendCloseRequest(client, now, liveness)) {
    if (!SendCloseRequestToApp(
             client.app_id,
             0,
             static_cast<common::u32>(ipc::v1::CloseReason::kUnresponsiveClient),
             context)
             .ok()) {
      return true;
    }
    client.close_request_sent = true;
  }

  if (ShouldSendPing(client, now, liveness)) {
    ipc::v1::PingEvent ping{};
    ping.nonce = (*context->next_ping_nonce)++;
    std::vector<std::uint8_t> payload(sizeof(ping), 0);
    std::memcpy(payload.data(), &ping, sizeof(ping));
    if (!SendFrame(client.fd, ipc::v1::MessageType::kPingEvent, payload).ok()) {
      return true;
    }
    client.ping_outstanding = true;
    client.last_ping_time = now;
  }

  return false;
}

void CleanupClientWindows(ClientConnection& client, RuntimeClientOpsContext* context) {
  if (context->services.window_manager == nullptr) {
    return;
  }
  common::RectList cleanup_damage;
  cleanup_damage.reserve(client.window_ids.size());

  if (context->services.resource_limiter != nullptr) {
    for (const auto& entry : client.window_shm_bindings) {
      context->services.resource_limiter->ReleaseShmBytes(client.app_id, entry.second.bytes);
    }
    for (common::u64 window_id : client.window_ids) {
      (void)window_id;
      context->services.resource_limiter->ReleaseWindow(client.app_id);
    }
  }
  ReleaseAllWindowShmBindings(&client);

  for (common::u64 window_id : client.window_ids) {
    const auto snapshot = context->services.window_manager->GetWindow(window_id);
    if (snapshot.has_value()) {
      cleanup_damage.push_back(snapshot->bounds);
    }
    (void)context->services.window_manager->DestroyWindow(window_id);
    context->services.interaction_service->NotifyWindowDestroyed(window_id);
  }
  client.window_ids.clear();

  if (context->services.compositor != nullptr && !cleanup_damage.empty()) {
    (void)context->services.compositor->MarkDamage(0, cleanup_damage);
  }

  if (context->services.session_registry != nullptr && client.app_id != 0) {
    (void)context->services.session_registry->RemoveSession(client.app_id);
    client.app_id = 0;
  }

  if (context->services.compositor != nullptr && context->services.window_manager != nullptr) {
    (void)BroadcastTaskbarState(context);
  }
}

} // namespace

common::Status InitRuntimeIpcServer(RuntimeClientOpsContext* context) {
  if (context == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "InitRuntimeIpcServer: context is null");
  }
  const common::Status validate_status = ValidateContext(*context);
  if (!validate_status.ok()) {
    return validate_status;
  }

  *context->socket_path = common::ResolveIpcSocketPath();
  return CreateUnixServerSocket(*context->socket_path,
                                context->ipc_backlog,
                                context->listen_fd,
                                context->socket_path);
}

common::Status PumpRuntimeIpc(RuntimeClientOpsContext* context) {
  if (context == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "PumpRuntimeIpc: context is null");
  }
  const common::Status validate_status = ValidateContext(*context);
  if (!validate_status.ok()) {
    return validate_status;
  }

  if (*context->listen_fd < 0) {
    return common::Status(common::ErrorCode::kBadState,
                          "PumpRuntimeIpc: listen fd is invalid");
  }

  while (true) {
    const int client_fd = ::accept(*context->listen_fd, nullptr, nullptr);
    if (client_fd >= 0) {
      const auto now = std::chrono::steady_clock::now();
      const common::Status nonblocking_status = SetNonBlocking(client_fd);
      if (!nonblocking_status.ok()) {
        (void)::close(client_fd);
        return nonblocking_status;
      }
      context->clients->push_back(MakeClientConnection(client_fd, now));
      continue;
    }

    if (errno == EINTR) {
      continue;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      break;
    }
    return StatusFromErrno("accept failed");
  }

  std::size_t index = 0;
  while (index < context->clients->size()) {
    bool remove_client = false;
    ClientConnection& client = (*context->clients)[index];

    bool peer_closed = false;
    const common::Status recv_status =
        ReceiveClientDataNonBlocking(&client, &peer_closed);
    if (!recv_status.ok() || peer_closed) {
      remove_client = true;
    }

    if (!remove_client) {
      const common::Status process_status = ProcessClientBuffer(client, context);
      if (!process_status.ok()) {
        remove_client = true;
      }
    }

    if (!remove_client) {
      remove_client = ShouldDropClientByLiveness(client, context);
    }

    if (remove_client) {
      CleanupClientWindows(client, context);
      CloseReceivedFds(&client);
      (void)::close(client.fd);
      context->clients->erase(context->clients->begin() +
                              static_cast<std::ptrdiff_t>(index));
      continue;
    }
    ++index;
  }

  return common::Status::Ok();
}

void ShutdownRuntimeIpc(RuntimeClientOpsContext* context) {
  if (context == nullptr || context->clients == nullptr || context->listen_fd == nullptr ||
      context->socket_path == nullptr) {
    return;
  }

  for (ClientConnection& client : *context->clients) {
    if (context->services.interaction_service != nullptr &&
        context->services.window_manager != nullptr) {
      CleanupClientWindows(client, context);
    }
    CloseReceivedFds(&client);
    if (client.fd >= 0) {
      (void)::close(client.fd);
      client.fd = -1;
    }
  }
  context->clients->clear();

  if (*context->listen_fd >= 0) {
    (void)::close(*context->listen_fd);
    *context->listen_fd = -1;
  }
  if (!context->socket_path->empty()) {
    (void)::unlink(context->socket_path->c_str());
    context->socket_path->clear();
  }
}

} // namespace rgui::server
