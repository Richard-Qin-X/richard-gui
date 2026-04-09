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

#include "rgui/platform/vt_guard.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <memory>

#include <fcntl.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace rgui::platform {

namespace {

/// We keep a global fd so that the signal handler can restore the VT
/// even if the VtGuard object has been destroyed or the heap is corrupt.
int g_emergency_tty_fd = -1;
long g_emergency_saved_kb_mode = K_UNICODE;

void EmergencySignalHandler(int sig) {
  EmergencyVtRestore();

  // Re-raise with the default handler so we get a core dump / proper exit.
  std::signal(sig, SIG_DFL);
  std::raise(sig);
}

void InstallEmergencySignalHandlers() {
  std::signal(SIGSEGV, EmergencySignalHandler);
  std::signal(SIGABRT, EmergencySignalHandler);
  std::signal(SIGFPE, EmergencySignalHandler);
  std::signal(SIGBUS, EmergencySignalHandler);
  std::signal(SIGINT, EmergencySignalHandler);
  std::signal(SIGTERM, EmergencySignalHandler);
}

class PosixVtGuard final : public IVtGuard {
public:
  ~PosixVtGuard() override { Release(); }

  common::Status Acquire() override {
    if (acquired_) {
      return common::Status(common::ErrorCode::kBadState,
                            "VtGuard::Acquire: already acquired");
    }

    // Try the controlling terminal first, then fall back to /dev/tty0.
    tty_fd_ = ::open("/dev/tty", O_RDWR | O_CLOEXEC);
    if (tty_fd_ < 0) {
      tty_fd_ = ::open("/dev/tty0", O_RDWR | O_CLOEXEC);
    }
    if (tty_fd_ < 0) {
      // No controlling terminal at all — we might be running inside an
      // X/Wayland session or via SSH.  Skip VT management gracefully.
      return common::Status::Ok();
    }

    // Verify this is actually a VT by trying KDGETMODE.
    long current_mode = 0;
    if (::ioctl(tty_fd_, KDGETMODE, &current_mode) < 0) {
      // Not a VT (e.g. a pseudo-terminal).  Close and skip.
      ::close(tty_fd_);
      tty_fd_ = -1;
      return common::Status::Ok();
    }

    // Save the current keyboard mode so we can restore it later.
    if (::ioctl(tty_fd_, KDGKBMODE, &saved_kb_mode_) < 0) {
      saved_kb_mode_ = K_UNICODE;
    }

    // Switch to graphics mode — this hides the text cursor and prevents
    // the console subsystem from painting over our framebuffer.
    if (::ioctl(tty_fd_, KDSETMODE, KD_GRAPHICS) < 0) {
      const int err = errno;
      ::close(tty_fd_);
      tty_fd_ = -1;
      std::string msg = "KDSETMODE KD_GRAPHICS failed: ";
      msg.append(std::strerror(err));
      return common::Status(common::ErrorCode::kInternal, msg);
    }

    // Turn off the VT's keyboard processing.  This prevents the shell's line
    // discipline from consuming keystrokes — our evdev backend will be the
    // sole consumer of keyboard input.
    if (::ioctl(tty_fd_, KDSKBMODE, K_OFF) < 0) {
      // K_OFF is only available on kernels >= 3.14.  Fall back to K_RAW.
      (void)::ioctl(tty_fd_, KDSKBMODE, K_RAW);
    }

    // Populate globals for the emergency signal handler.
    g_emergency_tty_fd = tty_fd_;
    g_emergency_saved_kb_mode = saved_kb_mode_;
    InstallEmergencySignalHandlers();

    acquired_ = true;
    return common::Status::Ok();
  }

  void Release() override {
    if (!acquired_ || tty_fd_ < 0) {
      return;
    }

    // Always restore to K_UNICODE — the safest, most universally usable mode.
    // We do NOT blindly restore saved_kb_mode_ because it might itself be
    // K_RAW or K_OFF (e.g. from a nested / interrupted session).
    (void)::ioctl(tty_fd_, KDSKBMODE, K_UNICODE);

    // Switch back to text mode.
    (void)::ioctl(tty_fd_, KDSETMODE, KD_TEXT);

    ::close(tty_fd_);
    tty_fd_ = -1;
    acquired_ = false;

    // Clear the global so the signal handler doesn't double-close.
    g_emergency_tty_fd = -1;
  }

  bool IsAcquired() const override { return acquired_; }

private:
  int tty_fd_ = -1;
  long saved_kb_mode_ = K_UNICODE;
  bool acquired_ = false;
};

} // namespace

std::unique_ptr<IVtGuard> CreateVtGuard() {
  return std::make_unique<PosixVtGuard>();
}

void EmergencyVtRestore() {
  // This function must be safe to call from a signal handler — no heap
  // allocation, no exceptions, no non-reentrant functions.
  int fd = g_emergency_tty_fd;
  if (fd < 0) {
    // Try to open a fresh fd as a last resort.
    fd = ::open("/dev/tty0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
      return;
    }
    (void)::ioctl(fd, KDSKBMODE, K_UNICODE);
    (void)::ioctl(fd, KDSETMODE, KD_TEXT);
    ::close(fd);
    return;
  }

  (void)::ioctl(fd, KDSKBMODE, K_UNICODE);
  (void)::ioctl(fd, KDSETMODE, KD_TEXT);
}

} // namespace rgui::platform
