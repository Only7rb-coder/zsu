#ifndef LSPRIVILEGE_PLATFORM_SELINUX_HPP
#define LSPRIVILEGE_PLATFORM_SELINUX_HPP

#include <cstdint>

namespace lsprivilege::platform {
    /* Raw outcome of reading the SELinux enforce node. Callers keep their own
     * conservative mappings: OpenFailed means "probably enforcing" for the
     * handoff probe and "not provably permissive" for attack preflight, while
     * ReadFailed preserves the legacy zero-initialized-buffer behavior. */
    enum class EnforceStatus : std::uint8_t {
        Permissive,
        Enforcing,
        OpenFailed,
        ReadFailed,
        Unexpected,
    };

    [[nodiscard]] EnforceStatus read_enforce_at(const char *path) noexcept;

    [[nodiscard]] EnforceStatus read_enforce() noexcept;
} // namespace lsprivilege::platform

#endif
