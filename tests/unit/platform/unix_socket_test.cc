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

#include "rgui/platform/shared_memory.h"
#include "rgui/platform/unix_socket_channel.h"

#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <utility>

#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

constexpr int kBacklog = 4;
constexpr std::size_t kIoBufferSize = 16;
constexpr rgui::common::u64 kShmBytes = 4096;
constexpr std::size_t kPingSize = 4;
constexpr std::size_t kPongSize = 4;
constexpr std::size_t kFdPassStoredBytes = 8;
constexpr std::size_t kFdPassCompareBytes = 7;

bool CheckCondition(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "[FAIL] " << message << "\n";
    return false;
  }
  return true;
}

std::string MakeSocketPath() {
  return "/tmp/rgui_sock_" +
         std::to_string(static_cast<unsigned long>(::getpid()));
}

int RecvFdRaw(int socket_fd) {
  char payload = 0;
  iovec iov{};
  iov.iov_base = &payload;
  iov.iov_len = sizeof(payload);

  std::array<char, CMSG_SPACE(sizeof(int))> control{};
  msghdr msg{};
  msg.msg_iov = &iov;
  msg.msg_iovlen = 1;
  msg.msg_control = control.data();
  msg.msg_controllen = control.size();

  const ssize_t recv_result = ::recvmsg(socket_fd, &msg, 0);
  if (recv_result <= 0) {
    return -1;
  }

  for (cmsghdr* cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr;
       cmsg = CMSG_NXTHDR(&msg, cmsg)) {
    if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS &&
        cmsg->cmsg_len >= CMSG_LEN(sizeof(int))) {
      int received_fd = -1;
      std::memcpy(&received_fd, CMSG_DATA(cmsg), sizeof(int));
      return received_fd;
    }
  }

  return -1;
}

} // namespace

int main() {
  bool all_passed = true;

  auto server = rgui::platform::CreateUnixSocketChannel();
  auto client = rgui::platform::CreateUnixSocketChannel();

  const std::string path = MakeSocketPath();

  all_passed &= CheckCondition(server->Bind(path).ok(), "server Bind failed");
  all_passed &= CheckCondition(server->Listen(kBacklog).ok(), "server Listen failed");
  all_passed &= CheckCondition(client->Connect(path).ok(), "client Connect failed");

  auto accepted = server->Accept();
  all_passed &= CheckCondition(accepted.has_value(), "server Accept failed");
  if (!accepted.has_value()) {
    return EXIT_FAILURE;
  }
  const int peer_socket_fd = *accepted;

  const char* ping = "ping";
  all_passed &=
      CheckCondition(client->Send(ping, std::strlen(ping)).ok(), "client Send failed");

  std::array<char, kIoBufferSize> recv_buffer{};
  const ssize_t recv_size = ::recv(peer_socket_fd, recv_buffer.data(), recv_buffer.size(), 0);
  all_passed &= CheckCondition(std::cmp_equal(recv_size, kPingSize),
                               "server raw recv size mismatch");
  all_passed &= CheckCondition(std::strncmp(recv_buffer.data(), "ping", kPingSize) == 0,
                               "server raw recv payload mismatch");

  const char* pong = "pong";
  all_passed &= CheckCondition(
      ::send(peer_socket_fd, pong, kPongSize, 0) == static_cast<ssize_t>(kPongSize),
      "server raw send failed");

  std::array<char, kIoBufferSize> client_buffer{};
  std::size_t bytes_read = 0;
  all_passed &= CheckCondition(
      client->Recv(client_buffer.data(), client_buffer.size(), &bytes_read).ok(),
      "client Recv failed");
  all_passed &= CheckCondition(bytes_read == kPongSize, "client Recv size mismatch");
  all_passed &= CheckCondition(std::strncmp(client_buffer.data(), "pong", kPongSize) == 0,
                               "client Recv payload mismatch");

  auto shm = rgui::platform::CreateSharedMemory();
  const std::string shm_name =
      "rgui_fd_" + std::to_string(static_cast<unsigned long>(::getpid()));
  all_passed &= CheckCondition(shm->Create(shm_name, kShmBytes).ok(), "shm Create failed");
  all_passed &= CheckCondition(client->SendFd(shm->NativeFd()).ok(), "client SendFd failed");

  const int received_from_client = RecvFdRaw(peer_socket_fd);
  all_passed &= CheckCondition(received_from_client >= 0, "server raw RecvFd failed");

  if (received_from_client >= 0) {
    void* mapped_memory =
        ::mmap(nullptr, kShmBytes, PROT_READ | PROT_WRITE, MAP_SHARED, received_from_client, 0);
    all_passed &= CheckCondition(mapped_memory != MAP_FAILED,
                                 "server mmap on received fd failed");
    if (mapped_memory != MAP_FAILED) {
      std::memcpy(mapped_memory, "fd-pass", kFdPassStoredBytes);
      all_passed &=
          CheckCondition(::munmap(mapped_memory, kShmBytes) == 0, "server munmap failed");
    }
    ::close(received_from_client);
  }

  const auto send_fd_raw = [peer_socket_fd](int descriptor_to_send) -> bool {
    char payload = 'R';
    iovec iov{};
    iov.iov_base = &payload;
    iov.iov_len = sizeof(payload);

    std::array<char, CMSG_SPACE(sizeof(int))> control{};
    msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = control.data();
    msg.msg_controllen = control.size();

    cmsghdr* cmsg = CMSG_FIRSTHDR(&msg);
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    cmsg->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(cmsg), &descriptor_to_send, sizeof(int));
    msg.msg_controllen = cmsg->cmsg_len;

    return ::sendmsg(peer_socket_fd, &msg, 0) >= 0;
  };

  all_passed &= CheckCondition(send_fd_raw(shm->NativeFd()), "server raw SendFd failed");
  auto fd_from_server = client->RecvFd();
  all_passed &= CheckCondition(fd_from_server.has_value(), "client RecvFd failed");

  if (fd_from_server.has_value()) {
    void* mapped_memory =
        ::mmap(nullptr, kShmBytes, PROT_READ, MAP_SHARED, *fd_from_server, 0);
    all_passed &= CheckCondition(mapped_memory != MAP_FAILED,
                                 "client mmap on received fd failed");
    if (mapped_memory != MAP_FAILED) {
      const char* content = static_cast<const char*>(mapped_memory);
      all_passed &= CheckCondition(std::strncmp(content, "fd-pass", kFdPassCompareBytes) == 0,
                                   "fd content mismatch");
      all_passed &=
          CheckCondition(::munmap(mapped_memory, kShmBytes) == 0, "client munmap failed");
    }
    ::close(*fd_from_server);
  }

  ::close(peer_socket_fd);
  client->Close();
  server->Close();
  shm->Close();

  if (!all_passed) {
    return EXIT_FAILURE;
  }

  std::cout << "unix_socket_test passed\n";
  return EXIT_SUCCESS;
}
