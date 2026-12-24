#include "session/umh_gate_service.hpp"

namespace lsprivilege::session {
    UmhGateReleaseResult release_umh_gate(
        std::optional<platform::MarkerGate> &gate,
        UmhGateReleaseMode mode) noexcept {
        UmhGateReleaseResult result{};
        if (!gate.has_value()) return result;
        if (mode == UmhGateReleaseMode::CancelAndCleanup) {
            result.cancel = gate->cancel();
        }
        result.cleanup = gate->cleanup();
        gate.reset();
        return result;
    }
} // namespace lsprivilege::session
