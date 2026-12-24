#ifndef LSPRIVILEGE_SESSION_UMH_GATE_SERVICE_HPP
#define LSPRIVILEGE_SESSION_UMH_GATE_SERVICE_HPP

#include "platform/marker_gate.hpp"

#include <optional>

namespace lsprivilege::session {
    enum class UmhGateReleaseMode : std::uint8_t {
        CleanupOnly,
        CancelAndCleanup,
    };

    struct UmhGateReleaseResult final {
        platform::MarkerGateError cancel = platform::MarkerGateError::Ok;
        platform::MarkerGateError cleanup = platform::MarkerGateError::Ok;
    };

    /* Shared release shell for the backend failure path and the UMH frontend:
     * cancel (optional) then cleanup, always resetting the session slot. Error
     * logging and the stage-result mapping stay with the caller. */
    [[nodiscard]] UmhGateReleaseResult release_umh_gate(
        std::optional<platform::MarkerGate> &gate,
        UmhGateReleaseMode mode) noexcept;
} // namespace lsprivilege::session

#endif
