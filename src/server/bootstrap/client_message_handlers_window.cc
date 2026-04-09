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

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <unistd.h>

#include "ipc_runtime_utils.h"
#include "runtime_interaction_service.h"
#include "rgui/platform/shared_memory.h"

namespace rgui::server {

namespace {

bool IsWindowMessage(ipc::v1::MessageType type) {
  return type == ipc::v1::MessageType::kCreateWindowReq ||
         type == ipc::v1::MessageType::kSetTitleReq ||
         type == ipc::v1::MessageType::kResizeWindowReq ||
         type == ipc::v1::MessageType::kDestroyWindowReq;
}

std::atomic<common::u64> g_window_shm_nonce{0};

common::u64 SurfaceBytes(const WindowSurfaceDesc& desc) {
  return static_cast<common::u64>(desc.stride_bytes) * static_cast<common::u64>(desc.height);
}

std::string BuildWindowShmName(common::u64 window_id) {
  const common::u64 nonce = g_window_shm_nonce.fetch_add(1);
  return "rgui-win-" + std::to_string(static_cast<unsigned long>(::getpid())) +
         "-" + std::to_string(window_id) + "-" + std::to_string(nonce);
}

common::Status CreateOrReplaceWindowShmBinding(ClientConnection* client,
                                               common::u64 window_id,
                                               const WindowSurfaceDesc& desc,
                                               IWindowManager* window_manager) {
  if (client == nullptr || window_manager == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "CreateOrReplaceWindowShmBinding: null dependency");
  }

  const common::u64 shm_bytes = SurfaceBytes(desc);
  if (shm_bytes == 0U) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "CreateOrReplaceWindowShmBinding: zero shm bytes");
  }

  std::unique_ptr<platform::ISharedMemory> shm = platform::CreateSharedMemory();
  if (!shm) {
    return common::Status(common::ErrorCode::kInternal,
                          "CreateOrReplaceWindowShmBinding: shared memory backend unavailable");
  }

  common::Status status = shm->Create(BuildWindowShmName(window_id), shm_bytes);
  if (!status.ok()) {
    return status;
  }

  status = shm->Map();
  if (!status.ok()) {
    shm->Close();
    return status;
  }

  status = window_manager->BindWindowSurfaceMemory(window_id, shm->Data(), static_cast<std::size_t>(shm_bytes));
  if (!status.ok()) {
    shm->Close();
    return status;
  }

  ClientWindowShmBinding binding{};
  binding.bytes = shm_bytes;
  binding.shm = std::move(shm);

  ReleaseWindowShmBinding(client, window_id);
  client->window_shm_bindings[window_id] = std::move(binding);
  return common::Status::Ok();
}

common::Status SendCreateWindowAckWithFd(const ClientConnection& client,
                                         common::u64 window_id,
                                         const WindowSurfaceDesc& desc,
                                         common::u64 shm_size,
                                         int shm_fd) {
  ipc::v1::CreateWindowAck ack{};
  ack.window_id = window_id;
  ack.width = desc.width;
  ack.height = desc.height;
  ack.stride_bytes = desc.stride_bytes;
  ack.shm_fd = -1;
  ack.shm_size = shm_size;

  std::vector<std::uint8_t> payload(sizeof(ack), 0);
  std::memcpy(payload.data(), &ack, sizeof(ack));
  return SendFrameWithFd(client.fd, ipc::v1::MessageType::kCreateWindowAck, payload, shm_fd);
}

common::Status SendResizeWindowEventWithFd(const ClientConnection& client,
                                           common::u64 window_id,
                                           const WindowSurfaceDesc& desc,
                                           common::u64 shm_size,
                                           int shm_fd) {
  ipc::v1::ResizeWindowEvt evt{};
  evt.window_id = window_id;
  evt.width = desc.width;
  evt.height = desc.height;
  evt.stride_bytes = desc.stride_bytes;
  evt.shm_fd = -1;
  evt.shm_size = shm_size;

  std::vector<std::uint8_t> payload(sizeof(evt), 0);
  std::memcpy(payload.data(), &evt, sizeof(evt));
  return SendFrameWithFd(client.fd, ipc::v1::MessageType::kResizeWindowEvt, payload, shm_fd);
}

} // namespace

common::Status HandleClientWindowMessage(
    ClientConnection* client,
    ipc::v1::MessageType type,
    const std::vector<std::uint8_t>& payload,
    const ClientMessageDispatchContext& context,
    bool* handled) {
  if (handled == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "HandleClientWindowMessage: handled is null");
  }
  *handled = false;

  if (!IsWindowMessage(type)) {
    return common::Status::Ok();
  }
  *handled = true;

  if (!context.resource_limiter->TryConsumeMessage(client->app_id).ok()) {
    return common::Status(common::ErrorCode::kResourceExhausted,
                          "HandleClientMessage: app message rate exceeded");
  }

  if (type == ipc::v1::MessageType::kCreateWindowReq) {
    if (payload.size() != sizeof(ipc::v1::CreateWindowReq)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "CREATE_WINDOW_REQ payload size mismatch");
    }

    ipc::v1::CreateWindowReq req{};
    std::memcpy(&req, payload.data(), sizeof(req));
    if (req.width == 0U || req.height == 0U) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "CREATE_WINDOW_REQ invalid size");
    }

    WindowCreateOptions options{};
    options.bounds =
        common::Rect{.x = req.x, .y = req.y, .width = req.width, .height = req.height};
    options.flags = req.flags;

    const common::Status quota_status =
        context.resource_limiter->TryConsumeWindow(client->app_id);
    if (!quota_status.ok()) {
      return quota_status;
    }

    const common::u64 window_id =
        context.window_manager->CreateWindow(client->app_id, options);
    if (window_id == 0) {
      context.resource_limiter->ReleaseWindow(client->app_id);
      return common::Status(common::ErrorCode::kInternal,
                            "CREATE_WINDOW_REQ failed to create window");
    }

    WindowSurfaceDesc desc{};
    desc.width = req.width;
    desc.height = req.height;
    desc.stride_bytes = req.width * 4U;
    desc.format = common::PixelFormat::kArgb8888;
    const common::Status surface_status =
        context.window_manager->ConfigureWindowSurface(window_id, desc);
    if (!surface_status.ok()) {
      (void)context.window_manager->DestroyWindow(window_id);
      context.resource_limiter->ReleaseWindow(client->app_id);
      return surface_status;
    }

    const common::u64 shm_bytes = SurfaceBytes(desc);
    const common::Status shm_quota_status =
        context.resource_limiter->TryConsumeShmBytes(client->app_id, shm_bytes);
    if (!shm_quota_status.ok()) {
      (void)context.window_manager->DestroyWindow(window_id);
      context.resource_limiter->ReleaseWindow(client->app_id);
      return shm_quota_status;
    }

    const common::Status shm_bind_status =
        CreateOrReplaceWindowShmBinding(client, window_id, desc, context.window_manager);
    if (!shm_bind_status.ok()) {
      context.resource_limiter->ReleaseShmBytes(client->app_id, shm_bytes);
      (void)context.window_manager->DestroyWindow(window_id);
      context.resource_limiter->ReleaseWindow(client->app_id);
      return shm_bind_status;
    }

    const common::Status focus_status =
        context.interaction_service->FocusWindowAndMarkDamage(window_id);
    if (!focus_status.ok()) {
      ReleaseWindowShmBinding(client, window_id);
      context.resource_limiter->ReleaseShmBytes(client->app_id, shm_bytes);
      (void)context.window_manager->DestroyWindow(window_id);
      context.resource_limiter->ReleaseWindow(client->app_id);
      return focus_status;
    }

    client->window_ids.push_back(window_id);

    const auto binding_it = client->window_shm_bindings.find(window_id);
    if (binding_it == client->window_shm_bindings.end() ||
        binding_it->second.shm == nullptr ||
        binding_it->second.shm->NativeFd() < 0) {
      client->window_ids.erase(
          std::remove(client->window_ids.begin(), client->window_ids.end(), window_id),
          client->window_ids.end());
      ReleaseWindowShmBinding(client, window_id);
      context.resource_limiter->ReleaseShmBytes(client->app_id, shm_bytes);
      (void)context.window_manager->DestroyWindow(window_id);
      context.resource_limiter->ReleaseWindow(client->app_id);
      return common::Status(common::ErrorCode::kInternal,
                            "CREATE_WINDOW_REQ missing window shm binding");
    }

    const common::Status ack_status = SendCreateWindowAckWithFd(*client,
                                                                 window_id,
                                                                 desc,
                                                                 binding_it->second.bytes,
                                                                 binding_it->second.shm->NativeFd());
    if (!ack_status.ok()) {
      client->window_ids.erase(
          std::remove(client->window_ids.begin(), client->window_ids.end(), window_id),
          client->window_ids.end());
      ReleaseWindowShmBinding(client, window_id);
      context.resource_limiter->ReleaseShmBytes(client->app_id, shm_bytes);
      (void)context.window_manager->DestroyWindow(window_id);
      context.resource_limiter->ReleaseWindow(client->app_id);
      return ack_status;
    }

    return context.interaction_service->BroadcastTaskbarState();
  }

  if (type == ipc::v1::MessageType::kSetTitleReq) {
    if (payload.size() != sizeof(ipc::v1::SetTitleReq)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "SET_TITLE_REQ payload size mismatch");
    }

    ipc::v1::SetTitleReq req{};
    std::memcpy(&req, payload.data(), sizeof(req));
    const std::string_view title(req.title.data());
    const common::Status content_status =
        context.window_manager->UpdateWindowContent(req.window_id, title, "", "");
    if (!content_status.ok()) {
      return content_status;
    }

    auto snapshot = context.window_manager->GetWindow(req.window_id);
    if (!snapshot.has_value()) {
      return common::Status(common::ErrorCode::kNotFound,
                            "SET_TITLE_REQ unknown window id");
    }
    const common::Status damage_status =
        context.compositor->MarkDamage(req.window_id, common::RectList{snapshot->bounds});
    if (!damage_status.ok()) {
      return damage_status;
    }

    return context.interaction_service->BroadcastTaskbarState();
  }

  if (type == ipc::v1::MessageType::kResizeWindowReq) {
    if (payload.size() != sizeof(ipc::v1::ResizeWindowReq)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "RESIZE_WINDOW_REQ payload size mismatch");
    }

    ipc::v1::ResizeWindowReq req{};
    std::memcpy(&req, payload.data(), sizeof(req));
    if (req.width == 0U || req.height == 0U) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "RESIZE_WINDOW_REQ invalid size");
    }

    auto before_snapshot = context.window_manager->GetWindow(req.window_id);
    if (!before_snapshot.has_value()) {
      return common::Status(common::ErrorCode::kNotFound,
                            "RESIZE_WINDOW_REQ unknown window id");
    }

    const common::Status resize_status = context.window_manager->ResizeWindow(
        req.window_id, common::Size{.width = req.width, .height = req.height});
    if (!resize_status.ok()) {
      return resize_status;
    }

    WindowSurfaceDesc desc{};
    desc.width = req.width;
    desc.height = req.height;
    desc.stride_bytes = req.width * 4U;
    desc.format = common::PixelFormat::kArgb8888;
    const common::Status surface_status =
        context.window_manager->ConfigureWindowSurface(req.window_id, desc);
    if (!surface_status.ok()) {
      return surface_status;
    }

    common::u64 old_bytes = 0;
    const auto old_binding_it = client->window_shm_bindings.find(req.window_id);
    if (old_binding_it != client->window_shm_bindings.end()) {
      old_bytes = old_binding_it->second.bytes;
    }

    const common::u64 new_bytes = SurfaceBytes(desc);
    if (new_bytes > old_bytes) {
      const common::Status shm_quota_status =
          context.resource_limiter->TryConsumeShmBytes(client->app_id, new_bytes - old_bytes);
      if (!shm_quota_status.ok()) {
        return shm_quota_status;
      }
    } else if (old_bytes > new_bytes) {
      context.resource_limiter->ReleaseShmBytes(client->app_id, old_bytes - new_bytes);
    }

    const common::Status shm_bind_status =
        CreateOrReplaceWindowShmBinding(client, req.window_id, desc, context.window_manager);
    if (!shm_bind_status.ok()) {
      if (new_bytes > old_bytes) {
        context.resource_limiter->ReleaseShmBytes(client->app_id, new_bytes - old_bytes);
      } else if (old_bytes > new_bytes) {
        (void)context.resource_limiter->TryConsumeShmBytes(client->app_id, old_bytes - new_bytes);
      }
      return shm_bind_status;
    }

    auto after_snapshot = context.window_manager->GetWindow(req.window_id);
    if (!after_snapshot.has_value()) {
      return common::Status(common::ErrorCode::kNotFound,
                            "RESIZE_WINDOW_REQ lost window after resize");
    }

    common::RectList damage;
    damage.push_back(before_snapshot->bounds);
    damage.push_back(after_snapshot->bounds);
    const common::Status damage_status =
        context.compositor->MarkDamage(req.window_id, damage);
    if (!damage_status.ok()) {
      return damage_status;
    }

    const auto new_binding_it = client->window_shm_bindings.find(req.window_id);
    if (new_binding_it == client->window_shm_bindings.end() ||
        new_binding_it->second.shm == nullptr ||
        new_binding_it->second.shm->NativeFd() < 0) {
      return common::Status(common::ErrorCode::kInternal,
                            "RESIZE_WINDOW_REQ missing window shm binding");
    }

    const common::Status evt_status = SendResizeWindowEventWithFd(*client,
                                                                   req.window_id,
                                                                   desc,
                                                                   new_binding_it->second.bytes,
                                                                   new_binding_it->second.shm->NativeFd());
    if (!evt_status.ok()) {
      return evt_status;
    }

    return context.interaction_service->BroadcastTaskbarState();
  }

  if (payload.size() != sizeof(ipc::v1::DestroyWindowReq)) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "DESTROY_WINDOW_REQ payload size mismatch");
  }

  ipc::v1::DestroyWindowReq req{};
  std::memcpy(&req, payload.data(), sizeof(req));

  const common::Status destroy_status =
      context.interaction_service->DestroyClientWindow(*client, req.window_id);
  if (!destroy_status.ok()) {
    return destroy_status;
  }

  return context.interaction_service->BroadcastTaskbarState();
}

} // namespace rgui::server
