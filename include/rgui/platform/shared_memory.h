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

#ifndef RGUI_PLATFORM_PUBLIC_SHARED_MEMORY_H_
#define RGUI_PLATFORM_PUBLIC_SHARED_MEMORY_H_

#include <cstddef>
#include <memory>
#include <string>

#include "rgui/common/status.h"
#include "rgui/common/types.h"

namespace rgui::platform {

class ISharedMemory {
public:
  virtual ~ISharedMemory() = default;

  virtual common::Status Create(const std::string& name, common::u64 bytes) = 0;
  virtual common::Status Open(const std::string& name, common::u64 bytes) = 0;
  virtual common::Status Map() = 0;
  virtual common::Status Unmap() = 0;
  virtual common::Status Resize(common::u64 bytes) = 0;

  virtual void* Data() = 0;
  virtual const void* Data() const = 0;
  virtual common::u64 SizeBytes() const = 0;
  virtual int NativeFd() const = 0;

  virtual void Close() = 0;
};

std::unique_ptr<ISharedMemory> CreateSharedMemory();

} // namespace rgui::platform

#endif // RGUI_PLATFORM_PUBLIC_SHARED_MEMORY_H_
