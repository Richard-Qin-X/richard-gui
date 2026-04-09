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

#ifndef RGUI_SERVER_BOOTSTRAP_RUNTIME_CLIENT_OPS_H_
#define RGUI_SERVER_BOOTSTRAP_RUNTIME_CLIENT_OPS_H_

#include <string>
#include <vector>

#include "client_connection.h"
#include "runtime_interaction_service.h"
#include "runtime_policies.h"
#include "rgui/server/compositor.h"
#include "rgui/server/session.h"
#include "rgui/server/window_manager.h"

namespace rgui::server {

struct RuntimeClientOpsServices {
  ISessionRegistry* session_registry = nullptr;
  IResourceLimiter* resource_limiter = nullptr;
  IWindowManager* window_manager = nullptr;
  ICompositor* compositor = nullptr;
  RuntimeInteractionService* interaction_service = nullptr;
};

struct RuntimeClientOpsContext {
  int* listen_fd = nullptr;
  std::string* socket_path = nullptr;
  std::vector<ClientConnection>* clients = nullptr;

  RuntimeClientOpsServices services{};

  int ipc_backlog = 8;
  const ClientLivenessPolicy* liveness_policy = nullptr;
  common::u64* next_ping_nonce = nullptr;
};

common::Status InitRuntimeIpcServer(RuntimeClientOpsContext* context);
common::Status PumpRuntimeIpc(RuntimeClientOpsContext* context);
void ShutdownRuntimeIpc(RuntimeClientOpsContext* context);

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_RUNTIME_CLIENT_OPS_H_
