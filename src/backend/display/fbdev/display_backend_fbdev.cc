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

#include "rgui/backend/display_backend.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace rgui::backend {

namespace {

std::string JoinPath(std::string_view parent, std::string_view child) {
    if (parent.empty()) {
        return std::string(child);
    }
    if (parent.back() == '/') {
        return std::string(parent) + std::string(child);
    }
    return std::string(parent) + "/" + std::string(child);
}

bool PathExists(const std::string& path) {
    std::ifstream probe(path);
    return probe.is_open();
}

std::string ResolveFramebufferDevicePath(const DisplayBackendFbdevConfig& config) {
    if (!config.device_path.empty()) {
        return config.device_path;
    }

    const char* explicit_path = std::getenv("RGUI_FB_DEVICE");
    if (explicit_path != nullptr && explicit_path[0] != '\0') {
        return std::string(explicit_path);
    }

    const char* fb_dir = std::getenv("RGUI_FB_DIR");
    if (fb_dir != nullptr && fb_dir[0] != '\0') {
        return JoinPath(fb_dir, "fb0");
    }

    const std::array<const char*, 2> candidates = {
        "/dev/fb0",
        "/dev/graphics/fb0",
    };
    for (const char* candidate : candidates) {
        if (PathExists(candidate)) {
            return std::string(candidate);
        }
    }

    return std::string("/dev/fb0");
}

common::Status ErrorFromErrno(int err, const char* prefix) {
    using common::ErrorCode;
    ErrorCode code = ErrorCode::kInternal;

    switch (err) {
    case EINVAL:
        code = ErrorCode::kInvalidArgument;
        break;
    case EACCES:
    case EPERM:
        code = ErrorCode::kPermissionDenied;
        break;
    case EMFILE:
    case ENFILE:
    case ENOMEM:
        code = ErrorCode::kResourceExhausted;
        break;
    default:
        code = ErrorCode::kInternal;
        break;
    }

    std::string message(prefix);
    message.append(": ");
    message.append(std::strerror(err));
    return common::Status(code, message);
}

class PosixDisplayBackend final : public IDisplayBackend {
public:
    explicit PosixDisplayBackend(const DisplayBackendFbdevConfig& config)
        : fb_device_path_(ResolveFramebufferDevicePath(config)) {}

    ~PosixDisplayBackend() override {
        Shutdown();
    }

    common::Status Init() override {
        if (fb_fd_ >= 0) {
            return common::Status(common::ErrorCode::kBadState, "Init: backend already initialized");
        }

        const int fb_fd = ::open(fb_device_path_.c_str(), O_RDWR | O_CLOEXEC);
        if (fb_fd < 0) {
            std::string error_prefix = "open framebuffer device failed (" + fb_device_path_ + ")";
            return ErrorFromErrno(errno, error_prefix.c_str());
    }

        fb_fix_screeninfo finfo{};
        if (::ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo) != 0) {
            const int err = errno;
            ::close(fb_fd);
            return ErrorFromErrno(err, "ioctl(FBIOGET_FSCREENINFO) failed");
        }

        fb_var_screeninfo vinfo{};
        if (::ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) != 0) {
            const int err = errno;
            ::close(fb_fd);
            return ErrorFromErrno(err, "ioctl(FBIOGET_VSCREENINFO) failed");
        }

        if (vinfo.bits_per_pixel != 32) {
            ::close(fb_fd);
            return common::Status(common::ErrorCode::kInvalidArgument,
                                                        "Init: only 32bpp framebuffer is supported");
        }

        const std::size_t fb_bytes = static_cast<std::size_t>(finfo.smem_len);
        if (fb_bytes == 0) {
            ::close(fb_fd);
            return common::Status(common::ErrorCode::kInternal, "Init: framebuffer size is zero");
        }

        void* mapped =
                ::mmap(nullptr, fb_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
        if (mapped == MAP_FAILED) {
            const int err = errno;
            ::close(fb_fd);
            return ErrorFromErrno(err, "mmap framebuffer failed");
        }

        fb_fd_ = fb_fd;
        fb_ptr_ = mapped;
        fb_bytes_ = fb_bytes;
        mode_.width = vinfo.xres;
        mode_.height = vinfo.yres;
        mode_.stride_bytes = finfo.line_length;
        mode_.format = common::PixelFormat::kArgb8888;
        return common::Status::Ok();
    }

    common::FrameBufferDesc CurrentMode() const override {
        return mode_;
    }

    common::Status Present(const void* frame, std::size_t frame_bytes,
                           const common::RectList& damage) override {
        if (fb_fd_ < 0 || fb_ptr_ == nullptr) {
            return common::Status(common::ErrorCode::kBadState, "Present: backend is not initialized");
        }
        if (frame == nullptr) {
            return common::Status(common::ErrorCode::kInvalidArgument, "Present: frame is null");
        }

        const std::size_t required_bytes =
                static_cast<std::size_t>(mode_.stride_bytes) * static_cast<std::size_t>(mode_.height);
        if (required_bytes == 0) {
            return common::Status(common::ErrorCode::kBadState, "Present: invalid mode");
        }
        if (frame_bytes < required_bytes) {
            return common::Status(common::ErrorCode::kInvalidArgument,
                                                        "Present: frame size is smaller than current mode");
        }
        if (fb_bytes_ < required_bytes) {
            return common::Status(common::ErrorCode::kInternal,
                                                        "Present: mapped framebuffer is smaller than mode");
        }

        if (damage.empty()) {
            return common::Status::Ok();
        }

        const auto* src_bytes = static_cast<const std::uint8_t*>(frame);
        auto* dst_bytes = static_cast<std::uint8_t*>(fb_ptr_);
        const std::size_t src_stride = static_cast<std::size_t>(mode_.stride_bytes);
        const std::size_t dst_stride = static_cast<std::size_t>(mode_.stride_bytes);
        for (const common::Rect& rect : damage) {
            const common::i32 left = std::max<common::i32>(0, rect.x);
            const common::i32 top = std::max<common::i32>(0, rect.y);
            const common::i32 right = std::min<common::i32>(rect.x + static_cast<common::i32>(rect.width),
                                                            static_cast<common::i32>(mode_.width));
            const common::i32 bottom = std::min<common::i32>(rect.y + static_cast<common::i32>(rect.height),
                                                             static_cast<common::i32>(mode_.height));
            if (right <= left || bottom <= top) {
                continue;
            }

            const std::size_t copy_width_bytes = static_cast<std::size_t>(right - left) * sizeof(common::u32);
            for (common::i32 y = top; y < bottom; ++y) {
                const std::size_t row = static_cast<std::size_t>(y);
                const std::size_t src_offset = row * src_stride + static_cast<std::size_t>(left) * sizeof(common::u32);
                const std::size_t dst_offset = row * dst_stride + static_cast<std::size_t>(left) * sizeof(common::u32);
                std::memcpy(dst_bytes + dst_offset, src_bytes + src_offset, copy_width_bytes);
            }
        }
        return common::Status::Ok();
    }

    void Shutdown() override {
        if (fb_ptr_ != nullptr && fb_bytes_ > 0) {
            (void)::munmap(fb_ptr_, fb_bytes_);
        }

        if (fb_fd_ >= 0) {
            ::close(fb_fd_);
        }

        fb_fd_ = -1;
        fb_ptr_ = nullptr;
        fb_bytes_ = 0;
        mode_ = {};
    }

private:
    std::string fb_device_path_;
    int fb_fd_ = -1;
    void* fb_ptr_ = nullptr;
    std::size_t fb_bytes_ = 0;
    common::FrameBufferDesc mode_{};
};

} // namespace

std::unique_ptr<IDisplayBackend> CreateDisplayBackendFbdev(
    const DisplayBackendFbdevConfig& config) {
    return std::make_unique<PosixDisplayBackend>(config);
}

} // namespace rgui::backend
