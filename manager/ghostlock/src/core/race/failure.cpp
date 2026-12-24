#include "race/failure.hpp"

#include "support/log_flush.hpp"
#include "support/logging.h"

#include <sys/syscall.h>
#include <unistd.h>

namespace lsprivilege::race {
    [[noreturn]] void fail_stop_dirty_race(const char *reason,
                                           int32_t error_number) noexcept {
        pr_error("terminal dirty race: %s errno=%d; stopping native process\n",
                 reason ? reason : "unknown", error_number);
        support::log_sync();
        syscall(SYS_exit_group, 70);
        __builtin_unreachable();
    }
} // namespace lsprivilege::race
