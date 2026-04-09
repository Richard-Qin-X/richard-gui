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

#include "rgui/server/compositor.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rgui/common/ascii_bitmap_font.h"
#include "rgui/common/window_flags.h"
#include "rgui/server/theme_defaults.h"
#include "rgui/server/theme_model.h"
#include "rgui/server/window_chrome_geometry.h"

namespace rgui::server {

namespace {

constexpr common::i32 kCursorWidth = 10;
constexpr common::i32 kCursorHeight = 14;

class BasicCompositor final : public ICompositor {
public:
	common::Status Configure(const common::FrameBufferDesc& mode) override {
		if (mode.width == 0 || mode.height == 0 || mode.stride_bytes == 0) {
			return common::Status(common::ErrorCode::kInvalidArgument,
													"Configure: framebuffer mode must be non-zero");
		}
		if (mode.format != common::PixelFormat::kArgb8888) {
			return common::Status(common::ErrorCode::kInvalidArgument,
													"Configure: only ARGB8888 is supported");
		}

		mode_ = mode;
		LoadThemeConfig();
		frame_.assign(static_cast<std::size_t>(mode_.stride_bytes) * static_cast<std::size_t>(mode_.height), 0);
		cursor_ = {static_cast<common::i32>(mode_.width / 2U), static_cast<common::i32>(mode_.height / 2U)};
		dirty_regions_.clear();
		full_redraw_ = true;
		return common::Status::Ok();
	}

	common::Status AttachWindowManager(const IWindowManager* window_manager) override {
		window_manager_ = window_manager;
		full_redraw_ = true;
		AddDamageRect({.x = 0, .y = 0, .width = mode_.width, .height = mode_.height});
		return common::Status::Ok();
	}

	common::Status SetWindowChromeLayout(const WindowChromeLayout& layout) override {
		chrome_layout_override_ = NormalizeWindowChromeLayout(layout);
		if (mode_.width != 0U && mode_.height != 0U) {
			full_redraw_ = true;
			AddDamageRect({.x = 0, .y = 0, .width = mode_.width, .height = mode_.height});
		}
		return common::Status::Ok();
	}

	common::Status SetCursorPosition(common::Point position) override {
		if (mode_.width == 0 || mode_.height == 0) {
			return common::Status(common::ErrorCode::kBadState, "SetCursorPosition: compositor not configured");
		}

		const common::Point next_cursor{
			ClampCoord(position.x, mode_.width),
			ClampCoord(position.y, mode_.height),
		};
		if (next_cursor.x == cursor_.x && next_cursor.y == cursor_.y) {
			return common::Status::Ok();
		}

		AddDamageRect(CursorRect(cursor_));
		cursor_ = next_cursor;
		AddDamageRect(CursorRect(cursor_));
		return common::Status::Ok();
	}

	common::Status MarkDamage(common::u64 /*window_id*/, const common::RectList& rects) override {
		for (const common::Rect& rect : rects) {
			AddDamageRect(rect);
		}
		return common::Status::Ok();
	}

	bool HasPendingDamage() const override {
		return full_redraw_ || !dirty_regions_.empty();
	}

	common::Status ComposeFrame() override {
		if (frame_.empty() || mode_.width == 0 || mode_.height == 0) {
			return common::Status(common::ErrorCode::kBadState,
													"ComposeFrame: compositor is not configured");
		}

		const std::size_t pixels_per_row = static_cast<std::size_t>(mode_.stride_bytes) / sizeof(common::u32);
		if (pixels_per_row == 0) {
			return common::Status(common::ErrorCode::kInternal,
													"ComposeFrame: invalid framebuffer stride");
		}

		if (full_redraw_) {
			AddDamageRect({.x = 0, .y = 0, .width = mode_.width, .height = mode_.height});
		}

		if (dirty_regions_.empty()) {
			present_damage_.clear();
			return common::Status::Ok();
		}

		const std::vector<common::Rect> damage = CoalesceDamageRegions(dirty_regions_);
		dirty_regions_.clear();
		present_damage_ = damage;
		if (present_damage_.empty()) {
			full_redraw_ = false;
			return common::Status::Ok();
		}

		const std::vector<WindowRenderState> window_states = BuildWindowRenderStates();
		for (const common::Rect& rect : damage) {
			PaintBackground(rect, pixels_per_row);
			PaintWindows(rect, pixels_per_row, window_states);
			PaintCursor(rect, pixels_per_row);
		}

		full_redraw_ = false;
		return common::Status::Ok();
	}

	common::RectList ConsumeDamage() override {
		common::RectList damage = std::move(present_damage_);
		present_damage_.clear();
		return damage;
	}

	const void* FrameData() const override {
		return frame_.data();
	}

	std::size_t FrameBytes() const override {
		return frame_.size();
	}

	common::FrameBufferDesc CurrentMode() const override {
		return mode_;
	}

private:
	struct WindowRenderState {
		WindowSnapshot snapshot{};
		const std::uint8_t* surface_data = nullptr;
		std::size_t surface_byte_size = 0;
	};

	static common::i32 RectRight(const common::Rect& rect) {
		return rect.x + static_cast<common::i32>(rect.width);
	}

	static common::i32 RectBottom(const common::Rect& rect) {
		return rect.y + static_cast<common::i32>(rect.height);
	}

	common::Rect CursorRect(common::Point top_left) const {
		return common::Rect{.x = top_left.x, .y = top_left.y,
												.width = static_cast<common::u32>(kCursorWidth),
												.height = static_cast<common::u32>(kCursorHeight)};
	}

	WindowChromeLayout ChromeLayout() const {
		if (chrome_layout_override_.has_value()) {
			return NormalizeWindowChromeLayout(*chrome_layout_override_);
		}

		WindowChromeLayout layout{};
		layout.border_thickness = theme_.metrics.frame_thickness_px;
		layout.title_bar_height = theme_.metrics.titlebar_height_px;
		layout.close_button_size = theme_.window.caption_button_size_px;
		layout.close_button_padding = theme_.window.caption_button_gap_px;
		layout.minimize_button_size = theme_.window.caption_button_size_px;
		layout.minimize_button_padding = theme_.window.caption_button_gap_px;
		return NormalizeWindowChromeLayout(layout);
	}

	common::i32 BorderThickness() const {
		return ChromeLayout().border_thickness;
	}

	common::i32 TitleBarHeight() const {
		return ChromeLayout().title_bar_height;
	}

	common::i32 CloseButtonSize() const {
		return ChromeLayout().close_button_size;
	}

	common::i32 CloseButtonPadding() const {
		return ChromeLayout().close_button_padding;
	}

	common::i32 TextScale() const {
		const common::i32 preferred = std::max<common::i32>(1, theme_defaults_.render.text_scale);
		const common::i32 fit_height = std::max<common::i32>(1, (TitleBarHeight() - 4) / common::kAsciiBitmapFont8x8Height);
		return std::min(preferred, fit_height);
	}

	common::i32 TextAdvance() const {
		return (common::kAsciiBitmapFont8x8Width + 1) * TextScale();
	}

	common::i32 TextLineHeight() const {
		return common::kAsciiBitmapFont8x8Height * TextScale();
	}

	static bool HasWindowChrome(common::u32 flags) {
		return (flags & (common::kWindowFlagDesktop | common::kWindowFlagTaskbar)) == 0U;
	}

	void AddDamageRect(common::Rect rect) {
		common::Rect clipped = ClipToMode(rect);
		if (clipped.width == 0U || clipped.height == 0U) {
			return;
		}
		dirty_regions_.push_back(clipped);
	}

	static common::Rect UnionRect(const common::Rect& a, const common::Rect& b) {
		const common::i32 left = std::min(a.x, b.x);
		const common::i32 top = std::min(a.y, b.y);
		const common::i32 right = std::max(RectRight(a), RectRight(b));
		const common::i32 bottom = std::max(RectBottom(a), RectBottom(b));
		if (right <= left || bottom <= top) {
			return {};
		}
		return common::Rect{.x = left,
								.y = top,
								.width = static_cast<common::u32>(right - left),
								.height = static_cast<common::u32>(bottom - top)};
	}

	static bool RectsOverlapOrTouch(const common::Rect& a, const common::Rect& b) {
		if (a.width == 0U || a.height == 0U || b.width == 0U || b.height == 0U) {
			return false;
		}
		return !(RectRight(a) < b.x || RectRight(b) < a.x || RectBottom(a) < b.y ||
					 RectBottom(b) < a.y);
	}

	std::vector<common::Rect> CoalesceDamageRegions(
		const std::vector<common::Rect>& regions) const {
		std::vector<common::Rect> out;
		out.reserve(regions.size());
		for (const common::Rect& rect : regions) {
			common::Rect clipped = ClipToMode(rect);
			if (clipped.width == 0U || clipped.height == 0U) {
				continue;
			}
			out.push_back(clipped);
		}

		bool merged = true;
		while (merged) {
			merged = false;
			for (std::size_t i = 0; i < out.size(); ++i) {
				for (std::size_t j = i + 1; j < out.size();) {
					if (RectsOverlapOrTouch(out[i], out[j])) {
						out[i] = UnionRect(out[i], out[j]);
						out.erase(out.begin() + static_cast<std::ptrdiff_t>(j));
						merged = true;
						continue;
					}
					++j;
				}
			}
		}

		return out;
	}

	std::vector<WindowRenderState> BuildWindowRenderStates() const {
		if (window_manager_ == nullptr) {
			return {};
		}

		const std::vector<WindowSnapshot> windows = window_manager_->ListWindows();
		std::vector<WindowRenderState> states;
		states.reserve(windows.size());
		for (const WindowSnapshot& window : windows) {
			WindowRenderState state{};
			state.snapshot = window;
			if (state.snapshot.has_surface_content) {
				state.surface_data = window_manager_->GetWindowSurfaceData(state.snapshot.window_id);
				state.surface_byte_size =
					window_manager_->GetWindowSurfaceByteSize(state.snapshot.window_id);
			}
			states.push_back(state);
		}
		return states;
	}

	common::Rect ClipToMode(common::Rect rect) const {
		if (mode_.width == 0 || mode_.height == 0) {
			return {};
		}

		const common::i32 left = std::max<common::i32>(0, rect.x);
		const common::i32 top = std::max<common::i32>(0, rect.y);
		const common::i32 right = std::min<common::i32>(RectRight(rect), static_cast<common::i32>(mode_.width));
		const common::i32 bottom = std::min<common::i32>(RectBottom(rect), static_cast<common::i32>(mode_.height));
		if (right <= left || bottom <= top) {
			return {};
		}

		return common::Rect{.x = left, .y = top,
												.width = static_cast<common::u32>(right - left),
												.height = static_cast<common::u32>(bottom - top)};
	}

	static common::Rect IntersectRects(const common::Rect& a, const common::Rect& b) {
		const common::i32 left = std::max(a.x, b.x);
		const common::i32 top = std::max(a.y, b.y);
		const common::i32 right = std::min(RectRight(a), RectRight(b));
		const common::i32 bottom = std::min(RectBottom(a), RectBottom(b));
		if (right <= left || bottom <= top) {
			return {};
		}

		return common::Rect{.x = left,
								.y = top,
								.width = static_cast<common::u32>(right - left),
								.height = static_cast<common::u32>(bottom - top)};
	}

	static std::vector<common::Rect> SubtractRect(const common::Rect& src,
												const common::Rect& occluder) {
		const common::Rect overlap = IntersectRects(src, occluder);
		if (overlap.width == 0U || overlap.height == 0U) {
			return std::vector<common::Rect>{src};
		}

		const common::i32 src_left = src.x;
		const common::i32 src_top = src.y;
		const common::i32 src_right = RectRight(src);
		const common::i32 src_bottom = RectBottom(src);

		const common::i32 over_left = overlap.x;
		const common::i32 over_top = overlap.y;
		const common::i32 over_right = RectRight(overlap);
		const common::i32 over_bottom = RectBottom(overlap);

		std::vector<common::Rect> out;
		out.reserve(4);

		if (over_top > src_top) {
			out.push_back(common::Rect{.x = src_left,
										.y = src_top,
										.width = static_cast<common::u32>(src_right - src_left),
										.height = static_cast<common::u32>(over_top - src_top)});
		}
		if (over_bottom < src_bottom) {
			out.push_back(common::Rect{.x = src_left,
										.y = over_bottom,
										.width = static_cast<common::u32>(src_right - src_left),
										.height = static_cast<common::u32>(src_bottom - over_bottom)});
		}
		if (over_left > src_left) {
			out.push_back(common::Rect{.x = src_left,
										.y = over_top,
										.width = static_cast<common::u32>(over_left - src_left),
										.height = static_cast<common::u32>(over_bottom - over_top)});
		}
		if (over_right < src_right) {
			out.push_back(common::Rect{.x = over_right,
										.y = over_top,
										.width = static_cast<common::u32>(src_right - over_right),
										.height = static_cast<common::u32>(over_bottom - over_top)});
		}

		return out;
	}

	void PaintBackground(const common::Rect& rect, std::size_t pixels_per_row) {
		const common::i32 right = RectRight(rect);
		const common::i32 bottom = RectBottom(rect);
		for (common::i32 y = rect.y; y < bottom; ++y) {
			for (common::i32 x = rect.x; x < right; ++x) {
				PutPixel(x, y, theme_.palette.desktop, pixels_per_row);
			}
		}
	}

	void PaintWindows(const common::Rect& rect,
						 std::size_t pixels_per_row,
						 const std::vector<WindowRenderState>& windows) {
		for (std::size_t i = 0; i < windows.size(); ++i) {
			const WindowSnapshot& window = windows[i].snapshot;
			const common::Rect initial = IntersectRects(window.bounds, rect);
			if (initial.width == 0U || initial.height == 0U) {
				continue;
			}

			std::vector<common::Rect> visible_regions{initial};
			for (std::size_t j = i + 1; j < windows.size() && !visible_regions.empty(); ++j) {
				const common::Rect overlap_candidate =
					IntersectRects(rect, windows[j].snapshot.bounds);
				if (overlap_candidate.width == 0U || overlap_candidate.height == 0U) {
					continue;
				}

				std::vector<common::Rect> next_regions;
				for (const common::Rect& region : visible_regions) {
					if (!region.Intersects(overlap_candidate)) {
						next_regions.push_back(region);
						continue;
					}
					std::vector<common::Rect> fragments = SubtractRect(region, overlap_candidate);
					next_regions.insert(next_regions.end(), fragments.begin(), fragments.end());
				}
				visible_regions.swap(next_regions);
			}

			for (const common::Rect& region : visible_regions) {
				PaintWindow(windows[i], region, pixels_per_row);
			}
		}
	}

	void PaintWindow(const WindowRenderState& window_state,
					   const common::Rect& rect,
					   std::size_t pixels_per_row) {
		const WindowSnapshot& window = window_state.snapshot;
		const bool has_chrome = HasWindowChrome(window.flags);
		const common::Rect& window_rect = window.bounds;
		const common::Rect clipped = IntersectRects(window_rect, rect);
		if (clipped.width == 0U || clipped.height == 0U) {
			return;
		}

		const common::i32 right = RectRight(clipped);
		const common::i32 bottom = RectBottom(clipped);
		for (common::i32 y = clipped.y; y < bottom; ++y) {
			for (common::i32 x = clipped.x; x < right; ++x) {
				PutPixel(x, y, WindowPixelColor(window, x, y), pixels_per_row);
			}
		}

		PaintWindowClient(window_state, clipped, pixels_per_row);
		if (!has_chrome) {
			return;
		}

		const common::i32 border = BorderThickness();
		const common::i32 title_bar_height = TitleBarHeight();
		const common::i32 title_x = window_rect.x + border + 6;
		const common::i32 title_y = window_rect.y + border +
			std::max<common::i32>(0, (title_bar_height - TextLineHeight()) / 2);
		const common::i32 body_x = window_rect.x + theme_defaults_.render.text_left_margin;
		const common::i32 body_y =
			window_rect.y + title_bar_height + theme_defaults_.render.body_top_offset;

		const common::Rect title_rect{
			.x = window_rect.x + border,
			.y = window_rect.y + border,
			.width = window_rect.width > static_cast<common::u32>(border * 2)
				? window_rect.width - static_cast<common::u32>(border * 2)
				: 0U,
			.height = static_cast<common::u32>(title_bar_height),
		};
		if (clipped.Intersects(title_rect)) {
			DrawString(title_x, title_y,
					 window.title.empty() ? theme_defaults_.window_title : window.title,
					 window.focused ? theme_.palette.active_title_text : theme_.palette.inactive_title_text,
					 pixels_per_row);
			DrawMinimizeButton(window, clipped, pixels_per_row);
			DrawCloseButton(window, clipped, pixels_per_row);
		}
		if (!window.has_surface_content) {
			const common::Rect body_rect = WindowClientRect(window);
			if (clipped.Intersects(body_rect)) {
				DrawString(body_x, body_y,
						 window.intro_line.empty() ? theme_defaults_.window_intro_line : window.intro_line,
						 theme_.palette.window_text, pixels_per_row);
				DrawString(body_x,
						 body_y + TextLineHeight() + theme_defaults_.render.body_line_spacing,
						 window.license_line.empty() ? theme_defaults_.window_license_line : window.license_line,
						 theme_.palette.window_text, pixels_per_row);
			}
		}
	}

	common::Rect WindowClientRect(const WindowSnapshot& window) const {
		if (!HasWindowChrome(window.flags)) {
			return window.bounds;
		}
		return ComputeWindowClientRect(window.bounds, ChromeLayout());
	}

	common::Rect WindowCloseButtonRect(const WindowSnapshot& window) const {
		if (!HasWindowChrome(window.flags)) {
			return {};
		}
		return ComputeWindowCloseButtonRect(window.bounds, ChromeLayout());
	}

	common::Rect WindowMinimizeButtonRect(const WindowSnapshot& window) const {
		if (!HasWindowChrome(window.flags)) {
			return {};
		}
		return ComputeWindowMinimizeButtonRect(window.bounds, ChromeLayout());
	}

	void DrawCloseButton(const WindowSnapshot& window, const common::Rect& clip_rect,
											std::size_t pixels_per_row) {
		const common::Rect button = WindowCloseButtonRect(window);
		const common::Rect clipped = IntersectRects(button, clip_rect);
		if (clipped.width == 0U || clipped.height == 0U) {
			return;
		}

		const common::i32 right = RectRight(clipped);
		const common::i32 bottom = RectBottom(clipped);
		for (common::i32 y = clipped.y; y < bottom; ++y) {
			for (common::i32 x = clipped.x; x < right; ++x) {
				common::u32 color = theme_.palette.button_face;
				if (x == button.x || y == button.y) {
					color = theme_.palette.button_highlight;
				} else if (x == RectRight(button) - 1 || y == RectBottom(button) - 1) {
					color = theme_.palette.button_dark_shadow;
				}
				PutPixel(x, y, color, pixels_per_row);
			}
		}

		const common::i32 glyph_pad = 3;
		const common::i32 gx0 = button.x + glyph_pad;
		const common::i32 gy0 = button.y + glyph_pad;
		const common::i32 gx1 = RectRight(button) - glyph_pad - 1;
		const common::i32 gy1 = RectBottom(button) - glyph_pad - 1;
		const common::i32 span = std::min(gx1 - gx0, gy1 - gy0);
		for (common::i32 i = 0; i <= span; ++i) {
			const common::i32 x1 = gx0 + i;
			const common::i32 y1 = gy0 + i;
			const common::i32 x2 = gx1 - i;
			const common::i32 y2 = gy0 + i;
			if (clip_rect.Contains(common::Point{.x = x1, .y = y1})) {
				PutPixel(x1, y1, theme_.palette.button_text, pixels_per_row);
			}
			if (clip_rect.Contains(common::Point{.x = x2, .y = y2})) {
				PutPixel(x2, y2, theme_.palette.button_text, pixels_per_row);
			}
		}
	}

	void DrawMinimizeButton(const WindowSnapshot& window, const common::Rect& clip_rect,
												 std::size_t pixels_per_row) {
		const common::Rect button = WindowMinimizeButtonRect(window);
		const common::Rect clipped = IntersectRects(button, clip_rect);
		if (clipped.width == 0U || clipped.height == 0U) {
			return;
		}

		const common::i32 right = RectRight(clipped);
		const common::i32 bottom = RectBottom(clipped);
		for (common::i32 y = clipped.y; y < bottom; ++y) {
			for (common::i32 x = clipped.x; x < right; ++x) {
				common::u32 color = theme_.palette.button_face;
				if (x == button.x || y == button.y) {
					color = theme_.palette.button_highlight;
				} else if (x == RectRight(button) - 1 || y == RectBottom(button) - 1) {
					color = theme_.palette.button_dark_shadow;
				}
				PutPixel(x, y, color, pixels_per_row);
			}
		}

		const common::i32 line_y = RectBottom(button) - 4;
		const common::i32 line_x0 = button.x + 3;
		const common::i32 line_x1 = RectRight(button) - 4;
		for (common::i32 x = line_x0; x <= line_x1; ++x) {
			if (clip_rect.Contains(common::Point{.x = x, .y = line_y})) {
				PutPixel(x, line_y, theme_.palette.button_text, pixels_per_row);
			}
		}
	}

	void PaintWindowClient(const WindowRenderState& window_state,
										 const common::Rect& clip_rect,
										 std::size_t pixels_per_row) {
		(void)pixels_per_row;
		const WindowSnapshot& window = window_state.snapshot;
		if (!window.has_surface_content || window_state.surface_data == nullptr ||
				window_state.surface_byte_size == 0U) {
			return;
		}
		if (window.surface_format != common::PixelFormat::kArgb8888 ||
				window.surface_width == 0U || window.surface_height == 0U ||
				window.surface_stride_bytes < window.surface_width * 4U) {
			return;
		}

		const common::Rect client_rect = WindowClientRect(window);
		if (client_rect.width == 0U || client_rect.height == 0U || !clip_rect.Intersects(client_rect)) {
			return;
		}

		const common::Rect draw_rect = ClipToMode(common::Rect{
			.x = std::max(client_rect.x, clip_rect.x),
			.y = std::max(client_rect.y, clip_rect.y),
			.width = static_cast<common::u32>(
				std::min(RectRight(client_rect), RectRight(clip_rect)) - std::max(client_rect.x, clip_rect.x)),
			.height = static_cast<common::u32>(
				std::min(RectBottom(client_rect), RectBottom(clip_rect)) - std::max(client_rect.y, clip_rect.y)),
		});
		if (draw_rect.width == 0U || draw_rect.height == 0U) {
			return;
		}

		const common::i32 src_offset_x = draw_rect.x - client_rect.x;
		const common::i32 src_offset_y = draw_rect.y - client_rect.y;
		if (src_offset_x < 0 || src_offset_y < 0) {
			return;
		}
		const common::u32 max_copy_width = std::min(draw_rect.width,
			window.surface_width - static_cast<common::u32>(std::max(0, src_offset_x)));
		const common::u32 max_copy_height = std::min(draw_rect.height,
			window.surface_height - static_cast<common::u32>(std::max(0, src_offset_y)));
		if (max_copy_width == 0U || max_copy_height == 0U) {
			return;
		}

		const std::size_t row_copy_bytes = static_cast<std::size_t>(max_copy_width) * sizeof(common::u32);
		const std::size_t src_stride = static_cast<std::size_t>(window.surface_stride_bytes);
		const std::size_t dst_stride = static_cast<std::size_t>(mode_.stride_bytes);
		const std::size_t src_x_bytes = static_cast<std::size_t>(src_offset_x) * sizeof(common::u32);
		const std::size_t dst_x_bytes = static_cast<std::size_t>(draw_rect.x) * sizeof(common::u32);

		for (common::u32 row = 0; row < max_copy_height; ++row) {
			const std::size_t src_row = static_cast<std::size_t>(src_offset_y + static_cast<common::i32>(row));
			const std::size_t dst_row = static_cast<std::size_t>(draw_rect.y + static_cast<common::i32>(row));
			const std::size_t src_offset = src_row * src_stride + src_x_bytes;
			const std::size_t dst_offset = dst_row * dst_stride + dst_x_bytes;
			if (src_offset + row_copy_bytes > window_state.surface_byte_size) {
				break;
			}
			if (dst_offset + row_copy_bytes > frame_.size()) {
				break;
			}
			std::memcpy(frame_.data() + dst_offset,
						window_state.surface_data + src_offset,
						row_copy_bytes);
		}
	}

	void PaintCursor(const common::Rect& rect, std::size_t pixels_per_row) {
		const common::Rect cursor_rect = CursorRect(cursor_);
		if (!rect.Intersects(cursor_rect)) {
			return;
		}

		const common::Rect cursor_clip{
			.x = std::max(rect.x, cursor_rect.x),
			.y = std::max(rect.y, cursor_rect.y),
			.width = static_cast<common::u32>(
				std::min(RectRight(rect), RectRight(cursor_rect)) - std::max(rect.x, cursor_rect.x)),
			.height = static_cast<common::u32>(
				std::min(RectBottom(rect), RectBottom(cursor_rect)) - std::max(rect.y, cursor_rect.y)),
		};

		for (common::i32 dy = 0; dy < static_cast<common::i32>(cursor_clip.height); ++dy) {
			const common::i32 y = cursor_clip.y + dy;
			const common::i32 shape_y = y - cursor_rect.y;
			const common::i32 width = std::max(1, kCursorWidth - (shape_y / 2));
			for (common::i32 dx = 0; dx < static_cast<common::i32>(cursor_clip.width); ++dx) {
				const common::i32 x = cursor_clip.x + dx;
				const common::i32 shape_x = x - cursor_rect.x;
				if (shape_x < width) {
					PutPixel(x, y, theme_.palette.cursor, pixels_per_row);
				}
			}
		}
	}

	common::u32 WindowPixelColor(const WindowSnapshot& window, common::i32 x, common::i32 y) const {
		if (!HasWindowChrome(window.flags)) {
			return theme_.palette.window_face;
		}

		const common::Rect& window_rect = window.bounds;
		const common::i32 left = window_rect.x;
		const common::i32 top = window_rect.y;
		const common::i32 right = RectRight(window_rect);
		const common::i32 bottom = RectBottom(window_rect);

		const common::u32 title_bar_color =
			window.focused ? theme_.palette.active_title_start : theme_.palette.inactive_title_start;
		const common::u32 title_text_color =
			window.focused ? theme_.palette.active_title_text : theme_.palette.inactive_title_text;
		(void)title_text_color;
		const common::i32 border = BorderThickness();
		const common::i32 title_bar_height = TitleBarHeight();

		const bool on_top_edge = y < top + border;
		const bool on_left_edge = x < left + border;
		const bool on_bottom_edge = y >= bottom - border;
		const bool on_right_edge = x >= right - border;
		if (on_top_edge || on_left_edge) {
			return theme_.palette.button_highlight;
		}
		if (on_bottom_edge || on_right_edge) {
			return theme_.palette.button_dark_shadow;
		}
		if (y < top + border + title_bar_height) {
			return title_bar_color;
		}
		return theme_.palette.window_face;
	}

	void LoadThemeConfig() {
		theme_defaults_ = LoadThemeDefaultAssets();
		theme_ = LoadServerThemeConfig(theme_defaults_);
	}

	void DrawString(common::i32 x, common::i32 y, std::string_view text, common::u32 color,
						 std::size_t pixels_per_row) {
		common::i32 pen_x = x;
		for (char ch : text) {
			if (ch == ' ') {
				pen_x += TextAdvance();
				continue;
			}
			DrawGlyph(pen_x, y, ch, color, pixels_per_row);
			pen_x += TextAdvance();
		}
	}

	void DrawGlyph(common::i32 x, common::i32 y, char ch, common::u32 color,
						 std::size_t pixels_per_row) {
		const auto* glyph = common::GetAsciiGlyph8x8(static_cast<unsigned char>(ch));
		const common::i32 text_scale = TextScale();
		for (common::i32 row = 0; row < common::kAsciiBitmapFont8x8Height; ++row) {
			for (common::i32 scale_y = 0; scale_y < text_scale; ++scale_y) {
				for (common::i32 col = 0; col < common::kAsciiBitmapFont8x8Width; ++col) {
					if ((glyph[row] & (1U << col)) == 0U) {
						continue;
					}
					for (common::i32 scale_x = 0; scale_x < text_scale; ++scale_x) {
						PutPixel(x + (col * text_scale) + scale_x,
								 y + (row * text_scale) + scale_y,
								 color, pixels_per_row);
					}
				}
			}
		}
	}

	static common::i32 ClampCoord(common::i32 value, common::u32 max_extent) {
		if (max_extent == 0U) {
			return 0;
		}

		const common::i32 max_value = static_cast<common::i32>(max_extent - 1U);
		if (value < 0) {
			return 0;
		}
		if (value > max_value) {
			return max_value;
		}
		return value;
	}

	void PutPixel(common::i32 x, common::i32 y, common::u32 argb, std::size_t pixels_per_row) {
		if (x < 0 || y < 0) {
			return;
		}
		if (x >= static_cast<common::i32>(mode_.width) || y >= static_cast<common::i32>(mode_.height)) {
			return;
		}

		const std::size_t row_offset = static_cast<std::size_t>(y) * static_cast<std::size_t>(mode_.stride_bytes);
		const std::size_t col_offset = static_cast<std::size_t>(x) * sizeof(common::u32);
		const std::size_t index = static_cast<std::size_t>(y) * pixels_per_row + static_cast<std::size_t>(x);
		if (row_offset + col_offset + sizeof(common::u32) > frame_.size() ||
				index >= pixels_per_row * static_cast<std::size_t>(mode_.height)) {
			return;
		}

		common::u32* pixel = reinterpret_cast<common::u32*>(frame_.data() + row_offset + col_offset);
		*pixel = argb;
	}

	common::FrameBufferDesc mode_{};
	std::vector<std::uint8_t> frame_;
	std::vector<common::Rect> dirty_regions_;
	common::RectList present_damage_;
	const IWindowManager* window_manager_ = nullptr;
	common::Point cursor_{0, 0};
	bool full_redraw_ = false;
	ThemeConfig theme_{};
	ThemeDefaultAssets theme_defaults_{};
	std::optional<WindowChromeLayout> chrome_layout_override_;
};

} // namespace

std::unique_ptr<ICompositor> CreateCompositor() {
	return std::make_unique<BasicCompositor>();
}

} // namespace rgui::server
