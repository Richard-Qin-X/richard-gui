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

#include <chrono>
#include <cstdlib>
#include <thread>

#include <iostream>

int main() {
  bool all_passed = true;

  auto registry = rgui::server::CreateSessionRegistry();
  auto limiter = rgui::server::CreateResourceLimiter(/*max_windows_per_app=*/16,
                                                     /*max_shm_bytes_per_app=*/128ULL * 1024ULL * 1024ULL,
                                                     /*max_messages_per_second=*/3);

  all_passed &= rgui::tests::server::CheckCondition(registry != nullptr,
                                                    "CreateSessionRegistry returned null");
  all_passed &= rgui::tests::server::CheckCondition(limiter != nullptr,
                                                    "CreateResourceLimiter returned null");
  if (!registry || !limiter) {
    return EXIT_FAILURE;
  }

  const rgui::server::SessionInfo info =
      rgui::tests::server::MakeSessionInfo(3001, 1000, "rate-limit-test-app");

  const rgui::common::u64 app_id = registry->AddSession(info);
  all_passed &= rgui::tests::server::CheckCondition(app_id != 0,
                                                    "AddSession should return non-zero app_id");
  all_passed &= rgui::tests::server::CheckCondition(registry->Exists(app_id),
                                                    "session should exist after AddSession");

  // Burst 4 messages in the same second window; #4 should be rejected.
  all_passed &= rgui::tests::server::CheckCondition(limiter->TryConsumeMessage(app_id).ok(),
                                                    "message #1 should pass");
  all_passed &= rgui::tests::server::CheckCondition(limiter->TryConsumeMessage(app_id).ok(),
                                                    "message #2 should pass");
  all_passed &= rgui::tests::server::CheckCondition(limiter->TryConsumeMessage(app_id).ok(),
                                                    "message #3 should pass");
  all_passed &= rgui::tests::server::CheckCondition(!limiter->TryConsumeMessage(app_id).ok(),
                                                    "message #4 should be rejected by rate limit");

  // Wait for limiter's one-second window to roll over and verify recovery.
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    all_passed &= rgui::tests::server::CheckCondition(
      limiter->TryConsumeMessage(app_id).ok(), "rate limit should recover in next time window");

    all_passed &= rgui::tests::server::CheckCondition(
      registry->RemoveSession(app_id).ok(), "RemoveSession should succeed for active app");
    all_passed &= rgui::tests::server::CheckCondition(
      !registry->Exists(app_id), "session should not exist after RemoveSession");

  if (!all_passed) {
    return EXIT_FAILURE;
  }

  std::cout << "runtime_rate_limit_integration_test passed\n";
  return EXIT_SUCCESS;
}
