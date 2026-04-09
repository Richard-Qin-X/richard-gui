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

#ifndef RGUI_APPS_SESSION_SUPERVISOR_H_
#define RGUI_APPS_SESSION_SUPERVISOR_H_

#include <chrono>
#include <functional>
#include <vector>

#include "rgui/apps/session_processes.h"
#include "rgui/common/status.h"
#include "rgui/server/server_runtime.h"

namespace rgui::apps {

class SessionSupervisor {
public:
  common::Status Run(server::IServerRuntime* runtime,
                     SessionProcesses* session_processes,
                     const std::vector<SessionProcessSpec>& process_plan,
                     const std::function<bool()>& should_stop,
                     std::chrono::milliseconds poll_interval = std::chrono::milliseconds(50));
};

} // namespace rgui::apps

#endif // RGUI_APPS_SESSION_SUPERVISOR_H_
