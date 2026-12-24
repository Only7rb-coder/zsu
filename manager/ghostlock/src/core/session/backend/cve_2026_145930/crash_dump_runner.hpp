#ifndef LSPRIVILEGE_CRASH_DUMP_RUNNER_HPP
#define LSPRIVILEGE_CRASH_DUMP_RUNNER_HPP

#include <cstdint>

namespace lsprivilege::session::backend::dirtywrap::crash_dump_runner {
    /* Link-time helper-spawn seam. Production uses fork/dup2/execve; host
     * tests link a scripted fake instead. argv is null-terminated and has the
     * fixed shape {helper, offset, target, length, mode}. spawn_helper
     * duplicates output_fd onto child stdout and returns 0 with a child token
     * or -1 with errno. The bounded wait side of the protocol is the shared
     * platform::wait_child_zero primitive. */
    [[nodiscard]] std::int32_t spawn_helper(
        char *const *argv, std::int32_t output_fd,
        std::int64_t &child_token) noexcept;
} // namespace lsprivilege::session::backend::dirtywrap::crash_dump_runner

#endif
