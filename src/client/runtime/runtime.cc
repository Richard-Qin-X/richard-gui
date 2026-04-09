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

#include "rgui/client/runtime.h"

#include <array>
#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "rgui/ipc/protocol_v1.h"

namespace rgui::client {

namespace {

constexpr auto kHeartbeatInterval = std::chrono::milliseconds(1000);

common::Status StatusFromErrno(const char* op) {
  std::string message(op);
  message.append(": ");
  message.append(std::strerror(errno));
  return common::Status(common::ErrorCode::kInternal, message);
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

common::Status SendFrame(int fd, ipc::v1::MessageType type, const std::vector<std::uint8_t>& payload) {
  ipc::v1::MessageHeader header{};
  header.type = static_cast<common::u16>(type);
  header.payload_size = static_cast<common::u32>(payload.size());

  common::Status header_status = SendAll(fd, &header, sizeof(header));
  if (!header_status.ok()) {
    return header_status;
  }
  if (payload.empty()) {
    return common::Status::Ok();
  }
  return SendAll(fd, payload.data(), payload.size());
}

common::Status RecvHeaderWithOptionalFd(int fd, ipc::v1::MessageHeader* header, int* out_received_fd) {
  if (header == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "RecvHeaderWithOptionalFd: header is null");
  }

  if (out_received_fd != nullptr) {
    *out_received_fd = -1;
  }

  std::size_t received = 0;
  auto* header_bytes = reinterpret_cast<std::uint8_t*>(header);
  while (received < sizeof(*header)) {
    iovec iov{};
    iov.iov_base = header_bytes + received;
    iov.iov_len = sizeof(*header) - received;

    std::array<char, CMSG_SPACE(sizeof(int))> control{};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    if (out_received_fd != nullptr && *out_received_fd < 0) {
      msg.msg_control = control.data();
      msg.msg_controllen = control.size();
    }

    const ssize_t n = ::recvmsg(fd, &msg, 0);
    if (n > 0) {
      if (out_received_fd != nullptr && *out_received_fd < 0) {
        for (cmsghdr* cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr;
             cmsg = CMSG_NXTHDR(&msg, cmsg)) {
          if (cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS) {
            continue;
          }
          const std::size_t bytes = cmsg->cmsg_len - CMSG_LEN(0);
          if (bytes < sizeof(int)) {
            continue;
          }
          int received_fd = -1;
          std::memcpy(&received_fd, CMSG_DATA(cmsg), sizeof(int));
          if (received_fd >= 0) {
            *out_received_fd = received_fd;
          }
          break;
        }
      }

      received += static_cast<std::size_t>(n);
      continue;
    }
    if (n == 0) {
      return common::Status(common::ErrorCode::kBadState, "peer closed");
    }
    if (errno == EINTR) {
      continue;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      continue;
    }
    return StatusFromErrno("recvmsg failed");
  }

  return common::Status::Ok();
}

common::Status RecvExact(int fd, void* data, std::size_t size) {
  auto* ptr = static_cast<std::uint8_t*>(data);
  std::size_t received = 0;
  while (received < size) {
    const ssize_t n = ::recv(fd, ptr + received, size - received, 0);
    if (n > 0) {
      received += static_cast<std::size_t>(n);
      continue;
    }
    if (n == 0) {
      return common::Status(common::ErrorCode::kBadState, "peer closed");
    }
    if (errno == EINTR) {
      continue;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      continue;
    }
    return StatusFromErrno("recv failed");
  }
  return common::Status::Ok();
}

common::u64 MonotonicNowNs() {
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  return static_cast<common::u64>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

class SocketCanvas final : public ICanvas {
public:
  ~SocketCanvas() override {
    ResetMapping();
  }

  common::u32 Width() const override { return width_; }
  common::u32 Height() const override { return height_; }
  common::u32 StrideBytes() const override { return stride_bytes_; }
  void* Pixels() override { return pixels_; }

  const void* Data() const { return pixels_; }
  std::size_t ByteSize() const { return byte_size_; }

  common::Status MapFromSharedFd(int shm_fd,
                                 common::u32 width,
                                 common::u32 height,
                                 common::u32 stride_bytes,
                                 common::u64 shm_size) {
    if (shm_fd < 0 || width == 0U || height == 0U || stride_bytes < width * 4U) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "MapFromSharedFd: invalid shm surface parameters");
    }

    const std::size_t required_bytes =
        static_cast<std::size_t>(stride_bytes) * static_cast<std::size_t>(height);
    if (required_bytes == 0U) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "MapFromSharedFd: required bytes is zero");
    }
    if (shm_size > 0U && static_cast<common::u64>(required_bytes) > shm_size) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "MapFromSharedFd: shm size is smaller than required surface bytes");
    }

    void* mapped = ::mmap(nullptr, required_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    if (mapped == MAP_FAILED) {
      return StatusFromErrno("MapFromSharedFd mmap failed");
    }

    ResetMapping();
    pixels_ = mapped;
    byte_size_ = required_bytes;
    width_ = width;
    height_ = height;
    stride_bytes_ = stride_bytes;
    return common::Status::Ok();
  }

  void ResetMapping() {
    if (pixels_ != nullptr && byte_size_ > 0U) {
      (void)::munmap(pixels_, byte_size_);
    }
    pixels_ = nullptr;
    byte_size_ = 0U;
    width_ = 0U;
    height_ = 0U;
    stride_bytes_ = 0U;
  }

private:
  common::u32 width_ = 0;
  common::u32 height_ = 0;
  common::u32 stride_bytes_ = 0;
  void* pixels_ = nullptr;
  std::size_t byte_size_ = 0U;
};

class SocketClientRuntime;

class SocketWindow final : public IWindow {
public:
  SocketWindow(common::u64 id, SocketClientRuntime* owner)
      : id_(id), owner_(owner) {}

  common::u64 Id() const override { return id_; }
  ICanvas* Canvas() override { return &canvas_; }
  common::Status SetTitle(std::string_view title) override;
  common::Status Resize(common::Size size) override;
  common::Status CommitDamage(const common::RectList& rects) override;
  std::vector<WindowInputEvent> ConsumeInputEvents() override;

  void PushEvent(const WindowInputEvent& event) {
    if (event.type == WindowInputEventType::kPointerMove && !input_events_.empty()) {
      WindowInputEvent& last_event = input_events_.back();
      if (last_event.type == WindowInputEventType::kPointerMove) {
        last_event = event;
        return;
      }
    }
    input_events_.push_back(event);
  }
  SocketCanvas* CanvasImpl() { return &canvas_; }
  bool IsClosed() const { return closed_; }
  void MarkClosed() { closed_ = true; }
  common::Status RemapCanvas(int shm_fd,
                             common::u32 width,
                             common::u32 height,
                             common::u32 stride_bytes,
                             common::u64 shm_size) {
    return canvas_.MapFromSharedFd(shm_fd, width, height, stride_bytes, shm_size);
  }

private:
  common::u64 id_ = 0;
  SocketClientRuntime* owner_ = nullptr;
  SocketCanvas canvas_;
  std::vector<WindowInputEvent> input_events_;
  bool closed_ = false;
};

class SocketClientRuntime final : public IClientRuntime {
public:
  ~SocketClientRuntime() override {
    CloseSocket();
  }

  common::Status Connect(std::string_view socket_path, std::string_view app_name) override {
    if (socket_path.empty() || app_name.empty()) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "Connect: socket_path and app_name must be non-empty");
    }
    if (fd_ >= 0) {
      return common::Status(common::ErrorCode::kBadState, "Connect: already connected");
    }
    if (socket_path.size() >= sizeof(sockaddr_un::sun_path)) {
      return common::Status(common::ErrorCode::kInvalidArgument, "Connect: socket path too long");
    }

    const int sock = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock < 0) {
      return StatusFromErrno("socket failed");
    }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, std::string(socket_path).c_str(), sizeof(addr.sun_path) - 1);

    if (::connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
      const common::Status status = StatusFromErrno("connect failed");
      (void)::close(sock);
      return status;
    }

    fd_ = sock;

    ipc::v1::HelloReq hello{};
    const std::size_t copy_len = std::min(app_name.size(), hello.app_name.size() - 1U);
    std::memcpy(hello.app_name.data(), app_name.data(), copy_len);

    std::vector<std::uint8_t> payload(sizeof(hello));
    std::memcpy(payload.data(), &hello, sizeof(hello));
    common::Status send_status = SendFrame(fd_, ipc::v1::MessageType::kHelloReq, payload);
    if (!send_status.ok()) {
      CloseSocket();
      return send_status;
    }

    ipc::v1::MessageType type = ipc::v1::MessageType::kErrorEvent;
    std::vector<std::uint8_t> incoming;
    common::Status recv_status = RecvFrameBlocking(&type, &incoming);
    if (!recv_status.ok()) {
      CloseSocket();
      return recv_status;
    }
    if (type != ipc::v1::MessageType::kHelloAck || incoming.size() != sizeof(ipc::v1::HelloAck)) {
      CloseSocket();
      return common::Status(common::ErrorCode::kInternal, "Connect: invalid hello ack");
    }

    ipc::v1::HelloAck ack{};
    std::memcpy(&ack, incoming.data(), sizeof(ack));
    app_id_ = ack.app_id;

    const int flags = ::fcntl(fd_, F_GETFL, 0);
    if (flags >= 0) {
      (void)::fcntl(fd_, F_SETFL, flags | O_NONBLOCK);
    }
    connected_ = true;
    last_heartbeat_sent_ = std::chrono::steady_clock::now();
    return common::Status::Ok();
  }

  common::Status PumpOnce() override {
    if (!connected_ || fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState, "PumpOnce: runtime not connected");
    }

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

      const ssize_t n = ::recvmsg(fd_, &msg, MSG_DONTWAIT);
      if (n > 0) {
        rx_buffer_.insert(rx_buffer_.end(), chunk.begin(), chunk.begin() + n);

        for (cmsghdr* cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr;
             cmsg = CMSG_NXTHDR(&msg, cmsg)) {
          if (cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS) {
            continue;
          }
          const std::size_t bytes = cmsg->cmsg_len - CMSG_LEN(0);
          if (bytes < sizeof(int)) {
            continue;
          }
          const int* fds = reinterpret_cast<const int*>(CMSG_DATA(cmsg));
          const std::size_t fd_count = bytes / sizeof(int);
          for (std::size_t i = 0; i < fd_count; ++i) {
            if (fds[i] >= 0) {
              pending_fds_.push_back(fds[i]);
            }
          }
        }
        continue;
      }
      if (n == 0) {
        connected_ = false;
        return common::Status(common::ErrorCode::kBadState, "PumpOnce: server closed connection");
      }
      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        break;
      }
      return StatusFromErrno("PumpOnce recvmsg failed");
    }

    common::Status process_status = ProcessIncomingFrames();
    if (!process_status.ok()) {
      return process_status;
    }
    return SendHeartbeatIfDue();
  }

  IWindow* CreateWindow(const common::Rect& bounds, common::u32 flags = 0) override {
    if (!connected_ || fd_ < 0 || bounds.width == 0U || bounds.height == 0U) {
      return nullptr;
    }

    ipc::v1::CreateWindowReq req{};
    req.x = bounds.x;
    req.y = bounds.y;
    req.width = bounds.width;
    req.height = bounds.height;
    req.flags = flags;

    std::vector<std::uint8_t> payload(sizeof(req));
    std::memcpy(payload.data(), &req, sizeof(req));
    if (!SendFrame(fd_, ipc::v1::MessageType::kCreateWindowReq, payload).ok()) {
      return nullptr;
    }

    ipc::v1::MessageType type = ipc::v1::MessageType::kErrorEvent;
    std::vector<std::uint8_t> incoming;
    int create_ack_fd = -1;
    while (true) {
      int frame_fd = -1;
      common::Status recv_status = RecvFrameBlocking(&type, &incoming, &frame_fd);
      if (!recv_status.ok()) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        return nullptr;
      }
      if (type == ipc::v1::MessageType::kInputEvent) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        (void)HandleInputEventFrame(incoming);
        continue;
      }
      if (type == ipc::v1::MessageType::kTaskbarStateEvent) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        (void)HandleTaskbarStateEventFrame(incoming);
        continue;
      }
      if (type == ipc::v1::MessageType::kResizeWindowEvt) {
        common::Status resize_status = HandleResizeWindowEventFrame(incoming, frame_fd);
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        if (!resize_status.ok()) {
          return nullptr;
        }
        continue;
      }
      if (type == ipc::v1::MessageType::kPingEvent) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        common::Status ping_status = HandlePingEventFrame(incoming);
        if (!ping_status.ok()) {
          return nullptr;
        }
        continue;
      }
      if (type == ipc::v1::MessageType::kCloseRequestEvent) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        (void)HandleCloseRequestEventFrame(incoming);
        return nullptr;
      }

      if (type == ipc::v1::MessageType::kCreateWindowAck) {
        create_ack_fd = frame_fd;
      } else if (frame_fd >= 0) {
        (void)::close(frame_fd);
      }
      break;
    }

    if (type != ipc::v1::MessageType::kCreateWindowAck || incoming.size() != sizeof(ipc::v1::CreateWindowAck)) {
      return nullptr;
    }

    ipc::v1::CreateWindowAck ack{};
    std::memcpy(&ack, incoming.data(), sizeof(ack));
    if (ack.window_id == 0 || ack.width == 0U || ack.height == 0U ||
        ack.stride_bytes < ack.width * 4U || ack.shm_size == 0U) {
      if (create_ack_fd >= 0) {
        (void)::close(create_ack_fd);
      }
      return nullptr;
    }

    if (create_ack_fd < 0) {
      return nullptr;
    }

    auto window = std::make_unique<SocketWindow>(ack.window_id, this);
    common::Status map_status = window->RemapCanvas(create_ack_fd,
                                                    ack.width,
                                                    ack.height,
                                                    ack.stride_bytes,
                                                    ack.shm_size);
    (void)::close(create_ack_fd);
    if (!map_status.ok()) {
      return nullptr;
    }

    SocketWindow* raw = window.get();
    windows_.emplace(ack.window_id, std::move(window));
    return raw;
  }

  common::Status DestroyWindow(common::u64 window_id) override {
    if (!connected_ || fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState, "DestroyWindow: runtime not connected");
    }

    ipc::v1::DestroyWindowReq req{};
    req.window_id = window_id;

    std::vector<std::uint8_t> payload(sizeof(req));
    std::memcpy(payload.data(), &req, sizeof(req));
    common::Status status = SendFrame(fd_, ipc::v1::MessageType::kDestroyWindowReq, payload);
    if (!status.ok()) {
      return status;
    }
    windows_.erase(window_id);
    return common::Status::Ok();
  }

  common::Status RegisterAsTaskbar() override {
    if (!connected_ || fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState,
                            "RegisterAsTaskbar: runtime not connected");
    }

    ipc::v1::TaskbarRegisterReq req{};
    std::vector<std::uint8_t> payload(sizeof(req), 0);
    std::memcpy(payload.data(), &req, sizeof(req));
    return SendFrame(fd_, ipc::v1::MessageType::kTaskbarRegisterReq, payload);
  }

  std::vector<TaskbarWindowInfo> ConsumeTaskbarWindows() override {
    return taskbar_windows_;
  }

  common::Status SendTaskbarAction(common::u64 window_id, TaskbarAction action) override {
    if (!connected_ || fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState,
                            "SendTaskbarAction: runtime not connected");
    }

    ipc::v1::TaskbarActionReq req{};
    req.window_id = window_id;
    req.action = (action == TaskbarAction::kToggleMinimize)
      ? ipc::v1::TaskbarActionType::kToggleMinimize
      : ipc::v1::TaskbarActionType::kActivate;

    std::vector<std::uint8_t> payload(sizeof(req), 0);
    std::memcpy(payload.data(), &req, sizeof(req));
    return SendFrame(fd_, ipc::v1::MessageType::kTaskbarActionReq, payload);
  }

  common::Status SetWindowTitle(common::u64 window_id, std::string_view title) {
    if (!connected_ || fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState, "SetWindowTitle: runtime not connected");
    }

    ipc::v1::SetTitleReq req{};
    req.window_id = window_id;
    const std::size_t copy_len = std::min(title.size(), req.title.size() - 1U);
    std::memcpy(req.title.data(), title.data(), copy_len);

    std::vector<std::uint8_t> payload(sizeof(req));
    std::memcpy(payload.data(), &req, sizeof(req));
    return SendFrame(fd_, ipc::v1::MessageType::kSetTitleReq, payload);
  }

  common::Status ResizeWindow(common::u64 window_id, common::Size size) {
    if (!connected_ || fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState, "ResizeWindow: runtime not connected");
    }
    if (size.width == 0U || size.height == 0U) {
      return common::Status(common::ErrorCode::kInvalidArgument, "ResizeWindow: invalid size");
    }

    ipc::v1::ResizeWindowReq req{};
    req.window_id = window_id;
    req.width = size.width;
    req.height = size.height;

    std::vector<std::uint8_t> payload(sizeof(req));
    std::memcpy(payload.data(), &req, sizeof(req));
    common::Status send_status = SendFrame(fd_, ipc::v1::MessageType::kResizeWindowReq, payload);
    if (!send_status.ok()) {
      return send_status;
    }

    ipc::v1::MessageType type = ipc::v1::MessageType::kErrorEvent;
    std::vector<std::uint8_t> incoming;
    while (true) {
      int frame_fd = -1;
      common::Status recv_status = RecvFrameBlocking(&type, &incoming, &frame_fd);
      if (!recv_status.ok()) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        return recv_status;
      }
      if (type == ipc::v1::MessageType::kInputEvent) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        (void)HandleInputEventFrame(incoming);
        continue;
      }
      if (type == ipc::v1::MessageType::kTaskbarStateEvent) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        (void)HandleTaskbarStateEventFrame(incoming);
        continue;
      }
      if (type == ipc::v1::MessageType::kResizeWindowEvt) {
        common::Status resize_status = HandleResizeWindowEventFrame(incoming, frame_fd);
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        return resize_status;
      }
      if (type == ipc::v1::MessageType::kPingEvent) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        common::Status ping_status = HandlePingEventFrame(incoming);
        if (!ping_status.ok()) {
          return ping_status;
        }
        continue;
      }
      if (type == ipc::v1::MessageType::kCloseRequestEvent) {
        if (frame_fd >= 0) {
          (void)::close(frame_fd);
        }
        return HandleCloseRequestEventFrame(incoming);
      }
      if (frame_fd >= 0) {
        (void)::close(frame_fd);
      }
      return common::Status(common::ErrorCode::kInternal,
                            "ResizeWindow: unexpected response type");
    }
  }

  common::Status CommitWindow(common::u64 window_id, const SocketCanvas* canvas, const common::RectList& rects) {
    if (!connected_ || fd_ < 0 || canvas == nullptr) {
      return common::Status(common::ErrorCode::kBadState, "CommitWindow: runtime not connected");
    }

    common::RectList effective_rects = rects;
    if (effective_rects.empty()) {
      effective_rects.push_back(common::Rect{.x = 0,
                                             .y = 0,
                                             .width = canvas->Width(),
                                             .height = canvas->Height()});
    }

    ipc::v1::CommitSurfaceReq req{};
    req.window_id = window_id;
    req.rect_count = static_cast<common::u32>(std::min<std::size_t>(effective_rects.size(), ipc::v1::kMaxDamageRects));

    const std::size_t rect_bytes = static_cast<std::size_t>(req.rect_count) * sizeof(common::Rect);
    const std::size_t payload_size = sizeof(req) + rect_bytes;
    std::vector<std::uint8_t> payload(payload_size);

    std::size_t offset = 0;
    std::memcpy(payload.data() + offset, &req, sizeof(req));
    offset += sizeof(req);
    std::memcpy(payload.data() + offset, effective_rects.data(), rect_bytes);
    return SendFrame(fd_, ipc::v1::MessageType::kCommitSurfaceReq, payload);
  }

private:
  common::Status ProcessIncomingFrames() {
    while (true) {
      if (rx_buffer_.size() < sizeof(ipc::v1::MessageHeader)) {
        return common::Status::Ok();
      }

      ipc::v1::MessageHeader header{};
      std::memcpy(&header, rx_buffer_.data(), sizeof(header));
      if (header.magic != ipc::v1::kMagic || header.version != ipc::v1::kVersion) {
        return common::Status(common::ErrorCode::kInternal, "ProcessIncomingFrames: bad protocol header");
      }
      if (header.payload_size > ipc::v1::kMaxPayloadBytes) {
        return common::Status(common::ErrorCode::kResourceExhausted, "ProcessIncomingFrames: payload too large");
      }

      const std::size_t frame_size = sizeof(ipc::v1::MessageHeader) + static_cast<std::size_t>(header.payload_size);
      if (rx_buffer_.size() < frame_size) {
        return common::Status::Ok();
      }

      std::vector<std::uint8_t> payload(static_cast<std::size_t>(header.payload_size), 0);
      if (header.payload_size > 0U) {
        std::memcpy(payload.data(), rx_buffer_.data() + sizeof(ipc::v1::MessageHeader),
                    static_cast<std::size_t>(header.payload_size));
      }
      rx_buffer_.erase(rx_buffer_.begin(), rx_buffer_.begin() + static_cast<std::ptrdiff_t>(frame_size));

      const auto type = static_cast<ipc::v1::MessageType>(header.type);
      if (type == ipc::v1::MessageType::kInputEvent) {
        common::Status status = HandleInputEventFrame(payload);
        if (!status.ok()) {
          return status;
        }
      } else if (type == ipc::v1::MessageType::kTaskbarStateEvent) {
        common::Status status = HandleTaskbarStateEventFrame(payload);
        if (!status.ok()) {
          return status;
        }
      } else if (type == ipc::v1::MessageType::kResizeWindowEvt) {
        int resize_fd = -1;
        if (!pending_fds_.empty()) {
          resize_fd = pending_fds_.front();
          pending_fds_.erase(pending_fds_.begin());
        }
        common::Status status = HandleResizeWindowEventFrame(payload, resize_fd);
        if (resize_fd >= 0) {
          (void)::close(resize_fd);
        }
        if (!status.ok()) {
          return status;
        }
      } else if (type == ipc::v1::MessageType::kPingEvent) {
        common::Status status = HandlePingEventFrame(payload);
        if (!status.ok()) {
          return status;
        }
      } else if (type == ipc::v1::MessageType::kCloseRequestEvent) {
        return HandleCloseRequestEventFrame(payload);
      }
    }
  }

  common::Status HandlePingEventFrame(const std::vector<std::uint8_t>& payload) {
    if (payload.size() != sizeof(ipc::v1::PingEvent)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HandlePingEventFrame: invalid payload");
    }
    if (!connected_ || fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState,
                            "HandlePingEventFrame: runtime not connected");
    }

    ipc::v1::PingEvent ping{};
    std::memcpy(&ping, payload.data(), sizeof(ping));

    ipc::v1::PongReq pong{};
    pong.nonce = ping.nonce;
    std::vector<std::uint8_t> pong_payload(sizeof(pong), 0);
    std::memcpy(pong_payload.data(), &pong, sizeof(pong));
    return SendFrame(fd_, ipc::v1::MessageType::kPongReq, pong_payload);
  }

  common::Status HandleCloseRequestEventFrame(const std::vector<std::uint8_t>& payload) {
    if (payload.size() != sizeof(ipc::v1::CloseRequestEvent)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HandleCloseRequestEventFrame: invalid payload");
    }

    ipc::v1::CloseRequestEvent close_evt{};
    std::memcpy(&close_evt, payload.data(), sizeof(close_evt));

    ipc::v1::CloseAckReq ack{};
    ack.window_id = close_evt.window_id;
    std::vector<std::uint8_t> ack_payload(sizeof(ack), 0);
    std::memcpy(ack_payload.data(), &ack, sizeof(ack));
    (void)SendFrame(fd_, ipc::v1::MessageType::kCloseAckReq, ack_payload);

    if (close_evt.window_id == 0) {
      connected_ = false;
      return common::Status(common::ErrorCode::kBadState,
                            "server requested client shutdown");
    }

    auto it = windows_.find(close_evt.window_id);
    if (it != windows_.end()) {
      it->second->MarkClosed();
    }
    return common::Status(common::ErrorCode::kBadState,
                          "server requested window close");
  }

  common::Status HandleResizeWindowEventFrame(const std::vector<std::uint8_t>& payload,
                                              int received_fd) {
    if (payload.size() != sizeof(ipc::v1::ResizeWindowEvt)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HandleResizeWindowEventFrame: invalid payload");
    }

    ipc::v1::ResizeWindowEvt evt{};
    std::memcpy(&evt, payload.data(), sizeof(evt));
    if (evt.width == 0U || evt.height == 0U || evt.stride_bytes < evt.width * 4U ||
        evt.shm_size == 0U) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HandleResizeWindowEventFrame: invalid resize event");
    }
    if (received_fd < 0) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HandleResizeWindowEventFrame: missing resize shm fd");
    }

    auto it = windows_.find(evt.window_id);
    if (it == windows_.end()) {
      return common::Status::Ok();
    }
    return it->second->RemapCanvas(received_fd,
                                   evt.width,
                                   evt.height,
                                   evt.stride_bytes,
                                   evt.shm_size);
  }

  common::Status HandleInputEventFrame(const std::vector<std::uint8_t>& payload) {
    if (payload.size() != sizeof(ipc::v1::InputEvent)) {
      return common::Status(common::ErrorCode::kInvalidArgument, "HandleInputEventFrame: invalid payload");
    }

    ipc::v1::InputEvent input{};
    std::memcpy(&input, payload.data(), sizeof(input));
    auto it = windows_.find(input.window_id);
    if (it == windows_.end()) {
      return common::Status::Ok();
    }

    WindowInputEvent event{};
    if (input.type == ipc::v1::InputEventType::kPointerButton) {
      event.type = WindowInputEventType::kPointerButton;
    } else if (input.type == ipc::v1::InputEventType::kKey) {
      event.type = WindowInputEventType::kKey;
    } else {
      event.type = WindowInputEventType::kPointerMove;
    }
    event.local = common::Point{.x = input.local_x, .y = input.local_y};
    event.button = input.button;
    event.keycode = input.keycode;
    event.state = input.state;
    event.modifiers = input.modifiers;
    it->second->PushEvent(event);
    return common::Status::Ok();
  }

  common::Status HandleTaskbarStateEventFrame(const std::vector<std::uint8_t>& payload) {
    if (payload.size() < sizeof(ipc::v1::TaskbarStateEvent)) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HandleTaskbarStateEventFrame: invalid payload");
    }

    ipc::v1::TaskbarStateEvent header{};
    std::memcpy(&header, payload.data(), sizeof(header));
    if (header.window_count > ipc::v1::kMaxTaskbarWindows) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HandleTaskbarStateEventFrame: window count too large");
    }

    const std::size_t expected_size = sizeof(ipc::v1::TaskbarStateEvent) +
      static_cast<std::size_t>(header.window_count) * sizeof(ipc::v1::TaskbarWindowEntry);
    if (payload.size() != expected_size) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "HandleTaskbarStateEventFrame: payload size mismatch");
    }

    std::vector<TaskbarWindowInfo> entries;
    entries.reserve(header.window_count);
    const auto* base = payload.data() + sizeof(ipc::v1::TaskbarStateEvent);
    for (common::u32 i = 0; i < header.window_count; ++i) {
      ipc::v1::TaskbarWindowEntry wire{};
      std::memcpy(&wire, base + static_cast<std::size_t>(i) * sizeof(wire), sizeof(wire));

      TaskbarWindowInfo info{};
      info.window_id = wire.window_id;
      info.focused = (wire.flags & ipc::v1::kTaskbarWindowFocused) != 0U;
      info.minimized = (wire.flags & ipc::v1::kTaskbarWindowMinimized) != 0U;
      info.title.assign(wire.title.data(), strnlen(wire.title.data(), wire.title.size()));
      entries.push_back(std::move(info));
    }

    taskbar_windows_ = std::move(entries);
    return common::Status::Ok();
  }

  common::Status RecvFrameBlocking(ipc::v1::MessageType* type,
                                   std::vector<std::uint8_t>* payload,
                                   int* out_received_fd = nullptr) {
    if (type == nullptr || payload == nullptr || fd_ < 0) {
      return common::Status(common::ErrorCode::kInvalidArgument, "RecvFrameBlocking: invalid arguments");
    }

    ipc::v1::MessageHeader header{};
    common::Status status = RecvHeaderWithOptionalFd(fd_, &header, out_received_fd);
    if (!status.ok()) {
      return status;
    }
    if (header.magic != ipc::v1::kMagic || header.version != ipc::v1::kVersion) {
      return common::Status(common::ErrorCode::kInternal, "RecvFrameBlocking: bad protocol header");
    }
    if (header.payload_size > ipc::v1::kMaxPayloadBytes) {
      return common::Status(common::ErrorCode::kResourceExhausted, "RecvFrameBlocking: payload too large");
    }

    payload->assign(header.payload_size, 0);
    if (header.payload_size > 0U) {
      status = RecvExact(fd_, payload->data(), payload->size());
      if (!status.ok()) {
        return status;
      }
    }

    *type = static_cast<ipc::v1::MessageType>(header.type);
    return common::Status::Ok();
  }

  common::Status SendHeartbeatIfDue() {
    if (!connected_ || fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState,
                            "SendHeartbeatIfDue: runtime not connected");
    }

    const auto now = std::chrono::steady_clock::now();
    if (last_heartbeat_sent_.time_since_epoch().count() != 0 &&
        (now - last_heartbeat_sent_) < kHeartbeatInterval) {
      return common::Status::Ok();
    }

    ipc::v1::HeartbeatReq heartbeat{};
    heartbeat.monotonic_ns = MonotonicNowNs();
    std::vector<std::uint8_t> payload(sizeof(heartbeat), 0);
    std::memcpy(payload.data(), &heartbeat, sizeof(heartbeat));
    common::Status send_status = SendFrame(fd_, ipc::v1::MessageType::kHeartbeatReq, payload);
    if (!send_status.ok()) {
      return send_status;
    }

    last_heartbeat_sent_ = now;
    return common::Status::Ok();
  }

  void CloseSocket() {
    if (fd_ >= 0) {
      (void)::close(fd_);
      fd_ = -1;
    }
    connected_ = false;
    app_id_ = 0;
    rx_buffer_.clear();
    for (int pending_fd : pending_fds_) {
      if (pending_fd >= 0) {
        (void)::close(pending_fd);
      }
    }
    pending_fds_.clear();
    last_heartbeat_sent_ = {};
  }

  int fd_ = -1;
  bool connected_ = false;
  common::u64 app_id_ = 0;
  std::vector<std::uint8_t> rx_buffer_;
  std::vector<int> pending_fds_;
  std::unordered_map<common::u64, std::unique_ptr<SocketWindow>> windows_;
  std::vector<TaskbarWindowInfo> taskbar_windows_;
  std::chrono::steady_clock::time_point last_heartbeat_sent_{};
};

common::Status SocketWindow::SetTitle(std::string_view title) {
  if (owner_ == nullptr) {
    return common::Status(common::ErrorCode::kBadState, "SetTitle: owner is null");
  }
  if (closed_) {
    return common::Status(common::ErrorCode::kBadState, "SetTitle: window is closed");
  }
  return owner_->SetWindowTitle(id_, title);
}

common::Status SocketWindow::Resize(common::Size size) {
  if (owner_ == nullptr) {
    return common::Status(common::ErrorCode::kBadState, "Resize: owner is null");
  }
  if (closed_) {
    return common::Status(common::ErrorCode::kBadState, "Resize: window is closed");
  }
  return owner_->ResizeWindow(id_, size);
}

common::Status SocketWindow::CommitDamage(const common::RectList& rects) {
  if (owner_ == nullptr) {
    return common::Status(common::ErrorCode::kBadState, "CommitDamage: owner is null");
  }
  if (closed_) {
    return common::Status(common::ErrorCode::kBadState, "CommitDamage: window is closed");
  }
  return owner_->CommitWindow(id_, &canvas_, rects);
}

std::vector<WindowInputEvent> SocketWindow::ConsumeInputEvents() {
  std::vector<WindowInputEvent> events;
  events.swap(input_events_);
  return events;
}

} // namespace

std::unique_ptr<IClientRuntime> CreateClientRuntime() {
  return std::make_unique<SocketClientRuntime>();
}

} // namespace rgui::client
