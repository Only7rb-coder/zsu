/* Host test for the Batch 5 backend contract: identity vs execution, the single
 * availability authority, the declared registry against the catalogue, and the
 * no-middleware DirtyWrap pipeline. */

#include "route/backend_contract.hpp"
#include "route/pipeline.hpp"
#include "route/route_policy.hpp"
#include "session/backend/cve_2026_43499_backend.hpp"
#include "session/backend/cve_2026_64560_backend.hpp"
#include "session/backend/cve_2026_145930_backend.hpp"
#include "session/root_child_frontend.hpp"

#include <cassert>
#include <cstdio>

using namespace lsprivilege;

int32_t main(void) {
    using runtime::BackendExecution;
    using runtime::BackendIdentity;

    /* Identity: every declared backend carries a stable id. */
    static_assert(BackendIdentity<runtime::backend::Cve2026_43499>);
    static_assert(BackendIdentity<runtime::backend::Cve2026_64560>);
    static_assert(BackendIdentity<runtime::backend::Cve2026_145930>);
    static_assert(BackendIdentity<session::backend::DirtyWrapPolicy>);

    /* Execution: the available cve_2026_43499 backend provides steps for every
     * catalogued middleware and none for NoMiddlewarePolicy; the placeholder
     * provides none; DirtyWrap provides exactly the no-middleware step. */
    static_assert(BackendExecution<session::backend::Cve2026_43499Policy, route::SelectPolicy>);
    static_assert(BackendExecution<session::backend::Cve2026_43499Policy, route::TcpPolicy>);
    static_assert(BackendExecution<session::backend::Cve2026_43499Policy, route::MulticastPolicy>);
    static_assert(!BackendExecution<session::backend::Cve2026_64560Policy, route::SelectPolicy>);
    static_assert(!BackendExecution<session::backend::Cve2026_64560Policy, route::TcpPolicy>);
    static_assert(!BackendExecution<session::backend::Cve2026_64560Policy, route::MulticastPolicy>);
    static_assert(!BackendExecution<session::backend::Cve2026_64560Policy, route::NoMiddlewarePolicy>);
    static_assert(BackendExecution<session::backend::DirtyWrapPolicy, route::NoMiddlewarePolicy>);
    static_assert(!BackendExecution<session::backend::DirtyWrapPolicy, route::SelectPolicy>);
    static_assert(!BackendExecution<session::backend::DirtyWrapPolicy, route::TcpPolicy>);
    static_assert(!BackendExecution<session::backend::DirtyWrapPolicy, route::MulticastPolicy>);

    /* NoMiddlewarePolicy is a genuine tag, not a fake route policy. */
    static_assert(route::NoMiddlewarePolicy::kind == profile::RouteKind::Auto);
    static_assert(route::NoMiddleware<route::NoMiddlewarePolicy>);
    static_assert(!route::RoutePolicy<route::NoMiddlewarePolicy>);
    static_assert(!route::MiddlewarePolicy<route::NoMiddlewarePolicy>);
    static_assert(!runtime::middleware_available(route::NoMiddlewarePolicy::kind));

    /* Identity and execution policy name the same backend. */
    static_assert(session::backend::Cve2026_43499Policy::kind ==
                  runtime::backend::Cve2026_43499::kind);
    static_assert(session::backend::Cve2026_64560Policy::kind ==
                  runtime::backend::Cve2026_64560::kind);
    static_assert(session::backend::DirtyWrapPolicy::kind ==
                  runtime::backend::Cve2026_145930::kind);

    /* Pipeline is the composition entry: it enforces the backend execution
     * contract and wires the middleware policy to its dispatch target. */
    using SelectPipeline = runtime::Pipeline<session::frontend::RootChildPolicy,
                                             session::backend::Cve2026_43499Policy,
                                             route::SelectPolicy>;
    using TcpPipeline = runtime::Pipeline<session::frontend::RootChildPolicy,
                                          session::backend::Cve2026_43499Policy,
                                          route::TcpPolicy>;
    using MulticastPipeline = runtime::Pipeline<session::frontend::RootChildPolicy,
                                                session::backend::Cve2026_43499Policy,
                                                route::MulticastPolicy>;
    using DirtyWrapPipeline = runtime::Pipeline<session::frontend::UmhForwardPolicy,
                                                session::backend::DirtyWrapPolicy,
                                                route::NoMiddlewarePolicy>;
    static_assert(SelectPipeline::catalogued && TcpPipeline::catalogued &&
                  MulticastPipeline::catalogued && DirtyWrapPipeline::catalogued);
    static_assert(SelectPipeline::target ==
                  runtime::DispatchTarget::RootChild_Cve43499_SelectStack);
    static_assert(TcpPipeline::target ==
                  runtime::DispatchTarget::RootChild_Cve43499_TcpZerocopy);
    static_assert(MulticastPipeline::target ==
                  runtime::DispatchTarget::RootChild_Cve43499_MulticastWaiter);
    static_assert(DirtyWrapPipeline::target ==
                  runtime::DispatchTarget::UmhForward_Cve145930_NoMiddleware);
    static_assert(!runtime::pipeline_catalogued<session::frontend::UmhForwardPolicy,
                                                session::backend::DirtyWrapPolicy,
                                                route::SelectPolicy>());
    static_assert(!runtime::pipeline_catalogued<session::frontend::RootChildPolicy,
                                                session::backend::Cve2026_43499Policy,
                                                route::NoMiddlewarePolicy>());

    /* The frontend contract is symmetric with the backend one: identity plus
     * the terminal step for an available frontend. */
    static_assert(runtime::FrontendIdentity<session::frontend::RootChildPolicy>);
    static_assert(runtime::FrontendExecution<session::frontend::RootChildPolicy>);
    static_assert(runtime::FrontendIdentity<session::frontend::UmhForwardPolicy>);
    static_assert(runtime::FrontendExecution<session::frontend::UmhForwardPolicy>);

    /* Pipeline outcome mapping: backend clean results reach the clean
     * RunCodes, backend failures keep the old codes, and the frontend stays
     * terminal (its Done/Completed and all other results/Failed contract are
     * unchanged). */
    {
        using session::StageResult;
        using runtime::RunCode;
        using runtime::RunStage;
        constexpr auto backend = runtime::pipeline_backend_result;
        constexpr auto frontend = runtime::pipeline_frontend_result;
        static_assert(backend(StageResult::Failed).has_value());
        static_assert(backend(StageResult::Failed)->code == RunCode::Failed);
        static_assert(backend(StageResult::Failed)->stage == RunStage::Backend);
        static_assert(backend(StageResult::Done).has_value());
        static_assert(backend(StageResult::Done)->code == RunCode::DiagnosticStop);
        static_assert(backend(StageResult::Done)->stage == RunStage::Backend);
        static_assert(!backend(StageResult::Continue).has_value());
        static_assert(backend(StageResult::CleanSkip).has_value());
        static_assert(backend(StageResult::CleanSkip)->code == RunCode::CleanSkip);
        static_assert(backend(StageResult::CleanSkip)->stage == RunStage::Backend);
        static_assert(backend(StageResult::CleanFailure).has_value());
        static_assert(backend(StageResult::CleanFailure)->code == RunCode::CleanFailure);
        static_assert(backend(StageResult::CleanFailure)->stage == RunStage::Backend);
        static_assert(frontend(StageResult::Done).code == RunCode::Completed);
        static_assert(frontend(StageResult::Done).stage == RunStage::Frontend);
        for (const StageResult result :
             {StageResult::Failed, StageResult::Continue, StageResult::CleanSkip,
              StageResult::CleanFailure}) {
            const runtime::RunResult mapped = frontend(result);
            assert(mapped.code == RunCode::Failed);
            assert(mapped.stage == RunStage::Frontend);
        }
    }

    /* Settings conversion is a pure field mapping. */
    const profile::DirtyWrapSettings settings{
        .trigger_timeout_ms = 1500, .helper_timeout_ms = 2000};
    const session::backend::dirtywrap::DirtyWrapConfig config =
        session::backend::dirtywrap_config_from_settings(settings);
    assert(config.trigger_timeout_ms == 1500);
    assert(config.helper_timeout_ms == 2000);
    assert(session::backend::dirtywrap::validate_dirtywrap_config(config) ==
           session::backend::dirtywrap::DirtyWrapConfigError::Ok);
    const session::backend::dirtywrap::DirtyWrapConfig empty_config =
        session::backend::dirtywrap_config_from_settings(profile::DirtyWrapSettings{});
    assert(empty_config.trigger_timeout_ms == 0 &&
           empty_config.helper_timeout_ms == 0);
    assert(session::backend::dirtywrap::validate_dirtywrap_config(empty_config) ==
           session::backend::dirtywrap::DirtyWrapConfigError::TriggerTimeoutZero);
    const session::backend::dirtywrap::DirtyWrapConfig helper_only_config{
        .trigger_timeout_ms = 1500, .helper_timeout_ms = 0};
    assert(session::backend::dirtywrap::validate_dirtywrap_config(helper_only_config) ==
           session::backend::dirtywrap::DirtyWrapConfigError::HelperTimeoutZero);

    /* Registry walks the declared identities; availability is only ever the
     * catalogue's answer (no identity/policy carries an available state). */
    int32_t known = 0;
    runtime::for_each_backend([&]<class B>() {
        known++;
        assert(runtime::backend_name(B::kind) != "");
    });
    assert(known == 3);
    int32_t frontends = 0;
    runtime::for_each_frontend([&]<class F>() {
        frontends++;
        assert(runtime::frontend_name(F::kind) != "");
    });
    assert(frontends == 2);
    assert(runtime::backend_available(runtime::backend::Cve2026_43499::kind));
    assert(!runtime::backend_available(runtime::backend::Cve2026_64560::kind));
    assert(runtime::backend_available(runtime::backend::Cve2026_145930::kind));
    assert(runtime::backend_name(runtime::backend::Cve2026_64560::kind) == "cve_2026_64560");
    assert(runtime::backend_name(runtime::backend::Cve2026_145930::kind) == "cve_2026_145930");

    puts("backend_contract_test: ok");
    return 0;
}
