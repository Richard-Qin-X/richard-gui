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

#include "rgui/apps/session_processes.h"

#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>

namespace rgui::apps {

namespace {

common::Status SpawnOne(const std::string& executable, int* out_pid) {
  pid_t pid = fork();
  if (pid < 0) {
    return common::Status(common::ErrorCode::kInternal,
                          "fork failed: " + std::to_string(errno));
  }

  if (pid == 0) {
    execl(executable.c_str(), executable.c_str(), static_cast<char*>(nullptr));
    _exit(127);
  }

  *out_pid = static_cast<int>(pid);
  return common::Status::Ok();
}

bool ConsumeExitIfAny(int pid) {
  int status = 0;
  const pid_t wait_result = waitpid(static_cast<pid_t>(pid), &status, WNOHANG);
  return wait_result == static_cast<pid_t>(pid);
}

} // namespace

SessionProcesses::~SessionProcesses() { StopAll(); }

common::Status SessionProcesses::Start(const std::vector<SessionProcessSpec>& specs) {
  for (const SessionProcessSpec& spec : specs) {
    int pid = -1;
    const common::Status spawn_status = SpawnOne(spec.executable, &pid);
    if (!spawn_status.ok()) {
      StopAll();
      return spawn_status;
    }
    children_.push_back(ChildProcess{.spec = spec, .pid = pid});
  }
  return common::Status::Ok();
}

common::Status SessionProcesses::PollAndRestart() {
  for (ChildProcess& child : children_) {
    if (!ConsumeExitIfAny(child.pid)) {
      continue;
    }

    if (!child.spec.restart_on_exit) {
      child.pid = -1;
      continue;
    }

    int new_pid = -1;
    const common::Status spawn_status = SpawnOne(child.spec.executable, &new_pid);
    if (!spawn_status.ok()) {
      return common::Status(common::ErrorCode::kInternal,
                            "failed to restart child process: " + child.spec.executable +
                                ", cause: " + std::string(spawn_status.message()));
    }
    child.pid = new_pid;
  }
  return common::Status::Ok();
}

void SessionProcesses::StopAll() {
  for (const ChildProcess& child : children_) {
    if (child.pid > 0) {
      kill(static_cast<pid_t>(child.pid), SIGTERM);
    }
  }

  for (const ChildProcess& child : children_) {
    if (child.pid > 0) {
      int status = 0;
      (void)waitpid(static_cast<pid_t>(child.pid), &status, 0);
    }
  }

  children_.clear();
}

} // namespace rgui::apps
