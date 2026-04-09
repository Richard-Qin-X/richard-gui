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

#ifndef RGUI_PLATFORM_PUBLIC_UNIX_SOCKET_CHANNEL_H_
#define RGUI_PLATFORM_PUBLIC_UNIX_SOCKET_CHANNEL_H_

#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>

#include "rgui/common/status.h"

namespace rgui::platform {

class IUnixSocketChannel {
public:
  virtual ~IUnixSocketChannel() = default;

  virtual common::Status Bind(std::string_view path) = 0;
  virtual common::Status Listen(int backlog) = 0;
  virtual std::optional<int> Accept() = 0;

  virtual common::Status Connect(std::string_view path) = 0;
  virtual common::Status Send(const void* data, std::size_t size) = 0;
  virtual common::Status Recv(void* data, std::size_t size, std::size_t* bytes_read) = 0;

  virtual common::Status SendFd(int fd_to_send) = 0;
  virtual std::optional<int> RecvFd() = 0;

  virtual int NativeFd() const = 0;
  virtual void Close() = 0;
};

std::unique_ptr<IUnixSocketChannel> CreateUnixSocketChannel();

} // namespace rgui::platform

#endif // RGUI_PLATFORM_PUBLIC_UNIX_SOCKET_CHANNEL_H_
