#ifndef LSPRIVILEGE_PLATFORM_IO_HPP
#define LSPRIVILEGE_PLATFORM_IO_HPP

#include "support/native_result.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace lsprivilege::platform {
    /* Cold-path complete I/O: EINTR retried, short EOF/zero-write mapped to
     * EIO. Never use these for the kTLS single-exact-call protocol or the PI
     * race window. */
    [[nodiscard]] support::Result<void> write_all(
            int32_t fd, std::span<const std::byte> bytes) noexcept;

    [[nodiscard]] support::Result<void> read_exact(
            int32_t fd, std::span<std::byte> bytes) noexcept;

    enum class BoundedReadError : std::uint8_t {
        Ok = 0,
        OpenFailed,
        ReadFailed,
        Empty,
        TooLarge,
    };

    /* Read a whole file with a hard size cap; error_number carries errno (or
     * EFBIG when the cap is exceeded) for the caller's diagnostics. */
    [[nodiscard]] BoundedReadError read_file_bounded(
            const std::string &path, std::size_t max_bytes,
            std::vector<std::byte> &out, std::int32_t &error_number);
} // namespace lsprivilege::platform

#endif
