#ifndef LSPRIVILEGE_PAGE_ACCESS_HPP
#define LSPRIVILEGE_PAGE_ACCESS_HPP

#include "session/backend/cve_2026_145930/ktls_platform.hpp"

#include <cstddef>
#include <cstdint>

namespace lsprivilege::session::backend::dirtywrap {
    /* Non-virtual access seam for staging a target file range into a pipe and
     * reading a range back. The default-constructed value is the direct adapter
     * and uses the caller-supplied target fd with splice/pread. Custom access
     * sets both hooks; target_fd is then ignored and may be -1.
     *
     * The access value and its context are borrowed. The caller must keep the
     * context valid for every write() using the access and for the whole
     * PatchTransaction lifetime (registration through destroy). Neither the
     * writer nor the transaction owns, closes, or frees the context or any
     * resource it references. Hooks must not allocate, throw, or log.
     *
     * Hooks follow the platform seam return contract: a non-negative byte
     * count, or -1 with errno set. stage_exact performs one exact-length
     * file->pipe staging attempt with the same single-call semantics as a
     * direct splice (a short result is a failure, never looped). read_at may
     * return a short read; callers loop until the requested range is complete
     * or the hook fails or returns 0. */
    struct PageAccess final {
        using StageExactFn = std::int64_t (*)(
            void *context, std::uint64_t file_offset,
            std::int32_t pipe_write_fd, std::size_t length) noexcept;
        using ReadAtFn = std::int64_t (*)(
            void *context, void *buffer, std::size_t length,
            std::uint64_t file_offset) noexcept;

        void *context = nullptr;
        StageExactFn stage_exact = nullptr;
        ReadAtFn read_at = nullptr;

        [[nodiscard]] static constexpr PageAccess direct() noexcept {
            return PageAccess{};
        }

        [[nodiscard]] constexpr bool is_direct() const noexcept {
            return stage_exact == nullptr && read_at == nullptr;
        }

        [[nodiscard]] constexpr bool valid() const noexcept {
            return (stage_exact == nullptr) == (read_at == nullptr);
        }

        /* Direct access identifies targets by target fd. Custom access
         * identifies targets by borrowed context and hook pair; supplied fds
         * are ignored. Direct and custom access never identify the same
         * target. */
        [[nodiscard]] constexpr bool same_target(
            const PageAccess &other, std::int32_t self_fd,
            std::int32_t other_fd) const noexcept {
            if (!valid() || !other.valid()) return false;
            if (is_direct() || other.is_direct()) {
                return is_direct() && other.is_direct() &&
                       self_fd == other_fd;
            }
            return context == other.context &&
                   stage_exact == other.stage_exact &&
                   read_at == other.read_at;
        }
    };

    namespace page_access {
        [[nodiscard]] inline std::int64_t stage_exact(
            const PageAccess &access, std::int32_t direct_fd,
            std::uint64_t file_offset, std::int32_t pipe_write_fd,
            std::size_t length) noexcept {
            if (access.stage_exact != nullptr) {
                return access.stage_exact(access.context, file_offset,
                                          pipe_write_fd, length);
            }
            std::int64_t offset = static_cast<std::int64_t>(file_offset);
            return platform::splice_bytes(direct_fd, &offset, pipe_write_fd,
                                          nullptr, length, false);
        }

        [[nodiscard]] inline std::int64_t read_at(
            const PageAccess &access, std::int32_t direct_fd, void *buffer,
            std::size_t length, std::uint64_t file_offset) noexcept {
            if (access.read_at != nullptr) {
                return access.read_at(access.context, buffer, length,
                                      file_offset);
            }
            return platform::pread_bytes(
                direct_fd, buffer, length,
                static_cast<std::int64_t>(file_offset));
        }
    } // namespace page_access
} // namespace lsprivilege::session::backend::dirtywrap

#endif
