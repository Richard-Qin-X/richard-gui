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

#include "rgui/apps/session_plan.h"
#include "rgui/apps/session_programs.h"

namespace rgui::apps {

std::vector<SessionProcessSpec>
BuildDesktopSessionProcessPlan(const server::ServerThemeLayout& layout) {
  const SessionProgramPaths paths = ResolveSessionProgramPaths();

  std::vector<SessionProcessSpec> plan;
  plan.push_back(SessionProcessSpec{.executable = paths.background, .restart_on_exit = true});

  if (layout.taskbar_enabled) {
    plan.push_back(SessionProcessSpec{.executable = paths.taskbar, .restart_on_exit = true});
  }

  plan.push_back(SessionProcessSpec{.executable = paths.welcome, .restart_on_exit = false});
  plan.push_back(SessionProcessSpec{.executable = paths.paint, .restart_on_exit = false});
  plan.push_back(SessionProcessSpec{.executable = paths.terminal, .restart_on_exit = false});

  return plan;
}

} // namespace rgui::apps
