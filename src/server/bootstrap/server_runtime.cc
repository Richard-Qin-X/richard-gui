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

#include "rgui/server/server_runtime.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

#include "rgui/backend/display_backend.h"
#include "rgui/backend/input_backend.h"
#include "rgui/common/runtime_paths.h"
#include "rgui/ipc/protocol_v1.h"
#include "rgui/platform/vt_guard.h"
#include "client_message_dispatch.h"
#include "client_connection.h"
#include "runtime_client_ops.h"
#include "runtime_interaction_service.h"
#include "runtime_policies.h"
#include "rgui/server/compositor.h"
#include "rgui/server/session.h"
#include "rgui/server/theme_layout.h"
#include "rgui/server/window_manager.h"

namespace rgui::server {

namespace {

void ExportScreenModeToEnv(const common::FrameBufferDesc& mode) {
  if (mode.width == 0U || mode.height == 0U) {
    return;
  }

  const std::string width = std::to_string(mode.width);
  const std::string height = std::to_string(mode.height);
  (void)::setenv("RGUI_SCREEN_WIDTH", width.c_str(), 1);
  (void)::setenv("RGUI_SCREEN_HEIGHT", height.c_str(), 1);
}

class MinimalServerRuntime final : public IServerRuntime {
public:
  common::Status Init() override {
    if (initialized_) {
      return common::Status(common::ErrorCode::kBadState, "Init: runtime already initialized");
    }

    display_backend_ = backend::CreateDisplayBackendFbdev();
    if (!display_backend_) {
      return common::Status(common::ErrorCode::kInternal, "Init: failed to create display backend");
    }
    common::Status display_status = display_backend_->Init();
    if (!display_status.ok()) {
      Shutdown();
      return display_status;
    }

    vt_guard_ = platform::CreateVtGuard();
    if (vt_guard_) {
      common::Status vt_status = vt_guard_->Acquire();
      if (!vt_status.ok()) {
        Shutdown();
        return vt_status;
      }
    }

    compositor_ = CreateCompositor();
    if (!compositor_) {
      Shutdown();
      return common::Status(common::ErrorCode::kInternal, "Init: failed to create compositor");
    }

    window_manager_ = CreateWindowManager();
    if (!window_manager_) {
      Shutdown();
      return common::Status(common::ErrorCode::kInternal, "Init: failed to create window manager");
    }

    session_registry_ = CreateSessionRegistry();
    if (!session_registry_) {
      Shutdown();
      return common::Status(common::ErrorCode::kInternal, "Init: failed to create session registry");
    }

    resource_limiter_ = CreateResourceLimiter();
    if (!resource_limiter_) {
      Shutdown();
      return common::Status(common::ErrorCode::kInternal, "Init: failed to create resource limiter");
    }

    mode_ = display_backend_->CurrentMode();
    ExportScreenModeToEnv(mode_);
    common::Status compose_status = compositor_->Configure(mode_);
    if (!compose_status.ok()) {
      Shutdown();
      return compose_status;
    }

    common::Status attach_status = compositor_->AttachWindowManager(window_manager_.get());
    if (!attach_status.ok()) {
      Shutdown();
      return attach_status;
    }

    input_backend_ = backend::CreateInputBackendEvdev();
    if (!input_backend_) {
      Shutdown();
      return common::Status(common::ErrorCode::kInternal, "Init: failed to create input backend");
    }
    common::Status input_status = input_backend_->Init();
    if (!input_status.ok()) {
      Shutdown();
      return input_status;
    }

    loop_policy_ = LoadRuntimeLoopPolicy();
    liveness_policy_ = LoadClientLivenessPolicy();

    const ServerThemeLayout layout = LoadServerThemeLayout();
    window_border_thickness_ = std::max<common::i32>(1, layout.window_border_thickness);
    window_title_bar_height_ = std::max<common::i32>(8, layout.window_title_bar_height);
    close_button_size_ = std::max<common::i32>(8, layout.caption_button_size);
    close_button_padding_ = std::max<common::i32>(1, layout.caption_button_gap);
    minimize_button_size_ = close_button_size_;
    minimize_button_padding_ = close_button_padding_;
    taskbar_enabled_ = layout.taskbar_enabled;
    taskbar_height_ = std::max<common::i32>(0, layout.taskbar_height);

    WindowChromeLayout chrome_layout{};
    chrome_layout.border_thickness = window_border_thickness_;
    chrome_layout.title_bar_height = window_title_bar_height_;
    chrome_layout.close_button_size = close_button_size_;
    chrome_layout.close_button_padding = close_button_padding_;
    chrome_layout.minimize_button_size = minimize_button_size_;
    chrome_layout.minimize_button_padding = minimize_button_padding_;
    const common::Status chrome_status = compositor_->SetWindowChromeLayout(chrome_layout);
    if (!chrome_status.ok()) {
      Shutdown();
      return chrome_status;
    }

    RuntimeInteractionService::Config interaction_config{};
    interaction_config.window_manager = window_manager_.get();
    interaction_config.compositor = compositor_.get();
    interaction_config.resource_limiter = resource_limiter_.get();
    interaction_config.clients = &clients_;
    interaction_config.mode = mode_;
    interaction_config.chrome_layout = chrome_layout;
    interaction_config.taskbar_enabled = taskbar_enabled_;
    interaction_config.taskbar_height = taskbar_height_;
    interaction_service_ =
      std::make_unique<RuntimeInteractionService>(interaction_config);

    common::Status ipc_status = InitIpcServer();
    if (!ipc_status.ok()) {
      Shutdown();
      return ipc_status;
    }

    stop_requested_.store(false);

    initialized_ = true;
    return common::Status::Ok();
  }

  common::Status Run() override {
    if (!initialized_) {
      return common::Status(common::ErrorCode::kBadState, "Run: runtime is not initialized");
    }

    std::vector<backend::InputEvent> events;
    while (!stop_requested_.load()) {
      common::Status ipc_status = PumpIpc();
      if (!ipc_status.ok()) {
        return ipc_status;
      }

      common::Status poll_status = input_backend_->Poll(&events);
      if (!poll_status.ok()) {
        return poll_status;
      }

      if (input_backend_->IsEmergencyExitRequested()) {
        stop_requested_.store(true);
        break;
      }

      bool have_pending_move = false;
      common::Point pending_pointer{};
      bool had_activity = !events.empty();

      auto flush_pending_move = [&]() -> common::Status {
        if (!have_pending_move) {
          return common::Status::Ok();
        }

        common::Status cursor_status = compositor_->SetCursorPosition(pending_pointer);
        if (!cursor_status.ok()) {
          return cursor_status;
        }

        if (interaction_service_ == nullptr) {
          return common::Status(common::ErrorCode::kBadState,
                                "Run: interaction service is not ready");
        }

        const common::Status route_status =
            interaction_service_->DispatchPointerMove(pending_pointer);
        if (!route_status.ok()) {
          return route_status;
        }

        have_pending_move = false;
        return common::Status::Ok();
      };

      for (const backend::InputEvent& event : events) {
        const common::Point pointer{.x = event.x, .y = event.y};
        if (event.type == backend::InputEventType::kPointerMove) {
          pending_pointer = pointer;
          have_pending_move = true;
          continue;
        }

        common::Status flush_status = flush_pending_move();
        if (!flush_status.ok()) {
          return flush_status;
        }

        if (event.type == backend::InputEventType::kPointerButton && event.button == 1U) {
          if (interaction_service_ == nullptr) {
            return common::Status(common::ErrorCode::kBadState,
                                  "Run: interaction service is not ready");
          }

          const bool pressed = (event.state == 1U);
          common::Status route_status =
              interaction_service_->DispatchPointerButton(pointer, pressed);
          if (!route_status.ok()) {
            return route_status;
          }

          if (pressed) {
            (void)interaction_service_->BeginDrag(pointer);
          } else {
            interaction_service_->EndDrag();
          }
          continue;
        }

        if (event.type == backend::InputEventType::kKey) {
          if (interaction_service_ == nullptr) {
            return common::Status(common::ErrorCode::kBadState,
                                  "Run: interaction service is not ready");
          }

          common::Status key_status = interaction_service_->DispatchKeyEvent(event);
          if (!key_status.ok()) {
            return key_status;
          }
        }
      }

      common::Status trailing_flush_status = flush_pending_move();
      if (!trailing_flush_status.ok()) {
        return trailing_flush_status;
      }

      const bool needs_present = compositor_->HasPendingDamage();
      if (!needs_present) {
        if (!had_activity) {
          std::this_thread::sleep_for(loop_policy_.idle_sleep);
        }
        continue;
      }

      common::Status compose_status = compositor_->ComposeFrame();
      if (!compose_status.ok()) {
        return compose_status;
      }

      common::RectList damage = compositor_->ConsumeDamage();
      if (damage.empty()) {
        if (!had_activity) {
          std::this_thread::sleep_for(loop_policy_.idle_sleep);
        }
        continue;
      }

      common::Status present_status = display_backend_->Present(compositor_->FrameData(),
                                                                compositor_->FrameBytes(),
                                                                damage);
      if (!present_status.ok()) {
        return present_status;
      }

      if (!had_activity) {
        std::this_thread::sleep_for(loop_policy_.idle_sleep);
      }
    }

    return common::Status::Ok();
  }

  void RequestStop() override {
    stop_requested_.store(true);
  }

  void Shutdown() override {
    stop_requested_.store(true);
    initialized_ = false;

    RuntimeClientOpsContext client_context = BuildClientOpsContext();
    ShutdownRuntimeIpc(&client_context);

    interaction_service_.reset();
    session_registry_.reset();
    resource_limiter_.reset();
    compositor_.reset();
    window_manager_.reset();

    if (input_backend_) {
      input_backend_->Shutdown();
      input_backend_.reset();
    }

    if (vt_guard_) {
      vt_guard_->Release();
      vt_guard_.reset();
    }

    if (display_backend_) {
      display_backend_->Shutdown();
      display_backend_.reset();
    }

    mode_ = {};
  }

private:

  RuntimeClientOpsContext BuildClientOpsContext() {
    RuntimeClientOpsContext context{};
    context.listen_fd = &listen_fd_;
    context.socket_path = &socket_path_;
    context.clients = &clients_;
    context.services.session_registry = session_registry_.get();
    context.services.resource_limiter = resource_limiter_.get();
    context.services.window_manager = window_manager_.get();
    context.services.compositor = compositor_.get();
    context.services.interaction_service = interaction_service_.get();
    context.ipc_backlog = loop_policy_.ipc_backlog;
    context.liveness_policy = &liveness_policy_;
    context.next_ping_nonce = &next_ping_nonce_;
    return context;
  }

  common::Status InitIpcServer() {
    RuntimeClientOpsContext client_context = BuildClientOpsContext();
    return InitRuntimeIpcServer(&client_context);
  }

  common::Status PumpIpc() {
    RuntimeClientOpsContext client_context = BuildClientOpsContext();
    return PumpRuntimeIpc(&client_context);
  }

  std::unique_ptr<backend::IDisplayBackend> display_backend_;
  std::unique_ptr<backend::IInputBackend> input_backend_;
  std::unique_ptr<ICompositor> compositor_;
  std::unique_ptr<IWindowManager> window_manager_;
  std::unique_ptr<ISessionRegistry> session_registry_;
  std::unique_ptr<IResourceLimiter> resource_limiter_;
  std::unique_ptr<RuntimeInteractionService> interaction_service_;
  std::unique_ptr<platform::IVtGuard> vt_guard_;

  common::FrameBufferDesc mode_{};
  std::atomic<bool> stop_requested_{false};
  bool initialized_ = false;

  int listen_fd_ = -1;
  std::string socket_path_;
  std::vector<ClientConnection> clients_;

  RuntimeLoopPolicy loop_policy_{};
  ClientLivenessPolicy liveness_policy_{};

  common::u64 next_ping_nonce_ = 1;
  common::i32 window_border_thickness_ = 2;
  common::i32 window_title_bar_height_ = 24;
  common::i32 close_button_size_ = 14;
  common::i32 close_button_padding_ = 2;
  common::i32 minimize_button_size_ = 14;
  common::i32 minimize_button_padding_ = 2;
  bool taskbar_enabled_ = false;
  common::i32 taskbar_height_ = 28;
};

} // namespace

std::unique_ptr<IServerRuntime> CreateServerRuntime() {
  return std::make_unique<MinimalServerRuntime>();
}

} // namespace rgui::server
