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

#include "rgui/platform/shared_memory.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

#include <unistd.h>

namespace {

bool CheckCondition(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "[FAIL] " << message << "\n";
    return false;
  }
  return true;
}

std::string MakeName() {
  return "rgui_shm_" + std::to_string(static_cast<unsigned long>(::getpid()));
}

} // namespace

int main() {
  bool all_passed = true;

  auto creator = rgui::platform::CreateSharedMemory();
  auto opener = rgui::platform::CreateSharedMemory();

  const std::string name = MakeName();
  constexpr rgui::common::u64 kInitialSize = 4096;

  all_passed &= CheckCondition(creator->Create(name, kInitialSize).ok(),
                               "creator Create failed");
  all_passed &= CheckCondition(creator->Map().ok(), "creator Map failed");

  const char* msg = "shared_memory_ok";
  std::memcpy(creator->Data(), msg, std::strlen(msg) + 1);

  all_passed &= CheckCondition(opener->Open(name, kInitialSize).ok(),
                               "opener Open failed");
  all_passed &= CheckCondition(opener->Map().ok(), "opener Map failed");

  const char* read_back = static_cast<const char*>(opener->Data());
  all_passed &= CheckCondition(std::strcmp(read_back, msg) == 0,
                               "mapped data mismatch");

  constexpr rgui::common::u64 kResized = 8192;
  all_passed &= CheckCondition(creator->Resize(kResized).ok(),
                               "creator Resize failed");
  all_passed &= CheckCondition(creator->SizeBytes() == kResized,
                               "creator size did not update");

  all_passed &= CheckCondition(opener->Unmap().ok(), "opener Unmap failed");
  all_passed &= CheckCondition(creator->Unmap().ok(), "creator Unmap failed");

  opener->Close();
  creator->Close();

  if (!all_passed) {
    return EXIT_FAILURE;
  }

  std::cout << "shared_memory_test passed\n";
  return EXIT_SUCCESS;
}
