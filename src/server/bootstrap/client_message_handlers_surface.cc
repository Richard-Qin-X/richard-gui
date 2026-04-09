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

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "ipc_runtime_utils.h"
#include "runtime_interaction_service.h"

namespace rgui::server {

common::Status HandleClientSurfaceMessage(
    ClientConnection* client,
    ipc::v1::MessageType type,
    const std::vector<std::uint8_t>& payload,
    const ClientMessageDispatchContext& context,
    bool* handled) {
  if (handled == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "HandleClientSurfaceMessage: handled is null");
  }
  *handled = false;

  if (type != ipc::v1::MessageType::kCommitSurfaceReq) {
    return common::Status::Ok();
  }
  *handled = true;

  if (!context.resource_limiter->TryConsumeMessage(client->app_id).ok()) {
    return common::Status(common::ErrorCode::kResourceExhausted,
                          "HandleClientMessage: app message rate exceeded");
  }

  if (payload.size() < sizeof(ipc::v1::CommitSurfaceReq)) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "COMMIT_SURFACE_REQ payload too small");
  }

  ipc::v1::CommitSurfaceReq req{};
  std::memcpy(&req, payload.data(), sizeof(req));
  if (req.rect_count > ipc::v1::kMaxDamageRects) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "COMMIT_SURFACE_REQ too many damage rects");
  }

  const std::size_t rect_bytes =
      static_cast<std::size_t>(req.rect_count) * sizeof(common::Rect);
  const std::size_t expected_size = sizeof(req) + rect_bytes;
  if (payload.size() != expected_size) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "COMMIT_SURFACE_REQ payload size mismatch");
  }

  const auto shm_it = client->window_shm_bindings.find(req.window_id);
  if (shm_it == client->window_shm_bindings.end() ||
      shm_it->second.shm == nullptr ||
      shm_it->second.shm->Data() == nullptr ||
      shm_it->second.bytes == 0U) {
    return common::Status(common::ErrorCode::kBadState,
                          "COMMIT_SURFACE_REQ missing window shared memory binding");
  }

  common::RectList local_damage;
  local_damage.resize(req.rect_count);
  if (req.rect_count > 0U) {
    const std::uint8_t* rect_ptr = payload.data() + sizeof(req);
    std::memcpy(local_damage.data(), rect_ptr, rect_bytes);
  }

  if (context.window_manager->ListWindows().size() > 1U) {
    const auto surface_desc = context.window_manager->GetWindowSurfaceDesc(req.window_id);
    if (!surface_desc.has_value()) {
      return common::Status(common::ErrorCode::kNotFound,
                            "COMMIT_SURFACE_REQ missing surface desc");
    }
    local_damage.clear();
    local_damage.push_back(
        common::Rect{.x = 0,
                     .y = 0,
                     .width = surface_desc->width,
                     .height = surface_desc->height});
  }

  const common::Status commit_status = context.window_manager->CommitWindowSurface(
      req.window_id, nullptr, 0U, local_damage);
  if (!commit_status.ok()) {
    return commit_status;
  }

  auto snapshot = context.window_manager->GetWindow(req.window_id);
  if (!snapshot.has_value()) {
    return common::Status(common::ErrorCode::kNotFound,
                          "COMMIT_SURFACE_REQ unknown window id");
  }

  const common::RectList consumed_damage =
      context.window_manager->ConsumeWindowSurfaceDamage(req.window_id);
  common::RectList screen_damage;
  screen_damage.reserve(consumed_damage.size());
  for (const common::Rect& rect : consumed_damage) {
    screen_damage.push_back(
        context.interaction_service->LocalSurfaceRectToScreen(snapshot->bounds, rect));
  }
  return context.compositor->MarkDamage(req.window_id, screen_damage);
}

} // namespace rgui::server
