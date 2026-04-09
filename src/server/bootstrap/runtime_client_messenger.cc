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

#include "runtime_client_messenger.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <vector>

#include "ipc_runtime_utils.h"
#include "rgui/common/window_flags.h"

namespace rgui::server {

RuntimeClientMessenger::RuntimeClientMessenger(const Config& config)
    : window_manager_(config.window_manager), clients_(config.clients) {}

common::Status RuntimeClientMessenger::SendTaskbarStateToClient(
    const ClientConnection& client) const {
  if (!client.is_taskbar) {
    return common::Status::Ok();
  }
  if (window_manager_ == nullptr) {
    return common::Status(common::ErrorCode::kBadState,
                          "SendTaskbarStateToClient: window manager is not ready");
  }

  const std::vector<WindowSnapshot> windows = window_manager_->ListWindows();
  std::vector<ipc::v1::TaskbarWindowEntry> entries;
  entries.reserve(std::min<std::size_t>(windows.size(), ipc::v1::kMaxTaskbarWindows));
  for (const WindowSnapshot& window : windows) {
    if (window.app_id == client.app_id) {
      continue;
    }
    if ((window.flags & (common::kWindowFlagDesktop | common::kWindowFlagTaskbar)) != 0U) {
      continue;
    }
    if (entries.size() >= ipc::v1::kMaxTaskbarWindows) {
      break;
    }

    ipc::v1::TaskbarWindowEntry entry{};
    entry.window_id = window.window_id;
    if (window.focused) {
      entry.flags |= ipc::v1::kTaskbarWindowFocused;
    }
    if (window.minimized) {
      entry.flags |= ipc::v1::kTaskbarWindowMinimized;
    }
    const std::size_t title_len = std::min(window.title.size(), entry.title.size() - 1U);
    if (title_len > 0U) {
      std::memcpy(entry.title.data(), window.title.data(), title_len);
    }
    entries.push_back(entry);
  }

  ipc::v1::TaskbarStateEvent state{};
  state.window_count = static_cast<common::u32>(entries.size());
  const std::size_t payload_size =
      sizeof(state) + entries.size() * sizeof(ipc::v1::TaskbarWindowEntry);
  std::vector<std::uint8_t> payload(payload_size, 0);
  std::memcpy(payload.data(), &state, sizeof(state));
  if (!entries.empty()) {
    std::memcpy(payload.data() + sizeof(state),
                entries.data(),
                entries.size() * sizeof(ipc::v1::TaskbarWindowEntry));
  }
  return SendFrame(client.fd, ipc::v1::MessageType::kTaskbarStateEvent, payload);
}

common::Status RuntimeClientMessenger::BroadcastTaskbarState() const {
  if (clients_ == nullptr) {
    return common::Status::Ok();
  }

  for (const ClientConnection& client : *clients_) {
    if (!client.is_taskbar) {
      continue;
    }
    const common::Status status = SendTaskbarStateToClient(client);
    if (!status.ok()) {
      return status;
    }
  }
  return common::Status::Ok();
}

common::Status RuntimeClientMessenger::SendInputEventToApp(
    common::u64 app_id, const ipc::v1::InputEvent& event) const {
  if (clients_ == nullptr) {
    return common::Status::Ok();
  }

  std::vector<std::uint8_t> payload(sizeof(event), 0);
  std::memcpy(payload.data(), &event, sizeof(event));

  for (ClientConnection& client : *clients_) {
    if (client.app_id == app_id) {
      return SendFrame(client.fd, ipc::v1::MessageType::kInputEvent, payload);
    }
  }
  return common::Status::Ok();
}

common::Status RuntimeClientMessenger::RequestAppClose(common::u64 app_id,
                                                        common::u64 window_id,
                                                        common::u32 reason) const {
  if (clients_ == nullptr) {
    return common::Status::Ok();
  }

  ipc::v1::CloseRequestEvent close_evt{};
  close_evt.window_id = window_id;
  close_evt.reason = reason;

  std::vector<std::uint8_t> payload(sizeof(close_evt), 0);
  std::memcpy(payload.data(), &close_evt, sizeof(close_evt));

  for (ClientConnection& client : *clients_) {
    if (client.app_id == app_id) {
      return SendFrame(client.fd, ipc::v1::MessageType::kCloseRequestEvent, payload);
    }
  }
  return common::Status::Ok();
}

} // namespace rgui::server
