#include "session/root_preflight.hpp"

#include "session/handoff_probe.hpp"

namespace lsprivilege::session {
    bool should_skip_rooted_attack(bool force_attack) noexcept {
        return !force_attack && ksu_root_owned();
    }
} // namespace lsprivilege::session
