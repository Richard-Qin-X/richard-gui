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

#include "rgui/platform/unix_socket_channel.h"

#include <cerrno>
#include <cstring>
#include <memory>
#include <string>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace rgui::platform {

namespace {

common::Status ErrorFromErrno(int err, const char* prefix) {
  using common::ErrorCode;
  ErrorCode code = ErrorCode::kInternal;

  switch (err) {
  case EINVAL:
  case ENAMETOOLONG:
    code = ErrorCode::kInvalidArgument;
    break;
  case EACCES:
  case EPERM:
    code = ErrorCode::kPermissionDenied;
    break;
  case ENOENT:
    code = ErrorCode::kNotFound;
    break;
  case EMFILE:
  case ENFILE:
  case ENOMEM:
  case ENOBUFS:
    code = ErrorCode::kResourceExhausted;
    break;
  default:
    code = ErrorCode::kInternal;
    break;
  }

  std::string message(prefix);
  message.append(": ");
  message.append(std::strerror(err));
  return common::Status(code, message);
}

class PosixUnixSocketChannel final : public IUnixSocketChannel {
public:
  ~PosixUnixSocketChannel() override {
    Close();
  }

  common::Status Bind(std::string_view path) override {
    if (path.empty()) {
      return common::Status(common::ErrorCode::kInvalidArgument, "Bind: path must be non-empty");
    }

    if (path.size() >= sizeof(sockaddr_un::sun_path)) {
      return common::Status(common::ErrorCode::kInvalidArgument, "Bind: unix socket path too long");
    }

    Close();

    const int sock = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock < 0) {
      return ErrorFromErrno(errno, "socket failed");
    }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, std::string(path).c_str(), sizeof(addr.sun_path) - 1);

    // Remove stale path from previous crashes.
    (void)::unlink(addr.sun_path);

    if (::bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
      const int err = errno;
      ::close(sock);
      return ErrorFromErrno(err, "bind failed");
    }

    fd_ = sock;
    bound_path_ = std::string(path);
    return common::Status::Ok();
  }

  common::Status Listen(int backlog) override {
    if (fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState, "Listen: socket is not bound");
    }
    if (backlog <= 0) {
      return common::Status(common::ErrorCode::kInvalidArgument, "Listen: backlog must be > 0");
    }

    if (::listen(fd_, backlog) != 0) {
      return ErrorFromErrno(errno, "listen failed");
    }

    return common::Status::Ok();
  }

  std::optional<int> Accept() override {
    if (fd_ < 0) {
      return std::nullopt;
    }

    while (true) {
      const int client_fd = ::accept(fd_, nullptr, nullptr);
      if (client_fd >= 0) {
        return client_fd;
      }

      if (errno == EINTR) {
        continue;
      }
      return std::nullopt;
    }
  }

  common::Status Connect(std::string_view path) override {
    if (path.empty()) {
      return common::Status(common::ErrorCode::kInvalidArgument, "Connect: path must be non-empty");
    }

    if (path.size() >= sizeof(sockaddr_un::sun_path)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "Connect: unix socket path too long");
    }

    Close();

    const int sock = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock < 0) {
      return ErrorFromErrno(errno, "socket failed");
    }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, std::string(path).c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
      const int err = errno;
      ::close(sock);
      return ErrorFromErrno(err, "connect failed");
    }

    fd_ = sock;
    return common::Status::Ok();
  }

  common::Status Send(const void* data, std::size_t size) override {
    if (fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState, "Send: socket is not connected");
    }
    if (data == nullptr || size == 0) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "Send: data must be non-null and size > 0");
    }

    const char* ptr = static_cast<const char*>(data);
    std::size_t remaining = size;

    while (remaining > 0) {
      const ssize_t n = ::send(fd_, ptr, remaining, 0);
      if (n > 0) {
        ptr += static_cast<std::size_t>(n);
        remaining -= static_cast<std::size_t>(n);
        continue;
      }

      if (n < 0 && errno == EINTR) {
        continue;
      }
      if (n < 0 && (errno == EPIPE || errno == ECONNRESET)) {
        return common::Status(common::ErrorCode::kBadState, "Send: peer disconnected");
      }
      return ErrorFromErrno(errno, "send failed");
    }

    return common::Status::Ok();
  }

  common::Status Recv(void* data, std::size_t size, std::size_t* bytes_read) override {
    if (fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState, "Recv: socket is not connected");
    }
    if (data == nullptr || size == 0 || bytes_read == nullptr) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "Recv: data and bytes_read must be non-null, size > 0");
    }

    *bytes_read = 0;

    while (true) {
      const ssize_t n = ::recv(fd_, data, size, 0);
      if (n >= 0) {
        *bytes_read = static_cast<std::size_t>(n);
        return common::Status::Ok();
      }

      if (errno == EINTR) {
        continue;
      }
      return ErrorFromErrno(errno, "recv failed");
    }
  }

  common::Status SendFd(int fd_to_send) override {
    if (fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState, "SendFd: socket is not connected");
    }
    if (fd_to_send < 0) {
      return common::Status(common::ErrorCode::kInvalidArgument, "SendFd: fd_to_send must be >= 0");
    }

    char payload = 'F';
    iovec iov{};
    iov.iov_base = &payload;
    iov.iov_len = sizeof(payload);

    char control[CMSG_SPACE(sizeof(int))] = {};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);

    cmsghdr* cmsg = CMSG_FIRSTHDR(&msg);
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    cmsg->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(cmsg), &fd_to_send, sizeof(int));
    msg.msg_controllen = cmsg->cmsg_len;

    while (true) {
      const ssize_t n = ::sendmsg(fd_, &msg, 0);
      if (n >= 0) {
        return common::Status::Ok();
      }
      if (errno == EINTR) {
        continue;
      }
      return ErrorFromErrno(errno, "sendmsg(SCM_RIGHTS) failed");
    }
  }

  std::optional<int> RecvFd() override {
    if (fd_ < 0) {
      return std::nullopt;
    }

    char payload = 0;
    iovec iov{};
    iov.iov_base = &payload;
    iov.iov_len = sizeof(payload);

    char control[CMSG_SPACE(sizeof(int))] = {};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);

    while (true) {
      const ssize_t n = ::recvmsg(fd_, &msg, 0);
      if (n < 0 && errno == EINTR) {
        continue;
      }
      if (n <= 0) {
        return std::nullopt;
      }
      break;
    }

    for (cmsghdr* cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
      if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS &&
          cmsg->cmsg_len >= CMSG_LEN(sizeof(int))) {
        int received_fd = -1;
        std::memcpy(&received_fd, CMSG_DATA(cmsg), sizeof(int));
        if (received_fd >= 0) {
          return received_fd;
        }
      }
    }

    return std::nullopt;
  }

  int NativeFd() const override {
    return fd_;
  }

  void Close() override {
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }

    if (!bound_path_.empty()) {
      (void)::unlink(bound_path_.c_str());
      bound_path_.clear();
    }
  }

private:
  int fd_ = -1;
  std::string bound_path_;
};

} // namespace

std::unique_ptr<IUnixSocketChannel> CreateUnixSocketChannel() {
  return std::make_unique<PosixUnixSocketChannel>();
}

} // namespace rgui::platform
