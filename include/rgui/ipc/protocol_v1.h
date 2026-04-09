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

#ifndef RGUI_IPC_PUBLIC_PROTOCOL_V1_H_
#define RGUI_IPC_PUBLIC_PROTOCOL_V1_H_

#include <array>
#include <cstddef>

#include "rgui/common/geometry.h"
#include "rgui/common/types.h"

namespace rgui::ipc::v1 {

constexpr common::u32 kMagic = 0x31475052U; // "RGP1"
constexpr common::u16 kVersion = 1;
constexpr common::u32 kMaxPayloadBytes = 8U * 1024U * 1024U;
constexpr std::size_t kMaxDamageRects = 64;
constexpr std::size_t kMaxTaskbarWindows = 64;

struct MessageHeader {
  common::u32 magic = kMagic;
  common::u16 version = kVersion;
  common::u16 type = 0;
  common::u32 payload_size = 0;
};

enum class MessageType : common::u16 {
  kHelloReq = 1,
  kHelloAck = 2,
  kPingEvent = 3,
  kPongReq = 4,
  kHeartbeatReq = 5,
  kCloseRequestEvent = 6,
  kCloseAckReq = 7,
  kCreateWindowReq = 10,
  kCreateWindowAck = 11,
  kSetTitleReq = 12,
  kCommitSurfaceReq = 13,
  kDestroyWindowReq = 14,
  kResizeWindowReq = 15,
  kResizeWindowEvt = 16,
  kInputEvent = 20,
  kTaskbarRegisterReq = 30,
  kTaskbarStateEvent = 31,
  kTaskbarActionReq = 32,
  kErrorEvent = 255,
};

struct HelloReq {
  std::array<char, 64> app_name{};
};

struct HelloAck {
  common::u64 app_id = 0;
};

struct PingEvent {
  common::u64 nonce = 0;
};

struct PongReq {
  common::u64 nonce = 0;
};

struct HeartbeatReq {
  common::u64 monotonic_ns = 0;
};

struct CloseRequestEvent {
  common::u64 window_id = 0;
  common::u32 reason = 0;
};

enum class CloseReason : common::u32 {
  kUnresponsiveClient = 1,
  kUserRequested = 2,
};

struct CloseAckReq {
  common::u64 window_id = 0;
};

struct CreateWindowReq {
  common::i32 x = 0;
  common::i32 y = 0;
  common::u32 width = 0;
  common::u32 height = 0;
  common::u32 flags = 0;
};

struct CreateWindowAck {
  common::u64 window_id = 0;
  common::u32 width = 0;
  common::u32 height = 0;
  common::u32 stride_bytes = 0;
  common::i32 shm_fd = -1;
  common::u64 shm_size = 0;
};

struct SetTitleReq {
  common::u64 window_id = 0;
  std::array<char, 128> title{};
};

struct CommitSurfaceReq {
  common::u64 window_id = 0;
  common::u32 rect_count = 0;
};

struct DestroyWindowReq {
  common::u64 window_id = 0;
};

struct ResizeWindowReq {
  common::u64 window_id = 0;
  common::u32 width = 0;
  common::u32 height = 0;
};

struct ResizeWindowEvt {
  common::u64 window_id = 0;
  common::u32 width = 0;
  common::u32 height = 0;
  common::u32 stride_bytes = 0;
  common::i32 shm_fd = -1;
  common::u64 shm_size = 0;
};

enum class InputEventType : common::u32 {
  kPointerMove = 0,
  kPointerButton = 1,
  kKey = 2,
};

struct InputEvent {
  common::u64 window_id = 0;
  InputEventType type = InputEventType::kPointerMove;
  common::i32 local_x = 0;
  common::i32 local_y = 0;
  common::u32 button = 0;
  common::u32 keycode = 0;
  common::u32 state = 0;
  common::u32 modifiers = 0;
};

struct TaskbarRegisterReq {
  common::u32 reserved = 0;
};

enum class TaskbarActionType : common::u32 {
  kActivate = 1,
  kToggleMinimize = 2,
};

struct TaskbarActionReq {
  common::u64 window_id = 0;
  TaskbarActionType action = TaskbarActionType::kActivate;
};

enum TaskbarWindowFlags : common::u32 {
  kTaskbarWindowFocused = 1U << 0,
  kTaskbarWindowMinimized = 1U << 1,
};

struct TaskbarWindowEntry {
  common::u64 window_id = 0;
  common::u32 flags = 0;
  std::array<char, 64> title{};
};

struct TaskbarStateEvent {
  common::u32 window_count = 0;
};

struct ErrorEvent {
  common::i32 code = 0;
  std::array<char, 128> message{};
};

} // namespace rgui::ipc::v1

#endif // RGUI_IPC_PUBLIC_PROTOCOL_V1_H_
