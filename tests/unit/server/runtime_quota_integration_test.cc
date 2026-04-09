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

#include "runtime_test_common.h"

#include <array>
#include <cstdlib>
#include <iostream>

int main() {
  bool all_passed = true;

  auto registry = rgui::server::CreateSessionRegistry();
  auto limiter = rgui::server::CreateResourceLimiter(/*max_windows_per_app=*/4,
                                                     /*max_shm_bytes_per_app=*/8192,
                                                     /*max_messages_per_second=*/1000);

  all_passed &= rgui::tests::server::CheckCondition(registry != nullptr,
                                                    "CreateSessionRegistry returned null");
  all_passed &= rgui::tests::server::CheckCondition(limiter != nullptr,
                                                    "CreateResourceLimiter returned null");
  if (!registry || !limiter) {
    return EXIT_FAILURE;
  }

  const rgui::server::SessionInfo info =
      rgui::tests::server::MakeSessionInfo(2000, 1000, "quota-integration-test");

  const rgui::common::u64 app_id = registry->AddSession(info);
  all_passed &= rgui::tests::server::CheckCondition(app_id != 0,
                                                    "AddSession should return non-zero app id");
  all_passed &= rgui::tests::server::CheckCondition(registry->Exists(app_id),
                                                    "session should exist after AddSession");

  // Simulate a malicious or buggy client that keeps requesting new windows.
  for (int i = 0; i < 4; ++i) {
    all_passed &= rgui::tests::server::CheckCondition(
      limiter->TryConsumeMessage(app_id).ok(), "message quota should allow window create request");
    all_passed &= rgui::tests::server::CheckCondition(
      limiter->TryConsumeWindow(app_id).ok(), "window quota should allow create within limit");
  }

    all_passed &= rgui::tests::server::CheckCondition(
      limiter->TryConsumeMessage(app_id).ok(), "message quota should still allow overflow request");
    all_passed &= rgui::tests::server::CheckCondition(
      !limiter->TryConsumeWindow(app_id).ok(), "window quota must block create beyond limit");

  std::array<rgui::common::u64, 4> shm_sizes{1024, 1024, 1024, 1024};
  for (rgui::common::u64 bytes : shm_sizes) {
    all_passed &= rgui::tests::server::CheckCondition(
      limiter->TryConsumeShmBytes(app_id, bytes).ok(), "shm quota should allow commit within limit");
  }

    all_passed &= rgui::tests::server::CheckCondition(
      !limiter->TryConsumeShmBytes(app_id, 5000).ok(), "shm quota must block oversized commit");

  // Simulate runtime cleanup on disconnect: release all window and shm quotas.
  for (int i = 0; i < 4; ++i) {
    limiter->ReleaseWindow(app_id);
  }
  limiter->ReleaseShmBytes(app_id, 4096);

    all_passed &= rgui::tests::server::CheckCondition(
      limiter->TryConsumeWindow(app_id).ok(), "window quota should recover after release");
    all_passed &= rgui::tests::server::CheckCondition(
      limiter->TryConsumeShmBytes(app_id, 2048).ok(), "shm quota should recover after release");

  limiter->ReleaseWindow(app_id);
  limiter->ReleaseShmBytes(app_id, 2048);

    all_passed &= rgui::tests::server::CheckCondition(
      registry->RemoveSession(app_id).ok(), "RemoveSession should succeed for active app");
    all_passed &= rgui::tests::server::CheckCondition(
      !registry->Exists(app_id), "session should not exist after RemoveSession");

  if (!all_passed) {
    return EXIT_FAILURE;
  }

  std::cout << "runtime_quota_integration_test passed\n";
  return EXIT_SUCCESS;
}
