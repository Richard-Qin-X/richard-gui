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
#include "rgui/apps/session_processes.h"
#include "rgui/apps/session_supervisor.h"
#include "rgui/server/server_runtime.h"
#include "rgui/server/theme_layout.h"

#include <csignal>
#include <cstdlib>
#include <iostream>

namespace {

volatile std::sig_atomic_t g_stop_requested = 0;

void HandleSignal(int /*signal*/) {
  g_stop_requested = 1;
}

} // namespace

int main() {
  std::signal(SIGINT, HandleSignal);
  std::signal(SIGTERM, HandleSignal);

  auto runtime = rgui::server::CreateServerRuntime();
  if (!runtime) {
    std::cerr << "failed to create server runtime\n";
    return EXIT_FAILURE;
  }

  rgui::common::Status init_status = runtime->Init();
  if (!init_status.ok()) {
    std::cerr << "runtime init failed: " << init_status.message() << "\n";
    runtime->Shutdown();
    return EXIT_FAILURE;
  }

  rgui::apps::SessionProcesses session_processes;
  rgui::apps::SessionSupervisor supervisor;

  const rgui::server::ServerThemeLayout layout = rgui::server::LoadServerThemeLayout();
  const auto process_plan = rgui::apps::BuildDesktopSessionProcessPlan(layout);

  const rgui::common::Status run_status = supervisor.Run(
      runtime.get(),
      &session_processes,
      process_plan,
      []() { return g_stop_requested != 0; });

  runtime->Shutdown();

  if (!run_status.ok()) {
    std::cerr << "runtime run failed: " << run_status.message() << "\n";
    return EXIT_FAILURE;
  }

  return EXIT_SUCCESS;
}
