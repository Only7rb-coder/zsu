#include "host_attack_script.hpp"
#include "attack/startup_diagnostics.hpp"
#include "memory/kernel_page_preparer.hpp"
#include "memory/payload_page_pool.hpp"
#include "race/thread_ops.hpp"
#include "support/log_flush.hpp"

/* Host stubs for the side-effecting primitives the attack data flow calls.
 * No allocation, no socket, no kernel page: a fake base is handed back and the
 * route stub ignores it. */
namespace lsprivilege::support {
    void log_sync(void) {}
} // namespace lsprivilege::support

namespace lsprivilege::attack {
    void log_startup_context(void) {}

    void init_p0_profile(void) {}
} // namespace lsprivilege::attack

namespace lsprivilege::race {
    void disable_rseq_for_thread(void) {}
} // namespace lsprivilege::race

namespace lsprivilege::memory {
    uintptr_t prepare_good_kernel_page(const WriteRequest &request) {
        (void) request;
        return host::script().page_base;
    }

    void discard_prebuilt_page(void) {}

    int32_t quarantine_reclaim_sockets(void) { return 1; }

    void release_quarantined_reclaim_sockets(void) {}
} // namespace lsprivilege::memory
