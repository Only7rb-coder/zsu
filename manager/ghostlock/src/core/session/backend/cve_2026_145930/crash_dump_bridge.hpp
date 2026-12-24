#ifndef LSPRIVILEGE_CRASH_DUMP_BRIDGE_HPP
#define LSPRIVILEGE_CRASH_DUMP_BRIDGE_HPP

#include "session/backend/cve_2026_145930/page_access.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace lsprivilege::session::backend::dirtywrap {
    /* Borrowed PageAccess adapter that stages ranges of one target path through
     * an external crash-dump helper process. Paths are copied into bounded
     * setup-time storage and never allocated or modified by the hooks. Hooks
     * validate inputs, format argv on the stack, and use the link-time
     * crash-dump runner seam without logging or virtual dispatch. */
    class CrashDumpBridge final {
    public:
        static constexpr std::size_t kMaxPathLength = 4096;
        static constexpr std::uint32_t kDefaultTimeoutMs = 2000;

        explicit CrashDumpBridge(
            std::string_view helper_path, std::string_view target_path,
            std::uint32_t timeout_ms = kDefaultTimeoutMs) noexcept;

        CrashDumpBridge(const CrashDumpBridge &) = delete;
        CrashDumpBridge &operator=(const CrashDumpBridge &) = delete;
        CrashDumpBridge(CrashDumpBridge &&) = delete;
        CrashDumpBridge &operator=(CrashDumpBridge &&) = delete;

        [[nodiscard]] bool valid() const noexcept { return path_error_ == 0; }

        [[nodiscard]] std::uint32_t timeout_ms() const noexcept {
            return timeout_ms_;
        }

        /* Borrowed access; context is this and must outlive every use. */
        [[nodiscard]] PageAccess access() noexcept;

        [[nodiscard]] static std::int64_t stage_exact(
            void *context, std::uint64_t file_offset,
            std::int32_t pipe_write_fd, std::size_t length) noexcept;

        [[nodiscard]] static std::int64_t read_at(
            void *context, void *buffer, std::size_t length,
            std::uint64_t file_offset) noexcept;

    private:
        static std::int32_t copy_path(
            std::array<char, kMaxPathLength> &destination,
            std::string_view source) noexcept;

        [[nodiscard]] std::int32_t validate_request(
            std::uint64_t file_offset, std::size_t length) const noexcept;

        [[nodiscard]] std::int64_t stage_exact_impl(
            std::uint64_t file_offset, std::int32_t pipe_write_fd,
            std::size_t length) noexcept;

        [[nodiscard]] std::int64_t read_at_impl(
            void *buffer, std::size_t length,
            std::uint64_t file_offset) noexcept;

        std::array<char, kMaxPathLength> helper_path_{};
        std::array<char, kMaxPathLength> target_path_{};
        std::uint32_t timeout_ms_ = 0;
        std::int32_t path_error_ = 0;
    };
} // namespace lsprivilege::session::backend::dirtywrap

#endif
