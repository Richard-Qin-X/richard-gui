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

#ifndef RGUI_SERVER_BOOTSTRAP_IPC_RUNTIME_UTILS_H_
#define RGUI_SERVER_BOOTSTRAP_IPC_RUNTIME_UTILS_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "rgui/common/status.h"
#include "rgui/ipc/protocol_v1.h"

namespace rgui::server {

common::Status StatusFromErrno(const char* op);
common::Status SetNonBlocking(int fd);
common::Status SendAll(int fd, const void* data, std::size_t size);
common::Status SendFrame(int fd, ipc::v1::MessageType type,
                         const std::vector<std::uint8_t>& payload);
common::Status SendFrameWithFd(int fd,
                               ipc::v1::MessageType type,
                               const std::vector<std::uint8_t>& payload,
                               int fd_to_send);
common::Status CreateUnixServerSocket(std::string_view socket_path,
                                      int backlog,
                                      int* out_listen_fd,
                                      std::string* out_bound_path);

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_IPC_RUNTIME_UTILS_H_
