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

#include "rgui/server/session.h"

#include <chrono>
#include <memory>
#include <unordered_map>

namespace rgui::server {

namespace {

class BasicSessionRegistry final : public ISessionRegistry {
public:
	common::u64 AddSession(const SessionInfo& info) override {
		common::u64 app_id = info.app_id;
		if (app_id == 0) {
			app_id = next_app_id_++;
		}

		SessionInfo stored = info;
		stored.app_id = app_id;
		sessions_[app_id] = stored;
		return app_id;
	}

	common::Status RemoveSession(common::u64 app_id) override {
		if (sessions_.erase(app_id) == 0) {
			return common::Status(common::ErrorCode::kNotFound, "RemoveSession: unknown app id");
		}
		return common::Status::Ok();
	}

	bool Exists(common::u64 app_id) const override {
		return sessions_.find(app_id) != sessions_.end();
	}

private:
	common::u64 next_app_id_ = 1;
	std::unordered_map<common::u64, SessionInfo> sessions_;
};

struct AppUsage {
	common::u32 window_count = 0;
	common::u64 shm_bytes = 0;
	common::u32 messages_in_window = 0;
	std::chrono::steady_clock::time_point window_start = std::chrono::steady_clock::now();
};

class BasicResourceLimiter final : public IResourceLimiter {
public:
	BasicResourceLimiter(common::u32 max_windows_per_app, common::u64 max_shm_bytes_per_app,
											 common::u32 max_messages_per_second)
			: max_windows_per_app_(max_windows_per_app),
				max_shm_bytes_per_app_(max_shm_bytes_per_app),
				max_messages_per_second_(max_messages_per_second) {}

	common::Status TryConsumeWindow(common::u64 app_id) override {
		AppUsage& usage = usage_[app_id];
		if (usage.window_count >= max_windows_per_app_) {
			return common::Status(common::ErrorCode::kResourceExhausted,
														"TryConsumeWindow: app window quota exceeded");
		}
		++usage.window_count;
		return common::Status::Ok();
	}

	common::Status TryConsumeShmBytes(common::u64 app_id, common::u64 bytes) override {
		AppUsage& usage = usage_[app_id];
		if (bytes > max_shm_bytes_per_app_ || usage.shm_bytes > max_shm_bytes_per_app_ - bytes) {
			return common::Status(common::ErrorCode::kResourceExhausted,
														"TryConsumeShmBytes: app shm quota exceeded");
		}
		usage.shm_bytes += bytes;
		return common::Status::Ok();
	}

	common::Status TryConsumeMessage(common::u64 app_id) override {
		AppUsage& usage = usage_[app_id];
		const auto now = std::chrono::steady_clock::now();
		if (now - usage.window_start >= std::chrono::seconds(1)) {
			usage.window_start = now;
			usage.messages_in_window = 0;
		}

		if (usage.messages_in_window >= max_messages_per_second_) {
			return common::Status(common::ErrorCode::kResourceExhausted,
														"TryConsumeMessage: app message rate exceeded");
		}
		++usage.messages_in_window;
		return common::Status::Ok();
	}

	void ReleaseWindow(common::u64 app_id) override {
		AppUsage& usage = usage_[app_id];
		if (usage.window_count > 0) {
			--usage.window_count;
		}
	}

	void ReleaseShmBytes(common::u64 app_id, common::u64 bytes) override {
		AppUsage& usage = usage_[app_id];
		if (usage.shm_bytes <= bytes) {
			usage.shm_bytes = 0;
			return;
		}
		usage.shm_bytes -= bytes;
	}

private:
	common::u32 max_windows_per_app_;
	common::u64 max_shm_bytes_per_app_;
	common::u32 max_messages_per_second_;
	std::unordered_map<common::u64, AppUsage> usage_;
};

} // namespace

std::unique_ptr<ISessionRegistry> CreateSessionRegistry() {
	return std::make_unique<BasicSessionRegistry>();
}

std::unique_ptr<IResourceLimiter> CreateResourceLimiter(common::u32 max_windows_per_app,
																												common::u64 max_shm_bytes_per_app,
																												common::u32 max_messages_per_second) {
	return std::make_unique<BasicResourceLimiter>(max_windows_per_app, max_shm_bytes_per_app,
																								max_messages_per_second);
}

} // namespace rgui::server
