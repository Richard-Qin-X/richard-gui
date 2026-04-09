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

#ifndef RGUI_IPC_PUBLIC_V1_PROTOCOL_H_
#define RGUI_IPC_PUBLIC_V1_PROTOCOL_H_

#include "rgui/common/types.h"

namespace rgui::ipc::v1 {

constexpr common::u32 kMagic = 0x49475552; // 'RGUI'
constexpr common::u16 kMajor = 1;
constexpr common::u16 kMinor = 0;

constexpr common::u32 kMaxMessageBytes = 1024 * 1024;
constexpr common::u32 kMaxDamageRects = 32;

enum class MessageType : common::u16 {
  kHelloReq = 1,
  kHelloAck = 2,
  kErrorEvt = 3,

  kPingEvt = 10,
  kPongReq = 11,
  kHeartbeatReq = 12,

  kCreateWindowReq = 100,
  kCreateWindowAck = 101,
  kMapWindowReq = 102,
  kUnmapWindowReq = 103,
  kDestroyWindowReq = 104,
  kSetTitleReq = 105,
  kMoveWindowEvt = 106,
  kResizeWindowEvt = 107,
  kFocusChangedEvt = 108,
  kCloseRequestEvt = 109,
  kCloseAckReq = 110,

  kCommitDamageReq = 200,
  kCommitDoneEvt = 201,

  kPointerMotionEvt = 300,
  kPointerButtonEvt = 301,
  kKeyEvt = 302,
};

enum class ProtocolError : common::u32 {
  kOk = 0,
  kBadMagic = 1,
  kBadVersion = 2,
  kBadLength = 3,
  kBadState = 4,
  kBadObject = 5,
  kPermission = 6,
  kResourceLimit = 7,
  kInvalidPayload = 8,
  kInternal = 255,
};

enum MessageFlags : common::u16 {
  kFlagNone = 0,
  kFlagAck = 1 << 0,
  kFlagError = 1 << 1,
  kFlagUrgent = 1 << 2,
};

} // namespace rgui::ipc::v1

#endif // RGUI_IPC_PUBLIC_V1_PROTOCOL_H_
