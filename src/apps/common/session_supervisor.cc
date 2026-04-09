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

#include "rgui/apps/session_supervisor.h"

#include <atomic>
#include <thread>

namespace rgui::apps {

common::Status SessionSupervisor::Run(server::IServerRuntime* runtime,
                                      SessionProcesses* session_processes,
                                      const std::vector<SessionProcessSpec>& process_plan,
                                      const std::function<bool()>& should_stop,
                                      std::chrono::milliseconds poll_interval) {
  if (runtime == nullptr || session_processes == nullptr) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "SessionSupervisor::Run: invalid null pointer argument");
  }
  if (poll_interval.count() <= 0) {
    return common::Status(common::ErrorCode::kInvalidArgument,
                          "SessionSupervisor::Run: poll interval must be positive");
  }

  const common::Status start_status = session_processes->Start(process_plan);
  if (!start_status.ok()) {
    return start_status;
  }

  common::Status run_status = common::Status::Ok();
  common::Status supervisor_status = common::Status::Ok();
  std::atomic<bool> run_finished{false};

  std::thread run_thread([runtime, &run_status, &run_finished]() {
    run_status = runtime->Run();
    run_finished.store(true);
  });

  while (!run_finished.load()) {
    const common::Status poll_status = session_processes->PollAndRestart();
    if (!poll_status.ok()) {
      supervisor_status = poll_status;
      runtime->RequestStop();
      break;
    }

    if (should_stop && should_stop()) {
      runtime->RequestStop();
      break;
    }

    std::this_thread::sleep_for(poll_interval);
  }

  if (run_thread.joinable()) {
    run_thread.join();
  }

  session_processes->StopAll();

  if (!supervisor_status.ok()) {
    return supervisor_status;
  }
  return run_status;
}

} // namespace rgui::apps
