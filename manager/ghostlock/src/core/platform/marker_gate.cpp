#include "platform/marker_gate.hpp"

#include "platform/fs.hpp"
#include "platform/io.hpp"
#include "platform/poll.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <random>
#include <thread>
#include <unistd.h>

namespace lsprivilege::platform {
    namespace {
        constexpr std::size_t kTokenHexLength = 16;

        [[nodiscard]] std::string format_token(std::uint64_t token) {
            constexpr char kHex[] = "0123456789abcdef";
            std::string text(kTokenHexLength, '0');
            for (unsigned int index = 0; index < 16U; ++index) {
                const unsigned int shift = (15U - index) * 4U;
                text[index] = kHex[static_cast<std::size_t>(
                        (token >> shift) & 0xFU)];
            }
            return text;
        }

        [[nodiscard]] std::string slashed_base(std::string_view base) {
            std::string result(base);
            while (result.size() > 1 && result.back() == '/') {
                result.pop_back();
            }
            if (result.back() != '/') result.push_back('/');
            return result;
        }

        [[nodiscard]] MarkerGateError write_entry_file(
                const std::string &path, std::string_view contents) noexcept {
            const int32_t fd = ::open(path.c_str(),
                                      O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                                      0700);
            if (fd < 0) return MarkerGateError::SetupScriptFailed;
            const std::span<const std::byte> bytes(
                    reinterpret_cast<const std::byte *>(contents.data()),
                    contents.size());
            if (!write_all(fd, bytes).has_value()) {
                (void) ::close(fd);
                const auto removed = remove_file_if_exists(path.c_str());
                (void) removed;
                return MarkerGateError::SetupScriptFailed;
            }
            if (::close(fd) != 0) {
                const auto removed = remove_file_if_exists(path.c_str());
                (void) removed;
                return MarkerGateError::SetupScriptFailed;
            }
            return MarkerGateError::Ok;
        }
    } // namespace

    std::expected<MarkerGate, MarkerGateError> MarkerGate::setup(
        const MarkerGateSpec &spec) {
        std::random_device device;
        std::uint64_t seed =
                (static_cast<std::uint64_t>(device()) << 32U) ^
                static_cast<std::uint64_t>(device());
        seed ^= static_cast<std::uint64_t>(
                std::chrono::steady_clock::now().time_since_epoch().count());
        std::mt19937_64 generator(seed);
        std::array<std::uint64_t, kMarkerGateMaxSetupAttempts> tokens{};
        for (std::uint64_t &token : tokens) {
            token = generator();
        }
        return setup_with_tokens(spec, tokens);
    }

    std::expected<MarkerGate, MarkerGateError> MarkerGate::setup_with_tokens(
        const MarkerGateSpec &spec, std::span<const std::uint64_t> tokens) {
        if (spec.directory_base.empty() ||
            spec.directory_base.find('\0') != std::string_view::npos) {
            return std::unexpected(MarkerGateError::InvalidDirectoryBase);
        }
        if (spec.auxiliary_base.empty() ||
            spec.auxiliary_base.find('\0') != std::string_view::npos) {
            return std::unexpected(MarkerGateError::InvalidAuxiliaryBase);
        }
        std::string prefix = slashed_base(spec.directory_base);
        prefix.append(spec.directory_prefix.data(),
                      spec.directory_prefix.size());
        const std::string auxiliary_base = slashed_base(spec.auxiliary_base);

        const std::string probe_dir =
                prefix + std::string(kTokenHexLength, '0');
        const std::string probe_entry = probe_dir + "/" +
                                        std::string(spec.entry_filename);
        if (probe_dir.size() >= spec.path_capacity ||
            probe_entry.size() >= spec.path_capacity) {
            return std::unexpected(MarkerGateError::PathTooLong);
        }
        if (tokens.empty()) {
            return std::unexpected(MarkerGateError::SetupTokenExhausted);
        }

        const std::size_t attempts =
                std::min(tokens.size(), kMarkerGateMaxSetupAttempts);
        for (std::size_t attempt = 0; attempt < attempts; ++attempt) {
            const std::string token_hex = format_token(tokens[attempt]);
            std::string gate_dir = prefix + token_hex;
            const auto directory = create_directory_exclusive(
                    gate_dir.c_str(), 0700);
            if (!directory.has_value()) {
                if (directory.error().code.value() == EEXIST) continue;
                return std::unexpected(
                        MarkerGateError::SetupDirectoryFailed);
            }
            std::string entry_path = gate_dir + "/" +
                                     std::string(spec.entry_filename);
            const MarkerGateError entry_status =
                    write_entry_file(entry_path, spec.entry_contents);
            if (entry_status != MarkerGateError::Ok) {
                const auto removed =
                        remove_directory_if_exists(gate_dir.c_str());
                (void) removed;
                return std::unexpected(entry_status);
            }
            std::string auxiliary_path = auxiliary_base;
            auxiliary_path.append(spec.directory_prefix.data(),
                                  spec.directory_prefix.size());
            auxiliary_path += token_hex;
            auxiliary_path.append(spec.auxiliary_suffix.data(),
                                  spec.auxiliary_suffix.size());
            MarkerGate gate;
            gate.gate_dir_ = std::move(gate_dir);
            gate.entry_path_ = std::move(entry_path);
            gate.ready_path_ = gate.gate_dir_ + "/ready";
            gate.go_path_ = gate.gate_dir_ + "/go";
            gate.cancel_path_ = gate.gate_dir_ + "/cancel";
            gate.dispatched_path_ = gate.gate_dir_ + "/dispatched";
            gate.auxiliary_path_ = std::move(auxiliary_path);
            return gate;
        }
        return std::unexpected(MarkerGateError::SetupTokenExhausted);
    }

    MarkerGateError MarkerGate::wait_for_path(
        const std::string &path, std::uint32_t timeout_ms) const noexcept {
        if (!setup_complete()) return MarkerGateError::NotSetup;
        const PollOutcome outcome = poll_until(timeout_ms, 10, [&] {
            const auto state = path_state(path.c_str());
            if (!state.has_value()) return PollProbe::Error;
            return *state == PathState::Present ? PollProbe::Ready
                                                : PollProbe::Retry;
        });
        switch (outcome) {
            case PollOutcome::Ready:
                return MarkerGateError::Ok;
            case PollOutcome::TimedOut:
                return MarkerGateError::WaitTimedOut;
            case PollOutcome::Error:
                return MarkerGateError::WaitFailed;
        }
        return MarkerGateError::WaitFailed;
    }

    MarkerGateError MarkerGate::wait_ready(
        std::uint32_t timeout_ms) const noexcept {
        return wait_for_path(ready_path_, timeout_ms);
    }

    MarkerGateError MarkerGate::wait_dispatched(
        std::uint32_t timeout_ms) const noexcept {
        return wait_for_path(dispatched_path_, timeout_ms);
    }

    MarkerGateError MarkerGate::signal_go() const noexcept {
        if (!setup_complete()) return MarkerGateError::NotSetup;
        if (create_marker(go_path_.c_str()).has_value()) {
            return MarkerGateError::Ok;
        }
        return MarkerGateError::MarkerCreateFailed;
    }

    MarkerGateError MarkerGate::cancel() const noexcept {
        if (!setup_complete()) return MarkerGateError::NotSetup;
        if (!create_marker(cancel_path_.c_str()).has_value()) {
            return MarkerGateError::MarkerCreateFailed;
        }
        return signal_go();
    }

    MarkerGateError MarkerGate::cleanup() const noexcept {
        if (!setup_complete()) return MarkerGateError::NotSetup;
        bool ok = true;
        const std::array<const std::string *, 6> files{
                &ready_path_, &go_path_, &cancel_path_,
                &dispatched_path_, &entry_path_, &auxiliary_path_};
        for (const std::string *path : files) {
            if (!remove_file_if_exists(path->c_str()).has_value()) ok = false;
        }
        if (!remove_directory_if_exists(gate_dir_.c_str()).has_value()) {
            ok = false;
        }
        return ok ? MarkerGateError::Ok : MarkerGateError::CleanupFailed;
    }
} // namespace lsprivilege::platform
