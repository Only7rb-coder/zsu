#include "platform/fs.hpp"

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace lsprivilege::platform {
    support::Result<PathState> path_state(const char *path) noexcept {
        struct stat status {};
        if (::stat(path, &status) == 0) return PathState::Present;
        if (errno == ENOENT) return PathState::Missing;
        return std::unexpected(support::SysError::from_errno());
    }

    support::Result<void> create_directory_exclusive(
            const char *path, unsigned int mode) noexcept {
        if (::mkdir(path, static_cast<mode_t>(mode)) == 0) return {};
        return std::unexpected(support::SysError::from_errno());
    }

    support::Result<void> create_marker(const char *path) noexcept {
        const int32_t fd = ::open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                                  0600);
        if (fd < 0) {
            if (errno == EEXIST) return {};
            return std::unexpected(support::SysError::from_errno());
        }
        if (::close(fd) != 0) {
            return std::unexpected(support::SysError::from_errno());
        }
        return {};
    }

    support::Result<void> remove_file_if_exists(const char *path) noexcept {
        if (::unlink(path) == 0 || errno == ENOENT) return {};
        return std::unexpected(support::SysError::from_errno());
    }

    support::Result<void> remove_directory_if_exists(const char *path) noexcept {
        if (::rmdir(path) == 0 || errno == ENOENT) return {};
        return std::unexpected(support::SysError::from_errno());
    }
} // namespace lsprivilege::platform
