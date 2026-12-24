#ifndef LSPRIVILEGE_COMPONENT_CATALOG_HPP
#define LSPRIVILEGE_COMPONENT_CATALOG_HPP

#include <cstdint>
#include <string_view>

#include "profile/model.h"

namespace lsprivilege::runtime {
    /* Stable component ids. Explicit numeric values; never rely on the
     * compiler's enum layout. The root_child/cve_2026_43499 middleware
     * pipelines and the umh_forward/cve_2026_145930 (DirtyWrap) pipeline are
     * the catalogued combinations; cve_2026_64560 is reserved and reports
     * unavailable. */
    enum class FrontendKind : std::uint8_t {
        RootChild = 1,
        UmhForward = 2,
    };

    enum class BackendKind : std::uint8_t {
        Cve2026_43499 = 1,
        Cve2026_64560 = 2,
        Cve2026_145930 = 3,
    };

    /* Middleware reuses the profile route enum: the three tactics are exactly
     * the set the wire carries. Auto means "no PI middleware" and is only
     * selectable through the exact UmhForward+Cve2026_145930 combination. */
    using MiddlewareKind = lsprivilege::profile::RouteKind;

    struct ComponentSelection final {
        FrontendKind frontend;
        BackendKind backend;
        MiddlewareKind middleware;
    };

    [[nodiscard]] constexpr bool frontend_available(FrontendKind kind) noexcept {
        return kind == FrontendKind::RootChild ||
               kind == FrontendKind::UmhForward;
    }

    [[nodiscard]] constexpr bool backend_available(BackendKind kind) noexcept {
        return kind == BackendKind::Cve2026_43499 ||
               kind == BackendKind::Cve2026_145930;
    }

    [[nodiscard]] constexpr bool middleware_available(MiddlewareKind kind) noexcept {
        return kind == MiddlewareKind::TcpZerocopy ||
               kind == MiddlewareKind::SelectStack ||
               kind == MiddlewareKind::MulticastWaiter;
    }

    /* THE dispatch authority: the exact tuples the orchestrator can enumerate
     * and run. The available ids do not form a rectangular product:
     * root_child/cve_2026_43499 requires one of the three real middleware
     * tactics, while umh_forward/cve_2026_145930 requires Auto (no
     * middleware). Adding a component updates this catalogue and the
     * orchestrator switch together; the host test asserts the two never
     * diverge. */
    [[nodiscard]] constexpr bool combination_supported(
        const ComponentSelection &selection) noexcept {
        if (selection.frontend == FrontendKind::RootChild &&
            selection.backend == BackendKind::Cve2026_43499) {
            return middleware_available(selection.middleware);
        }
        return selection.frontend == FrontendKind::UmhForward &&
               selection.backend == BackendKind::Cve2026_145930 &&
               selection.middleware == MiddlewareKind::Auto;
    }

    /* Selection pre-check: only the catalogued shapes are selectable. Auto is
     * accepted solely for UmhForward+Cve2026_145930; cve_2026_43499+Auto and
     * DirtyWrap with any real middleware are rejected. */
    [[nodiscard]] constexpr bool selection_supported(
        const ComponentSelection &selection) noexcept {
        return combination_supported(selection);
    }

    /* Dispatch target for one catalogued combination. It names the FULL triple,
     * not just the middleware: opening a second frontend/backend must extend
     * this enum and the mapping below, so the dispatch can never key on a
     * single axis while the catalogue grows on the others. Pipeline exposes it
     * as Pipeline::target and every orchestrator case asserts its own target
     * against that value, so a branch cannot be wired to another (still
     * supported) combination without failing to compile. */
    enum class DispatchTarget : std::uint8_t {
        None,
        RootChild_Cve43499_SelectStack,
        RootChild_Cve43499_TcpZerocopy,
        RootChild_Cve43499_MulticastWaiter,
        UmhForward_Cve145930_NoMiddleware,
    };

    [[nodiscard]] constexpr DispatchTarget dispatch_target_of(
        FrontendKind frontend, BackendKind backend,
        MiddlewareKind middleware) noexcept {
        if (frontend == FrontendKind::RootChild &&
            backend == BackendKind::Cve2026_43499) {
            switch (middleware) {
                case MiddlewareKind::SelectStack:
                    return DispatchTarget::RootChild_Cve43499_SelectStack;
                case MiddlewareKind::TcpZerocopy:
                    return DispatchTarget::RootChild_Cve43499_TcpZerocopy;
                case MiddlewareKind::MulticastWaiter:
                    return DispatchTarget::RootChild_Cve43499_MulticastWaiter;
                default:
                    return DispatchTarget::None;
            }
        }
        if (frontend == FrontendKind::UmhForward &&
            backend == BackendKind::Cve2026_145930 &&
            middleware == MiddlewareKind::Auto) {
            return DispatchTarget::UmhForward_Cve145930_NoMiddleware;
        }
        return DispatchTarget::None;
    }

    [[nodiscard]] constexpr DispatchTarget dispatch_target(
        const ComponentSelection &selection) noexcept {
        if (!combination_supported(selection)) return DispatchTarget::None;
        return dispatch_target_of(selection.frontend, selection.backend,
                                  selection.middleware);
    }

    [[nodiscard]] constexpr std::string_view frontend_name(FrontendKind kind) noexcept {
        return kind == FrontendKind::RootChild ? "root_child" : "umh_forward";
    }

    [[nodiscard]] constexpr std::string_view backend_name(BackendKind kind) noexcept {
        switch (kind) {
            case BackendKind::Cve2026_43499: return "cve_2026_43499";
            case BackendKind::Cve2026_64560: return "cve_2026_64560";
            case BackendKind::Cve2026_145930: return "cve_2026_145930";
        }
        return "unknown";
    }

    [[nodiscard]] constexpr std::string_view middleware_name(MiddlewareKind kind) noexcept {
        switch (kind) {
            case MiddlewareKind::TcpZerocopy: return "tcp_zerocopy";
            case MiddlewareKind::SelectStack: return "select_stack";
            case MiddlewareKind::MulticastWaiter: return "multicast_waiter";
            default: return "auto";
        }
    }
} // namespace lsprivilege::runtime

#endif
