#ifndef LSPRIVILEGE_RACE_THREAD_OPS_HPP
#define LSPRIVILEGE_RACE_THREAD_OPS_HPP

#include <cstdint>

namespace lsprivilege::race {
    void disable_rseq_for_thread(void);

    long futex_op(uint32_t *uaddr, int32_t op, uint32_t val,
                  const void *timeout_or_value, uint32_t *uaddr2,
                  uint32_t val3);

    long sched_setattr_tid(int32_t tid, int32_t nice_value);
} // namespace lsprivilege::race

#endif
