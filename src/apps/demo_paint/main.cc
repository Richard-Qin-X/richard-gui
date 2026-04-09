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

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

namespace {

constexpr std::uint32_t kBrushColor = 0xFF0A246AU;
constexpr int kBrushRadius = 3;
constexpr auto kIdleSleep = std::chrono::milliseconds(2);

rgui::common::Rect MergeDamageRects(const rgui::common::RectList& rects) {
  if (rects.empty()) {
    return {};
  }

  int min_x = rects.front().x;
  int min_y = rects.front().y;
  int max_x = rects.front().x + static_cast<int>(rects.front().width);
  int max_y = rects.front().y + static_cast<int>(rects.front().height);

  for (const rgui::common::Rect& rect : rects) {
    min_x = std::min(min_x, rect.x);
    min_y = std::min(min_y, rect.y);
    max_x = std::max(max_x, rect.x + static_cast<int>(rect.width));
    max_y = std::max(max_y, rect.y + static_cast<int>(rect.height));
  }

  return rgui::common::Rect{.x = min_x,
                            .y = min_y,
                            .width = static_cast<rgui::common::u32>(max_x - min_x),
                            .height = static_cast<rgui::common::u32>(max_y - min_y)};
}

void FillArgbGradient(rgui::client::ICanvas* canvas) {
  const auto width = canvas->Width();
  const auto height = canvas->Height();
  const auto stride = canvas->StrideBytes();
  auto* pixels = static_cast<std::uint8_t*>(canvas->Pixels());

  for (rgui::common::u32 y = 0; y < height; ++y) {
    for (rgui::common::u32 x = 0; x < width; ++x) {
      const rgui::common::u32 r = (x * 255U) / (width == 0 ? 1U : width);
      const rgui::common::u32 g = (y * 255U) / (height == 0 ? 1U : height);
      const rgui::common::u32 b = 180U;
      const rgui::common::u32 argb = 0xFF000000U | (r << 16) | (g << 8) | b;
      const std::size_t offset = static_cast<std::size_t>(y) * static_cast<std::size_t>(stride) +
                                 static_cast<std::size_t>(x) * sizeof(rgui::common::u32);
      std::memcpy(pixels + offset, &argb, sizeof(argb));
    }
  }
}

void PutPixel(rgui::client::ICanvas* canvas, int x, int y, std::uint32_t argb) {
  if (x < 0 || y < 0) {
    return;
  }

  const auto width = static_cast<int>(canvas->Width());
  const auto height = static_cast<int>(canvas->Height());
  if (x >= width || y >= height) {
    return;
  }

  auto* pixels = static_cast<std::uint8_t*>(canvas->Pixels());
  const std::size_t offset =
      static_cast<std::size_t>(y) * static_cast<std::size_t>(canvas->StrideBytes()) +
      static_cast<std::size_t>(x) * sizeof(rgui::common::u32);
  std::memcpy(pixels + offset, &argb, sizeof(argb));
}

void DrawBrush(rgui::client::ICanvas* canvas, rgui::common::Point point,
               rgui::common::Rect* out_damage) {
  int min_x = point.x;
  int min_y = point.y;
  int max_x = point.x;
  int max_y = point.y;

  for (int dy = -kBrushRadius; dy <= kBrushRadius; ++dy) {
    for (int dx = -kBrushRadius; dx <= kBrushRadius; ++dx) {
      if ((dx * dx) + (dy * dy) > (kBrushRadius * kBrushRadius)) {
        continue;
      }
      const int px = point.x + dx;
      const int py = point.y + dy;
      PutPixel(canvas, px, py, kBrushColor);
      min_x = std::min(min_x, px);
      min_y = std::min(min_y, py);
      max_x = std::max(max_x, px);
      max_y = std::max(max_y, py);
    }
  }

  if (out_damage != nullptr) {
    out_damage->x = min_x;
    out_damage->y = min_y;
    out_damage->width = static_cast<rgui::common::u32>(max_x - min_x + 1);
    out_damage->height = static_cast<rgui::common::u32>(max_y - min_y + 1);
  }
}

void DrawLine(rgui::client::ICanvas* canvas, rgui::common::Point from, rgui::common::Point to,
              rgui::common::Rect* out_damage) {
  int x0 = from.x;
  int y0 = from.y;
  const int x1 = to.x;
  const int y1 = to.y;

  const int dx = std::abs(x1 - x0);
  const int sx = (x0 < x1) ? 1 : -1;
  const int dy = -std::abs(y1 - y0);
  const int sy = (y0 < y1) ? 1 : -1;
  int err = dx + dy;

  rgui::common::Rect accum{};
  bool has_accum = false;

  while (true) {
    rgui::common::Rect brush_damage{};
    DrawBrush(canvas, {.x = x0, .y = y0}, &brush_damage);
    if (!has_accum) {
      accum = brush_damage;
      has_accum = true;
    } else {
      const int min_x = std::min(accum.x, brush_damage.x);
      const int min_y = std::min(accum.y, brush_damage.y);
      const int max_x = std::max(accum.x + static_cast<int>(accum.width),
                                 brush_damage.x + static_cast<int>(brush_damage.width));
      const int max_y = std::max(accum.y + static_cast<int>(accum.height),
                                 brush_damage.y + static_cast<int>(brush_damage.height));
      accum.x = min_x;
      accum.y = min_y;
      accum.width = static_cast<rgui::common::u32>(max_x - min_x);
      accum.height = static_cast<rgui::common::u32>(max_y - min_y);
    }

    if (x0 == x1 && y0 == y1) {
      break;
    }

    const int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }

  if (out_damage != nullptr && has_accum) {
    *out_damage = accum;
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
  auto connect_status = runtime->Connect(socket_path, "demo_paint");
  if (!connect_status.ok()) {
    std::cerr << "connect failed: " << connect_status.message() << "\n";
    return EXIT_FAILURE;
  }

  rgui::common::Rect bounds{.x = 120, .y = 90, .width = 360, .height = 260};
  rgui::client::IWindow* window = runtime->CreateWindow(bounds, 0);
  if (window == nullptr) {
    std::cerr << "create window failed\n";
    return EXIT_FAILURE;
  }

  auto title_status = window->SetTitle("Paint (IPC)");
  if (!title_status.ok()) {
    std::cerr << "set title failed: " << title_status.message() << "\n";
    return EXIT_FAILURE;
  }

  FillArgbGradient(window->Canvas());
  rgui::common::RectList full_damage{{.x = 0,
                                      .y = 0,
                                      .width = window->Canvas()->Width(),
                                      .height = window->Canvas()->Height()}};
  auto commit_status = window->CommitDamage(full_damage);
  if (!commit_status.ok()) {
    std::cerr << "initial commit failed: " << commit_status.message() << "\n";
    return EXIT_FAILURE;
  }

  bool drawing = false;
  std::optional<rgui::common::Point> last_point;

  while (true) {
    auto pump_status = runtime->PumpOnce();
    if (!pump_status.ok()) {
      const std::string_view message = pump_status.message();
      if (message == "server requested window close" ||
          message == "server requested client shutdown") {
        return EXIT_SUCCESS;
      }
      std::cerr << "pump failed: " << pump_status.message() << "\n";
      return EXIT_FAILURE;
    }

    rgui::common::RectList damage;
    const auto input_events = window->ConsumeInputEvents();
    const bool had_input = !input_events.empty();
    for (const rgui::client::WindowInputEvent& event : input_events) {
      if (event.type == rgui::client::WindowInputEventType::kPointerButton) {
        if (event.button == 1U && event.state == 1U) {
          drawing = true;
          last_point = event.local;
          rgui::common::Rect brush_damage{};
          DrawBrush(window->Canvas(), event.local, &brush_damage);
          damage.push_back(brush_damage);
        }
        if (event.button == 1U && event.state == 0U) {
          drawing = false;
          last_point.reset();
        }
      }

      if (event.type == rgui::client::WindowInputEventType::kPointerMove && drawing) {
        if (!last_point.has_value()) {
          last_point = event.local;
        }
        rgui::common::Rect line_damage{};
        DrawLine(window->Canvas(), *last_point, event.local, &line_damage);
        damage.push_back(line_damage);
        last_point = event.local;
      }
    }

    if (!damage.empty()) {
      rgui::common::Rect merged_damage = MergeDamageRects(damage);
      rgui::common::RectList merged_list{merged_damage};
      auto draw_status = window->CommitDamage(merged_list);
      if (!draw_status.ok()) {
        std::cerr << "draw commit failed: " << draw_status.message() << "\n";
        return EXIT_FAILURE;
      }
    }

    if (!had_input && damage.empty()) {
      std::this_thread::sleep_for(kIdleSleep);
    }
  }

  return EXIT_SUCCESS;
}
