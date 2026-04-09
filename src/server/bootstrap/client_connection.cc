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

#include "client_connection.h"

#include <array>
#include <cerrno>
#include <cstddef>

#include <sys/socket.h>
#include <unistd.h>

#include "ipc_runtime_utils.h"

namespace rgui::server {

ClientConnection MakeClientConnection(int client_fd,
                                      std::chrono::steady_clock::time_point now) {
  return ClientConnection{.fd = client_fd,
                          .app_id = 0,
                          .is_taskbar = false,
                          .window_ids = {},
                          .window_shm_bindings = {},
                          .rx_buffer = {},
                          .received_fds = {},
                          .last_rx_time = now,
                          .last_ping_time = now,
                          .ping_outstanding = false,
                          .close_request_sent = false};
}

common::Status ReceiveClientDataNonBlocking(ClientConnection* client,
                                            bool* out_peer_closed) {
  if (client == nullptr || out_peer_closed == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "ReceiveClientDataNonBlocking: invalid null argument");
  }

  *out_peer_closed = false;
  std::array<std::uint8_t, 4096> chunk{};
  while (true) {
    iovec iov{};
    iov.iov_base = chunk.data();
    iov.iov_len = chunk.size();

    std::array<char, CMSG_SPACE(sizeof(int))> control{};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = control.data();
    msg.msg_controllen = control.size();

    const ssize_t n = ::recvmsg(client->fd, &msg, MSG_DONTWAIT);
    if (n > 0) {
      client->rx_buffer.insert(client->rx_buffer.end(), chunk.begin(), chunk.begin() + n);

      for (cmsghdr* cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr;
           cmsg = CMSG_NXTHDR(&msg, cmsg)) {
        if (cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS) {
          continue;
        }

        const std::size_t data_bytes = cmsg->cmsg_len - CMSG_LEN(0);
        if (data_bytes < sizeof(int)) {
          continue;
        }

        const int* fds = reinterpret_cast<const int*>(CMSG_DATA(cmsg));
        const std::size_t fd_count = data_bytes / sizeof(int);
        for (std::size_t i = 0; i < fd_count; ++i) {
          if (fds[i] >= 0) {
            client->received_fds.push_back(fds[i]);
          }
        }
      }
      continue;
    }
    if (n == 0) {
      *out_peer_closed = true;
      return common::Status::Ok();
    }
    if (errno == EINTR) {
      continue;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return common::Status::Ok();
    }
    return StatusFromErrno("recvmsg failed");
  }
}

void CloseReceivedFds(ClientConnection* client) {
  if (client == nullptr) {
    return;
  }

  for (int fd : client->received_fds) {
    if (fd >= 0) {
      (void)::close(fd);
    }
  }
  client->received_fds.clear();
}

void ReleaseWindowShmBinding(ClientConnection* client, common::u64 window_id) {
  if (client == nullptr) {
    return;
  }

  const auto it = client->window_shm_bindings.find(window_id);
  if (it == client->window_shm_bindings.end()) {
    return;
  }

  if (it->second.shm) {
    it->second.shm->Close();
  }
  client->window_shm_bindings.erase(it);
}

void ReleaseAllWindowShmBindings(ClientConnection* client) {
  if (client == nullptr) {
    return;
  }

  for (auto& [window_id, binding] : client->window_shm_bindings) {
    (void)window_id;
    if (binding.shm) {
      binding.shm->Close();
    }
  }
  client->window_shm_bindings.clear();
}

} // namespace rgui::server
