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

#include "runtime_policies.h"

#include <cstdlib>

namespace rgui::server {

namespace {

int ReadPositiveIntEnv(const char* name, int fallback) {
  const char* value = std::getenv(name);
  if (value == nullptr || value[0] == '\0') {
    return fallback;
  }

  char* end = nullptr;
  const long parsed = std::strtol(value, &end, 10);
  if (end == value || *end != '\0' || parsed <= 0) {
    return fallback;
  }
  return static_cast<int>(parsed);
}

std::chrono::milliseconds ReadPositiveMsEnv(const char* name,
                                            std::chrono::milliseconds fallback) {
  const int fallback_ms = static_cast<int>(fallback.count());
  const int value = ReadPositiveIntEnv(name, fallback_ms);
  return std::chrono::milliseconds(value);
}

} // namespace

RuntimeLoopPolicy LoadRuntimeLoopPolicy() {
  RuntimeLoopPolicy policy{};
  policy.idle_sleep = ReadPositiveMsEnv("RGUI_IDLE_SLEEP_MS", policy.idle_sleep);
  policy.ipc_backlog = ReadPositiveIntEnv("RGUI_IPC_BACKLOG", policy.ipc_backlog);
  return policy;
}

ClientLivenessPolicy LoadClientLivenessPolicy() {
  ClientLivenessPolicy policy{};
  policy.unresponsive_timeout =
      ReadPositiveMsEnv("RGUI_CLIENT_UNRESPONSIVE_TIMEOUT_MS", policy.unresponsive_timeout);
  policy.close_request_timeout =
      ReadPositiveMsEnv("RGUI_CLIENT_CLOSE_REQUEST_TIMEOUT_MS", policy.close_request_timeout);
  policy.drop_timeout =
      ReadPositiveMsEnv("RGUI_CLIENT_DROP_TIMEOUT_MS", policy.drop_timeout);
  policy.ping_retry_interval =
      ReadPositiveMsEnv("RGUI_CLIENT_PING_RETRY_INTERVAL_MS", policy.ping_retry_interval);
  return policy;
}

} // namespace rgui::server
