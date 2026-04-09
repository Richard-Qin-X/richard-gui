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

#ifndef RGUI_SERVER_BOOTSTRAP_CLIENT_MESSAGE_DISPATCH_H_
#define RGUI_SERVER_BOOTSTRAP_CLIENT_MESSAGE_DISPATCH_H_

#include <cstdint>
#include <vector>

#include "client_connection.h"
#include "rgui/ipc/protocol_v1.h"
#include "rgui/server/compositor.h"
#include "rgui/server/session.h"
#include "rgui/server/window_manager.h"

namespace rgui::server {

class RuntimeInteractionService;

struct ClientMessageDispatchContext {
  ISessionRegistry* session_registry = nullptr;
  IResourceLimiter* resource_limiter = nullptr;
  IWindowManager* window_manager = nullptr;
  ICompositor* compositor = nullptr;
  RuntimeInteractionService* interaction_service = nullptr;
};

common::Status DispatchClientMessage(ClientConnection* client,
                                     ipc::v1::MessageType type,
                                     const std::vector<std::uint8_t>& payload,
                                     const ClientMessageDispatchContext& context);

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_CLIENT_MESSAGE_DISPATCH_H_
