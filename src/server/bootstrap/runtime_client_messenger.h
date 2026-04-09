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

#ifndef RGUI_SERVER_BOOTSTRAP_RUNTIME_CLIENT_MESSENGER_H_
#define RGUI_SERVER_BOOTSTRAP_RUNTIME_CLIENT_MESSENGER_H_

#include <vector>

#include "client_connection.h"
#include "rgui/ipc/protocol_v1.h"
#include "rgui/server/window_manager.h"

namespace rgui::server {

class RuntimeClientMessenger {
public:
  struct Config {
    IWindowManager* window_manager = nullptr;
    std::vector<ClientConnection>* clients = nullptr;
  };

  explicit RuntimeClientMessenger(const Config& config);

  common::Status SendTaskbarStateToClient(const ClientConnection& client) const;
  common::Status BroadcastTaskbarState() const;

  common::Status SendInputEventToApp(common::u64 app_id,
                                     const ipc::v1::InputEvent& event) const;

  common::Status RequestAppClose(common::u64 app_id, common::u64 window_id,
                                 common::u32 reason) const;

private:
  IWindowManager* window_manager_ = nullptr;
  std::vector<ClientConnection>* clients_ = nullptr;
};

} // namespace rgui::server

#endif // RGUI_SERVER_BOOTSTRAP_RUNTIME_CLIENT_MESSENGER_H_
