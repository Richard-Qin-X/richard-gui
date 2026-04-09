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

#ifndef RGUI_COMMON_PUBLIC_GEOMETRY_H_
#define RGUI_COMMON_PUBLIC_GEOMETRY_H_

#include <vector>

#include "rgui/common/types.h"

namespace rgui::common {

struct Point {
  i32 x = 0;
  i32 y = 0;
};

struct Size {
  u32 width = 0;
  u32 height = 0;
};

struct Rect {
  i32 x = 0;
  i32 y = 0;
  u32 width = 0;
  u32 height = 0;

  bool Contains(Point p) const;
  bool Intersects(const Rect& other) const;
};

using RectList = std::vector<Rect>;

} // namespace rgui::common

#endif // RGUI_COMMON_PUBLIC_GEOMETRY_H_
