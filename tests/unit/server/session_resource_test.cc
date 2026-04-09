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

#include "rgui/server/session.h"

#include <cstdlib>
#include <iostream>

namespace {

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

  auto registry = rgui::server::CreateSessionRegistry();
  all_passed &= CheckCondition(registry != nullptr, "CreateSessionRegistry returned null");
  if (!registry) {
    return EXIT_FAILURE;
  }

  rgui::server::SessionInfo info{};
  info.pid = 1000;
  info.uid = 1000;
  info.app_name = "phase2-test-app";

  const rgui::common::u64 app_id = registry->AddSession(info);
  all_passed &= CheckCondition(app_id != 0, "AddSession should return non-zero app_id");
  all_passed &= CheckCondition(registry->Exists(app_id), "session should exist after AddSession");
  all_passed &= CheckCondition(registry->RemoveSession(app_id).ok(), "RemoveSession failed");
  all_passed &= CheckCondition(!registry->Exists(app_id), "session should not exist after remove");

  auto limiter = rgui::server::CreateResourceLimiter(/*max_windows_per_app=*/2,
                                                     /*max_shm_bytes_per_app=*/4096,
                                                     /*max_messages_per_second=*/3);
  all_passed &= CheckCondition(limiter != nullptr, "CreateResourceLimiter returned null");
  if (!limiter) {
    return EXIT_FAILURE;
  }

  constexpr rgui::common::u64 kApp = 42;

  all_passed &= CheckCondition(limiter->TryConsumeWindow(kApp).ok(), "consume window #1 failed");
  all_passed &= CheckCondition(limiter->TryConsumeWindow(kApp).ok(), "consume window #2 failed");
  all_passed &= CheckCondition(!limiter->TryConsumeWindow(kApp).ok(),
                               "window quota should be exceeded at #3");
  limiter->ReleaseWindow(kApp);
  all_passed &= CheckCondition(limiter->TryConsumeWindow(kApp).ok(),
                               "window quota should recover after release");

  all_passed &= CheckCondition(limiter->TryConsumeShmBytes(kApp, 1024).ok(),
                               "consume shm 1024 failed");
  all_passed &= CheckCondition(limiter->TryConsumeShmBytes(kApp, 2048).ok(),
                               "consume shm 2048 failed");
  all_passed &= CheckCondition(!limiter->TryConsumeShmBytes(kApp, 2048).ok(),
                               "shm quota should be exceeded");
  limiter->ReleaseShmBytes(kApp, 3072);
  all_passed &= CheckCondition(limiter->TryConsumeShmBytes(kApp, 1024).ok(),
                               "shm quota should recover after release");

  all_passed &= CheckCondition(limiter->TryConsumeMessage(kApp).ok(), "message #1 failed");
  all_passed &= CheckCondition(limiter->TryConsumeMessage(kApp).ok(), "message #2 failed");
  all_passed &= CheckCondition(limiter->TryConsumeMessage(kApp).ok(), "message #3 failed");
  all_passed &= CheckCondition(!limiter->TryConsumeMessage(kApp).ok(),
                               "message quota should be exceeded at #4 in same second");

  if (!all_passed) {
    return EXIT_FAILURE;
  }

  std::cout << "session_resource_test passed\n";
  return EXIT_SUCCESS;
}
