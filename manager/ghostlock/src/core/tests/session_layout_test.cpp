/* Locks the ExploitSession field layout across the MarkerGate move: the
 * generic gate keeps the old UmhGate shape (seven std::string members), so the
 * attack-function stack offsets do not move. The numeric session values are
 * the host libstdc++ baseline recorded before the move; the shape assertions
 * are platform-independent. */

#include "../session/exploit_session.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

using lsprivilege::platform::MarkerGate;
using lsprivilege::session::ExploitSession;

static_assert(sizeof(MarkerGate) == 7 * sizeof(std::string));
static_assert(alignof(MarkerGate) == alignof(std::string));
static_assert(sizeof(std::optional<MarkerGate>) ==
              sizeof(MarkerGate) + alignof(MarkerGate));

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
static_assert(sizeof(ExploitSession) == 1912);
static_assert(offsetof(ExploitSession, umh_gate) == 1680);
static_assert(offsetof(ExploitSession, umh_gate) +
                      sizeof(std::optional<MarkerGate>) ==
              sizeof(ExploitSession));
#pragma GCC diagnostic pop

int32_t main(void) {
    std::puts("session_layout_test: ok");
    return 0;
}
