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

#include "runtime_window_action_service.h"

#include <algorithm>

namespace rgui::server {

RuntimeWindowActionService::RuntimeWindowActionService(const Config& config)
		: window_manager_(config.window_manager),
			compositor_(config.compositor),
			resource_limiter_(config.resource_limiter),
			client_messenger_(config.client_messenger),
			mode_(config.mode),
			window_border_thickness_(config.window_border_thickness),
			window_title_bar_height_(config.window_title_bar_height),
			taskbar_enabled_(config.taskbar_enabled),
			taskbar_height_(config.taskbar_height) {}

common::Status RuntimeWindowActionService::BroadcastTaskbarState() const {
	if (!client_messenger_) {
		return common::Status(common::ErrorCode::kBadState,
													"BroadcastTaskbarState: messenger is not ready");
	}
	return client_messenger_->BroadcastTaskbarState();
}

common::Rect RuntimeWindowActionService::UnionRect(const common::Rect& a,
																									 const common::Rect& b) {
	const common::i32 left = std::min(a.x, b.x);
	const common::i32 top = std::min(a.y, b.y);
	const common::i32 right =
			std::max(a.x + static_cast<common::i32>(a.width),
							 b.x + static_cast<common::i32>(b.width));
	const common::i32 bottom =
			std::max(a.y + static_cast<common::i32>(a.height),
							 b.y + static_cast<common::i32>(b.height));
	if (right <= left || bottom <= top) {
		return common::Rect{};
	}

	return common::Rect{.x = left,
											.y = top,
											.width = static_cast<common::u32>(right - left),
											.height = static_cast<common::u32>(bottom - top)};
}

common::Status RuntimeWindowActionService::FocusWindowAndMarkDamage(common::u64 window_id) const {
	if (!window_manager_ || !compositor_) {
		return common::Status(common::ErrorCode::kBadState,
													"FocusWindowAndMarkDamage: runtime not ready");
	}

	common::RectList focus_damage;
	const auto old_focused = window_manager_->FocusedWindow();
	if (old_focused.has_value() && *old_focused != window_id) {
		const auto old_snapshot = window_manager_->GetWindow(*old_focused);
		if (old_snapshot.has_value()) {
			focus_damage.push_back(old_snapshot->bounds);
		}
	}

	const common::Status focus_status = window_manager_->FocusWindow(window_id);
	if (!focus_status.ok()) {
		return focus_status;
	}

	const auto new_snapshot = window_manager_->GetWindow(window_id);
	if (new_snapshot.has_value()) {
		focus_damage.push_back(new_snapshot->bounds);
	}

	if (!focus_damage.empty()) {
		const common::Status damage_status =
				compositor_->MarkDamage(window_id, focus_damage);
		if (!damage_status.ok()) {
			return damage_status;
		}
	}
	return BroadcastTaskbarState();
}

common::Status RuntimeWindowActionService::RestoreWindowAndMarkDamage(common::u64 window_id) const {
	if (!window_manager_ || !compositor_) {
		return common::Status(common::ErrorCode::kBadState,
													"RestoreWindowAndMarkDamage: runtime not ready");
	}

	const auto before = window_manager_->GetWindow(window_id);
	if (!before.has_value()) {
		return common::Status(common::ErrorCode::kNotFound,
													"RestoreWindowAndMarkDamage: unknown window id");
	}

	const common::Status restore_status =
			window_manager_->SetWindowMinimized(window_id, false);
	if (!restore_status.ok()) {
		return restore_status;
	}

	const auto after = window_manager_->GetWindow(window_id);
	if (!after.has_value()) {
		return common::Status(common::ErrorCode::kNotFound,
													"RestoreWindowAndMarkDamage: lost window after restore");
	}

	common::RectList damage{before->bounds, after->bounds};
	return compositor_->MarkDamage(window_id, damage);
}

common::Status RuntimeWindowActionService::ToggleWindowMinimizedAndMarkDamage(
		common::u64 window_id) const {
	if (!window_manager_ || !compositor_) {
		return common::Status(common::ErrorCode::kBadState,
													"ToggleWindowMinimizedAndMarkDamage: runtime not ready");
	}

	const auto before = window_manager_->GetWindow(window_id);
	if (!before.has_value()) {
		return common::Status(common::ErrorCode::kNotFound,
													"ToggleWindowMinimizedAndMarkDamage: unknown window id");
	}

	if (before->minimized) {
		return RestoreWindowAndMarkDamage(window_id);
	}

	const common::Status minimize_status =
			window_manager_->SetWindowMinimized(window_id, true);
	if (!minimize_status.ok()) {
		return minimize_status;
	}

	common::Status layout_status = common::Status::Ok();
	if (taskbar_enabled_) {
		common::i32 target_y = static_cast<common::i32>(mode_.height) -
													 std::max<common::i32>(0, taskbar_height_);
		if (target_y < 0) {
			target_y = 0;
		}
		layout_status =
				window_manager_->MoveWindow(window_id, {.x = before->bounds.x, .y = target_y});
	} else {
		const common::u32 minimized_height =
				static_cast<common::u32>(window_title_bar_height_ + window_border_thickness_ * 2);
		layout_status = window_manager_->ResizeWindow(
				window_id,
				{.width = before->bounds.width, .height = minimized_height});
	}

	if (!layout_status.ok()) {
		return layout_status;
	}

	const auto after = window_manager_->GetWindow(window_id);
	if (!after.has_value()) {
		return common::Status(common::ErrorCode::kNotFound,
													"ToggleWindowMinimizedAndMarkDamage: lost window after minimize");
	}

	common::RectList damage{before->bounds, after->bounds};
	return compositor_->MarkDamage(window_id, damage);
}

common::Status RuntimeWindowActionService::DestroyClientWindow(ClientConnection& client,
																															 common::u64 window_id) const {
	if (!window_manager_ || !compositor_ || !resource_limiter_) {
		return common::Status(common::ErrorCode::kBadState,
													"DestroyClientWindow: runtime not ready");
	}

	const auto snapshot = window_manager_->GetWindow(window_id);
	common::Rect old_bounds{};
	if (snapshot.has_value()) {
		old_bounds = snapshot->bounds;
	}

	client.window_ids.erase(
			std::remove(client.window_ids.begin(), client.window_ids.end(), window_id),
			client.window_ids.end());
	const auto shm_it = client.window_shm_bindings.find(window_id);
	if (shm_it != client.window_shm_bindings.end()) {
		resource_limiter_->ReleaseShmBytes(client.app_id, shm_it->second.bytes);
		ReleaseWindowShmBinding(&client, window_id);
	}
	resource_limiter_->ReleaseWindow(client.app_id);

	const common::Status destroy_status = window_manager_->DestroyWindow(window_id);
	if (!destroy_status.ok()) {
		return destroy_status;
	}
	if (old_bounds.width != 0U && old_bounds.height != 0U) {
		return compositor_->MarkDamage(window_id, common::RectList{old_bounds});
	}
	return common::Status::Ok();
}

} // namespace rgui::server
