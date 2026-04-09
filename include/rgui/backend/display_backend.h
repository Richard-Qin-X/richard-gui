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

#ifndef RGUI_BACKEND_PUBLIC_DISPLAY_BACKEND_H_
#define RGUI_BACKEND_PUBLIC_DISPLAY_BACKEND_H_

#include <cstddef>
#include <memory>
#include <string>

#include "rgui/common/geometry.h"
#include "rgui/common/pixel.h"
#include "rgui/common/status.h"

namespace rgui::backend {

class IDisplayBackend {
public:
  virtual ~IDisplayBackend() = default;

  virtual common::Status Init() = 0;
  virtual common::FrameBufferDesc CurrentMode() const = 0;

  virtual common::Status Present(const void* frame, std::size_t frame_bytes,
                                 const common::RectList& damage) = 0;
  virtual void Shutdown() = 0;
};

struct DisplayBackendFbdevConfig {
  std::string device_path;
};

std::unique_ptr<IDisplayBackend> CreateDisplayBackendFbdev(
    const DisplayBackendFbdevConfig& config = {});

} // namespace rgui::backend

#endif // RGUI_BACKEND_PUBLIC_DISPLAY_BACKEND_H_
