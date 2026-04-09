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

#include "rgui/server/window_manager.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#include "rgui/common/window_flags.h"

namespace rgui::server {

namespace {

struct WindowEntry {
	common::u64 app_id = 0;
	common::Rect bounds;
	common::Rect restore_bounds;
	common::u32 flags = 0;
	bool minimized = false;
	std::string title;
	std::string intro_line;
	std::string license_line;
	WindowSurfaceDesc surface_desc{};
	bool surface_configured = false;
	bool has_surface_content = false;
	bool use_external_surface = false;
	const std::uint8_t* external_surface_data = nullptr;
	std::size_t external_surface_bytes = 0;
	std::vector<std::uint8_t> surface_bytes;
	common::RectList surface_damage;
	std::vector<WindowInputEvent> input_events;
};

common::Rect ClipRectToBounds(const common::Rect& rect, common::u32 width, common::u32 height) {
	if (width == 0U || height == 0U) {
		return {};
	}

	const common::i32 left = std::max<common::i32>(0, rect.x);
	const common::i32 top = std::max<common::i32>(0, rect.y);
	const common::i32 right = std::min<common::i32>(
		rect.x + static_cast<common::i32>(rect.width), static_cast<common::i32>(width));
	const common::i32 bottom = std::min<common::i32>(
		rect.y + static_cast<common::i32>(rect.height), static_cast<common::i32>(height));
	if (right <= left || bottom <= top) {
		return {};
	}

	return common::Rect{.x = left,
									.y = top,
									.width = static_cast<common::u32>(right - left),
									.height = static_cast<common::u32>(bottom - top)};
}

std::size_t RequiredSurfaceBytes(const WindowSurfaceDesc& desc) {
	return static_cast<std::size_t>(desc.stride_bytes) * static_cast<std::size_t>(desc.height);
}

class BasicWindowManager final : public IWindowManager {
public:
	common::u64 CreateWindow(common::u64 app_id, const WindowCreateOptions& opts) override {
		if (app_id == 0 || opts.bounds.width == 0 || opts.bounds.height == 0) {
			return 0;
		}

		const common::u64 new_id = next_window_id_++;
		WindowEntry entry{};
		entry.app_id = app_id;
		entry.bounds = opts.bounds;
		entry.restore_bounds = opts.bounds;
		entry.flags = opts.flags;

		windows_.emplace(new_id, entry);

		if ((opts.flags & common::kWindowFlagDesktop) != 0U) {
			z_order_.insert(z_order_.begin(), new_id);
		} else if ((opts.flags & common::kWindowFlagTaskbar) != 0U) {
			z_order_.push_back(new_id);
		} else {
			auto insert_it = std::find_if(z_order_.begin(), z_order_.end(),
				[&](common::u64 id) {
					auto found = windows_.find(id);
					return found != windows_.end() &&
						(found->second.flags & common::kWindowFlagTaskbar) != 0U;
				});
			z_order_.insert(insert_it, new_id);
			focused_window_id_ = new_id;
		}
		return new_id;
	}

	common::Status DestroyWindow(common::u64 window_id) override {
		if (window_id == 0 || windows_.find(window_id) == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound, "DestroyWindow: unknown window id");
		}

		windows_.erase(window_id);
		z_order_.erase(std::remove(z_order_.begin(), z_order_.end(), window_id), z_order_.end());

		if (focused_window_id_.has_value() && *focused_window_id_ == window_id) {
			if (z_order_.empty()) {
				focused_window_id_.reset();
			} else {
				focused_window_id_ = z_order_.back();
			}
		}

		return common::Status::Ok();
	}

	common::Status MoveWindow(common::u64 window_id, common::Point top_left) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound, "MoveWindow: unknown window id");
		}

		it->second.bounds.x = top_left.x;
		it->second.bounds.y = top_left.y;
		if (!it->second.minimized) {
			it->second.restore_bounds = it->second.bounds;
		}
		return common::Status::Ok();
	}

	common::Status ResizeWindow(common::u64 window_id, common::Size size) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound, "ResizeWindow: unknown window id");
		}
		if (size.width == 0 || size.height == 0) {
			return common::Status(common::ErrorCode::kInvalidArgument,
														"ResizeWindow: width and height must be > 0");
		}

		it->second.bounds.width = size.width;
		it->second.bounds.height = size.height;
		if (!it->second.minimized) {
			it->second.restore_bounds = it->second.bounds;
		}
		return common::Status::Ok();
	}

	common::Status UpdateWindowContent(common::u64 window_id, std::string_view title,
	                                  std::string_view intro_line,
	                                  std::string_view license_line) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound, "UpdateWindowContent: unknown window id");
		}

		it->second.title.assign(title.begin(), title.end());
		it->second.intro_line.assign(intro_line.begin(), intro_line.end());
		it->second.license_line.assign(license_line.begin(), license_line.end());
		return common::Status::Ok();
	}

	common::Status ConfigureWindowSurface(common::u64 window_id,
	                                    const WindowSurfaceDesc& desc) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound, "ConfigureWindowSurface: unknown window id");
		}
		if (desc.width == 0U || desc.height == 0U || desc.stride_bytes == 0U) {
			return common::Status(common::ErrorCode::kInvalidArgument,
														"ConfigureWindowSurface: invalid surface desc");
		}
		if (desc.format != common::PixelFormat::kArgb8888) {
			return common::Status(common::ErrorCode::kInvalidArgument,
														"ConfigureWindowSurface: only ARGB8888 supported");
		}
		if (desc.stride_bytes < desc.width * 4U) {
			return common::Status(common::ErrorCode::kInvalidArgument,
														"ConfigureWindowSurface: stride too small");
		}

		WindowEntry& entry = it->second;
		entry.surface_desc = desc;
		entry.surface_configured = true;
		entry.has_surface_content = false;
		entry.use_external_surface = false;
		entry.external_surface_data = nullptr;
		entry.external_surface_bytes = 0U;
		entry.surface_bytes.assign(RequiredSurfaceBytes(desc), 0);
		entry.surface_damage.clear();
		return common::Status::Ok();
	}

	common::Status BindWindowSurfaceMemory(common::u64 window_id,
	                                     const void* pixels,
	                                     std::size_t bytes) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound,
					"BindWindowSurfaceMemory: unknown window id");
		}
		if (pixels == nullptr || bytes == 0U) {
			return common::Status(common::ErrorCode::kInvalidArgument,
					"BindWindowSurfaceMemory: invalid external surface memory");
		}

		WindowEntry& entry = it->second;
		if (!entry.surface_configured) {
			return common::Status(common::ErrorCode::kBadState,
					"BindWindowSurfaceMemory: surface is not configured");
		}

		const std::size_t required_bytes = RequiredSurfaceBytes(entry.surface_desc);
		if (bytes < required_bytes) {
			return common::Status(common::ErrorCode::kInvalidArgument,
					"BindWindowSurfaceMemory: external bytes smaller than configured surface");
		}

		entry.use_external_surface = true;
		entry.external_surface_data = static_cast<const std::uint8_t*>(pixels);
		entry.external_surface_bytes = bytes;
		entry.has_surface_content = false;
		entry.surface_damage.clear();
		return common::Status::Ok();
	}

	common::Status CommitWindowSurface(common::u64 window_id, const void* pixels,
	                                 std::size_t bytes,
	                                 const common::RectList& damage_rects) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound, "CommitWindowSurface: unknown window id");
		}
		WindowEntry& entry = it->second;
		if (!entry.surface_configured) {
			return common::Status(common::ErrorCode::kBadState,
														"CommitWindowSurface: surface is not configured");
		}

		const std::size_t required_bytes = RequiredSurfaceBytes(entry.surface_desc);
		if (entry.use_external_surface) {
			if (entry.external_surface_data == nullptr || entry.external_surface_bytes < required_bytes) {
				return common::Status(common::ErrorCode::kBadState,
						"CommitWindowSurface: bound external surface is invalid");
			}
		} else {
			if (pixels == nullptr) {
				return common::Status(common::ErrorCode::kInvalidArgument,
						"CommitWindowSurface: null pixels for internal surface path");
			}
			if (bytes < required_bytes) {
				return common::Status(common::ErrorCode::kInvalidArgument,
						"CommitWindowSurface: bytes smaller than configured surface");
			}
			std::memcpy(entry.surface_bytes.data(), pixels, required_bytes);
		}
		entry.has_surface_content = true;

		if (damage_rects.empty()) {
			entry.surface_damage.push_back(
				common::Rect{.x = 0,
											.y = 0,
											.width = entry.surface_desc.width,
											.height = entry.surface_desc.height});
			return common::Status::Ok();
		}

		for (const common::Rect& rect : damage_rects) {
			common::Rect clipped = ClipRectToBounds(rect, entry.surface_desc.width, entry.surface_desc.height);
			if (clipped.width != 0U && clipped.height != 0U) {
				entry.surface_damage.push_back(clipped);
			}
		}
		return common::Status::Ok();
	}

	common::RectList ConsumeWindowSurfaceDamage(common::u64 window_id) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return {};
		}

		common::RectList damage;
		damage.swap(it->second.surface_damage);
		return damage;
	}

	common::Status PushInputEvent(common::u64 window_id,
	                            const WindowInputEvent& event) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound, "PushInputEvent: unknown window id");
		}
		it->second.input_events.push_back(event);
		return common::Status::Ok();
	}

	std::vector<WindowInputEvent> ConsumeInputEvents(common::u64 window_id) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return {};
		}

		std::vector<WindowInputEvent> events;
		events.swap(it->second.input_events);
		return events;
	}

	common::Status FocusWindow(common::u64 window_id) override {
		auto found = windows_.find(window_id);
		if (found == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound, "FocusWindow: unknown window id");
		}

		const common::u32 flags = found->second.flags;
		if ((flags & common::kWindowFlagDesktop) != 0U ||
				(flags & common::kWindowFlagTaskbar) != 0U) {
			return common::Status::Ok();
		}

		z_order_.erase(std::remove(z_order_.begin(), z_order_.end(), window_id), z_order_.end());
		auto insert_it = std::find_if(z_order_.begin(), z_order_.end(),
			[&](common::u64 id) {
				auto it = windows_.find(id);
				return it != windows_.end() && (it->second.flags & common::kWindowFlagTaskbar) != 0U;
			});
		z_order_.insert(insert_it, window_id);
		focused_window_id_ = window_id;
		return common::Status::Ok();
	}

	common::Status SetWindowMinimized(common::u64 window_id, bool minimized) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound,
									"SetWindowMinimized: unknown window id");
		}

		WindowEntry& entry = it->second;
		if (entry.minimized == minimized) {
			return common::Status::Ok();
		}

		if (minimized) {
			entry.restore_bounds = entry.bounds;
			entry.minimized = true;
			if (focused_window_id_.has_value() && *focused_window_id_ == window_id) {
				focused_window_id_.reset();
			}
		} else {
			entry.minimized = false;
			entry.bounds = entry.restore_bounds;
			z_order_.erase(std::remove(z_order_.begin(), z_order_.end(), window_id), z_order_.end());
			auto insert_it = std::find_if(z_order_.begin(), z_order_.end(),
				[&](common::u64 id) {
					auto found = windows_.find(id);
					return found != windows_.end() &&
						(found->second.flags & common::kWindowFlagTaskbar) != 0U;
				});
			z_order_.insert(insert_it, window_id);
			focused_window_id_ = window_id;
		}

		return common::Status::Ok();
	}

	common::Status ToggleWindowMinimized(common::u64 window_id) override {
		auto it = windows_.find(window_id);
		if (it == windows_.end()) {
			return common::Status(common::ErrorCode::kNotFound,
									"ToggleWindowMinimized: unknown window id");
		}
		return SetWindowMinimized(window_id, !it->second.minimized);
	}

	std::optional<common::u64> FocusedWindow() const override {
		return focused_window_id_;
	}

	std::optional<common::u64> HitTest(common::Point screen_point) const override {
		for (auto it = z_order_.rbegin(); it != z_order_.rend(); ++it) {
			auto found = windows_.find(*it);
			if (found != windows_.end() && found->second.bounds.Contains(screen_point)) {
				return found->first;
			}
		}
		return std::nullopt;
	}

	std::optional<WindowSnapshot> GetWindow(common::u64 window_id) const override {
		auto found = windows_.find(window_id);
		if (found == windows_.end()) {
			return std::nullopt;
		}
		return BuildSnapshot(window_id, found->second);
	}

	std::optional<WindowSurfaceDesc> GetWindowSurfaceDesc(common::u64 window_id) const override {
		auto found = windows_.find(window_id);
		if (found == windows_.end()) {
			return std::nullopt;
		}
		return found->second.surface_desc;
	}

	const std::uint8_t* GetWindowSurfaceData(common::u64 window_id) const override {
		auto found = windows_.find(window_id);
		if (found == windows_.end()) {
			return nullptr;
		}

		const WindowEntry& entry = found->second;
		if (!entry.has_surface_content) {
			return nullptr;
		}
		if (entry.use_external_surface) {
			return entry.external_surface_data;
		}
		if (entry.surface_bytes.empty()) {
			return nullptr;
		}
		return entry.surface_bytes.data();
	}

	std::size_t GetWindowSurfaceByteSize(common::u64 window_id) const override {
		auto found = windows_.find(window_id);
		if (found == windows_.end()) {
			return 0U;
		}

		const WindowEntry& entry = found->second;
		if (!entry.has_surface_content) {
			return 0U;
		}
		if (entry.use_external_surface) {
			return entry.external_surface_bytes;
		}
		return entry.surface_bytes.size();
	}

	std::vector<WindowSnapshot> ListWindows() const override {
		std::vector<WindowSnapshot> windows;
		windows.reserve(z_order_.size());
		for (common::u64 window_id : z_order_) {
			auto found = windows_.find(window_id);
			if (found != windows_.end()) {
				windows.push_back(BuildSnapshot(window_id, found->second));
			}
		}
		return windows;
	}

private:
	WindowSnapshot BuildSnapshot(common::u64 window_id, const WindowEntry& entry) const {
		WindowSnapshot snapshot{};
		snapshot.window_id = window_id;
		snapshot.app_id = entry.app_id;
		snapshot.bounds = entry.bounds;
		snapshot.flags = entry.flags;
		snapshot.focused = focused_window_id_.has_value() && *focused_window_id_ == window_id;
		snapshot.minimized = entry.minimized;
		snapshot.title = entry.title;
		snapshot.intro_line = entry.intro_line;
		snapshot.license_line = entry.license_line;
		snapshot.surface_width = entry.surface_desc.width;
		snapshot.surface_height = entry.surface_desc.height;
		snapshot.surface_stride_bytes = entry.surface_desc.stride_bytes;
		snapshot.surface_format = entry.surface_desc.format;
		snapshot.has_surface_content = entry.has_surface_content;
		return snapshot;
	}

	common::u64 next_window_id_ = 1;
	std::unordered_map<common::u64, WindowEntry> windows_;
	std::vector<common::u64> z_order_;
	std::optional<common::u64> focused_window_id_;
};

} // namespace

std::unique_ptr<IWindowManager> CreateWindowManager() {
	return std::make_unique<BasicWindowManager>();
}

} // namespace rgui::server
