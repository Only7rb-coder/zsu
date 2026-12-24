#ifndef LSPRIVILEGE_SUPPORT_LOG_FLUSH_HPP
#define LSPRIVILEGE_SUPPORT_LOG_FLUSH_HPP

namespace lsprivilege::support {
    /* Persist stage-boundary diagnostics before a kernel panic or filesystem
     * rollback can discard buffered lines. Unsupported fsync targets are
     * ignored. */
    void log_sync(void);
} // namespace lsprivilege::support

#endif
