#ifndef LSPRIVILEGE_PLATFORM_MARKER_GATE_HPP
#define LSPRIVILEGE_PLATFORM_MARKER_GATE_HPP

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace lsprivilege::platform {
    inline constexpr std::size_t kMarkerGateMaxSetupAttempts = 32;

    enum class MarkerGateError : std::uint8_t {
        Ok = 0,
        NotSetup,
        InvalidDirectoryBase,
        InvalidAuxiliaryBase,
        PathTooLong,
        SetupTokenExhausted,
        SetupDirectoryFailed,
        SetupScriptFailed,
        WaitTimedOut,
        WaitFailed,
        MarkerCreateFailed,
        CleanupFailed,
    };

    /* Backend-owned protocol ingredients; the gate mechanism itself stays
     * protocol-agnostic. entry_* describes the executable dropped into the
     * gate directory (the DirtyWrap UMH forwarder script); auxiliary_* names
     * the one-shot mutex created by another privileged context. */
    struct MarkerGateSpec final {
        std::string_view directory_base;
        std::string_view directory_prefix;
        std::string_view auxiliary_base;
        std::string_view auxiliary_suffix;
        std::string_view entry_filename;
        std::string_view entry_contents;
        std::size_t path_capacity; /* includes the trailing NUL */
    };

    /* Filesystem gate between two privilege contexts. setup() claims a fresh
     * private directory under directory_base with an exclusive mkdir, retrying
     * bounded per-run random tokens on collisions, and writes the executable
     * entry file into it. The auxiliary path derives from the same token and
     * is removed by cleanup. The gate never spawns, waits for, or reaps the
     * peer process; setup/wait/marker failures are returned as error values.
     * The destructor intentionally does not delete files so callers report
     * cancel()/cleanup() failures explicitly. */
    class MarkerGate final {
    public:
        MarkerGate() = default;

        ~MarkerGate() = default;

        MarkerGate(const MarkerGate &) = delete;

        MarkerGate &operator=(const MarkerGate &) = delete;

        MarkerGate(MarkerGate &&) noexcept = default;

        MarkerGate &operator=(MarkerGate &&) noexcept = default;

        [[nodiscard]] static std::expected<MarkerGate, MarkerGateError> setup(
            const MarkerGateSpec &spec);

        /* Deterministic host-test seam for the same bounded exclusive setup
         * path; production callers use setup(spec). */
        [[nodiscard]] static std::expected<MarkerGate, MarkerGateError>
        setup_with_tokens(const MarkerGateSpec &spec,
                          std::span<const std::uint64_t> tokens);

        [[nodiscard]] MarkerGateError wait_ready(
            std::uint32_t timeout_ms) const noexcept;

        [[nodiscard]] MarkerGateError wait_dispatched(
            std::uint32_t timeout_ms) const noexcept;

        [[nodiscard]] MarkerGateError signal_go() const noexcept;

        [[nodiscard]] MarkerGateError cancel() const noexcept;

        [[nodiscard]] MarkerGateError cleanup() const noexcept;

        [[nodiscard]] const std::string &gate_dir() const noexcept {
            return gate_dir_;
        }

        [[nodiscard]] const std::string &entry_path() const noexcept {
            return entry_path_;
        }

        [[nodiscard]] const std::string &ready_path() const noexcept {
            return ready_path_;
        }

        [[nodiscard]] const std::string &go_path() const noexcept {
            return go_path_;
        }

        [[nodiscard]] const std::string &cancel_path() const noexcept {
            return cancel_path_;
        }

        [[nodiscard]] const std::string &dispatched_path() const noexcept {
            return dispatched_path_;
        }

        [[nodiscard]] const std::string &auxiliary_path() const noexcept {
            return auxiliary_path_;
        }

        [[nodiscard]] bool setup_complete() const noexcept {
            return !gate_dir_.empty();
        }

    private:
        [[nodiscard]] MarkerGateError wait_for_path(
            const std::string &path, std::uint32_t timeout_ms) const noexcept;

        std::string gate_dir_{};
        std::string entry_path_{};
        std::string ready_path_{};
        std::string go_path_{};
        std::string cancel_path_{};
        std::string dispatched_path_{};
        std::string auxiliary_path_{};
    };
} // namespace lsprivilege::platform

#endif
