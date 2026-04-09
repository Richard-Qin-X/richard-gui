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

#include "rgui/server/window_manager.h"

#include <array>
#include <cstdlib>
#include <iostream>

namespace {

constexpr rgui::common::u64 kAppId = 1;
constexpr rgui::common::u64 kUnknownWindowId = 9999;
constexpr rgui::common::Rect kWindowABounds{.x = 10, .y = 10, .width = 120, .height = 90};
constexpr rgui::common::Rect kWindowBBounds{.x = 30, .y = 30, .width = 100, .height = 80};
constexpr rgui::common::Point kHitPoint{.x = 35, .y = 35};
constexpr rgui::common::Point kMoveTopLeft{.x = 200, .y = 100};
constexpr rgui::common::u32 kInvalidResizeHeight = 10;
constexpr rgui::common::u32 kSurfaceWidth = 16;
constexpr rgui::common::u32 kSurfaceHeight = 8;
constexpr std::size_t kSurfacePixelCount =
  static_cast<std::size_t>(kSurfaceWidth) * static_cast<std::size_t>(kSurfaceHeight);
constexpr rgui::common::u32 kSurfaceFillArgb = 0xFF00AA55U;
constexpr rgui::common::Rect kSurfaceDamageRect{.x = 2, .y = 1, .width = 4, .height = 3};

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

  auto window_manager = rgui::server::CreateWindowManager();
  all_passed &= CheckCondition(window_manager != nullptr, "CreateWindowManager returned null");
  if (!window_manager) {
    return EXIT_FAILURE;
  }

  rgui::server::WindowCreateOptions window_a_options{};
  window_a_options.bounds = kWindowABounds;
  const rgui::common::u64 window_a_id = window_manager->CreateWindow(kAppId, window_a_options);
  all_passed &= CheckCondition(window_a_id != 0, "CreateWindow for A failed");
  all_passed &= CheckCondition(window_manager->UpdateWindowContent(window_a_id, "A", "intro-a", "license-a").ok(),
                               "UpdateWindowContent(A) failed");

  rgui::server::WindowCreateOptions window_b_options{};
  window_b_options.bounds = kWindowBBounds;
  const rgui::common::u64 window_b_id = window_manager->CreateWindow(kAppId, window_b_options);
  all_passed &= CheckCondition(window_b_id != 0, "CreateWindow for B failed");
  all_passed &= CheckCondition(window_manager->UpdateWindowContent(window_b_id, "B", "intro-b", "license-b").ok(),
                               "UpdateWindowContent(B) failed");

  auto focused_window = window_manager->FocusedWindow();
  all_passed &= CheckCondition(focused_window.has_value() && *focused_window == window_b_id,
                               "last created window should be focused");

  auto top_hit_window = window_manager->HitTest(kHitPoint);
  all_passed &= CheckCondition(top_hit_window.has_value() && *top_hit_window == window_b_id,
                               "HitTest should return topmost window");

  auto snapshot = window_manager->GetWindow(window_a_id);
  all_passed &= CheckCondition(snapshot.has_value(), "GetWindow(A) failed");
  if (snapshot.has_value()) {
    all_passed &= CheckCondition(snapshot->title == "A", "window title should be stored");
    all_passed &= CheckCondition(snapshot->intro_line == "intro-a", "window intro should be stored");
    all_passed &= CheckCondition(snapshot->license_line == "license-a",
                                 "window license should be stored");
  }

  auto windows = window_manager->ListWindows();
  all_passed &= CheckCondition(windows.size() == 2, "ListWindows should return two windows");

  rgui::server::WindowSurfaceDesc surface_desc{};
  surface_desc.width = kSurfaceWidth;
  surface_desc.height = kSurfaceHeight;
  surface_desc.stride_bytes = surface_desc.width * 4;
  surface_desc.format = rgui::common::PixelFormat::kArgb8888;
  all_passed &= CheckCondition(window_manager->ConfigureWindowSurface(window_a_id, surface_desc).ok(),
                               "ConfigureWindowSurface(A) failed");

  std::array<rgui::common::u32, kSurfacePixelCount> pixels{};
  pixels.fill(kSurfaceFillArgb);
  rgui::common::RectList local_damage{kSurfaceDamageRect};
  all_passed &= CheckCondition(
      window_manager->CommitWindowSurface(window_a_id, pixels.data(), pixels.size() * sizeof(rgui::common::u32),
                              local_damage)
          .ok(),
      "CommitWindowSurface(A) failed");

  auto consumed_damage = window_manager->ConsumeWindowSurfaceDamage(window_a_id);
  all_passed &= CheckCondition(consumed_damage.size() == 1,
                               "ConsumeWindowSurfaceDamage should return one rect");
  if (!consumed_damage.empty()) {
    all_passed &= CheckCondition(consumed_damage[0].x == kSurfaceDamageRect.x &&
                                     consumed_damage[0].y == kSurfaceDamageRect.y,
                                 "damage rect origin mismatch");
  }

  consumed_damage = window_manager->ConsumeWindowSurfaceDamage(window_a_id);
  all_passed &= CheckCondition(consumed_damage.empty(),
                               "ConsumeWindowSurfaceDamage should clear rects");

  snapshot = window_manager->GetWindow(window_a_id);
  all_passed &= CheckCondition(snapshot.has_value(), "GetWindow(A) after surface commit failed");
  if (snapshot.has_value()) {
    all_passed &= CheckCondition(snapshot->has_surface_content,
                                 "window should report committed surface content");
    all_passed &= CheckCondition(snapshot->surface_width == surface_desc.width,
                                 "surface width mismatch");
    all_passed &= CheckCondition(snapshot->surface_height == surface_desc.height,
                                 "surface height mismatch");
  }

    all_passed &= CheckCondition(window_manager->FocusWindow(window_a_id).ok(), "FocusWindow(A) failed");
    focused_window = window_manager->FocusedWindow();
    all_passed &= CheckCondition(focused_window.has_value() && *focused_window == window_a_id,
                               "FocusWindow did not update focused id");

    top_hit_window = window_manager->HitTest(kHitPoint);
    all_passed &= CheckCondition(top_hit_window.has_value() && *top_hit_window == window_a_id,
                               "HitTest should reflect z-order after focus");

    all_passed &= CheckCondition(window_manager->MoveWindow(window_a_id, kMoveTopLeft).ok(),
                   "MoveWindow failed");
    auto hit_after_move = window_manager->HitTest(kHitPoint);
    all_passed &= CheckCondition(hit_after_move.has_value() && *hit_after_move == window_b_id,
                               "MoveWindow should move hit target");

    all_passed &= CheckCondition(
      !window_manager->ResizeWindow(window_b_id, {.width = 0, .height = kInvalidResizeHeight}).ok(),
      "ResizeWindow should reject zero size");

    all_passed &= CheckCondition(window_manager->DestroyWindow(window_b_id).ok(),
                   "DestroyWindow(B) failed");
    auto hit_after_destroy = window_manager->HitTest(kHitPoint);
  all_passed &= CheckCondition(!hit_after_destroy.has_value(),
                               "HitTest should miss after destroying B");

    all_passed &= CheckCondition(!window_manager->DestroyWindow(kUnknownWindowId).ok(),
                               "DestroyWindow should fail for unknown id");

  if (!all_passed) {
    return EXIT_FAILURE;
  }

  std::cout << "window_manager_test passed\n";
  return EXIT_SUCCESS;
}
