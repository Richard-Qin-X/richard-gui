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
#include "rgui/common/ascii_bitmap_font.h"
#include "rgui/common/runtime_paths.h"
#include "rgui/common/window_flags.h"
#include "rgui/server/theme_layout.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <linux/fb.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

constexpr rgui::common::u32 kDefaultScreenWidth = 1024;
constexpr rgui::common::u32 kDefaultScreenHeight = 768;
constexpr rgui::common::u32 kMinTaskbarHeight = 28;
constexpr auto kIdleSleep = std::chrono::milliseconds(8);

constexpr rgui::common::u32 kFace = 0xFFC0C0C0U;
constexpr rgui::common::u32 kHighlight = 0xFFFFFFFFU;
constexpr rgui::common::u32 kShadow = 0xFF808080U;
constexpr rgui::common::u32 kDarkShadow = 0xFF404040U;
constexpr rgui::common::u32 kTextDark = 0xFF101010U;
constexpr rgui::common::u32 kTextLight = 0xFFFFFFFFU;
constexpr rgui::common::u32 kMenuHot = 0xFF000080U;
constexpr rgui::common::u32 kMenuStrip = 0xFF0A246AU;

constexpr rgui::common::u32 kStartButtonWidth = 78;
constexpr rgui::common::u32 kQuickLaunchWidth = 70;
constexpr rgui::common::u32 kTrayWidth = 86;
constexpr rgui::common::u32 kPowerButtonWidth = 42;
constexpr rgui::common::u32 kPowerButtonGap = 2;
constexpr rgui::common::u32 kPowerButtonCount = 3;
constexpr rgui::common::u32 kTaskButtonMinWidth = 100;
constexpr rgui::common::u32 kTaskButtonMaxWidth = 220;
constexpr rgui::common::u32 kTaskButtonGap = 3;

constexpr rgui::common::i32 kMenuWidth = 220;
constexpr rgui::common::i32 kMenuStripWidth = 28;
constexpr rgui::common::i32 kMenuRowHeight = 20;
constexpr rgui::common::i32 kMenuPadding = 4;

struct ScreenMode {
  rgui::common::u32 width = kDefaultScreenWidth;
  rgui::common::u32 height = kDefaultScreenHeight;
};

enum class PowerButton {
  kShutdown = 0,
  kReboot = 1,
  kExitDesktop = 2,
};

enum class MenuCommand {
  kNone = 0,
  kShutdown,
  kReboot,
  kExitDesktop,
};

struct StartMenuItem {
  std::string_view label;
  MenuCommand command = MenuCommand::kNone;
  bool separator_before = false;
};

constexpr std::array<StartMenuItem, 8> kStartMenuItems = {{
    {"Programs", MenuCommand::kNone, false},
    {"Documents", MenuCommand::kNone, false},
    {"Settings", MenuCommand::kNone, false},
    {"Run...", MenuCommand::kNone, false},
    {"Help", MenuCommand::kNone, false},
    {"Reboot", MenuCommand::kReboot, true},
    {"Shut down", MenuCommand::kShutdown, false},
    {"Exit desktop", MenuCommand::kExitDesktop, false},
}};

struct StartMenuLayout {
  rgui::common::Rect bounds{};
  std::array<rgui::common::Rect, kStartMenuItems.size()> item_rects{};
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

std::string JoinPath(std::string_view parent, std::string_view child) {
  if (parent.empty()) {
    return std::string(child);
  }
  if (parent.back() == '/') {
    return std::string(parent) + std::string(child);
  }
  return std::string(parent) + "/" + std::string(child);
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

std::string ResolveDesktopExecutablePath() {
  const char* explicit_path = std::getenv("RGUI_DESKTOP_EXECUTABLE");
  if (explicit_path != nullptr && explicit_path[0] != '\0') {
    return std::string(explicit_path);
  }

  const char* bin_dir = std::getenv("RGUI_SESSION_BIN_DIR");
  if (bin_dir != nullptr && bin_dir[0] != '\0') {
    return JoinPath(std::string_view(bin_dir), "rgui_demo_desktop");
  }

  const std::string executable_dir = rgui::common::ResolveExecutableDirectory();
  if (!executable_dir.empty()) {
    return JoinPath(executable_dir, "rgui_demo_desktop");
  }

  return std::string("rgui_demo_desktop");
}

void RequestDesktopExit() {
  const pid_t parent = ::getppid();
  if (parent > 1) {
    (void)::kill(parent, SIGTERM);
  }
}

void LaunchDetached(std::string_view executable) {
  if (executable.empty()) {
    return;
  }

  const pid_t pid = ::fork();
  if (pid != 0) {
    return;
  }

  (void)::setsid();
  const std::string path(executable);
  ::execl(path.c_str(), path.c_str(), static_cast<char*>(nullptr));
  _exit(127);
}

void PerformPowerAction(PowerButton action, const std::string& desktop_executable) {
  if (action == PowerButton::kReboot) {
    LaunchDetached(desktop_executable);
    RequestDesktopExit();
    return;
  }
  RequestDesktopExit();
}

void PerformMenuCommand(MenuCommand command, const std::string& desktop_executable) {
  if (command == MenuCommand::kShutdown) {
    PerformPowerAction(PowerButton::kShutdown, desktop_executable);
  } else if (command == MenuCommand::kReboot) {
    PerformPowerAction(PowerButton::kReboot, desktop_executable);
  } else if (command == MenuCommand::kExitDesktop) {
    PerformPowerAction(PowerButton::kExitDesktop, desktop_executable);
  }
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

void FillRect(rgui::client::ICanvas* canvas, rgui::common::Rect rect, rgui::common::u32 color) {
  if (canvas == nullptr) {
    return;
  }
  const rgui::common::i32 left = std::max<rgui::common::i32>(0, rect.x);
  const rgui::common::i32 top = std::max<rgui::common::i32>(0, rect.y);
  const rgui::common::i32 right = std::min<rgui::common::i32>(
      rect.x + static_cast<rgui::common::i32>(rect.width),
      static_cast<rgui::common::i32>(canvas->Width()));
  const rgui::common::i32 bottom = std::min<rgui::common::i32>(
      rect.y + static_cast<rgui::common::i32>(rect.height),
      static_cast<rgui::common::i32>(canvas->Height()));

  for (rgui::common::i32 y = top; y < bottom; ++y) {
    for (rgui::common::i32 x = left; x < right; ++x) {
      PutPixel(canvas, x, y, color);
    }
  }
}

void DrawBevel(rgui::client::ICanvas* canvas, rgui::common::Rect rect, bool pressed) {
  if (rect.width < 2U || rect.height < 2U) {
    return;
  }
  const rgui::common::u32 tl = pressed ? kDarkShadow : kHighlight;
  const rgui::common::u32 br = pressed ? kHighlight : kDarkShadow;

  const rgui::common::i32 left = rect.x;
  const rgui::common::i32 top = rect.y;
  const rgui::common::i32 right = rect.x + static_cast<rgui::common::i32>(rect.width) - 1;
  const rgui::common::i32 bottom = rect.y + static_cast<rgui::common::i32>(rect.height) - 1;

  for (rgui::common::i32 x = left; x <= right; ++x) {
    PutPixel(canvas, x, top, tl);
    PutPixel(canvas, x, bottom, br);
  }
  for (rgui::common::i32 y = top; y <= bottom; ++y) {
    PutPixel(canvas, left, y, tl);
    PutPixel(canvas, right, y, br);
  }
}

void DrawInset(rgui::client::ICanvas* canvas, rgui::common::Rect rect) {
  DrawBevel(canvas, rect, true);
}

void DrawGlyph(rgui::client::ICanvas* canvas,
               rgui::common::i32 x,
               rgui::common::i32 y,
               char ch,
               rgui::common::u32 color) {
  const auto* glyph = rgui::common::GetAsciiGlyph8x8(static_cast<unsigned char>(ch));
  for (rgui::common::i32 row = 0; row < rgui::common::kAsciiBitmapFont8x8Height; ++row) {
    for (rgui::common::i32 col = 0; col < rgui::common::kAsciiBitmapFont8x8Width; ++col) {
      if ((glyph[row] & (1U << col)) == 0U) {
        continue;
      }
      PutPixel(canvas, x + col, y + row, color);
    }
  }
}

void DrawString(rgui::client::ICanvas* canvas,
                rgui::common::i32 x,
                rgui::common::i32 y,
                std::string_view text,
                rgui::common::u32 color) {
  rgui::common::i32 pen_x = x;
  for (char ch : text) {
    DrawGlyph(canvas, pen_x, y, ch, color);
    pen_x += rgui::common::kAsciiBitmapFont8x8Width + 1;
  }
}

void DrawWinLogo(rgui::client::ICanvas* canvas, rgui::common::i32 x, rgui::common::i32 y) {
  FillRect(canvas, {.x = x + 0, .y = y + 0, .width = 4, .height = 4}, 0xFFF10000U);
  FillRect(canvas, {.x = x + 5, .y = y + 0, .width = 4, .height = 4}, 0xFF00A2FFU);
  FillRect(canvas, {.x = x + 0, .y = y + 5, .width = 4, .height = 4}, 0xFF00B050U);
  FillRect(canvas, {.x = x + 5, .y = y + 5, .width = 4, .height = 4}, 0xFFF5D000U);
}

std::string ElideTitle(std::string title, std::size_t max_chars) {
  if (title.size() <= max_chars) {
    return title;
  }
  if (max_chars <= 3U) {
    return title.substr(0, max_chars);
  }
  title.resize(max_chars - 3U);
  title += "...";
  return title;
}

std::string CurrentClockText() {
  std::time_t now = std::time(nullptr);
  std::tm tm_now{};
  localtime_r(&now, &tm_now);
  char buffer[32] = {0};
  std::strftime(buffer, sizeof(buffer), "%H:%M", &tm_now);
  return std::string(buffer);
}

rgui::common::Rect StartButtonRect(rgui::common::u32 height) {
  return {.x = 4,
          .y = 2,
          .width = kStartButtonWidth,
          .height = (height > 4U) ? (height - 4U) : height};
}

rgui::common::Rect PowerClusterRect(rgui::common::u32 width, rgui::common::u32 height) {
  const rgui::common::u32 cluster_width =
      kPowerButtonCount * kPowerButtonWidth + (kPowerButtonCount - 1U) * kPowerButtonGap + 8U;
  const rgui::common::i32 x = static_cast<rgui::common::i32>(
      (width > cluster_width + 4U) ? (width - cluster_width - 4U) : 0U);
  return {.x = x,
          .y = 2,
          .width = cluster_width,
          .height = (height > 4U) ? (height - 4U) : height};
}

rgui::common::Rect TrayRect(rgui::common::u32 width, rgui::common::u32 height) {
  const rgui::common::Rect power = PowerClusterRect(width, height);
  const rgui::common::i32 x = power.x - static_cast<rgui::common::i32>(kTrayWidth) - 4;
  return {.x = std::max(0, x),
          .y = 2,
          .width = kTrayWidth,
          .height = (height > 4U) ? (height - 4U) : height};
}

rgui::common::Rect QuickLaunchRect(rgui::common::u32 width, rgui::common::u32 height) {
  const rgui::common::Rect start = StartButtonRect(height);
  (void)width;
  return {.x = start.x + static_cast<rgui::common::i32>(start.width) + 6,
          .y = 2,
          .width = kQuickLaunchWidth,
          .height = (height > 4U) ? (height - 4U) : height};
}

rgui::common::Rect TaskStripRect(rgui::common::u32 width, rgui::common::u32 height) {
  const rgui::common::Rect quick = QuickLaunchRect(width, height);
  const rgui::common::Rect tray = TrayRect(width, height);
  const rgui::common::i32 left = quick.x + static_cast<rgui::common::i32>(quick.width) + 6;
  const rgui::common::i32 right = tray.x - 6;
  if (right <= left) {
    return {};
  }
  return {.x = left,
          .y = 2,
          .width = static_cast<rgui::common::u32>(right - left),
          .height = (height > 4U) ? (height - 4U) : height};
}

rgui::common::Rect PowerButtonRect(PowerButton button,
                                   rgui::common::u32 width,
                                   rgui::common::u32 height) {
  const rgui::common::Rect cluster = PowerClusterRect(width, height);
  const std::size_t index = static_cast<std::size_t>(button);
  const rgui::common::i32 x = cluster.x + 4 +
      static_cast<rgui::common::i32>(index * (kPowerButtonWidth + kPowerButtonGap));
  return {.x = x,
          .y = cluster.y + 1,
          .width = kPowerButtonWidth,
          .height = (cluster.height > 2U) ? (cluster.height - 2U) : cluster.height};
}

rgui::common::u32 ComputeTaskButtonWidth(const rgui::common::Rect& task_strip,
                                         std::size_t task_count) {
  if (task_strip.width == 0U || task_count == 0U) {
    return 0U;
  }
  const rgui::common::u32 total_gap = static_cast<rgui::common::u32>(
      (task_count > 0U) ? ((task_count - 1U) * kTaskButtonGap) : 0U);
  if (task_strip.width <= total_gap) {
    return 0U;
  }
  const rgui::common::u32 candidate =
      (task_strip.width - total_gap) / static_cast<rgui::common::u32>(task_count);
  return std::clamp(candidate, kTaskButtonMinWidth, kTaskButtonMaxWidth);
}

rgui::common::Rect TaskButtonRect(std::size_t index,
                                  const rgui::common::Rect& task_strip,
                                  rgui::common::u32 width) {
  const rgui::common::i32 x =
      task_strip.x + static_cast<rgui::common::i32>(index * (width + kTaskButtonGap));
  return {.x = x, .y = task_strip.y, .width = width, .height = task_strip.height};
}

StartMenuLayout BuildStartMenuLayout(rgui::common::u32 screen_width,
                                     rgui::common::u32 taskbar_y) {
  StartMenuLayout layout{};

  rgui::common::i32 y = kMenuPadding;
  for (std::size_t i = 0; i < kStartMenuItems.size(); ++i) {
    if (kStartMenuItems[i].separator_before) {
      y += 4;
    }
    layout.item_rects[i] = {.x = kMenuStripWidth + 2,
                            .y = y,
                            .width = static_cast<rgui::common::u32>(kMenuWidth - kMenuStripWidth - 6),
                            .height = static_cast<rgui::common::u32>(kMenuRowHeight)};
    y += kMenuRowHeight;
  }
  const rgui::common::i32 menu_height = y + kMenuPadding;

  const rgui::common::Rect start_rect = StartButtonRect(kMinTaskbarHeight);
  const rgui::common::i32 x = std::max(2, start_rect.x - 1);
  const rgui::common::i32 top = static_cast<rgui::common::i32>(taskbar_y) - menu_height - 1;
  (void)screen_width;
  layout.bounds = {.x = x,
                   .y = std::max(2, top),
                   .width = static_cast<rgui::common::u32>(kMenuWidth),
                   .height = static_cast<rgui::common::u32>(menu_height)};
  return layout;
}

int HitStartMenuItem(const StartMenuLayout& layout, rgui::common::Point local) {
  for (std::size_t i = 0; i < kStartMenuItems.size(); ++i) {
    if (layout.item_rects[i].Contains(local)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

void DrawQuickLaunchIcons(rgui::client::ICanvas* canvas, const rgui::common::Rect& quick_rect) {
  const rgui::common::Rect icon_a{.x = quick_rect.x + 6, .y = quick_rect.y + 4, .width = 16, .height = 16};
  const rgui::common::Rect icon_b{.x = quick_rect.x + 26, .y = quick_rect.y + 4, .width = 16, .height = 16};
  const rgui::common::Rect icon_c{.x = quick_rect.x + 46, .y = quick_rect.y + 4, .width = 16, .height = 16};

  FillRect(canvas, icon_a, 0xFF2F6ACAU);
  DrawBevel(canvas, icon_a, false);
  FillRect(canvas, icon_b, 0xFF1B9F5AU);
  DrawBevel(canvas, icon_b, false);
  FillRect(canvas, icon_c, 0xFFC08A24U);
  DrawBevel(canvas, icon_c, false);
}

bool SameTaskList(const std::vector<rgui::client::TaskbarWindowInfo>& a,
                  const std::vector<rgui::client::TaskbarWindowInfo>& b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i].window_id != b[i].window_id || a[i].focused != b[i].focused ||
        a[i].minimized != b[i].minimized || a[i].title != b[i].title) {
      return false;
    }
  }
  return true;
}

void RenderStartMenu(rgui::client::IWindow* menu_window,
                     const StartMenuLayout& layout,
                     int hover_index) {
  if (menu_window == nullptr || menu_window->Canvas() == nullptr) {
    return;
  }

  rgui::client::ICanvas* canvas = menu_window->Canvas();
  FillRect(canvas, {.x = 0, .y = 0, .width = canvas->Width(), .height = canvas->Height()}, kFace);
  DrawBevel(canvas, {.x = 0, .y = 0, .width = canvas->Width(), .height = canvas->Height()}, false);

  FillRect(canvas,
           {.x = 2,
            .y = 2,
            .width = static_cast<rgui::common::u32>(kMenuStripWidth - 2),
            .height = canvas->Height() - 4U},
           kMenuStrip);
  DrawString(canvas, 6, 10, "W", kTextLight);
  DrawString(canvas, 6, 26, "i", kTextLight);
  DrawString(canvas, 6, 42, "n", kTextLight);
  DrawString(canvas, 6, 58, "9", kTextLight);
  DrawString(canvas, 6, 74, "8", kTextLight);

  for (std::size_t i = 0; i < kStartMenuItems.size(); ++i) {
    const rgui::common::Rect row = layout.item_rects[i];
    const bool hot = static_cast<int>(i) == hover_index;

    if (kStartMenuItems[i].separator_before) {
      const rgui::common::i32 sep_y = row.y - 2;
      FillRect(canvas, {.x = row.x, .y = sep_y, .width = row.width, .height = 1}, kShadow);
      FillRect(canvas, {.x = row.x, .y = sep_y + 1, .width = row.width, .height = 1}, kHighlight);
    }

    FillRect(canvas, row, hot ? kMenuHot : kFace);
    DrawString(canvas,
               row.x + 6,
               row.y + (kMenuRowHeight - rgui::common::kAsciiBitmapFont8x8Height) / 2,
               kStartMenuItems[i].label,
               hot ? kTextLight : kTextDark);
  }

  const rgui::common::RectList full_damage{{.x = 0,
                                            .y = 0,
                                            .width = canvas->Width(),
                                            .height = canvas->Height()}};
  (void)menu_window->CommitDamage(full_damage);
}

void RenderTaskbar(rgui::client::IWindow* window,
                   const std::vector<rgui::client::TaskbarWindowInfo>& tasks,
                   bool start_pressed,
                   const std::string& clock_text) {
  if (window == nullptr || window->Canvas() == nullptr) {
    return;
  }

  rgui::client::ICanvas* canvas = window->Canvas();
  FillRect(canvas, {.x = 0, .y = 0, .width = canvas->Width(), .height = canvas->Height()}, kFace);

  FillRect(canvas, {.x = 0, .y = 0, .width = canvas->Width(), .height = 1}, kHighlight);
  FillRect(canvas, {.x = 0, .y = 1, .width = canvas->Width(), .height = 1}, 0xFFE0E0E0U);
  FillRect(canvas,
           {.x = 0,
            .y = static_cast<rgui::common::i32>(canvas->Height()) - 1,
            .width = canvas->Width(),
            .height = 1},
           kShadow);

  const rgui::common::Rect start_rect = StartButtonRect(canvas->Height());
  FillRect(canvas, start_rect, kFace);
  DrawBevel(canvas, start_rect, start_pressed);
  DrawWinLogo(canvas, start_rect.x + 5, start_rect.y + 6 + (start_pressed ? 1 : 0));
  DrawString(canvas,
             start_rect.x + 20 + (start_pressed ? 1 : 0),
             start_rect.y + 7 + (start_pressed ? 1 : 0),
             "Start",
             kTextDark);

  const rgui::common::Rect quick_rect = QuickLaunchRect(canvas->Width(), canvas->Height());
  FillRect(canvas, quick_rect, kFace);
  DrawInset(canvas, quick_rect);
  DrawQuickLaunchIcons(canvas, quick_rect);

  const rgui::common::Rect task_strip = TaskStripRect(canvas->Width(), canvas->Height());
  FillRect(canvas, task_strip, kFace);
  DrawInset(canvas, task_strip);

  const std::size_t max_buttons = (task_strip.width > kTaskButtonMinWidth)
      ? static_cast<std::size_t>((task_strip.width + kTaskButtonGap) /
                                 (kTaskButtonMinWidth + kTaskButtonGap))
      : 0U;
  const std::size_t draw_count = std::min(tasks.size(), max_buttons);
  const rgui::common::u32 task_button_width = ComputeTaskButtonWidth(task_strip, draw_count);

  for (std::size_t i = 0; i < draw_count; ++i) {
    const auto& task = tasks[i];
    const rgui::common::Rect rect = TaskButtonRect(i, task_strip, task_button_width);
    const bool pressed = task.focused && !task.minimized;

    FillRect(canvas, rect, kFace);
    DrawBevel(canvas, rect, pressed);

    const rgui::common::Rect icon{.x = rect.x + 4 + (pressed ? 1 : 0),
                                  .y = rect.y + 5 + (pressed ? 1 : 0),
                                  .width = 10,
                                  .height = 10};
    FillRect(canvas, icon, pressed ? 0xFF0A246AU : 0xFF2F6ACAU);

    const std::size_t max_chars = (rect.width > 20U)
        ? static_cast<std::size_t>((rect.width - 20U) /
                                   (rgui::common::kAsciiBitmapFont8x8Width + 1))
        : 0U;
    if (max_chars == 0U) {
      continue;
    }

    std::string title = task.title.empty() ? std::string("Window") : task.title;
    title = ElideTitle(std::move(title), max_chars);
    DrawString(canvas,
               rect.x + 18 + (pressed ? 1 : 0),
               rect.y + 7 + (pressed ? 1 : 0),
               title,
               kTextDark);
  }

  const rgui::common::Rect tray_rect = TrayRect(canvas->Width(), canvas->Height());
  FillRect(canvas, tray_rect, kFace);
  DrawInset(canvas, tray_rect);

  FillRect(canvas, {.x = tray_rect.x + 6, .y = tray_rect.y + 7, .width = 6, .height = 6}, 0xFF1BA2F2U);
  FillRect(canvas, {.x = tray_rect.x + 16, .y = tray_rect.y + 7, .width = 6, .height = 6}, 0xFF35B24AU);
  DrawString(canvas, tray_rect.x + 30, tray_rect.y + 7, clock_text, kTextDark);

  const rgui::common::Rect power_cluster = PowerClusterRect(canvas->Width(), canvas->Height());
  FillRect(canvas, power_cluster, kFace);
  DrawInset(canvas, power_cluster);

  const rgui::common::Rect shutdown_rect =
      PowerButtonRect(PowerButton::kShutdown, canvas->Width(), canvas->Height());
  const rgui::common::Rect reboot_rect =
      PowerButtonRect(PowerButton::kReboot, canvas->Width(), canvas->Height());
  const rgui::common::Rect exit_rect =
      PowerButtonRect(PowerButton::kExitDesktop, canvas->Width(), canvas->Height());

  FillRect(canvas, shutdown_rect, kFace);
  DrawBevel(canvas, shutdown_rect, false);
  FillRect(canvas, reboot_rect, kFace);
  DrawBevel(canvas, reboot_rect, false);
  FillRect(canvas, exit_rect, kFace);
  DrawBevel(canvas, exit_rect, false);

  DrawString(canvas, shutdown_rect.x + 8, shutdown_rect.y + 7, "Off", kTextDark);
  DrawString(canvas, reboot_rect.x + 10, reboot_rect.y + 7, "Re", kTextDark);
  DrawString(canvas, exit_rect.x + 6, exit_rect.y + 7, "Exit", kTextDark);

  const rgui::common::RectList full_damage{{.x = 0,
                                            .y = 0,
                                            .width = canvas->Width(),
                                            .height = canvas->Height()}};
  (void)window->CommitDamage(full_damage);
}

} // namespace

int main() {
  auto runtime = rgui::client::CreateClientRuntime();
  if (!runtime) {
    std::cerr << "failed to create client runtime\n";
    return EXIT_FAILURE;
  }

  const std::string socket_path = rgui::common::ResolveIpcSocketPath();
  rgui::common::Status connect_status = runtime->Connect(socket_path, "demo_taskbar");
  if (!connect_status.ok()) {
    std::cerr << "taskbar connect failed: " << connect_status.message() << "\n";
    return EXIT_FAILURE;
  }

  const rgui::server::ServerThemeLayout layout = rgui::server::LoadServerThemeLayout();
  const rgui::common::u32 taskbar_height = static_cast<rgui::common::u32>(
      std::max<rgui::common::i32>(static_cast<rgui::common::i32>(kMinTaskbarHeight),
                                  layout.taskbar_height));

  const ScreenMode screen_mode = ResolveScreenMode();
  const rgui::common::u32 screen_width = screen_mode.width;
  const rgui::common::u32 screen_height = screen_mode.height;
  const rgui::common::i32 taskbar_y = static_cast<rgui::common::i32>(
      (screen_height > taskbar_height) ? (screen_height - taskbar_height) : 0U);

  rgui::common::Rect taskbar_bounds{.x = 0,
                                    .y = taskbar_y,
                                    .width = screen_width,
                                    .height = taskbar_height};
  rgui::client::IWindow* taskbar_window =
      runtime->CreateWindow(taskbar_bounds, rgui::common::kWindowFlagTaskbar);
  if (taskbar_window == nullptr) {
    std::cerr << "taskbar create window failed\n";
    return EXIT_FAILURE;
  }

  (void)taskbar_window->SetTitle("Taskbar");
  const rgui::common::Status register_status = runtime->RegisterAsTaskbar();
  if (!register_status.ok()) {
    std::cerr << "taskbar register failed: " << register_status.message() << "\n";
    return EXIT_FAILURE;
  }

  std::vector<rgui::client::TaskbarWindowInfo> tasks;
  std::string clock_text = CurrentClockText();
  const std::string desktop_executable = ResolveDesktopExecutablePath();

  bool start_menu_open = false;
  int start_menu_hover = -1;
  StartMenuLayout start_menu_layout = BuildStartMenuLayout(screen_width, static_cast<rgui::common::u32>(taskbar_y));
  rgui::client::IWindow* start_menu_window = nullptr;

  auto close_start_menu = [&]() {
    if (start_menu_window != nullptr) {
      (void)runtime->DestroyWindow(start_menu_window->Id());
      start_menu_window = nullptr;
    }
    start_menu_open = false;
    start_menu_hover = -1;
  };

  auto open_start_menu = [&]() {
    if (start_menu_window != nullptr) {
      return;
    }
    start_menu_layout = BuildStartMenuLayout(screen_width, static_cast<rgui::common::u32>(taskbar_y));
    start_menu_window = runtime->CreateWindow(start_menu_layout.bounds, rgui::common::kWindowFlagTaskbar);
    if (start_menu_window == nullptr) {
      return;
    }
    start_menu_open = true;
    start_menu_hover = -1;
    RenderStartMenu(start_menu_window, start_menu_layout, start_menu_hover);
  };

  RenderTaskbar(taskbar_window, tasks, start_menu_open, clock_text);

  while (true) {
    const rgui::common::Status pump_status = runtime->PumpOnce();
    if (!pump_status.ok()) {
      const std::string_view message = pump_status.message();
      if (message == "server requested window close" ||
          message == "server requested client shutdown") {
        return EXIT_SUCCESS;
      }
      std::cerr << "taskbar pump failed: " << message << "\n";
      return EXIT_FAILURE;
    }

    bool redrew_taskbar = false;

    const std::string latest_clock = CurrentClockText();
    if (latest_clock != clock_text) {
      clock_text = latest_clock;
      redrew_taskbar = true;
    }

    std::vector<rgui::client::TaskbarWindowInfo> latest_tasks = runtime->ConsumeTaskbarWindows();
    if (!SameTaskList(latest_tasks, tasks)) {
      tasks = std::move(latest_tasks);
      redrew_taskbar = true;
    }

    if (start_menu_window != nullptr) {
      const std::vector<rgui::client::WindowInputEvent> menu_events =
          start_menu_window->ConsumeInputEvents();
      for (const auto& event : menu_events) {
        if (event.type == rgui::client::WindowInputEventType::kPointerMove) {
          const int hovered = HitStartMenuItem(start_menu_layout, event.local);
          if (hovered != start_menu_hover) {
            start_menu_hover = hovered;
            RenderStartMenu(start_menu_window, start_menu_layout, start_menu_hover);
          }
          continue;
        }

        if (event.type == rgui::client::WindowInputEventType::kPointerButton &&
            event.button == 1U && event.state == 1U) {
          const int selected = HitStartMenuItem(start_menu_layout, event.local);
          if (selected >= 0) {
            const MenuCommand command = kStartMenuItems[static_cast<std::size_t>(selected)].command;
            close_start_menu();
            if (command != MenuCommand::kNone) {
              PerformMenuCommand(command, desktop_executable);
            }
            redrew_taskbar = true;
          }
        }
      }
    }

    const std::vector<rgui::client::WindowInputEvent> taskbar_events =
        taskbar_window->ConsumeInputEvents();
    for (const auto& event : taskbar_events) {
      if (event.type != rgui::client::WindowInputEventType::kPointerButton ||
          event.button != 1U || event.state != 1U) {
        continue;
      }

      const rgui::common::Rect shutdown_rect =
          PowerButtonRect(PowerButton::kShutdown, taskbar_window->Canvas()->Width(), taskbar_window->Canvas()->Height());
      const rgui::common::Rect reboot_rect =
          PowerButtonRect(PowerButton::kReboot, taskbar_window->Canvas()->Width(), taskbar_window->Canvas()->Height());
      const rgui::common::Rect exit_rect =
          PowerButtonRect(PowerButton::kExitDesktop, taskbar_window->Canvas()->Width(), taskbar_window->Canvas()->Height());

      if (shutdown_rect.Contains(event.local)) {
        PerformPowerAction(PowerButton::kShutdown, desktop_executable);
        continue;
      }
      if (reboot_rect.Contains(event.local)) {
        PerformPowerAction(PowerButton::kReboot, desktop_executable);
        continue;
      }
      if (exit_rect.Contains(event.local)) {
        PerformPowerAction(PowerButton::kExitDesktop, desktop_executable);
        continue;
      }

      const rgui::common::Rect start_rect = StartButtonRect(taskbar_window->Canvas()->Height());
      if (start_rect.Contains(event.local)) {
        if (start_menu_open) {
          close_start_menu();
        } else {
          open_start_menu();
        }
        redrew_taskbar = true;
        continue;
      }

      if (start_menu_open) {
        close_start_menu();
        redrew_taskbar = true;
      }

      const rgui::common::Rect task_strip =
          TaskStripRect(taskbar_window->Canvas()->Width(), taskbar_window->Canvas()->Height());
      const std::size_t max_buttons = (task_strip.width > kTaskButtonMinWidth)
          ? static_cast<std::size_t>((task_strip.width + kTaskButtonGap) /
                                     (kTaskButtonMinWidth + kTaskButtonGap))
          : 0U;
      const std::size_t draw_count = std::min(tasks.size(), max_buttons);
      const rgui::common::u32 task_button_width = ComputeTaskButtonWidth(task_strip, draw_count);

      for (std::size_t i = 0; i < draw_count; ++i) {
        const rgui::common::Rect button = TaskButtonRect(i, task_strip, task_button_width);
        if (!button.Contains(event.local)) {
          continue;
        }

        const auto& task = tasks[i];
        const rgui::client::TaskbarAction action =
            (task.focused && !task.minimized)
                ? rgui::client::TaskbarAction::kToggleMinimize
                : rgui::client::TaskbarAction::kActivate;
        (void)runtime->SendTaskbarAction(task.window_id, action);
        break;
      }
    }

    if (redrew_taskbar) {
      RenderTaskbar(taskbar_window, tasks, start_menu_open, clock_text);
    }

    if (!redrew_taskbar && taskbar_events.empty()) {
      std::this_thread::sleep_for(kIdleSleep);
    }
  }

  return EXIT_SUCCESS;
}
