#ifndef LSPRIVILEGE_UMH_GATE_HPP
#define LSPRIVILEGE_UMH_GATE_HPP

#include "platform/marker_gate.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace lsprivilege::session::backend::dirtywrap {
    /* Matches the kernel module's 256-byte path fields including the trailing
     * NUL byte. */
    inline constexpr std::size_t kUmhGatePathFieldCapacity = 256;
    inline constexpr std::size_t kUmhGateMaxSetupAttempts =
            lsprivilege::platform::kMarkerGateMaxSetupAttempts;

    using UmhGate = lsprivilege::platform::MarkerGate;
    using UmhGateError = lsprivilege::platform::MarkerGateError;

    /* DirtyWrap UMH forwarder protocol: the generic marker-gate mechanism plus
     * the backend-owned gate/mutex naming, forwarder script bytes, and module
     * path-field capacity. The gate itself lives in platform/marker_gate. */
    [[nodiscard]] std::expected<UmhGate, UmhGateError> setup_dirtywrap_umh_gate(
        std::string_view runtime_home, std::string_view init_mutex_base);

    [[nodiscard]] std::expected<UmhGate, UmhGateError>
    setup_dirtywrap_umh_gate_with_tokens(
        std::string_view runtime_home, std::string_view init_mutex_base,
        std::span<const std::uint64_t> tokens);
} // namespace lsprivilege::session::backend::dirtywrap

#endif
