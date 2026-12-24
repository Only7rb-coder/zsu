#ifndef LSPRIVILEGE_PLATFORM_FS_HPP
#define LSPRIVILEGE_PLATFORM_FS_HPP

#include "support/native_result.hpp"

#include <cstdint>

namespace lsprivilege::platform {
    enum class PathState : std::uint8_t {
        Present,
        Missing,
    };

    /* Non-owning filesystem primitives. Errors stay SysError (errno); callers
     * keep their own retry and cleanup policies. */
    [[nodiscard]] support::Result<PathState> path_state(
            const char *path) noexcept;

    [[nodiscard]] support::Result<void> create_directory_exclusive(
            const char *path, unsigned int mode) noexcept;

    /* O_EXCL marker creation; an already-existing marker counts as success so
     * signal operations stay idempotent. */
    [[nodiscard]] support::Result<void> create_marker(const char *path) noexcept;

    /* ENOENT is ignored so repeated cleanup succeeds. */
    [[nodiscard]] support::Result<void> remove_file_if_exists(
            const char *path) noexcept;

    [[nodiscard]] support::Result<void> remove_directory_if_exists(
            const char *path) noexcept;
} // namespace lsprivilege::platform

#endif
