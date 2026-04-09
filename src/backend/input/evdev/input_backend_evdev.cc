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

#include "rgui/backend/input_backend.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace rgui::backend {

namespace {

constexpr int kMaxEventDevices = 64;
constexpr double kDefaultRelSpeed = 0.55;
constexpr double kDefaultAbsSpeed = 1.0;
constexpr double kDefaultVirtualWidth = 1600.0;
constexpr double kDefaultVirtualHeight = 900.0;
constexpr double kTargetRelStep = 6.0;
constexpr double kRelAdaptiveMin = 0.15;
constexpr double kRelAdaptiveMax = 4.0;
constexpr common::u64 kRelPriorityWindowNs = 120000000ULL;

enum class PointerKind {
  kNone = 0,
  kRelative,
  kAbsolute,
  kRelativeAndAbsolute,
};

struct DeviceAccumulator {
  common::i32 rel_dx = 0;
  common::i32 rel_dy = 0;
  bool abs_updated = false;
  bool have_abs_x = false;
  bool have_abs_y = false;
  common::i32 abs_x = 0;
  common::i32 abs_y = 0;
  bool have_last_abs_x = false;
  bool have_last_abs_y = false;
  common::i32 last_abs_x = 0;
  common::i32 last_abs_y = 0;
  double rel_ema_step = kTargetRelStep;
};

struct InputDevice {
  int fd = -1;
  PointerKind kind = PointerKind::kNone;
  bool has_keyboard = false;
  std::string path;
  bool has_abs_bounds = false;
  common::i32 abs_min_x = 0;
  common::i32 abs_max_x = 1;
  common::i32 abs_min_y = 0;
  common::i32 abs_max_y = 1;
  DeviceAccumulator acc;
};

common::Status ErrorFromErrno(int err, const char* prefix) {
  using common::ErrorCode;
  ErrorCode code = ErrorCode::kInternal;

  switch (err) {
  case EINVAL:
    code = ErrorCode::kInvalidArgument;
    break;
  case EACCES:
  case EPERM:
    code = ErrorCode::kPermissionDenied;
    break;
  case ENOENT:
    code = ErrorCode::kNotFound;
    break;
  case EMFILE:
  case ENFILE:
  case ENOMEM:
    code = ErrorCode::kResourceExhausted;
    break;
  default:
    code = ErrorCode::kInternal;
    break;
  }

  std::string message(prefix);
  message.append(": ");
  message.append(std::strerror(err));
  return common::Status(code, message);
}

bool IsBitSet(const unsigned long* bits, int bit_index) {
  const int word_bits = static_cast<int>(sizeof(unsigned long) * 8U);
  const int word_index = bit_index / word_bits;
  const int bit_offset = bit_index % word_bits;
  return (bits[word_index] & (1UL << bit_offset)) != 0;
}

bool IsRelativeCapable(PointerKind kind) {
  return kind == PointerKind::kRelative || kind == PointerKind::kRelativeAndAbsolute;
}

bool IsAbsoluteCapable(PointerKind kind) {
  return kind == PointerKind::kAbsolute || kind == PointerKind::kRelativeAndAbsolute;
}

bool IsKeyboardKeyCode(std::uint16_t code) {
  return code < BTN_MISC;
}

common::u32 ModifierMaskForKey(std::uint16_t code) {
  switch (code) {
  case KEY_LEFTSHIFT:
  case KEY_RIGHTSHIFT:
    return kInputModifierShift;
  case KEY_LEFTCTRL:
  case KEY_RIGHTCTRL:
    return kInputModifierCtrl;
  case KEY_LEFTALT:
  case KEY_RIGHTALT:
    return kInputModifierAlt;
  case KEY_LEFTMETA:
  case KEY_RIGHTMETA:
    return kInputModifierMeta;
  case KEY_CAPSLOCK:
    return kInputModifierCapsLock;
  default:
    return 0U;
  }
}

PointerKind DetectPointerKind(int fd) {
  unsigned long ev_bits[(EV_MAX + 1) / (sizeof(unsigned long) * 8U) + 1] = {};
  if (::ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) < 0) {
    return PointerKind::kNone;
  }

  bool has_rel_axis = false;
  if (IsBitSet(ev_bits, EV_REL)) {
    unsigned long rel_bits[(REL_MAX + 1) / (sizeof(unsigned long) * 8U) + 1] = {};
    if (::ioctl(fd, EVIOCGBIT(EV_REL, sizeof(rel_bits)), rel_bits) >= 0) {
      has_rel_axis = IsBitSet(rel_bits, REL_X) && IsBitSet(rel_bits, REL_Y);
    }
  }

  bool has_abs_axis = false;
  if (IsBitSet(ev_bits, EV_ABS)) {
    unsigned long abs_bits[(ABS_MAX + 1) / (sizeof(unsigned long) * 8U) + 1] = {};
    if (::ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) >= 0) {
      has_abs_axis = IsBitSet(abs_bits, ABS_X) && IsBitSet(abs_bits, ABS_Y);
    }
  }

  if (!has_rel_axis && !has_abs_axis) {
    return PointerKind::kNone;
  }

  unsigned long key_bits[(KEY_MAX + 1) / (sizeof(unsigned long) * 8U) + 1] = {};
  if (::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0) {
    if (has_rel_axis && has_abs_axis) {
      return PointerKind::kRelativeAndAbsolute;
    }
    return has_rel_axis ? PointerKind::kRelative : PointerKind::kAbsolute;
  }

  if (!IsBitSet(key_bits, BTN_LEFT)) {
    return PointerKind::kNone;
  }

  if (has_rel_axis && has_abs_axis) {
    return PointerKind::kRelativeAndAbsolute;
  }
  return has_rel_axis ? PointerKind::kRelative : PointerKind::kAbsolute;
}

bool DetectKeyboardKind(int fd) {
  unsigned long ev_bits[(EV_MAX + 1) / (sizeof(unsigned long) * 8U) + 1] = {};
  if (::ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) < 0) {
    return false;
  }
  if (!IsBitSet(ev_bits, EV_KEY)) {
    return false;
  }

  unsigned long key_bits[(KEY_MAX + 1) / (sizeof(unsigned long) * 8U) + 1] = {};
  if (::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0) {
    return false;
  }

  return IsBitSet(key_bits, KEY_A) || IsBitSet(key_bits, KEY_ENTER) ||
         IsBitSet(key_bits, KEY_SPACE);
}

common::u32 MapPointerButton(std::uint16_t code) {
  switch (code) {
  case BTN_LEFT:
    return 1;
  case BTN_RIGHT:
    return 2;
  case BTN_MIDDLE:
    return 3;
  default:
    return 0;
  }
}

double ReadPointerSpeedEnv(const char* name, double fallback) {
  const char* value = std::getenv(name);
  if (value == nullptr || value[0] == '\0') {
    return fallback;
  }

  char* end = nullptr;
  const double parsed = std::strtod(value, &end);
  if (end == value || parsed <= 0.0 || !std::isfinite(parsed)) {
    return fallback;
  }
  return parsed;
}

common::u64 EventTimeNs(const input_event& event) {
  return static_cast<common::u64>(event.time.tv_sec) * 1000000000ULL +
         static_cast<common::u64>(event.time.tv_usec) * 1000ULL;
}

std::string JoinPath(std::string_view parent, std::string_view child) {
  if (parent.empty()) {
    return std::string(child);
  }
  if (parent.back() == '/') {
    return std::string(parent) + std::string(child);
  }
  return std::string(parent) + "/" + std::string(child);
}

std::string ResolveInputRootPath(const InputBackendEvdevConfig& config) {
  if (!config.input_root_path.empty()) {
    return config.input_root_path;
  }

  const char* env_root = std::getenv("RGUI_INPUT_ROOT");
  if (env_root != nullptr && env_root[0] != '\0') {
    return std::string(env_root);
  }

  return std::string("/dev/input");
}

std::string ResolveMiceDevicePath(const InputBackendEvdevConfig& config,
                                  std::string_view input_root_path) {
  if (!config.mice_device_path.empty()) {
    return config.mice_device_path;
  }

  const char* env_path = std::getenv("RGUI_INPUT_MICE_DEVICE");
  if (env_path != nullptr && env_path[0] != '\0') {
    return std::string(env_path);
  }

  return JoinPath(input_root_path, "mice");
}

std::string ResolveForcedDevicePath(const InputBackendEvdevConfig& config) {
  if (!config.forced_device_path.empty()) {
    return config.forced_device_path;
  }

  const char* env_path = std::getenv("RGUI_INPUT_DEVICE");
  if (env_path != nullptr && env_path[0] != '\0') {
    return std::string(env_path);
  }

  return std::string();
}

} // namespace

class EvdevInputBackend final : public IInputBackend {
public:
  explicit EvdevInputBackend(const InputBackendEvdevConfig& config)
      : input_root_path_(ResolveInputRootPath(config)),
        mice_device_path_(ResolveMiceDevicePath(config, input_root_path_)),
        forced_device_path_(ResolveForcedDevicePath(config)) {}

  ~EvdevInputBackend() override {
    Shutdown();
  }

  common::Status Init() override {
    if (!devices_.empty()) {
      return common::Status(common::ErrorCode::kBadState, "Init: backend already initialized");
    }

    pointer_speed_rel_ = ReadPointerSpeedEnv("RGUI_POINTER_SPEED", kDefaultRelSpeed);
    pointer_speed_abs_ = ReadPointerSpeedEnv("RGUI_POINTER_SPEED_ABS", kDefaultAbsSpeed);
    virtual_width_ = ReadPointerSpeedEnv("RGUI_POINTER_VIRTUAL_WIDTH", kDefaultVirtualWidth);
    virtual_height_ = ReadPointerSpeedEnv("RGUI_POINTER_VIRTUAL_HEIGHT", kDefaultVirtualHeight);
    if (virtual_width_ < 64.0) {
      virtual_width_ = kDefaultVirtualWidth;
    }
    if (virtual_height_ < 64.0) {
      virtual_height_ = kDefaultVirtualHeight;
    }

    cursor_x_f_ = virtual_width_ * 0.5;
    cursor_y_f_ = virtual_height_ * 0.5;
    cursor_x_ = static_cast<common::i32>(std::lround(cursor_x_f_));
    cursor_y_ = static_cast<common::i32>(std::lround(cursor_y_f_));

    if (!forced_device_path_.empty()) {
      return AddForcedDevice(forced_device_path_.c_str());
    }

    common::Status scan_status = ScanAllEventDevices();
    common::Status mice_status = UpdateMiceFallbackState();

    inotify_fd_ = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (inotify_fd_ >= 0) {
      inotify_watch_ = ::inotify_add_watch(inotify_fd_, input_root_path_.c_str(),
                                           IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_MOVED_FROM);
      if (inotify_watch_ < 0) {
        ::close(inotify_fd_);
        inotify_fd_ = -1;
      }
    }

    if (!devices_.empty()) {
      return common::Status::Ok();
    }
    if (!mice_status.ok()) {
      return mice_status;
    }
    return scan_status;
  }

  common::Status Poll(std::vector<InputEvent>* out_events) override {
    if (out_events == nullptr) {
      return common::Status(common::ErrorCode::kInvalidArgument, "Poll: out_events is null");
    }
    out_events->clear();

    if (rescan_needed_) {
      (void)ScanAllEventDevices();
      (void)UpdateMiceFallbackState();
      rescan_needed_ = false;
    }

    std::vector<pollfd> fds;
    fds.reserve(devices_.size() + (inotify_fd_ >= 0 ? 1U : 0U) + (mice_fd_ >= 0 ? 1U : 0U));

    if (inotify_fd_ >= 0) {
      pollfd inotify_poll{};
      inotify_poll.fd = inotify_fd_;
      inotify_poll.events = POLLIN;
      fds.push_back(inotify_poll);
    }

    const bool has_mice = mice_fd_ >= 0;
    if (has_mice) {
      pollfd mice_poll{};
      mice_poll.fd = mice_fd_;
      mice_poll.events = POLLIN;
      fds.push_back(mice_poll);
    }

    for (const InputDevice& dev : devices_) {
      pollfd p{};
      p.fd = dev.fd;
      p.events = POLLIN;
      fds.push_back(p);
    }

    if (fds.empty()) {
      return common::Status::Ok();
    }

    const int poll_rc = ::poll(fds.data(), static_cast<nfds_t>(fds.size()), 0);
    if (poll_rc == 0) {
      return common::Status::Ok();
    }
    if (poll_rc < 0) {
      if (errno == EINTR) {
        return common::Status::Ok();
      }
      return ErrorFromErrno(errno, "poll input devices failed");
    }

    std::size_t offset = 0;
    if (inotify_fd_ >= 0) {
      if ((fds[0].revents & POLLIN) != 0) {
        DrainInotify();
      }
      offset = 1;
    }

    if (has_mice) {
      const pollfd& mice_p = fds[offset];
      if ((mice_p.revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
        common::Status mice_status = ReadMiceEvents(out_events);
        if (!mice_status.ok()) {
          CloseMiceFallback();
        }
      }
      ++offset;
    }

    std::vector<std::size_t> remove_indices;
    for (std::size_t i = 0; i < devices_.size(); ++i) {
      const pollfd& p = fds[offset + i];
      if ((p.revents & (POLLIN | POLLERR | POLLHUP)) == 0) {
        continue;
      }

      bool eof = false;
      common::Status st = ReadEventsFromDevice(i, out_events, &eof);
      if (!st.ok()) {
        return st;
      }
      if (eof) {
        remove_indices.push_back(i);
      }
    }

    for (std::size_t idx = remove_indices.size(); idx > 0; --idx) {
      const std::size_t remove_at = remove_indices[idx - 1];
      if (remove_at < devices_.size()) {
        ::close(devices_[remove_at].fd);
        devices_.erase(devices_.begin() + static_cast<std::ptrdiff_t>(remove_at));
      }
    }

    if (rescan_needed_) {
      (void)ScanAllEventDevices();
      (void)UpdateMiceFallbackState();
      rescan_needed_ = false;
    }

    return common::Status::Ok();
  }

  void Shutdown() override {
    CloseMiceFallback();

    for (InputDevice& dev : devices_) {
      if (dev.fd >= 0) {
        ::close(dev.fd);
      }
    }
    devices_.clear();

    if (inotify_watch_ >= 0 && inotify_fd_ >= 0) {
      (void)::inotify_rm_watch(inotify_fd_, inotify_watch_);
    }
    inotify_watch_ = -1;

    if (inotify_fd_ >= 0) {
      ::close(inotify_fd_);
    }
    inotify_fd_ = -1;

    cursor_x_ = 0;
    cursor_y_ = 0;
    cursor_x_f_ = 0.0;
    cursor_y_f_ = 0.0;
    pointer_speed_rel_ = kDefaultRelSpeed;
    pointer_speed_abs_ = kDefaultAbsSpeed;
    virtual_width_ = kDefaultVirtualWidth;
    virtual_height_ = kDefaultVirtualHeight;
    last_rel_event_ts_ns_ = 0;
    key_modifiers_ = 0;
    rescan_needed_ = false;
  }

private:
  bool HasPointerDevice() const {
    for (const InputDevice& dev : devices_) {
      if (dev.kind != PointerKind::kNone) {
        return true;
      }
    }
    return false;
  }

  common::Status UpdateMiceFallbackState() {
    if (HasPointerDevice()) {
      CloseMiceFallback();
      return common::Status::Ok();
    }

    if (mice_fd_ >= 0) {
      return common::Status::Ok();
    }

    const int mice_fd = ::open(mice_device_path_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (mice_fd < 0) {
      std::string error_prefix = "open mice device failed (" + mice_device_path_ + ")";
      return ErrorFromErrno(errno, error_prefix.c_str());
    }

    mice_fd_ = mice_fd;
    mice_packet_used_ = 0;
    last_buttons_mask_ = 0;
    return common::Status::Ok();
  }

  void CloseMiceFallback() {
    if (mice_fd_ >= 0) {
      ::close(mice_fd_);
    }
    mice_fd_ = -1;
    mice_packet_used_ = 0;
    last_buttons_mask_ = 0;
  }

  common::Status ReadMiceEvents(std::vector<InputEvent>* out_events) {
    while (true) {
      const std::size_t need = 3U - mice_packet_used_;
      const ssize_t n = ::read(mice_fd_, mice_packet_ + mice_packet_used_, need);

      if (n > 0) {
        mice_packet_used_ += static_cast<std::size_t>(n);
        if (mice_packet_used_ < 3U) {
          continue;
        }

        ProcessMicePacket(out_events);
        mice_packet_used_ = 0;
        continue;
      }

      if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        return common::Status::Ok();
      }
      if (n < 0 && errno == EINTR) {
        continue;
      }
      if (n == 0) {
        return common::Status(common::ErrorCode::kBadState,
                              "Poll: mice device reached EOF");
      }
      std::string error_prefix = "read mice device failed (" + mice_device_path_ + ")";
      return ErrorFromErrno(errno, error_prefix.c_str());
    }
  }

  void ProcessMicePacket(std::vector<InputEvent>* out_events) {
    const unsigned char b0 = mice_packet_[0];
    const unsigned char b1 = mice_packet_[1];
    const unsigned char b2 = mice_packet_[2];

    const common::i32 dx = static_cast<common::i32>(static_cast<signed char>(b1));
    const common::i32 dy = static_cast<common::i32>(static_cast<signed char>(b2));
    ApplyMotionDelta(static_cast<double>(dx) * pointer_speed_rel_,
                     -static_cast<double>(dy) * pointer_speed_rel_,
                     LastMonotonicNs(), out_events);

    const common::u32 buttons = static_cast<common::u32>(b0 & 0x07U);
    if (buttons != last_buttons_mask_) {
      EmitMiceButton(out_events, 0x01U, 1U, buttons);
      EmitMiceButton(out_events, 0x02U, 2U, buttons);
      EmitMiceButton(out_events, 0x04U, 3U, buttons);
      last_buttons_mask_ = buttons;
    }
  }

  void EmitMiceButton(std::vector<InputEvent>* out_events, common::u32 bit,
                      common::u32 button_id, common::u32 mask) {
    const bool was_down = (last_buttons_mask_ & bit) != 0U;
    const bool now_down = (mask & bit) != 0U;
    if (was_down == now_down) {
      return;
    }

    InputEvent out{};
    out.type = InputEventType::kPointerButton;
    out.ts_ns = LastMonotonicNs();
    out.x = cursor_x_;
    out.y = cursor_y_;
    out.button = button_id;
    out.state = now_down ? 1U : 0U;
    out_events->push_back(out);
  }

  common::u64 LastMonotonicNs() const {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<common::u64>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
  }

  common::Status AddForcedDevice(const char* forced_path) {
    const int fd = ::open(forced_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
      return ErrorFromErrno(errno, "open forced input device failed");
    }

    const PointerKind kind = DetectPointerKind(fd);
    const bool has_keyboard = DetectKeyboardKind(fd);
    if (kind == PointerKind::kNone && !has_keyboard) {
      ::close(fd);
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "Init: forced device is neither pointer nor keyboard");
    }

    InputDevice dev{};
    dev.fd = fd;
    dev.kind = kind;
    dev.has_keyboard = has_keyboard;
    dev.path = forced_path;
    ConfigureAbsBounds(&dev);
    devices_.push_back(std::move(dev));
    return common::Status::Ok();
  }

  bool HasPath(const std::string& path) const {
    for (const InputDevice& dev : devices_) {
      if (dev.path == path) {
        return true;
      }
    }
    return false;
  }

  common::Status ScanAllEventDevices() {
    common::Status last_error(common::ErrorCode::kNotFound,
                  "Init: no usable evdev input device");

    for (int i = 0; i < kMaxEventDevices; ++i) {
      const std::string path = JoinPath(input_root_path_, "event" + std::to_string(i));
      if (HasPath(path)) {
        continue;
      }

      const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (fd < 0) {
        const int err = errno;
        if (err != ENOENT && err != ENODEV) {
          last_error = ErrorFromErrno(err, "open input device failed");
        }
        continue;
      }

      const PointerKind kind = DetectPointerKind(fd);
      const bool has_keyboard = DetectKeyboardKind(fd);
      if (kind == PointerKind::kNone && !has_keyboard) {
        ::close(fd);
        continue;
      }

      InputDevice dev{};
      dev.fd = fd;
      dev.kind = kind;
      dev.has_keyboard = has_keyboard;
      dev.path = path;
      ConfigureAbsBounds(&dev);
      devices_.push_back(std::move(dev));
    }

    if (!devices_.empty()) {
      return common::Status::Ok();
    }
    return last_error;
  }

  void DrainInotify() {
    char buffer[1024];
    while (true) {
      const ssize_t n = ::read(inotify_fd_, buffer, sizeof(buffer));
      if (n > 0) {
        rescan_needed_ = true;
        continue;
      }
      if (n < 0 && errno == EINTR) {
        continue;
      }
      break;
    }
  }

  common::Status ReadEventsFromDevice(std::size_t index, std::vector<InputEvent>* out_events,
                                      bool* eof) {
    if (eof == nullptr) {
      return common::Status(common::ErrorCode::kInvalidArgument, "ReadEventsFromDevice: eof null");
    }
    *eof = false;

    InputDevice& dev = devices_[index];
    input_event event{};

    while (true) {
      const ssize_t n = ::read(dev.fd, &event, sizeof(event));
      if (n == static_cast<ssize_t>(sizeof(event))) {
        HandleEvent(dev, event, out_events);
        continue;
      }

      if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        return common::Status::Ok();
      }
      if (n < 0 && errno == EINTR) {
        continue;
      }
      if (n == 0) {
        *eof = true;
        return common::Status::Ok();
      }
      if (n > 0 && n < static_cast<ssize_t>(sizeof(event))) {
        return common::Status(common::ErrorCode::kInternal,
                              "Poll: short read from input device");
      }

      if (errno == ENODEV || errno == ENXIO) {
        *eof = true;
        return common::Status::Ok();
      }
      return ErrorFromErrno(errno, "read input event failed");
    }
  }

  void HandleEvent(InputDevice& dev, const input_event& event, std::vector<InputEvent>* out_events) {
    if (event.type == EV_REL && IsRelativeCapable(dev.kind)) {
      last_rel_event_ts_ns_ = EventTimeNs(event);
      if (event.code == REL_X) {
        dev.acc.rel_dx += event.value;
      } else if (event.code == REL_Y) {
        dev.acc.rel_dy += event.value;
      }
      return;
    }

    if (event.type == EV_ABS && IsAbsoluteCapable(dev.kind)) {
      const common::u64 ts = EventTimeNs(event);
      if (last_rel_event_ts_ns_ > 0 && ts >= last_rel_event_ts_ns_ &&
          ts - last_rel_event_ts_ns_ <= kRelPriorityWindowNs) {
        return;
      }

      if (event.code == ABS_X) {
        if (dev.acc.have_last_abs_x && event.value != dev.acc.last_abs_x) {
          dev.acc.abs_updated = true;
        }
        dev.acc.abs_x = event.value;
        dev.acc.have_abs_x = true;
        dev.acc.last_abs_x = event.value;
        dev.acc.have_last_abs_x = true;
      } else if (event.code == ABS_Y) {
        if (dev.acc.have_last_abs_y && event.value != dev.acc.last_abs_y) {
          dev.acc.abs_updated = true;
        }
        dev.acc.abs_y = event.value;
        dev.acc.have_abs_y = true;
        dev.acc.last_abs_y = event.value;
        dev.acc.have_last_abs_y = true;
      }
      return;
    }

    if (event.type == EV_KEY) {
      const common::u32 button = MapPointerButton(event.code);
      if (button != 0U) {
        InputEvent out{};
        out.type = InputEventType::kPointerButton;
        out.ts_ns = EventTimeNs(event);
        out.x = cursor_x_;
        out.y = cursor_y_;
        out.button = button;
        out.state = event.value > 0 ? 1U : 0U;
        out.modifiers = key_modifiers_;
        out_events->push_back(out);
      } else if (IsKeyboardKeyCode(event.code) && event.value >= 0) {
        const common::u32 modifier_mask = ModifierMaskForKey(event.code);
        if (modifier_mask != 0U) {
          if (event.code == KEY_CAPSLOCK) {
            if (event.value == 1) {
              key_modifiers_ ^= modifier_mask;
            }
          } else if (event.value > 0) {
            key_modifiers_ |= modifier_mask;
          } else {
            key_modifiers_ &= ~modifier_mask;
          }
        }

        // Ctrl+Alt+Backspace emergency exit (like X11 "zap").
        if (event.code == KEY_BACKSPACE && event.value == 1 &&
            (key_modifiers_ & kInputModifierCtrl) != 0U &&
            (key_modifiers_ & kInputModifierAlt) != 0U) {
          emergency_exit_requested_ = true;
        }

        InputEvent out{};
        out.type = InputEventType::kKey;
        out.ts_ns = EventTimeNs(event);
        out.x = cursor_x_;
        out.y = cursor_y_;
        out.keycode = static_cast<common::u32>(event.code);
        out.state = static_cast<common::u32>(event.value <= 2 ? event.value : 1);
        out.modifiers = key_modifiers_;
        out_events->push_back(out);
      }
      return;
    }

    if (event.type == EV_SYN && event.code == SYN_REPORT) {
      const common::u64 ts = EventTimeNs(event);

      if (dev.acc.abs_updated && dev.acc.have_abs_x && dev.acc.have_abs_y && dev.has_abs_bounds) {
        const double nx = NormalizeAbs(dev.acc.abs_x, dev.abs_min_x, dev.abs_max_x);
        const double ny = NormalizeAbs(dev.acc.abs_y, dev.abs_min_y, dev.abs_max_y);
        ApplyAbsolutePosition(nx, ny, ts, out_events);
      }

      const common::i32 rel_step = std::max(std::abs(dev.acc.rel_dx), std::abs(dev.acc.rel_dy));
      if (rel_step > 0) {
        dev.acc.rel_ema_step = dev.acc.rel_ema_step * 0.90 + static_cast<double>(rel_step) * 0.10;
      }
      const double adaptive =
          std::clamp(kTargetRelStep / std::max(1.0, dev.acc.rel_ema_step), kRelAdaptiveMin,
                     kRelAdaptiveMax);
      const double dx = static_cast<double>(dev.acc.rel_dx) * pointer_speed_rel_ * adaptive;
      const double dy = static_cast<double>(dev.acc.rel_dy) * pointer_speed_rel_ * adaptive;

      ApplyMotionDelta(dx, dy, ts, out_events);

      dev.acc.rel_dx = 0;
      dev.acc.rel_dy = 0;
      dev.acc.abs_updated = false;
    }
  }

  void ConfigureAbsBounds(InputDevice* dev) {
    if (dev == nullptr || !IsAbsoluteCapable(dev->kind)) {
      return;
    }

    input_absinfo x_info{};
    input_absinfo y_info{};
    if (::ioctl(dev->fd, EVIOCGABS(ABS_X), &x_info) != 0) {
      return;
    }
    if (::ioctl(dev->fd, EVIOCGABS(ABS_Y), &y_info) != 0) {
      return;
    }

    if (x_info.maximum <= x_info.minimum || y_info.maximum <= y_info.minimum) {
      return;
    }

    dev->has_abs_bounds = true;
    dev->abs_min_x = x_info.minimum;
    dev->abs_max_x = x_info.maximum;
    dev->abs_min_y = y_info.minimum;
    dev->abs_max_y = y_info.maximum;
  }

  static double NormalizeAbs(common::i32 value, common::i32 min_value, common::i32 max_value) {
    if (max_value <= min_value) {
      return 0.5;
    }
    const double denom = static_cast<double>(max_value - min_value);
    const double num = static_cast<double>(value - min_value);
    return std::clamp(num / denom, 0.0, 1.0);
  }

  void ApplyAbsolutePosition(double nx, double ny, common::u64 ts_ns,
                             std::vector<InputEvent>* out_events) {
    const double target_x = nx * virtual_width_;
    const double target_y = ny * virtual_height_;

    // ABS devices publish absolute coordinates, so snap directly to mapped target.
    cursor_x_f_ = target_x;
    cursor_y_f_ = target_y;
    ApplyMotionDelta(0.0, 0.0, ts_ns, out_events);
  }

  void ApplyMotionDelta(double dx, double dy, common::u64 ts_ns, std::vector<InputEvent>* out_events) {
    cursor_x_f_ += dx;
    cursor_y_f_ += dy;

    cursor_x_f_ = std::clamp(cursor_x_f_, 0.0, virtual_width_);
    cursor_y_f_ = std::clamp(cursor_y_f_, 0.0, virtual_height_);

    const common::i32 new_x = static_cast<common::i32>(std::lround(cursor_x_f_));
    const common::i32 new_y = static_cast<common::i32>(std::lround(cursor_y_f_));
    if (new_x == cursor_x_ && new_y == cursor_y_) {
      return;
    }

    cursor_x_ = new_x;
    cursor_y_ = new_y;

    InputEvent out{};
    out.type = InputEventType::kPointerMove;
    out.ts_ns = ts_ns;
    out.x = cursor_x_;
    out.y = cursor_y_;
    out_events->push_back(out);
  }

  std::vector<InputDevice> devices_;

  std::string input_root_path_;
  std::string mice_device_path_;
  std::string forced_device_path_;

  int mice_fd_ = -1;
  unsigned char mice_packet_[3] = {0, 0, 0};
  std::size_t mice_packet_used_ = 0;
  common::u32 last_buttons_mask_ = 0;

  int inotify_fd_ = -1;
  int inotify_watch_ = -1;
  bool rescan_needed_ = false;

  common::i32 cursor_x_ = 0;
  common::i32 cursor_y_ = 0;
  double cursor_x_f_ = 0.0;
  double cursor_y_f_ = 0.0;
  double pointer_speed_rel_ = kDefaultRelSpeed;
  double pointer_speed_abs_ = kDefaultAbsSpeed;
  double virtual_width_ = kDefaultVirtualWidth;
  double virtual_height_ = kDefaultVirtualHeight;
  common::u64 last_rel_event_ts_ns_ = 0;
  common::u32 key_modifiers_ = 0;
  bool emergency_exit_requested_ = false;

  bool IsEmergencyExitRequested() const override {
    return emergency_exit_requested_;
  }
};

std::unique_ptr<IInputBackend> CreateInputBackendEvdev(
    const InputBackendEvdevConfig& config) {
  return std::make_unique<EvdevInputBackend>(config);
}

} // namespace rgui::backend
