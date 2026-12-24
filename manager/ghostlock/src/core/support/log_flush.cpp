#include "support/log_flush.hpp"

#include <cstdio>
#include <unistd.h>

namespace lsprivilege::support {
    void log_sync(void) {
        fflush(stdout);
        (void) fsync(STDOUT_FILENO);
    }
} // namespace lsprivilege::support
