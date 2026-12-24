#include "platform/io.hpp"

#include "support/native_resource.hpp"

#include <array>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace lsprivilege::platform {
    namespace {
        constexpr std::size_t kReadChunkBytes = std::size_t{64} * 1024U;
    } // namespace

    support::Result<void> write_all(
            int32_t fd, std::span<const std::byte> bytes) noexcept {
        std::size_t written = 0;
        while (written < bytes.size()) {
            const ssize_t count = ::write(fd, bytes.data() + written,
                                          bytes.size() - written);
            if (count > 0) {
                written += static_cast<std::size_t>(count);
                continue;
            }
            if (count < 0 && errno == EINTR) continue;
            if (count == 0) errno = EIO;
            return std::unexpected(support::SysError::from_errno());
        }
        return {};
    }

    support::Result<void> read_exact(int32_t fd,
                                     std::span<std::byte> bytes) noexcept {
        std::size_t used = 0;
        while (used < bytes.size()) {
            const ssize_t count = ::read(fd, bytes.data() + used,
                                         bytes.size() - used);
            if (count > 0) {
                used += static_cast<std::size_t>(count);
                continue;
            }
            if (count == 0) {
                errno = EIO;
                return std::unexpected(support::SysError::from_errno());
            }
            if (errno == EINTR) continue;
            return std::unexpected(support::SysError::from_errno());
        }
        return {};
    }

    BoundedReadError read_file_bounded(
            const std::string &path, std::size_t max_bytes,
            std::vector<std::byte> &out, std::int32_t &error_number) {
        error_number = 0;
        out.clear();
        support::UniqueFd fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
        if (!fd.valid()) {
            error_number = errno;
            return BoundedReadError::OpenFailed;
        }
        std::array<std::byte, kReadChunkBytes> buffer{};
        for (;;) {
            const ssize_t count =
                    ::read(fd.get(), buffer.data(), buffer.size());
            if (count < 0) {
                if (errno == EINTR) continue;
                error_number = errno;
                return BoundedReadError::ReadFailed;
            }
            if (count == 0) break;
            const std::size_t chunk = static_cast<std::size_t>(count);
            if (out.size() > max_bytes || chunk > max_bytes - out.size()) {
                error_number = EFBIG;
                return BoundedReadError::TooLarge;
            }
            out.insert(out.end(), buffer.begin(),
                       buffer.begin() + static_cast<std::ptrdiff_t>(chunk));
        }
        if (out.empty()) return BoundedReadError::Empty;
        return BoundedReadError::Ok;
    }
} // namespace lsprivilege::platform
