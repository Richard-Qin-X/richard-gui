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

#ifndef RGUI_SERVER_BOOTSTRAP_CLIENT_CONNECTION_H_
#define RGUI_SERVER_BOOTSTRAP_CLIENT_CONNECTION_H_

#include <chrono>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "rgui/common/status.h"
#include "rgui/common/types.h"
#include "rgui/platform/shared_memory.h"

namespace rgui::server {

struct ClientWindowShmBinding {
  std::unique_ptr<platform::ISharedMemory> shm;
  common::u64 bytes = 0;
};

struct ClientConnection {
  int fd = -1;
  common::u64 app_id = 0;
  bool is_taskbar = false;
  std::vector<common::u64> window_ids;
  std::unordered_map<common::u64, ClientWindowShmBinding> window_shm_bindings;
  std::vector<std::uint8_t> rx_buffer;
  std::vector<int> received_fds;
  std::chrono::steady_clock::time_point last_rx_time{};
  std::chrono::steady_clock::time_point last_ping_time{};
  bool ping_outstanding = false;
  bool close_request_sent = false;
};

ClientConnection MakeClientConnection(int client_fd,
                                      std::chrono::steady_clock::time_point now);

common::Status ReceiveClientDataNonBlocking(ClientConnection* client,
                                            bool* out_peer_closed);

void CloseReceivedFds(ClientConnection* client);
void ReleaseWindowShmBinding(ClientConnection* client, common::u64 window_id);
void ReleaseAllWindowShmBindings(ClientConnection* client);

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_CLIENT_CONNECTION_H_
