#ifndef LSPRIVILEGE_PLATFORM_PROC_HPP
#define LSPRIVILEGE_PLATFORM_PROC_HPP

#include <cstdint>

namespace lsprivilege::platform {
    /* Bounded child wait: polls with WNOHANG up to timeout_ms, kills and reaps
     * only child_token on timeout, reaps on every completion path, and returns
     * 0 only for exit status 0; otherwise -1 with errno (ETIMEDOUT on
     * timeout). */
    [[nodiscard]] std::int32_t wait_child_zero(
            std::int64_t child_token, std::uint32_t timeout_ms) noexcept;
} // namespace lsprivilege::platform

#endif
