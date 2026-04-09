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

#ifndef RGUI_SERVER_BOOTSTRAP_RUNTIME_INPUT_EVENT_MAPPER_H_
#define RGUI_SERVER_BOOTSTRAP_RUNTIME_INPUT_EVENT_MAPPER_H_

#include "runtime_pointer_target_resolver.h"
#include "rgui/backend/input_backend.h"
#include "rgui/ipc/protocol_v1.h"

namespace rgui::server {

inline ipc::v1::InputEvent BuildPointerMoveEvent(const RuntimePointerTarget& target) {
  ipc::v1::InputEvent event{};
  event.window_id = target.window_id;
  event.type = ipc::v1::InputEventType::kPointerMove;
  event.local_x = target.client_local.x;
  event.local_y = target.client_local.y;
  return event;
}

inline ipc::v1::InputEvent BuildPointerButtonEvent(const RuntimePointerTarget& target,
                                                   bool pressed) {
  ipc::v1::InputEvent event{};
  event.window_id = target.window_id;
  event.type = ipc::v1::InputEventType::kPointerButton;
  event.local_x = target.client_local.x;
  event.local_y = target.client_local.y;
  event.button = 1U;
  event.state = pressed ? 1U : 0U;
  return event;
}

inline ipc::v1::InputEvent BuildKeyEvent(common::u64 window_id,
                                         const backend::InputEvent& key_event) {
  ipc::v1::InputEvent event{};
  event.window_id = window_id;
  event.type = ipc::v1::InputEventType::kKey;
  event.keycode = key_event.keycode;
  event.state = key_event.state;
  event.modifiers = key_event.modifiers;
  return event;
}

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_RUNTIME_INPUT_EVENT_MAPPER_H_
