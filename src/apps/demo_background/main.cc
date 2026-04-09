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
#include "rgui/common/runtime_paths.h"
#include "rgui/common/window_flags.h"
#include "rgui/server/theme_layout.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

constexpr rgui::common::u32 kDefaultScreenWidth = 1024;
constexpr rgui::common::u32 kDefaultScreenHeight = 768;
constexpr auto kIdleSleep = std::chrono::milliseconds(16);

struct ScreenMode {
  rgui::common::u32 width = kDefaultScreenWidth;
  rgui::common::u32 height = kDefaultScreenHeight;
};

std::optional<rgui::common::u32> ReadPositiveU32Env(const char* name) {
  const char* value = std::getenv(name);
  if (value == nullptr || value[0] == '\0') {
    return std::nullopt;
  }

  char* end = nullptr;
  const unsigned long parsed = std::strtoul(value, &end, 10);
  if (end == value || *end != '\0' || parsed == 0UL) {
    return std::nullopt;
  }
  return static_cast<rgui::common::u32>(parsed);
}

std::string ResolveFbDevicePath() {
  const char* fb_device = std::getenv("RGUI_FB_DEVICE");
  if (fb_device != nullptr && fb_device[0] != '\0') {
    return std::string(fb_device);
  }

  const char* fb_dir = std::getenv("RGUI_FB_DIR");
  if (fb_dir != nullptr && fb_dir[0] != '\0') {
    const std::string base(fb_dir);
    if (!base.empty() && base.back() == '/') {
      return base + "fb0";
    }
    return base + "/fb0";
  }

  return std::string("/dev/fb0");
}

ScreenMode ResolveScreenMode() {
  ScreenMode mode{};

  const auto env_width = ReadPositiveU32Env("RGUI_SCREEN_WIDTH");
  const auto env_height = ReadPositiveU32Env("RGUI_SCREEN_HEIGHT");
  if (env_width.has_value() && env_height.has_value()) {
    mode.width = *env_width;
    mode.height = *env_height;
    return mode;
  }

  const std::string fb_path = ResolveFbDevicePath();
  const int fb_fd = ::open(fb_path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fb_fd < 0) {
    return mode;
  }

  fb_var_screeninfo vinfo{};
  if (::ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) == 0 &&
      vinfo.xres > 0U && vinfo.yres > 0U) {
    mode.width = static_cast<rgui::common::u32>(vinfo.xres);
    mode.height = static_cast<rgui::common::u32>(vinfo.yres);
  }

  (void)::close(fb_fd);
  return mode;
}

void PutPixel(rgui::client::ICanvas* canvas, rgui::common::i32 x, rgui::common::i32 y,
              rgui::common::u32 argb) {
  if (canvas == nullptr || x < 0 || y < 0) {
    return;
  }
  if (x >= static_cast<rgui::common::i32>(canvas->Width()) ||
      y >= static_cast<rgui::common::i32>(canvas->Height())) {
    return;
  }

  auto* pixels = static_cast<std::uint8_t*>(canvas->Pixels());
  const std::size_t offset =
      static_cast<std::size_t>(y) * static_cast<std::size_t>(canvas->StrideBytes()) +
      static_cast<std::size_t>(x) * sizeof(rgui::common::u32);
  std::memcpy(pixels + offset, &argb, sizeof(argb));
}

void FillCanvas(rgui::client::ICanvas* canvas, rgui::common::u32 color) {
  if (canvas == nullptr) {
    return;
  }
  for (rgui::common::i32 y = 0; y < static_cast<rgui::common::i32>(canvas->Height()); ++y) {
    for (rgui::common::i32 x = 0; x < static_cast<rgui::common::i32>(canvas->Width()); ++x) {
      PutPixel(canvas, x, y, color);
    }
  }
}

} // namespace

int main() {
  auto runtime = rgui::client::CreateClientRuntime();
  if (!runtime) {
    std::cerr << "failed to create client runtime\n";
    return EXIT_FAILURE;
  }

  const std::string socket_path = rgui::common::ResolveIpcSocketPath();
  rgui::common::Status connect_status = runtime->Connect(socket_path, "demo_background");
  if (!connect_status.ok()) {
    std::cerr << "background connect failed: " << connect_status.message() << "\n";
    return EXIT_FAILURE;
  }

  const rgui::server::ServerThemeLayout layout = rgui::server::LoadServerThemeLayout();
  const rgui::common::u32 taskbar_height = layout.taskbar_enabled
      ? static_cast<rgui::common::u32>(std::max<rgui::common::i32>(0, layout.taskbar_height))
      : 0U;
  const ScreenMode screen_mode = ResolveScreenMode();
  const rgui::common::u32 screen_width = screen_mode.width;
  const rgui::common::u32 screen_height = screen_mode.height;
  const rgui::common::u32 background_height =
      (screen_height > taskbar_height) ? (screen_height - taskbar_height) : screen_height;

  rgui::common::Rect bounds{.x = 0,
                            .y = 0,
                            .width = screen_width,
                            .height = background_height};
  rgui::client::IWindow* window =
      runtime->CreateWindow(bounds, rgui::common::kWindowFlagDesktop);
  if (window == nullptr) {
    std::cerr << "background create window failed\n";
    return EXIT_FAILURE;
  }

  FillCanvas(window->Canvas(), 0xFF008080U);
  const rgui::common::RectList full_damage{{.x = 0,
                                            .y = 0,
                                            .width = window->Canvas()->Width(),
                                            .height = window->Canvas()->Height()}};
  (void)window->CommitDamage(full_damage);

  while (true) {
    rgui::common::Status pump_status = runtime->PumpOnce();
    if (!pump_status.ok()) {
      const std::string_view message = pump_status.message();
      if (message == "server requested window close" ||
          message == "server requested client shutdown") {
        return EXIT_SUCCESS;
      }
      std::cerr << "background pump failed: " << message << "\n";
      return EXIT_FAILURE;
    }
    std::this_thread::sleep_for(kIdleSleep);
  }

  return EXIT_SUCCESS;
}
