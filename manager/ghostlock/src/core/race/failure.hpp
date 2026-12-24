#ifndef LSPRIVILEGE_RACE_FAILURE_HPP
#define LSPRIVILEGE_RACE_FAILURE_HPP

#include <cstdint>

namespace lsprivilege::race {
    /* Terminal dirty-race stop: flush diagnostics and exit the whole process
     * without unwinding, so no borrowed stack object can end while a PI worker
     * still accesses it. */
    [[noreturn]] void fail_stop_dirty_race(const char *reason,
                                           int32_t error_number) noexcept;
} // namespace lsprivilege::race

#endif
