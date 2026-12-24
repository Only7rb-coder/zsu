#include "session/backend/cve_2026_145930/crash_dump_bridge.hpp"

#include "platform/proc.hpp"
#include "session/backend/cve_2026_145930/crash_dump_runner.hpp"
#include "session/backend/cve_2026_145930/ktls_platform.hpp"
#include "support/path.hpp"

#include <cerrno>
#include <charconv>
#include <limits>
#include <system_error>

namespace lsprivilege::session::backend::dirtywrap {
    namespace {
        constexpr std::size_t kNumberBufferLength = 24;

        struct HelperArguments final {
            char offset_text[kNumberBufferLength]{};
            char length_text[kNumberBufferLength]{};
            char mode_text[2]{};
        };

        [[nodiscard]] std::int32_t current_errno_or(
            std::int32_t fallback) noexcept {
            const std::int32_t value = errno;
            return value != 0 ? value : fallback;
        }

        [[nodiscard]] bool format_decimal(
            std::uint64_t value, char *buffer, std::size_t capacity) noexcept {
            const auto result =
                    std::to_chars(buffer, buffer + capacity - 1, value);
            if (result.ec != std::errc{}) return false;
            *result.ptr = '\0';
            return true;
        }

        [[nodiscard]] bool prepare_arguments(
            std::uint64_t file_offset, std::size_t length, char mode,
            HelperArguments &arguments) noexcept {
            if (!format_decimal(file_offset, arguments.offset_text,
                                sizeof(arguments.offset_text)) ||
                !format_decimal(static_cast<std::uint64_t>(length),
                                arguments.length_text,
                                sizeof(arguments.length_text))) {
                return false;
            }
            arguments.mode_text[0] = mode;
            arguments.mode_text[1] = '\0';
            return true;
        }
    } // namespace

    CrashDumpBridge::CrashDumpBridge(
        std::string_view helper_path, std::string_view target_path,
        std::uint32_t timeout_ms) noexcept : timeout_ms_(timeout_ms) {
        path_error_ = copy_path(helper_path_, helper_path);
        if (path_error_ == 0) {
            path_error_ = copy_path(target_path_, target_path);
        }
    }

    std::int32_t CrashDumpBridge::copy_path(
        std::array<char, kMaxPathLength> &destination,
        std::string_view source) noexcept {
        const auto result = support::copy_path(
                std::span<char>(destination.data(), destination.size()),
                source);
        if (result.has_value()) return 0;
        return result.error() == support::PathError::TooLong ? ENAMETOOLONG
                                                             : EINVAL;
    }

    std::int32_t CrashDumpBridge::validate_request(
        std::uint64_t file_offset, std::size_t length) const noexcept {
        if (path_error_ != 0) return path_error_;
        if (length == 0) return EINVAL;
        constexpr std::uint64_t kMaxOffset =
                static_cast<std::uint64_t>(
                        std::numeric_limits<std::int64_t>::max());
        if (file_offset > kMaxOffset) return EOVERFLOW;
        if (static_cast<std::uint64_t>(length) > kMaxOffset) {
            return EOVERFLOW;
        }
        return 0;
    }

    PageAccess CrashDumpBridge::access() noexcept {
        return PageAccess{this, &CrashDumpBridge::stage_exact,
                          &CrashDumpBridge::read_at};
    }

    std::int64_t CrashDumpBridge::stage_exact(
        void *context, std::uint64_t file_offset,
        std::int32_t pipe_write_fd, std::size_t length) noexcept {
        if (context == nullptr) {
            errno = EINVAL;
            return -1;
        }
        return static_cast<CrashDumpBridge *>(context)->stage_exact_impl(
                file_offset, pipe_write_fd, length);
    }

    std::int64_t CrashDumpBridge::read_at(
        void *context, void *buffer, std::size_t length,
        std::uint64_t file_offset) noexcept {
        if (context == nullptr) {
            errno = EINVAL;
            return -1;
        }
        return static_cast<CrashDumpBridge *>(context)->read_at_impl(
                buffer, length, file_offset);
    }

    std::int64_t CrashDumpBridge::stage_exact_impl(
        std::uint64_t file_offset, std::int32_t pipe_write_fd,
        std::size_t length) noexcept {
        std::int32_t error = validate_request(file_offset, length);
        if (error != 0) {
            errno = error;
            return -1;
        }
        if (pipe_write_fd < 0) {
            errno = EBADF;
            return -1;
        }
        HelperArguments arguments{};
        if (!prepare_arguments(file_offset, length, 's', arguments)) {
            errno = EOVERFLOW;
            return -1;
        }
        char *argv[6] = {
                helper_path_.data(),
                arguments.offset_text,
                target_path_.data(),
                arguments.length_text,
                arguments.mode_text,
                nullptr,
        };
        std::int64_t child = 0;
        if (crash_dump_runner::spawn_helper(argv, pipe_write_fd, child) != 0) {
            error = current_errno_or(EIO);
            errno = error;
            return -1;
        }
        if (lsprivilege::platform::wait_child_zero(child, timeout_ms_) != 0) {
            error = current_errno_or(EIO);
            errno = error;
            return -1;
        }
        return static_cast<std::int64_t>(length);
    }

    std::int64_t CrashDumpBridge::read_at_impl(
        void *buffer, std::size_t length,
        std::uint64_t file_offset) noexcept {
        std::int32_t error = validate_request(file_offset, length);
        if (error != 0) {
            errno = error;
            return -1;
        }
        if (buffer == nullptr) {
            errno = EINVAL;
            return -1;
        }
        HelperArguments arguments{};
        if (!prepare_arguments(file_offset, length, 'r', arguments)) {
            errno = EOVERFLOW;
            return -1;
        }
        char *argv[6] = {
                helper_path_.data(),
                arguments.offset_text,
                target_path_.data(),
                arguments.length_text,
                arguments.mode_text,
                nullptr,
        };
        std::int32_t pipe_fds[2] = {-1, -1};
        if (platform::create_pipe(pipe_fds) != 0) {
            error = current_errno_or(EIO);
            errno = error;
            return -1;
        }
        const std::int32_t read_fd = pipe_fds[0];
        const std::int32_t write_fd = pipe_fds[1];
        std::int64_t child = 0;
        if (crash_dump_runner::spawn_helper(argv, write_fd, child) != 0) {
            error = current_errno_or(EIO);
            platform::close_fd(write_fd);
            platform::close_fd(read_fd);
            errno = error;
            return -1;
        }
        platform::close_fd(write_fd);

        /* Reap before draining so a hung helper cannot block read_bytes past
         * the timeout. This bounds stdout to pipe capacity; the current
         * <=256-byte verification/readback use fits, larger fails with timeout. */
        const std::int32_t wait_result =
                lsprivilege::platform::wait_child_zero(child, timeout_ms_);
        if (wait_result != 0) {
            const std::int32_t wait_error = current_errno_or(EIO);
            platform::close_fd(read_fd);
            errno = wait_error != 0 ? wait_error : EIO;
            return -1;
        }

        std::size_t total = 0;
        std::int32_t read_error = 0;
        auto *bytes = static_cast<std::byte *>(buffer);
        while (total < length) {
            const std::int64_t received = platform::read_bytes(
                    read_fd, bytes + total, length - total);
            if (received > 0) {
                const std::size_t count = static_cast<std::size_t>(received);
                if (count > length - total) {
                    read_error = EIO;
                    break;
                }
                total += count;
                continue;
            }
            if (received == 0) break;
            error = current_errno_or(EIO);
            if (error == EINTR) continue;
            read_error = error;
            break;
        }
        platform::close_fd(read_fd);
        if (read_error != 0) {
            errno = read_error;
            return -1;
        }
        return static_cast<std::int64_t>(total);
    }
} // namespace lsprivilege::session::backend::dirtywrap
