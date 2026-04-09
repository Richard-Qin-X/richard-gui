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

#include "rgui/server/compositor.h"
#include "rgui/server/window_manager.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>

namespace {

constexpr std::uint32_t kDesktopColorArgb = 0xFF008080U;
constexpr std::uint32_t kTitleBarArgb = 0xFF0A246AU;
constexpr std::uint32_t kTitleTextArgb = 0xFFFFFFFFU;
constexpr std::uint32_t kWindowFaceArgb = 0xFFC0C0C0U;
constexpr std::uint32_t kCursorColorArgb = 0xFFFFFFFFU;
constexpr std::uint32_t kClientColorArgb = 0xFF22BB66U;
constexpr std::size_t kTestWidth = 320U;
constexpr std::size_t kTestHeight = 240U;
constexpr std::size_t kBytesPerPixel = 4U;
constexpr std::uint32_t kSentinelArgb = 0x12345678U;
constexpr rgui::common::u64 kAppId = 1;
constexpr rgui::common::i32 kWindowX = 40;
constexpr rgui::common::i32 kWindowY = 30;
constexpr rgui::common::u32 kWindowWidth = 240;
constexpr rgui::common::u32 kWindowHeight = 180;
constexpr rgui::common::u32 kWindowMinWidth = 64;
constexpr rgui::common::u32 kWindowMinHeight = 64;
constexpr rgui::common::u32 kSurfaceWidth = 236;
constexpr rgui::common::u32 kSurfaceHeight = 152;
constexpr std::size_t kSurfacePixelCount =
  static_cast<std::size_t>(kSurfaceWidth) * static_cast<std::size_t>(kSurfaceHeight);
constexpr rgui::common::i32 kClientOffsetX = 2;
constexpr rgui::common::i32 kClientOffsetY = 26;
constexpr std::size_t SentinelIndex() {
  return ((kTestHeight - 1U) * kTestWidth) + (kTestWidth - 1U);
}

bool CheckCondition(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "[FAIL] " << message << "\n";
    return false;
  }
  return true;
}

} // namespace

int main() {
  bool all_passed = true;

  auto compositor = rgui::server::CreateCompositor();
  auto window_manager = rgui::server::CreateWindowManager();
  all_passed &= CheckCondition(compositor != nullptr, "CreateCompositor returned null");
  all_passed &= CheckCondition(window_manager != nullptr, "CreateWindowManager returned null");
  if (!compositor) {
    return EXIT_FAILURE;
  }
  if (!window_manager) {
    return EXIT_FAILURE;
  }

  rgui::common::FrameBufferDesc mode{};
  mode.width = static_cast<rgui::common::u32>(kTestWidth);
  mode.height = static_cast<rgui::common::u32>(kTestHeight);
  mode.stride_bytes = static_cast<rgui::common::u32>(kTestWidth * kBytesPerPixel);
  mode.format = rgui::common::PixelFormat::kArgb8888;

  all_passed &= CheckCondition(compositor->Configure(mode).ok(), "Configure failed");
  all_passed &= CheckCondition(compositor->AttachWindowManager(window_manager.get()).ok(),
                               "AttachWindowManager failed");

    const rgui::server::WindowCreateOptions window_options{
      .bounds = {.x = kWindowX, .y = kWindowY, .width = kWindowWidth, .height = kWindowHeight},
      .min_width = kWindowMinWidth,
      .min_height = kWindowMinHeight,
      .flags = 0,
  };
    const rgui::common::u64 window_id = window_manager->CreateWindow(kAppId, window_options);
  all_passed &= CheckCondition(window_id != 0, "CreateWindow failed");
  all_passed &= CheckCondition(
      window_manager->UpdateWindowContent(window_id, "RGUI", "MINIMAL WINDOW", "GPL V3").ok(),
      "UpdateWindowContent failed");
  all_passed &= CheckCondition(window_manager->FocusWindow(window_id).ok(), "FocusWindow failed");

  rgui::server::WindowSurfaceDesc surface_desc{};
  surface_desc.width = kSurfaceWidth;
  surface_desc.height = kSurfaceHeight;
  surface_desc.stride_bytes = surface_desc.width * 4U;
  surface_desc.format = rgui::common::PixelFormat::kArgb8888;
  all_passed &= CheckCondition(window_manager->ConfigureWindowSurface(window_id, surface_desc).ok(),
                               "ConfigureWindowSurface failed");

  std::array<rgui::common::u32, kSurfacePixelCount> surface_pixels{};
  surface_pixels.fill(kClientColorArgb);
  rgui::common::RectList client_damage{{.x = 0,
                                        .y = 0,
                                        .width = surface_desc.width,
                                        .height = surface_desc.height}};
  all_passed &= CheckCondition(
      window_manager
          ->CommitWindowSurface(window_id, surface_pixels.data(),
                                surface_pixels.size() * sizeof(rgui::common::u32), client_damage)
          .ok(),
      "CommitWindowSurface failed");
  auto pending_damage = window_manager->ConsumeWindowSurfaceDamage(window_id);
  all_passed &= CheckCondition(!pending_damage.empty(), "surface damage should be produced");

  rgui::common::RectList screen_damage;
  for (const rgui::common::Rect& local_rect : pending_damage) {
    screen_damage.push_back(rgui::common::Rect{.x = window_options.bounds.x + kClientOffsetX + local_rect.x,
                                                .y = window_options.bounds.y + kClientOffsetY + local_rect.y,
                                                .width = local_rect.width,
                                                .height = local_rect.height});
  }
  all_passed &= CheckCondition(compositor->MarkDamage(window_id, screen_damage).ok(),
                               "MarkDamage for surface failed");

  all_passed &= CheckCondition(compositor->ComposeFrame().ok(), "ComposeFrame failed");
  all_passed &= CheckCondition(compositor->FrameBytes() == (kTestWidth * kTestHeight * kBytesPerPixel),
                               "unexpected frame size");

  const auto* frame = static_cast<const std::uint32_t*>(compositor->FrameData());
  all_passed &= CheckCondition(frame != nullptr, "FrameData returned null");
  if (frame == nullptr) {
    return EXIT_FAILURE;
  }

  all_passed &= CheckCondition(frame[0] == kDesktopColorArgb, "background pixel mismatch");

  const auto window_snapshot = window_manager->GetWindow(window_id);
  all_passed &= CheckCondition(window_snapshot.has_value(), "GetWindow failed");
  if (!window_snapshot.has_value()) {
    return EXIT_FAILURE;
  }

  const auto window_x = static_cast<std::size_t>(window_snapshot->bounds.x);
  const auto window_y = static_cast<std::size_t>(window_snapshot->bounds.y);
  const auto window_body_index = ((window_y + 40U) * kTestWidth) + (window_x + 20U);
  const auto title_bg_index = ((window_y + 6U) * kTestWidth) + (window_x + 120U);
  const auto title_text_index = ((window_y + 10U) * kTestWidth) + (window_x + 14U);
  const auto client_center_index = ((window_y + 80U) * kTestWidth) + (window_x + 60U);

  all_passed &= CheckCondition(frame[window_body_index] == kClientColorArgb,
                               "window client pixel mismatch");
  all_passed &= CheckCondition(frame[title_bg_index] == kTitleBarArgb,
                               "title bar background mismatch");
  all_passed &= CheckCondition(frame[title_text_index] == kTitleTextArgb,
                               "title text pixel mismatch");
  all_passed &= CheckCondition(frame[client_center_index] == kClientColorArgb,
                               "window client center mismatch");

  auto* mutable_frame = const_cast<std::uint32_t*>(frame);
  mutable_frame[SentinelIndex()] = kSentinelArgb;

  rgui::common::RectList damage{{.x = 0, .y = 0, .width = 2, .height = 2}};
  all_passed &= CheckCondition(compositor->MarkDamage(window_id, damage).ok(), "MarkDamage failed");
  all_passed &= CheckCondition(compositor->ComposeFrame().ok(), "ComposeFrame after damage failed");

  frame = static_cast<const std::uint32_t*>(compositor->FrameData());
  all_passed &= CheckCondition(frame[0] == kDesktopColorArgb, "damaged background should be redrawn");
  all_passed &= CheckCondition(frame[window_body_index] == kClientColorArgb,
                               "untouched window pixel should stay intact");
  all_passed &= CheckCondition(frame[SentinelIndex()] == kSentinelArgb,
                               "pixel outside damage region should remain unchanged");

  all_passed &= CheckCondition(compositor->SetCursorPosition({.x = 0, .y = 0}).ok(),
                               "SetCursorPosition failed");
  all_passed &= CheckCondition(compositor->ComposeFrame().ok(), "ComposeFrame after cursor move failed");

  frame = static_cast<const std::uint32_t*>(compositor->FrameData());
  all_passed &= CheckCondition(frame[0] == kCursorColorArgb, "cursor should cover top-left pixel");
  all_passed &= CheckCondition(frame[window_body_index] == kClientColorArgb,
                               "window center should remain intact after cursor move");

  if (!all_passed) {
    return EXIT_FAILURE;
  }

  std::cout << "compositor_test passed\n";
  return EXIT_SUCCESS;
}