#ifndef LSPRIVILEGE_PLATFORM_POLL_HPP
#define LSPRIVILEGE_PLATFORM_POLL_HPP

#include <chrono>
#include <cstdint>
#include <thread>

namespace lsprivilege::platform {
    enum class PollProbe : std::uint8_t {
        Ready,
        Retry,
        Error,
    };

    enum class PollOutcome : std::uint8_t {
        Ready,
        TimedOut,
        Error,
    };

    /* Cold-path deadline poll. The first probe runs before any timeout check
     * (a zero timeout still observes an already-ready condition), and the
     * final sleep is clamped to the remaining deadline. */
    template<typename Probe>
    PollOutcome poll_until(std::uint32_t timeout_ms, std::uint32_t interval_ms,
                           Probe &&probe) {
        using clock = std::chrono::steady_clock;
        const auto deadline =
                clock::now() + std::chrono::milliseconds(timeout_ms);
        for (;;) {
            const PollProbe step = probe();
            if (step == PollProbe::Ready) return PollOutcome::Ready;
            if (step == PollProbe::Error) return PollOutcome::Error;
            const auto now = clock::now();
            if (now >= deadline) return PollOutcome::TimedOut;
            auto remaining = deadline - now;
            const auto interval = std::chrono::milliseconds(interval_ms);
            if (remaining > interval) remaining = interval;
            std::this_thread::sleep_for(remaining);
        }
    }
} // namespace lsprivilege::platform

#endif
