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

#ifndef RGUI_PLATFORM_VT_GUARD_H_
#define RGUI_PLATFORM_VT_GUARD_H_

#include <memory>

#include "rgui/common/status.h"

namespace rgui::platform {

/// Acquires exclusive control of the current Linux Virtual Terminal.
///
/// On Acquire():
///   1. Switches the VT to KD_GRAPHICS mode (hides text cursor).
///   2. Disables the VT keyboard processing (K_OFF) so that key events
///      are not consumed by the shell's line discipline.
///
/// On Release() or destruction:
///   Restores the original keyboard mode and switches back to KD_TEXT.
///
/// A global emergency restore function is installed as a signal handler
/// for SIGSEGV / SIGABRT / SIGFPE so that a crash does not leave the
/// terminal in an unusable state.
class IVtGuard {
public:
  virtual ~IVtGuard() = default;

  virtual common::Status Acquire() = 0;
  virtual void Release() = 0;
  virtual bool IsAcquired() const = 0;
};

std::unique_ptr<IVtGuard> CreateVtGuard();

/// Force-restore the VT to text mode from any context (signal handler safe).
/// This is a last-resort function for crash recovery.
void EmergencyVtRestore();

} // namespace rgui::platform

#endif // RGUI_PLATFORM_VT_GUARD_H_
