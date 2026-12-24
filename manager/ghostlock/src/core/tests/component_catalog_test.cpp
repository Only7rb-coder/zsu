/* Host test for the component catalog: stable ids, per-shape selection and
 * dispatch. The orchestrator reuses the profile route enum for the middleware,
 * so Auto is only selectable through the exact UmhForward+Cve145930 tuple. */

#include "route/backend_policy.hpp"
#include "route/component_catalog.hpp"
#include "route/frontend_contract.hpp"
#include "route/pipeline.hpp"

#include <cassert>
#include <cstdio>

using namespace lsprivilege;

int32_t main(void) {
    using runtime::BackendKind;
    using runtime::FrontendKind;
    using runtime::MiddlewareKind;

    assert(runtime::frontend_available(FrontendKind::RootChild));
    assert(runtime::frontend_available(FrontendKind::UmhForward));
    assert(runtime::backend_available(BackendKind::Cve2026_43499));
    assert(!runtime::backend_available(BackendKind::Cve2026_64560));
    assert(runtime::backend_available(BackendKind::Cve2026_145930));

    for (MiddlewareKind kind : {MiddlewareKind::TcpZerocopy, MiddlewareKind::SelectStack,
                                MiddlewareKind::MulticastWaiter}) {
        assert(runtime::middleware_available(kind));
    }
    assert(!runtime::middleware_available(MiddlewareKind::Auto));

    /* Only exact catalogued shapes are supported: Auto is accepted only for
     * UmhForward+Cve145930; 43499+Auto and DirtyWrap with a real middleware
     * are rejected, as are cross-paired frontend/backend ids. */
    assert(runtime::selection_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_43499, MiddlewareKind::SelectStack}));
    assert(runtime::selection_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_145930, MiddlewareKind::Auto}));
    assert(!runtime::selection_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_43499, MiddlewareKind::Auto}));
    assert(!runtime::selection_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_43499, MiddlewareKind::SelectStack}));
    assert(!runtime::selection_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_145930, MiddlewareKind::SelectStack}));
    assert(!runtime::selection_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_145930, MiddlewareKind::Auto}));
    assert(!runtime::selection_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_145930,
         MiddlewareKind::SelectStack}));
    assert(!runtime::selection_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_145930,
         MiddlewareKind::TcpZerocopy}));
    assert(!runtime::selection_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_145930,
         MiddlewareKind::MulticastWaiter}));
    assert(!runtime::selection_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_43499, MiddlewareKind::Auto}));
    assert(!runtime::selection_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_64560,
         MiddlewareKind::SelectStack}));
    assert(!runtime::selection_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_64560, MiddlewareKind::Auto}));

    /* combination_supported is THE dispatch authority. Every admitted tuple
     * must also pass the selection pre-check, and the current catalogue admits
     * exactly root_child x cve_2026_43499 x {tcp, select, multicast} plus
     * umh_forward x cve_2026_145930 x Auto. */
    const FrontendKind frontends[] = {FrontendKind::RootChild, FrontendKind::UmhForward};
    const BackendKind backends[] = {BackendKind::Cve2026_43499, BackendKind::Cve2026_64560,
                                    BackendKind::Cve2026_145930};
    const MiddlewareKind middlewares[] = {MiddlewareKind::TcpZerocopy, MiddlewareKind::SelectStack,
                                          MiddlewareKind::MulticastWaiter, MiddlewareKind::Auto};
    int32_t catalogued = 0;
    for (FrontendKind f : frontends) {
        for (BackendKind b : backends) {
            for (MiddlewareKind m : middlewares) {
                const runtime::ComponentSelection s{f, b, m};
                const bool real_middleware = runtime::middleware_available(m);
                const bool expected =
                    (f == FrontendKind::RootChild && b == BackendKind::Cve2026_43499 &&
                     real_middleware) ||
                    (f == FrontendKind::UmhForward && b == BackendKind::Cve2026_145930 &&
                     m == MiddlewareKind::Auto);
                assert(runtime::combination_supported(s) == expected);
                assert(runtime::selection_supported(s) == expected);
                assert((runtime::dispatch_target(s) != runtime::DispatchTarget::None) ==
                       expected);
                if (expected) catalogued++;
            }
        }
    }
    assert(catalogued == 4);
    assert(runtime::combination_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_43499, MiddlewareKind::TcpZerocopy}));
    assert(runtime::combination_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_43499, MiddlewareKind::SelectStack}));
    assert(runtime::combination_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_43499, MiddlewareKind::MulticastWaiter}));
    assert(runtime::combination_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_145930, MiddlewareKind::Auto}));
    assert(!runtime::combination_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_43499, MiddlewareKind::Auto}));
    assert(!runtime::combination_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_145930,
         MiddlewareKind::SelectStack}));
    assert(!runtime::combination_supported(
        {FrontendKind::UmhForward, BackendKind::Cve2026_43499, MiddlewareKind::TcpZerocopy}));
    assert(!runtime::combination_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_64560, MiddlewareKind::TcpZerocopy}));
    assert(!runtime::combination_supported(
        {FrontendKind::RootChild, BackendKind::Cve2026_145930, MiddlewareKind::TcpZerocopy}));

    /* dispatch_target() is the exact value the orchestrator switch enumerates;
     * it must agree with the catalogue for every triple (P2 review), so the
     * predicate and the dispatch cannot drift. */
    assert(runtime::dispatch_target(
               {FrontendKind::RootChild, BackendKind::Cve2026_43499,
                MiddlewareKind::SelectStack}) ==
           runtime::DispatchTarget::RootChild_Cve43499_SelectStack);
    assert(runtime::dispatch_target(
               {FrontendKind::RootChild, BackendKind::Cve2026_43499,
                MiddlewareKind::TcpZerocopy}) ==
           runtime::DispatchTarget::RootChild_Cve43499_TcpZerocopy);
    assert(runtime::dispatch_target(
               {FrontendKind::RootChild, BackendKind::Cve2026_43499,
                MiddlewareKind::MulticastWaiter}) ==
           runtime::DispatchTarget::RootChild_Cve43499_MulticastWaiter);
    assert(runtime::dispatch_target(
               {FrontendKind::UmhForward, BackendKind::Cve2026_145930,
                MiddlewareKind::Auto}) ==
           runtime::DispatchTarget::UmhForward_Cve145930_NoMiddleware);
    assert(runtime::dispatch_target(
               {FrontendKind::RootChild, BackendKind::Cve2026_43499,
                MiddlewareKind::Auto}) == runtime::DispatchTarget::None);
    assert(runtime::dispatch_target(
               {FrontendKind::UmhForward, BackendKind::Cve2026_145930,
                MiddlewareKind::SelectStack}) == runtime::DispatchTarget::None);
    assert(runtime::dispatch_target(
               {FrontendKind::UmhForward, BackendKind::Cve2026_43499,
                MiddlewareKind::TcpZerocopy}) == runtime::DispatchTarget::None);
    assert(runtime::dispatch_target(
               {FrontendKind::RootChild, BackendKind::Cve2026_64560,
                MiddlewareKind::TcpZerocopy}) == runtime::DispatchTarget::None);

    /* The full-combination mapping is one function; Pipeline and the
     * orchestrator cases assert against it, so a mis-wired branch cannot pass. */
    static_assert(runtime::dispatch_target_of(
                      FrontendKind::RootChild, BackendKind::Cve2026_43499,
                      MiddlewareKind::SelectStack) ==
                  runtime::DispatchTarget::RootChild_Cve43499_SelectStack);
    static_assert(runtime::dispatch_target_of(
                      FrontendKind::RootChild, BackendKind::Cve2026_43499,
                      MiddlewareKind::TcpZerocopy) ==
                  runtime::DispatchTarget::RootChild_Cve43499_TcpZerocopy);
    static_assert(runtime::dispatch_target_of(
                      FrontendKind::RootChild, BackendKind::Cve2026_43499,
                      MiddlewareKind::MulticastWaiter) ==
                  runtime::DispatchTarget::RootChild_Cve43499_MulticastWaiter);
    static_assert(runtime::dispatch_target_of(
                      FrontendKind::UmhForward, BackendKind::Cve2026_145930,
                      MiddlewareKind::Auto) ==
                  runtime::DispatchTarget::UmhForward_Cve145930_NoMiddleware);
    static_assert(runtime::dispatch_target_of(
                      FrontendKind::RootChild, BackendKind::Cve2026_43499,
                      MiddlewareKind::Auto) == runtime::DispatchTarget::None);
    static_assert(runtime::dispatch_target_of(
                      FrontendKind::UmhForward, BackendKind::Cve2026_145930,
                      MiddlewareKind::SelectStack) == runtime::DispatchTarget::None);
    static_assert(runtime::dispatch_target_of(
                      FrontendKind::UmhForward, BackendKind::Cve2026_43499,
                      MiddlewareKind::SelectStack) == runtime::DispatchTarget::None);
    static_assert(runtime::dispatch_target_of(
                      FrontendKind::RootChild, BackendKind::Cve2026_145930,
                      MiddlewareKind::Auto) == runtime::DispatchTarget::None);
    static_assert(runtime::dispatch_target_of(
                      FrontendKind::RootChild, BackendKind::Cve2026_64560,
                      MiddlewareKind::SelectStack) == runtime::DispatchTarget::None);

    /* Names are stable for diagnostics. */
    assert(runtime::frontend_name(FrontendKind::RootChild) == "root_child");
    assert(runtime::frontend_name(FrontendKind::UmhForward) == "umh_forward");
    assert(runtime::backend_name(BackendKind::Cve2026_43499) == "cve_2026_43499");
    assert(runtime::backend_name(BackendKind::Cve2026_64560) == "cve_2026_64560");
    assert(runtime::backend_name(BackendKind::Cve2026_145930) == "cve_2026_145930");
    assert(runtime::middleware_name(MiddlewareKind::MulticastWaiter) == "multicast_waiter");
    assert(runtime::middleware_name(MiddlewareKind::Auto) == "auto");

    puts("component_catalog_test: ok");
    return 0;
}
