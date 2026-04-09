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

#ifndef RGUI_APPS_SESSION_PROCESSES_H_
#define RGUI_APPS_SESSION_PROCESSES_H_

#include <string>
#include <vector>

#include "rgui/common/status.h"

namespace rgui::apps {

struct SessionProcessSpec {
  std::string executable;
  bool restart_on_exit = true;
};

class SessionProcesses {
public:
  ~SessionProcesses();

  common::Status Start(const std::vector<SessionProcessSpec>& specs);
  common::Status PollAndRestart();
  void StopAll();

private:
  struct ChildProcess {
    SessionProcessSpec spec;
    int pid = -1;
  };

  std::vector<ChildProcess> children_;
};

} // namespace rgui::apps

#endif // RGUI_APPS_SESSION_PROCESSES_H_
