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
#include "rgui/ipc/protocol_v1.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

bool CheckCondition(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "[FAIL] " << message << "\n";
    return false;
  }
  return true;
}

bool RecvExact(int fd, void* out, std::size_t bytes) {
  auto* ptr = static_cast<std::uint8_t*>(out);
  std::size_t received = 0;
  while (received < bytes) {
    const ssize_t n = ::recv(fd, ptr + received, bytes - received, 0);
    if (n > 0) {
      received += static_cast<std::size_t>(n);
      continue;
    }
    if (n == 0) {
      return false;
    }
    if (errno == EINTR) {
      continue;
    }
    return false;
  }
  return true;
}

bool SendAll(int fd, const void* data, std::size_t bytes) {
  const auto* ptr = static_cast<const std::uint8_t*>(data);
  std::size_t sent = 0;
  while (sent < bytes) {
    const ssize_t n = ::send(fd, ptr + sent, bytes - sent, MSG_NOSIGNAL);
    if (n > 0) {
      sent += static_cast<std::size_t>(n);
      continue;
    }
    if (n < 0 && errno == EINTR) {
      continue;
    }
    return false;
  }
  return true;
}

bool SendFrame(int fd, rgui::ipc::v1::MessageType type, const void* payload, std::size_t payload_bytes) {
  rgui::ipc::v1::MessageHeader header{};
  header.type = static_cast<rgui::common::u16>(type);
  header.payload_size = static_cast<rgui::common::u32>(payload_bytes);

  if (!SendAll(fd, &header, sizeof(header))) {
    return false;
  }
  if (payload_bytes == 0) {
    return true;
  }
  return SendAll(fd, payload, payload_bytes);
}

bool SendFrameWithFd(int fd,
                     rgui::ipc::v1::MessageType type,
                     const void* payload,
                     std::size_t payload_bytes,
                     int fd_to_send) {
  if (fd_to_send < 0) {
    return false;
  }

  rgui::ipc::v1::MessageHeader header{};
  header.type = static_cast<rgui::common::u16>(type);
  header.payload_size = static_cast<rgui::common::u32>(payload_bytes);

  iovec iov[2]{};
  iov[0].iov_base = &header;
  iov[0].iov_len = sizeof(header);
  iov[1].iov_base = const_cast<void*>(payload);
  iov[1].iov_len = payload_bytes;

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
      return false;
    }
    const std::size_t expected = sizeof(header) + payload_bytes;
    return static_cast<std::size_t>(n) == expected;
  }
}

bool CreateTestShmFd(std::size_t bytes, int* out_fd) {
  if (out_fd == nullptr || bytes == 0U) {
    return false;
  }

  const std::string shm_name =
      "/rgui-e2e-" + std::to_string(static_cast<unsigned long>(::getpid()));
  const int shm_fd = ::shm_open(shm_name.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
  if (shm_fd < 0) {
    return false;
  }

  if (::ftruncate(shm_fd, static_cast<off_t>(bytes)) != 0) {
    (void)::close(shm_fd);
    (void)::shm_unlink(shm_name.c_str());
    return false;
  }

  (void)::shm_unlink(shm_name.c_str());
  *out_fd = shm_fd;
  return true;
}

bool RecvFrame(int fd, rgui::ipc::v1::MessageType* out_type, std::vector<std::uint8_t>* out_payload) {
  if (out_type == nullptr || out_payload == nullptr) {
    return false;
  }

  rgui::ipc::v1::MessageHeader header{};
  if (!RecvExact(fd, &header, sizeof(header))) {
    return false;
  }
  if (header.magic != rgui::ipc::v1::kMagic || header.version != rgui::ipc::v1::kVersion) {
    return false;
  }
  if (header.payload_size > rgui::ipc::v1::kMaxPayloadBytes) {
    return false;
  }

  out_payload->assign(header.payload_size, 0);
  if (header.payload_size > 0U) {
    if (!RecvExact(fd, out_payload->data(), out_payload->size())) {
      return false;
    }
  }

  *out_type = static_cast<rgui::ipc::v1::MessageType>(header.type);
  return true;
}

int RunServer(const std::string& socket_path) {
  int listen_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (listen_fd < 0) {
    return EXIT_FAILURE;
  }

  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::strncpy(addr.sun_path, socket_path.c_str(), sizeof(addr.sun_path) - 1);
  (void)::unlink(addr.sun_path);

  if (::bind(listen_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    (void)::close(listen_fd);
    return EXIT_FAILURE;
  }
  if (::listen(listen_fd, 1) != 0) {
    (void)::unlink(addr.sun_path);
    (void)::close(listen_fd);
    return EXIT_FAILURE;
  }

  const int client_fd = ::accept(listen_fd, nullptr, nullptr);
  if (client_fd < 0) {
    (void)::unlink(addr.sun_path);
    (void)::close(listen_fd);
    return EXIT_FAILURE;
  }

  bool ok = true;
  rgui::ipc::v1::MessageType type = rgui::ipc::v1::MessageType::kErrorEvent;
  std::vector<std::uint8_t> payload;
  rgui::common::u64 window_id = 0;

  ok &= RecvFrame(client_fd, &type, &payload);
  ok &= CheckCondition(type == rgui::ipc::v1::MessageType::kHelloReq, "server expected HelloReq");
  ok &= CheckCondition(payload.size() == sizeof(rgui::ipc::v1::HelloReq), "HelloReq size mismatch");

  rgui::ipc::v1::HelloAck hello_ack{};
  hello_ack.app_id = 42;
  ok &= SendFrame(client_fd, rgui::ipc::v1::MessageType::kHelloAck, &hello_ack, sizeof(hello_ack));

  while (ok) {
    ok &= RecvFrame(client_fd, &type, &payload);
    if (!ok) {
      break;
    }
    if (type == rgui::ipc::v1::MessageType::kHeartbeatReq) {
      continue;
    }
    if (type == rgui::ipc::v1::MessageType::kCreateWindowReq) {
      break;
    }
    ok = false;
  }

  ok &= CheckCondition(type == rgui::ipc::v1::MessageType::kCreateWindowReq,
                       "server expected CreateWindowReq");
  ok &= CheckCondition(payload.size() == sizeof(rgui::ipc::v1::CreateWindowReq),
                       "CreateWindowReq size mismatch");

  rgui::ipc::v1::CreateWindowAck create_ack{};
  create_ack.window_id = 1001;
  create_ack.width = 320;
  create_ack.height = 200;
  create_ack.stride_bytes = create_ack.width * 4U;
  create_ack.shm_fd = -1;
  create_ack.shm_size =
      static_cast<rgui::common::u64>(create_ack.stride_bytes) * create_ack.height;
  window_id = create_ack.window_id;
  int create_shm_fd = -1;
  ok &= CreateTestShmFd(static_cast<std::size_t>(create_ack.shm_size), &create_shm_fd);
  ok &= SendFrameWithFd(client_fd,
                        rgui::ipc::v1::MessageType::kCreateWindowAck,
                        &create_ack,
                        sizeof(create_ack),
                        create_shm_fd);
  if (create_shm_fd >= 0) {
    (void)::close(create_shm_fd);
  }

  while (ok) {
    ok &= RecvFrame(client_fd, &type, &payload);
    if (!ok) {
      break;
    }
    if (type == rgui::ipc::v1::MessageType::kHeartbeatReq) {
      continue;
    }
    if (type == rgui::ipc::v1::MessageType::kSetTitleReq) {
      break;
    }
    ok = false;
  }

  ok &= CheckCondition(type == rgui::ipc::v1::MessageType::kSetTitleReq,
                       "server expected SetTitleReq");

  rgui::ipc::v1::PingEvent ping{};
  ping.nonce = 9001;
  ok &= SendFrame(client_fd, rgui::ipc::v1::MessageType::kPingEvent, &ping, sizeof(ping));

  while (ok) {
    ok &= RecvFrame(client_fd, &type, &payload);
    if (!ok) {
      break;
    }
    if (type == rgui::ipc::v1::MessageType::kHeartbeatReq) {
      continue;
    }
    if (type == rgui::ipc::v1::MessageType::kPongReq) {
      break;
    }
    ok = false;
  }

  ok &= CheckCondition(type == rgui::ipc::v1::MessageType::kPongReq, "server expected PongReq");
  if (ok) {
    rgui::ipc::v1::PongReq pong{};
    std::memcpy(&pong, payload.data(), sizeof(pong));
    ok &= CheckCondition(pong.nonce == ping.nonce, "pong nonce mismatch");
  }

  rgui::ipc::v1::CloseRequestEvent close_evt{};
  close_evt.window_id = window_id;
  close_evt.reason = 2;
  ok &= SendFrame(client_fd, rgui::ipc::v1::MessageType::kCloseRequestEvent,
                  &close_evt, sizeof(close_evt));

  while (ok) {
    ok &= RecvFrame(client_fd, &type, &payload);
    if (!ok) {
      break;
    }
    if (type == rgui::ipc::v1::MessageType::kHeartbeatReq) {
      continue;
    }
    if (type == rgui::ipc::v1::MessageType::kCloseAckReq) {
      break;
    }
    ok = false;
  }

  ok &= CheckCondition(type == rgui::ipc::v1::MessageType::kCloseAckReq, "server expected CloseAckReq");
  if (ok) {
    rgui::ipc::v1::CloseAckReq close_ack{};
    std::memcpy(&close_ack, payload.data(), sizeof(close_ack));
    ok &= CheckCondition(close_ack.window_id == window_id, "close ack window_id mismatch");
  }

  (void)::close(client_fd);
  (void)::close(listen_fd);
  (void)::unlink(addr.sun_path);
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

int RunClient(const std::string& socket_path) {
  auto runtime = rgui::client::CreateClientRuntime();
  if (!runtime) {
    return EXIT_FAILURE;
  }

  rgui::common::Status status = runtime->Connect(socket_path, "fork-e2e-client");
  if (!status.ok()) {
    std::cerr << "client connect failed: " << status.message() << "\n";
    return EXIT_FAILURE;
  }

  rgui::common::Rect bounds{.x = 20, .y = 20, .width = 320, .height = 200};
  rgui::client::IWindow* window = runtime->CreateWindow(bounds, 0);
  if (window == nullptr) {
    std::cerr << "client create window failed\n";
    return EXIT_FAILURE;
  }

  status = window->SetTitle("fork-e2e");
  if (!status.ok()) {
    std::cerr << "client set title failed: " << status.message() << "\n";
    return EXIT_FAILURE;
  }

  for (int i = 0; i < 400; ++i) {
    status = runtime->PumpOnce();
    if (!status.ok()) {
      const std::string_view message = status.message();
      if (message == "server requested window close") {
        return EXIT_SUCCESS;
      }
      std::cerr << "client pump failed: " << message << "\n";
      return EXIT_FAILURE;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }

  std::cerr << "client timed out waiting for close request\n";
  return EXIT_FAILURE;
}

bool WaitPidWithTimeout(pid_t pid, int* status, int timeout_ms) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    const pid_t rc = ::waitpid(pid, status, WNOHANG);
    if (rc == pid) {
      return true;
    }
    if (rc < 0) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }

  (void)::kill(pid, SIGKILL);
  (void)::waitpid(pid, status, 0);
  return false;
}

} // namespace

int main() {
  bool all_passed = true;

  const std::string socket_path =
      "/tmp/rgui-fork-e2e-" + std::to_string(static_cast<unsigned long>(::getpid())) + ".sock";

  const pid_t server_pid = ::fork();
  all_passed &= CheckCondition(server_pid >= 0, "fork server failed");
  if (server_pid < 0) {
    return EXIT_FAILURE;
  }
  if (server_pid == 0) {
    return RunServer(socket_path);
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(80));

  const pid_t client_pid = ::fork();
  all_passed &= CheckCondition(client_pid >= 0, "fork client failed");
  if (client_pid < 0) {
    int status = 0;
    (void)::kill(server_pid, SIGKILL);
    (void)::waitpid(server_pid, &status, 0);
    return EXIT_FAILURE;
  }
  if (client_pid == 0) {
    return RunClient(socket_path);
  }

  int client_status = 0;
  int server_status = 0;
  all_passed &= CheckCondition(WaitPidWithTimeout(client_pid, &client_status, 8000),
                               "wait client timeout");
  all_passed &= CheckCondition(WaitPidWithTimeout(server_pid, &server_status, 8000),
                               "wait server timeout");

  all_passed &= CheckCondition(WIFEXITED(client_status) && WEXITSTATUS(client_status) == 0,
                               "client process failed");
  all_passed &= CheckCondition(WIFEXITED(server_status) && WEXITSTATUS(server_status) == 0,
                               "server process failed");

  if (!all_passed) {
    return EXIT_FAILURE;
  }

  std::cout << "fork_server_client_e2e_test passed\n";
  return EXIT_SUCCESS;
}
