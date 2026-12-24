#ifndef LSPRIVILEGE_MEMORY_PAYLOAD_PAGE_POOL_HPP
#define LSPRIVILEGE_MEMORY_PAYLOAD_PAGE_POOL_HPP

#include "support/status.hpp"

#include <cstdint>

namespace lsprivilege::memory {
    /* Payload-page state transitions on the session heap: current, prebuilt,
     * and quarantined pages plus the per-prepare context storage. */
    void close_reclaim_sockets(void);

    int32_t quarantine_reclaim_sockets(void);

    void release_quarantined_reclaim_sockets(void);

    lsprivilege::Status stash_prebuilt_page(void);

    lsprivilege::Status activate_prebuilt_page(void);

    void discard_prebuilt_page(void);

    void cleanup_page_prepare_state(void);
} // namespace lsprivilege::memory

#endif
