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

#include "ipc_runtime_utils.h"

#include <cerrno>
#include <cstring>
#include <string>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace rgui::server {

common::Status StatusFromErrno(const char* op) {
  std::string message(op);
  message.append(": ");
  message.append(std::strerror(errno));
  return common::Status(common::ErrorCode::kInternal, message);
}

common::Status SetNonBlocking(int fd) {
  const int flags = ::fcntl(fd, F_GETFL, 0);
  if (flags < 0) {
    return StatusFromErrno("fcntl(F_GETFL) failed");
  }
  if (::fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0) {
    return StatusFromErrno("fcntl(F_SETFL) failed");
  }
  return common::Status::Ok();
}

common::Status SendAll(int fd, const void* data, std::size_t size) {
  const auto* ptr = static_cast<const std::uint8_t*>(data);
  std::size_t sent = 0;
  while (sent < size) {
    const ssize_t n = ::send(fd, ptr + sent, size - sent, MSG_NOSIGNAL);
    if (n > 0) {
      sent += static_cast<std::size_t>(n);
      continue;
    }
    if (n < 0 && errno == EINTR) {
      continue;
    }
    return StatusFromErrno("send failed");
  }
  return common::Status::Ok();
}

common::Status SendFrame(int fd, ipc::v1::MessageType type,
                         const std::vector<std::uint8_t>& payload) {
  ipc::v1::MessageHeader header{};
  header.type = static_cast<common::u16>(type);
  header.payload_size = static_cast<common::u32>(payload.size());
  common::Status status = SendAll(fd, &header, sizeof(header));
  if (!status.ok()) {
    return status;
  }
  if (payload.empty()) {
    return common::Status::Ok();
  }
  return SendAll(fd, payload.data(), payload.size());
}

common::Status SendFrameWithFd(int fd,
                               ipc::v1::MessageType type,
                               const std::vector<std::uint8_t>& payload,
                               int fd_to_send) {
  if (fd_to_send < 0) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "SendFrameWithFd: invalid fd");
  }

  ipc::v1::MessageHeader header{};
  header.type = static_cast<common::u16>(type);
  header.payload_size = static_cast<common::u32>(payload.size());

  iovec iov[2]{};
  iov[0].iov_base = &header;
  iov[0].iov_len = sizeof(header);
  iov[1].iov_base = const_cast<std::uint8_t*>(payload.data());
  iov[1].iov_len = payload.size();

  char control[CMSG_SPACE(sizeof(int))]{};
  msghdr msg{};
  msg.msg_iov = iov;
  msg.msg_iovlen = 2;
  msg.msg_control = control;
  msg.msg_controllen = sizeof(control);

  cmsghdr* cmsg = CMSG_FIRSTHDR(&msg);
  cmsg->cmsg_level = SOL_SOCKET;
  cmsg->cmsg_type = SCM_RIGHTS;
  cmsg->cmsg_len = CMSG_LEN(sizeof(int));
  std::memcpy(CMSG_DATA(cmsg), &fd_to_send, sizeof(int));
  msg.msg_controllen = cmsg->cmsg_len;

  while (true) {
    const ssize_t n = ::sendmsg(fd, &msg, MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n < 0) {
      return StatusFromErrno("sendmsg(SCM_RIGHTS) failed");
    }
    const std::size_t expected = sizeof(header) + payload.size();
    if (static_cast<std::size_t>(n) != expected) {
      return common::Status(common::ErrorCode::kInternal,
                            "SendFrameWithFd: partial frame send is not supported");
    }
    return common::Status::Ok();
  }
}

common::Status CreateUnixServerSocket(std::string_view socket_path,
                                      int backlog,
                                      int* out_listen_fd,
                                      std::string* out_bound_path) {
  if (out_listen_fd == nullptr || out_bound_path == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "CreateUnixServerSocket: output parameter is null");
  }
  if (socket_path.empty()) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "CreateUnixServerSocket: socket path must be non-empty");
  }
  if (backlog <= 0) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "CreateUnixServerSocket: backlog must be positive");
  }
  if (socket_path.size() >= sizeof(sockaddr_un::sun_path)) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "CreateUnixServerSocket: socket path too long");
  }

  const int listen_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (listen_fd < 0) {
    return StatusFromErrno("socket failed");
  }

  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::strncpy(addr.sun_path, std::string(socket_path).c_str(), sizeof(addr.sun_path) - 1);
  (void)::unlink(addr.sun_path);

  if (::bind(listen_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    const common::Status status = StatusFromErrno("bind failed");
    (void)::close(listen_fd);
    return status;
  }
  if (::listen(listen_fd, backlog) != 0) {
    const common::Status status = StatusFromErrno("listen failed");
    (void)::close(listen_fd);
    (void)::unlink(addr.sun_path);
    return status;
  }

  const common::Status nonblocking_status = SetNonBlocking(listen_fd);
  if (!nonblocking_status.ok()) {
    (void)::close(listen_fd);
    (void)::unlink(addr.sun_path);
    return nonblocking_status;
  }

  *out_listen_fd = listen_fd;
  *out_bound_path = std::string(socket_path);
  return common::Status::Ok();
}

} // namespace rgui::server
