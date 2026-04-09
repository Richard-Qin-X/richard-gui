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

#ifndef RGUI_IPC_PUBLIC_V1_MESSAGES_H_
#define RGUI_IPC_PUBLIC_V1_MESSAGES_H_

#include "rgui/common/types.h"
#include "rgui/ipc/v1/protocol.h"

namespace rgui::ipc::v1 {

#pragma pack(push, 1)

struct MsgHeader {
  common::u32 magic;
  common::u16 major;
  common::u16 minor;
  common::u16 msg_type;
  common::u16 flags;
  common::u32 length;
  common::u64 seq;
  common::u64 object_id;
};

struct HelloReq {
  common::u16 major;
  common::u16 minor;
  common::u64 client_caps;
  common::u32 pid;
  common::u32 uid;
  char app_name[64];
};

struct HelloAck {
  common::u16 major;
  common::u16 minor;
  common::u64 server_caps;
  common::u64 app_id;
  common::u32 heartbeat_interval_ms;
  common::u32 heartbeat_timeout_ms;
};

struct ErrorEvt {
  common::u32 code;
  common::u64 failed_seq;
  char message[96];
};

struct Rect {
  common::i32 x;
  common::i32 y;
  common::u32 width;
  common::u32 height;
};

struct CreateWindowReq {
  common::i32 x;
  common::i32 y;
  common::u32 width;
  common::u32 height;
  common::u32 min_width;
  common::u32 min_height;
  common::u32 flags;
};

struct CreateWindowAck {
  common::u64 window_id;
  common::u64 surface_id;
  common::u32 width;
  common::u32 height;
  common::u32 pixel_format;
  common::u32 stride_bytes;
  common::u32 buffer_count;
  common::i32 shm_fd_placeholder;
  common::u64 shm_size;
};

struct CommitDamageReq {
  common::u64 window_id;
  common::u32 buffer_index;
  common::u32 rect_count;
  Rect rects[kMaxDamageRects];
};

struct PointerMotionEvt {
  common::u64 ts_ns;
  common::i32 screen_x;
  common::i32 screen_y;
  common::i32 local_x;
  common::i32 local_y;
  common::u64 target_window_id;
  common::u32 buttons_mask;
};

struct PointerButtonEvt {
  common::u64 ts_ns;
  common::u32 button;
  common::u32 state;
  common::i32 screen_x;
  common::i32 screen_y;
  common::i32 local_x;
  common::i32 local_y;
  common::u64 target_window_id;
};

struct KeyEvt {
  common::u64 ts_ns;
  common::u32 linux_keycode;
  common::u32 state;
  common::u32 modifiers;
  common::u64 target_window_id;
};

#pragma pack(pop)

} // namespace rgui::ipc::v1

#endif // RGUI_IPC_PUBLIC_V1_MESSAGES_H_
