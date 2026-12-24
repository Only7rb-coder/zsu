/* Host behavior test for the cold-path deadline poll: first probe precedes
 * the timeout check, retries stop at the deadline, and probe errors win. */

#include "../platform/poll.hpp"

#include <cassert>
#include <cstdint>
#include <cstdio>

using namespace lsprivilege;

int32_t main(void) {
    std::int32_t calls = 0;
    auto outcome = platform::poll_until(0, 10, [&] {
        ++calls;
        return platform::PollProbe::Ready;
    });
    assert(outcome == platform::PollOutcome::Ready && calls == 1);

    calls = 0;
    outcome = platform::poll_until(1000, 1, [&] {
        ++calls;
        return calls < 3 ? platform::PollProbe::Retry
                         : platform::PollProbe::Ready;
    });
    assert(outcome == platform::PollOutcome::Ready && calls == 3);

    calls = 0;
    outcome = platform::poll_until(30, 5, [&] {
        ++calls;
        return platform::PollProbe::Retry;
    });
    assert(outcome == platform::PollOutcome::TimedOut && calls >= 1);

    calls = 0;
    outcome = platform::poll_until(0, 5, [&] {
        ++calls;
        return platform::PollProbe::Retry;
    });
    assert(outcome == platform::PollOutcome::TimedOut && calls == 1);

    calls = 0;
    outcome = platform::poll_until(1000, 5, [&] {
        ++calls;
        return platform::PollProbe::Error;
    });
    assert(outcome == platform::PollOutcome::Error && calls == 1);

    puts("poll_test: ok");
    return 0;
}
