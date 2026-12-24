#ifndef LSPRIVILEGE_SESSION_ROOT_PREFLIGHT_HPP
#define LSPRIVILEGE_SESSION_ROOT_PREFLIGHT_HPP

namespace lsprivilege::session {
    /* Shared "objective already met" gate for exploit backends: running the
     * attack where KernelSU/APatch already owns root risks the re-enforce
     * panic path, so non-forced runs bail out cleanly. Logging and the stage
     * result mapping stay with each backend. */
    [[nodiscard]] bool should_skip_rooted_attack(bool force_attack) noexcept;
} // namespace lsprivilege::session

#endif
