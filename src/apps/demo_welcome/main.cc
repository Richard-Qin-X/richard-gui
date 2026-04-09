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

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace {

constexpr std::uint32_t kBgColor = 0xFFC0C0C0U;
constexpr std::uint32_t kPanelColor = 0xFFF4F4F4U;
constexpr std::uint32_t kHeaderColor = 0xFF0A246AU;
constexpr std::uint32_t kHeaderTextColor = 0xFFFFFFFFU;
constexpr std::uint32_t kTextColor = 0xFF202020U;
constexpr std::uint32_t kLightEdge = 0xFFFFFFFFU;
constexpr std::uint32_t kDarkEdge = 0xFF808080U;
constexpr auto kIdleSleep = std::chrono::milliseconds(16);

void PutPixel(rgui::client::ICanvas* canvas, int x, int y, std::uint32_t argb) {
  if (canvas == nullptr || x < 0 || y < 0) {
    return;
  }
  if (x >= static_cast<int>(canvas->Width()) || y >= static_cast<int>(canvas->Height())) {
    return;
  }

  auto* pixels = static_cast<std::uint8_t*>(canvas->Pixels());
  const std::size_t offset =
      static_cast<std::size_t>(y) * static_cast<std::size_t>(canvas->StrideBytes()) +
      static_cast<std::size_t>(x) * sizeof(std::uint32_t);
  std::memcpy(pixels + offset, &argb, sizeof(argb));
}

void FillRect(rgui::client::ICanvas* canvas, rgui::common::Rect rect, std::uint32_t color) {
  if (canvas == nullptr) {
    return;
  }

  const int left = std::max(0, rect.x);
  const int top = std::max(0, rect.y);
  const int right = std::min(rect.x + static_cast<int>(rect.width), static_cast<int>(canvas->Width()));
  const int bottom = std::min(rect.y + static_cast<int>(rect.height), static_cast<int>(canvas->Height()));
  if (right <= left || bottom <= top) {
    return;
  }

  for (int y = top; y < bottom; ++y) {
    for (int x = left; x < right; ++x) {
      PutPixel(canvas, x, y, color);
    }
  }
}

void DrawBevel(rgui::client::ICanvas* canvas, rgui::common::Rect rect) {
  if (rect.width < 2U || rect.height < 2U) {
    return;
  }

  const int left = rect.x;
  const int top = rect.y;
  const int right = rect.x + static_cast<int>(rect.width) - 1;
  const int bottom = rect.y + static_cast<int>(rect.height) - 1;

  for (int x = left; x <= right; ++x) {
    PutPixel(canvas, x, top, kLightEdge);
    PutPixel(canvas, x, bottom, kDarkEdge);
  }
  for (int y = top; y <= bottom; ++y) {
    PutPixel(canvas, left, y, kLightEdge);
    PutPixel(canvas, right, y, kDarkEdge);
  }
}

void DrawGlyph(rgui::client::ICanvas* canvas, int x, int y, char ch, std::uint32_t color) {
  const auto* glyph = rgui::common::GetAsciiGlyph8x8(static_cast<unsigned char>(ch));
  for (int row = 0; row < rgui::common::kAsciiBitmapFont8x8Height; ++row) {
    for (int col = 0; col < rgui::common::kAsciiBitmapFont8x8Width; ++col) {
      if ((glyph[row] & (1U << col)) == 0U) {
        continue;
      }
      PutPixel(canvas, x + col, y + row, color);
    }
  }
}

void DrawString(rgui::client::ICanvas* canvas, int x, int y, std::string_view text, std::uint32_t color) {
  int pen_x = x;
  for (char ch : text) {
    DrawGlyph(canvas, pen_x, y, ch, color);
    pen_x += rgui::common::kAsciiBitmapFont8x8Width + 1;
  }
}

void RenderWelcome(rgui::client::ICanvas* canvas) {
  if (canvas == nullptr) {
    return;
  }

  FillRect(canvas,
           {.x = 0, .y = 0, .width = canvas->Width(), .height = canvas->Height()},
           kBgColor);

  const rgui::common::Rect panel{.x = 12,
                                 .y = 12,
                                 .width = canvas->Width() - 24U,
                                 .height = canvas->Height() - 24U};
  FillRect(canvas, panel, kPanelColor);
  DrawBevel(canvas, panel);

  const rgui::common::Rect header{.x = panel.x + 2,
                                  .y = panel.y + 2,
                                  .width = panel.width - 4U,
                                  .height = 24};
  FillRect(canvas, header, kHeaderColor);
  DrawString(canvas, header.x + 8, header.y + 8, "Welcome", kHeaderTextColor);

  int y = header.y + static_cast<int>(header.height) + 12;
  DrawString(canvas, panel.x + 12, y, "Hello, user!", kTextColor);
  y += 16;
  DrawString(canvas,
             panel.x + 12,
             y,
             "Richard GUI is a minimal multi-process GUI stack for Linux.",
             kTextColor);
  y += 16;
  DrawString(canvas, panel.x + 12, y, "Author: Richard Qin", kTextColor);
  y += 16;
  DrawString(canvas, panel.x + 12, y, "License: GNU GPLv3 or later", kTextColor);
  y += 24;
  DrawString(canvas, panel.x + 12, y, "The terminal window is loaded at startup.", kTextColor);
}

} // namespace

int main() {
  auto runtime = rgui::client::CreateClientRuntime();
  if (!runtime) {
    std::cerr << "failed to create client runtime\n";
    return EXIT_FAILURE;
  }

  const std::string socket_path = rgui::common::ResolveIpcSocketPath();
  const rgui::common::Status connect_status = runtime->Connect(socket_path, "demo_welcome");
  if (!connect_status.ok()) {
    std::cerr << "welcome connect failed: " << connect_status.message() << "\n";
    return EXIT_FAILURE;
  }

  rgui::client::IWindow* window = runtime->CreateWindow(
      {.x = 220, .y = 150, .width = 560, .height = 230}, 0);
  if (window == nullptr) {
    std::cerr << "welcome create window failed\n";
    return EXIT_FAILURE;
  }

  const rgui::common::Status title_status = window->SetTitle("Welcome");
  if (!title_status.ok()) {
    std::cerr << "welcome set title failed: " << title_status.message() << "\n";
    return EXIT_FAILURE;
  }

  RenderWelcome(window->Canvas());
  const rgui::common::Status commit_status =
      window->CommitDamage({{.x = 0,
                             .y = 0,
                             .width = window->Canvas()->Width(),
                             .height = window->Canvas()->Height()}});
  if (!commit_status.ok()) {
    std::cerr << "welcome commit failed: " << commit_status.message() << "\n";
    return EXIT_FAILURE;
  }

  while (true) {
    const rgui::common::Status pump_status = runtime->PumpOnce();
    if (!pump_status.ok()) {
      const std::string_view message = pump_status.message();
      if (message == "server requested window close" ||
          message == "server requested client shutdown") {
        return EXIT_SUCCESS;
      }
      std::cerr << "welcome pump failed: " << message << "\n";
      return EXIT_FAILURE;
    }

    std::this_thread::sleep_for(kIdleSleep);
  }

  return EXIT_SUCCESS;
}
