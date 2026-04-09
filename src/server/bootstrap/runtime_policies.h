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

#ifndef RGUI_SERVER_BOOTSTRAP_RUNTIME_POLICIES_H_
#define RGUI_SERVER_BOOTSTRAP_RUNTIME_POLICIES_H_

#include <chrono>

namespace rgui::server {

struct RuntimeLoopPolicy {
  std::chrono::milliseconds idle_sleep = std::chrono::milliseconds(2);
  int ipc_backlog = 8;
};

struct ClientLivenessPolicy {
  std::chrono::milliseconds unresponsive_timeout = std::chrono::seconds(2);
  std::chrono::milliseconds close_request_timeout = std::chrono::seconds(5);
  std::chrono::milliseconds drop_timeout = std::chrono::seconds(8);
  std::chrono::milliseconds ping_retry_interval = std::chrono::seconds(1);
};

RuntimeLoopPolicy LoadRuntimeLoopPolicy();
ClientLivenessPolicy LoadClientLivenessPolicy();

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_RUNTIME_POLICIES_H_
