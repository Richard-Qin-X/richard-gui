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

#ifndef RGUI_COMMON_ASCII_BITMAP_FONT_H_
#define RGUI_COMMON_ASCII_BITMAP_FONT_H_

#include <cstdint>

namespace rgui::common {

constexpr int kAsciiBitmapFont8x8Width = 8;
constexpr int kAsciiBitmapFont8x8Height = 8;

// Returns a pointer to 8 rows of 8-bit pixels for the requested ASCII codepoint.
const std::uint8_t* GetAsciiGlyph8x8(unsigned char codepoint);

} // namespace rgui::common

#endif // RGUI_COMMON_ASCII_BITMAP_FONT_H_
