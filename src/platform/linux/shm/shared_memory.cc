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

#include "rgui/platform/shared_memory.h"

#include <cerrno>
#include <cstring>
#include <memory>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace rgui::platform {

namespace {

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
  case ENOENT:
    code = ErrorCode::kNotFound;
    break;
  case EMFILE:
  case ENFILE:
  case ENOMEM:
  case ENOSPC:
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

std::string NormalizeName(const std::string& name) {
  if (name.empty()) {
    return name;
  }
  if (name.front() == '/') {
    return name;
  }
  return "/" + name;
}

class PosixSharedMemory final : public ISharedMemory {
public:
  ~PosixSharedMemory() override {
    Close();
  }

  common::Status Create(const std::string& name, common::u64 bytes) override {
    if (name.empty() || bytes == 0) {
      return common::Status(common::ErrorCode::kInvalidArgument,
                            "Create: name must be non-empty and bytes > 0");
    }

    Close();

    shm_name_ = NormalizeName(name);
    fd_ = shm_open(shm_name_.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd_ < 0) {
      return ErrorFromErrno(errno, "shm_open(create) failed");
    }

    if (ftruncate(fd_, static_cast<off_t>(bytes)) != 0) {
      const int err = errno;
      ::close(fd_);
      fd_ = -1;
      shm_unlink(shm_name_.c_str());
      shm_name_.clear();
      return ErrorFromErrno(err, "ftruncate failed");
    }

    size_bytes_ = bytes;
    created_by_me_ = true;
    return common::Status::Ok();
  }

  common::Status Open(const std::string& name, common::u64 bytes) override {
    if (name.empty()) {
      return common::Status(common::ErrorCode::kInvalidArgument, "Open: name must be non-empty");
    }

    Close();

    shm_name_ = NormalizeName(name);
    fd_ = shm_open(shm_name_.c_str(), O_RDWR, 0600);
    if (fd_ < 0) {
      return ErrorFromErrno(errno, "shm_open(open) failed");
    }

    if (bytes > 0) {
      size_bytes_ = bytes;
    } else {
      struct stat st{};
      if (fstat(fd_, &st) != 0) {
        const int err = errno;
        ::close(fd_);
        fd_ = -1;
        shm_name_.clear();
        return ErrorFromErrno(err, "fstat failed");
      }
      size_bytes_ = static_cast<common::u64>(st.st_size);
    }

    created_by_me_ = false;
    return common::Status::Ok();
  }

  common::Status Map() override {
    if (fd_ < 0 || size_bytes_ == 0) {
      return common::Status(common::ErrorCode::kBadState,
                            "Map: not opened/created or size is zero");
    }
    if (data_ != nullptr) {
      return common::Status(common::ErrorCode::kBadState, "Map: already mapped");
    }

    void* mapped =
        mmap(nullptr, static_cast<size_t>(size_bytes_), PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
    if (mapped == MAP_FAILED) {
      data_ = nullptr;
      return ErrorFromErrno(errno, "mmap failed");
    }

    data_ = mapped;
    return common::Status::Ok();
  }

  common::Status Unmap() override {
    if (data_ == nullptr) {
      return common::Status::Ok();
    }

    if (munmap(data_, static_cast<size_t>(size_bytes_)) != 0) {
      return ErrorFromErrno(errno, "munmap failed");
    }

    data_ = nullptr;
    return common::Status::Ok();
  }

  common::Status Resize(common::u64 bytes) override {
    if (fd_ < 0) {
      return common::Status(common::ErrorCode::kBadState, "Resize: not opened/created");
    }
    if (bytes == 0) {
      return common::Status(common::ErrorCode::kInvalidArgument, "Resize: bytes must be > 0");
    }

    const bool was_mapped = data_ != nullptr;
    if (was_mapped) {
      common::Status status = Unmap();
      if (!status.ok()) {
        return status;
      }
    }

    if (ftruncate(fd_, static_cast<off_t>(bytes)) != 0) {
      return ErrorFromErrno(errno, "ftruncate resize failed");
    }

    size_bytes_ = bytes;

    if (was_mapped) {
      return Map();
    }
    return common::Status::Ok();
  }

  void* Data() override {
    return data_;
  }
  const void* Data() const override {
    return data_;
  }
  common::u64 SizeBytes() const override {
    return size_bytes_;
  }
  int NativeFd() const override {
    return fd_;
  }

  void Close() override {
    (void)Unmap();

    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }

    if (created_by_me_ && !shm_name_.empty()) {
      (void)shm_unlink(shm_name_.c_str());
    }

    data_ = nullptr;
    size_bytes_ = 0;
    created_by_me_ = false;
    shm_name_.clear();
  }

private:
  int fd_ = -1;
  void* data_ = nullptr;
  common::u64 size_bytes_ = 0;
  bool created_by_me_ = false;
  std::string shm_name_;
};

} // namespace

std::unique_ptr<ISharedMemory> CreateSharedMemory() {
  return std::make_unique<PosixSharedMemory>();
}

} // namespace rgui::platform
