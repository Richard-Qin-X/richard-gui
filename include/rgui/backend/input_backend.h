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

#ifndef RGUI_BACKEND_PUBLIC_INPUT_BACKEND_H_
#define RGUI_BACKEND_PUBLIC_INPUT_BACKEND_H_

#include <memory>
#include <string>
#include <vector>

#include "rgui/common/status.h"
#include "rgui/common/types.h"

namespace rgui::backend {

enum class InputEventType {
  kPointerMove = 0,
  kPointerButton,
  kKey,
};

enum InputModifier : common::u32 {
  kInputModifierShift = 1U << 0,
  kInputModifierCtrl = 1U << 1,
  kInputModifierAlt = 1U << 2,
  kInputModifierMeta = 1U << 3,
  kInputModifierCapsLock = 1U << 4,
};

struct InputEvent {
  InputEventType type = InputEventType::kPointerMove;
  common::u64 ts_ns = 0;

  common::i32 x = 0;
  common::i32 y = 0;
  common::u32 button = 0;
  common::u32 keycode = 0;
  common::u32 state = 0;
  common::u32 modifiers = 0;
};

class IInputBackend {
public:
  virtual ~IInputBackend() = default;

  virtual common::Status Init() = 0;
  virtual common::Status Poll(std::vector<InputEvent>* out_events) = 0;
  virtual void Shutdown() = 0;

  /// Returns true if the user pressed the emergency exit key combination
  /// (Ctrl+Alt+Backspace).  The server should shut down immediately.
  virtual bool IsEmergencyExitRequested() const { return false; }
};

struct InputBackendEvdevConfig {
  std::string forced_device_path;
  std::string input_root_path;
  std::string mice_device_path;
};

std::unique_ptr<IInputBackend> CreateInputBackendEvdev(
    const InputBackendEvdevConfig& config = {});

} // namespace rgui::backend

#endif // RGUI_BACKEND_PUBLIC_INPUT_BACKEND_H_
