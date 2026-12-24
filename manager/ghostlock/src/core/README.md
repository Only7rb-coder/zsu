# Native core

LSPrivilege compiles each supported frontend/backend/middleware combination as a `Pipeline<Frontend, Backend, Middleware>`. The resolved profile selects the combination at runtime.

## Components

| Component | Available | Unavailable placeholder |
| --- | --- | --- |
| Frontend: startup and handoff | `root_child`, `umh_forward` | |
| Backend: vulnerability and write stages | `cve_2026_43499`, `cve_2026_145930` | `cve_2026_64560` |
| Middleware: one write's route | `select_stack`, `tcp_zerocopy`, `multicast_waiter` | |

`cve_2026_145930` is the DirtyWrap backend (`session/backend/cve_2026_145930/`), paired with the `umh_forward` frontend (`session/umh_forward_frontend.cpp`) and `route::NoMiddlewarePolicy` instead of a route middleware.

The UMH handoff is split into the protocol-agnostic `platform::MarkerGate` (exclusive setup, ready/go/cancel/dispatched markers, bounded waits, explicit cleanup) and the DirtyWrap-owned protocol spec (`session/backend/cve_2026_145930/umh_gate.*`: gate naming, forwarder script bytes, path-field capacity). `session/umh_gate_service.*` holds the shared cancel/cleanup release shell used by the backend failure path and the frontend.

| File | Responsibility |
| --- | --- |
| [component_catalog.hpp](route/component_catalog.hpp) | IDs, availability, supported combinations, and dispatch targets. The single dispatch authority. |
| [frontend_contract.hpp](route/frontend_contract.hpp) | Frontend identities and execution contract. |
| [backend_policy.hpp](route/backend_policy.hpp), [backend_contract.hpp](route/backend_contract.hpp) | Backend identities, registry, and `BackendExecution<B, M>` contract. |
| [route_policy.hpp](route/route_policy.hpp) | `MiddlewarePolicy`, capabilities, and static hooks such as `w2_fast_repair_*`; also defines `NoMiddlewarePolicy` for middleware-free backends. Android hook bodies live in each middleware's route unit. |
| [pipeline.hpp](route/pipeline.hpp) | The execution entry. Checks the combination and contracts at compile time and returns `RunResult`. |
| [orchestrator.hpp](route/orchestrator.hpp) | `run_orchestrated_pipeline` dispatches each catalogued target to its checked pipeline. |
| `route/*_route.{h,cpp}` | Route implementations and Android hook bodies. |
| `session/backend/cve_2026_43499_backend.*` | W1/W2/W3 steps templated on middleware, instantiated for each catalogued route. |
| `session/backend/cve_2026_145930_backend.*`, `session/backend/cve_2026_145930/` | DirtyWrap backend (`cve_2026_145930`) procedure and supporting components. |
| `session/umh_forward_frontend.cpp` | `umh_forward` frontend built on the shared platform marker gate. |

## Directories

| Directory | Responsibility |
| --- | --- |
| `attack/` | Profile installation, shared attack helpers, and startup diagnostics. |
| `race/` | PI race owner and threads, thread syscalls, and the terminal dirty-race stop. |
| `memory/` | Address resolution, heap/page state, payload encoding, and kernel-page preparation (spray, SKB payload, page pool). |
| `session/` | Invocation state, runtime configuration, frontend handoff, stage types, probes, victim context, root preflight, and the UMH gate release service. [exploit_session.hpp](session/exploit_session.hpp) records each field's owner, borrowers, and termination point. |
| `profile/` | PRIV1 v2 codec, typed model, accessors, and entry points. |
| `kernel/` | Target ABI, constants, and offset tables. |
| `support/` | Result and RAII helpers, time, path/range/byte utilities, logging, and fatal errors. Depends only on C++/libc, never on higher layers. |
| `platform/` | Non-owning POSIX capabilities: filesystem and complete-I/O primitives, deadline poll, SELinux/proc queries, bounded child wait, and the protocol-agnostic `MarkerGate`. Depends only on `support/`. |
| `kernelsnitch/` | Kernel-address discovery. |
| `tests/` | Host fixed-vector, lifecycle, contract, and attack-dataflow tests. Test helpers are excluded from production. |

Dependency direction: `support` → `platform` → `kernel`/`profile`/`memory` → `session` → `attack`/`race`/route implementations and backends/frontends → `route` catalog and pipeline → `main`. There is no shared aggregate header; each translation unit includes exactly what it uses.

## Build boundaries and checks

The catalogue, contracts, policies, and pipeline headers compile on the host. Keep Android execution in route/backend units guarded by `__ANDROID__` or compiled only by the Android build. Includes are relative to `userspace/core`, such as `"route/tcp_zerocopy_route.h"`.

```sh
python3 build.py userspace
python3 build.py test --native
python3 build.py lint
```

The NDK build produces `build/native/lsprivilege` with zero warnings and zero `clang-tidy` findings. For attack-path changes, compare disassembly and verify on a real device (see `AGENTS.md`):

```sh
python3 tools/cmp_disasm.py <baseline> build/native/lsprivilege
```
