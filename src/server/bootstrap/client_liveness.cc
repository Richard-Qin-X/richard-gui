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

#include "client_liveness.h"

namespace rgui::server {

bool EnsureClientLivenessClock(ClientConnection* client,
                               std::chrono::steady_clock::time_point now) {
  if (client == nullptr) {
    return false;
  }

  if (client->last_rx_time.time_since_epoch().count() != 0) {
    return false;
  }

  client->last_rx_time = now;
  client->last_ping_time = now;
  return true;
}

bool ShouldForceDropClient(const ClientConnection& client,
                           std::chrono::steady_clock::time_point now,
                           const ClientLivenessPolicy& policy) {
  return (now - client.last_rx_time) >= policy.drop_timeout;
}

bool ShouldSendCloseRequest(const ClientConnection& client,
                            std::chrono::steady_clock::time_point now,
                            const ClientLivenessPolicy& policy) {
  return (now - client.last_rx_time) >= policy.close_request_timeout &&
         !client.close_request_sent;
}

bool ShouldSendPing(const ClientConnection& client,
                    std::chrono::steady_clock::time_point now,
                    const ClientLivenessPolicy& policy) {
  if ((now - client.last_rx_time) < policy.unresponsive_timeout) {
    return false;
  }

  return !client.ping_outstanding ||
         ((now - client.last_ping_time) >= policy.ping_retry_interval);
}

} // namespace rgui::server
