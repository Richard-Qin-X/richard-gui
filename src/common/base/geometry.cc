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

#include "rgui/common/geometry.h"

namespace rgui::common {

bool Rect::Contains(Point p) const {
  const i32 x_end = x + static_cast<i32>(width);
  const i32 y_end = y + static_cast<i32>(height);
  return p.x >= x && p.y >= y && p.x < x_end && p.y < y_end;
}

bool Rect::Intersects(const Rect& other) const {
  const i32 x_end = x + static_cast<i32>(width);
  const i32 y_end = y + static_cast<i32>(height);
  const i32 ox_end = other.x + static_cast<i32>(other.width);
  const i32 oy_end = other.y + static_cast<i32>(other.height);
  return x < ox_end && x_end > other.x && y < oy_end && y_end > other.y;
}

} // namespace rgui::common
