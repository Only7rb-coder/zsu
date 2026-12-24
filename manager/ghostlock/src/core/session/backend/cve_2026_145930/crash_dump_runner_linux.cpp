#include "session/backend/cve_2026_145930/crash_dump_runner.hpp"

#include <cerrno>
#include <csignal>
#include <ctime>
#include <sys/wait.h>
#include <unistd.h>

namespace lsprivilege::session::backend::dirtywrap::crash_dump_runner {
    std::int32_t spawn_helper(
        char *const *argv, std::int32_t output_fd,
        std::int64_t &child_token) noexcept {
        child_token = 0;
        if (argv == nullptr || argv[0] == nullptr ||
            argv[0][0] == '\0' || output_fd < 0) {
            errno = EINVAL;
            return -1;
        }
        const pid_t pid = fork();
        if (pid < 0) return -1;
        if (pid == 0) {
            if (dup2(output_fd, STDOUT_FILENO) < 0) _exit(127);
            char *const empty_env[] = {nullptr};
            execve(argv[0], argv, empty_env);
            _exit(127);
        }
        child_token = static_cast<std::int64_t>(pid);
        return 0;
    }
} // namespace lsprivilege::session::backend::dirtywrap::crash_dump_runner
