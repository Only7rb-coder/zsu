#ifndef LSPRIVILEGE_PATCH_TRANSACTION_HPP
#define LSPRIVILEGE_PATCH_TRANSACTION_HPP

#include "session/backend/cve_2026_145930/ktls_page_cache_writer.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace lsprivilege::session::backend::dirtywrap {
    using RegionId = std::uint32_t;
    inline constexpr RegionId kInvalidRegionId =
            std::numeric_limits<RegionId>::max();

    enum class PatchError : std::uint8_t {
        Ok = 0,
        InvalidRegion,
        Overlap,
        SnapshotReadFailed,
        SnapshotShortRead,
        RegionNotFound,
        SizeMismatch,
        ExpectedReadFailed,
        ExpectedShortRead,
        StaleExpected,
        NotPrepared,
        WriterCleanFailure,
        WriterIndeterminate,
    };

    struct RegisterResult final {
        RegionId id = kInvalidRegionId;
        PatchError error = PatchError::Ok;
        std::int32_t error_number = 0;

        [[nodiscard]] constexpr bool ok() const noexcept {
            return error == PatchError::Ok;
        }
    };

    struct PatchResult final {
        PatchError error = PatchError::Ok;
        std::int32_t error_number = 0;
        WriterStep writer_step = WriterStep::None;

        [[nodiscard]] constexpr bool ok() const noexcept {
            return error == PatchError::Ok;
        }
    };

    struct DisarmResult final {
        std::uint32_t restored = 0;
        std::uint32_t skipped = 0;
        std::vector<RegionId> dirty_regions{};

        [[nodiscard]] bool clean() const noexcept {
            return dirty_regions.empty();
        }
    };

    /* Reversible patch transaction over KtlsPageCacheWriter for direct fds or
     * custom PageAccess targets.
     *
     * Target fds and custom access contexts are borrowed: the caller keeps
     * them valid for the whole transaction lifetime and the transaction never
     * closes or frees them. Regions are snapshotted when registered, and
     * registration, snapshots, expected-current checks, patches, restores,
     * and disarm read-back all use the region's PageAccess. Overlap is checked
     * per target identity: direct regions collide by fd, custom regions collide
     * by borrowed context and hook pair (supplied fds are ignored), and direct
     * and custom regions never collide with each other. patch() only invokes
     * the writer after the current bytes match the caller's expected state;
     * disarm() restores regions in reverse patch order and verifies every
     * outcome by reading the original bytes back. destroy() closes the
     * writer-owned resources only after disarm() has been explicitly attempted
     * and every patched region has been proven original. If any region is
     * still dirty or unknown, destroy() refuses and keeps the writer available
     * for another disarm() retry. The destructor still closes writer-owned fds
     * when the transaction is destroyed, but that is not a substitute for
     * calling disarm() and reporting its result. */
    class PatchTransaction final {
    public:
        PatchTransaction() noexcept = default;

        ~PatchTransaction() noexcept = default;

        PatchTransaction(const PatchTransaction &) = delete;

        PatchTransaction &operator=(const PatchTransaction &) = delete;

        PatchTransaction(PatchTransaction &&) = delete;

        PatchTransaction &operator=(PatchTransaction &&) = delete;

        [[nodiscard]] std::int32_t prepare() noexcept;

        [[nodiscard]] bool prepared() const noexcept;

        /* Borrow target_fd and access, snapshot [offset, offset + length), and
         * return a stable region id. With the default direct access target_fd
         * must be readable; with custom access target_fd may be -1 and all I/O
         * for the region goes through access. The access value and its context
         * are borrowed for the whole transaction lifetime. Allocation happens
         * here; patch/disarm writer attempts do not allocate. */
        [[nodiscard]] RegisterResult register_region(
                std::int32_t target_fd, std::uint64_t offset,
                std::uint64_t length,
                PageAccess access = PageAccess::direct());

        /* Verify the region still holds expected_current, then replace it with
         * replacement. The original registration snapshot is retained. */
        [[nodiscard]] PatchResult patch(
            RegionId region, std::span<const std::byte> expected_current,
            std::span<const std::byte> replacement) noexcept;

        /* Read-only view of the registration snapshot; empty for an unknown id. */
        [[nodiscard]] std::span<const std::byte> original_bytes(
            RegionId region) const noexcept;

        /* Restore changed regions to their original snapshots in strict reverse
         * patch order. Read-back alone determines whether each region is clean.
         * Idempotent for already-clean regions. */
        [[nodiscard]] DisarmResult disarm();

        /* Returns true and releases writer-owned fds once disarm() was called
         * and every patched region is proven original; returns false without
         * releasing anything otherwise. */
        [[nodiscard]] bool destroy() noexcept;

    private:
        struct Region final {
            std::int32_t target_fd = -1;
            std::uint64_t offset = 0;
            std::uint64_t length = 0;
            std::vector<std::byte> original{};
            PageAccess access = PageAccess::direct();
        };

        enum class CompareOutcome : std::uint8_t {
            Match = 0,
            Mismatch,
            ReadError,
            ShortRead,
        };

        struct CompareResult final {
            CompareOutcome outcome = CompareOutcome::ReadError;
            std::int32_t error_number = 0;
        };

        [[nodiscard]] static CompareResult compare_bytes(
            const PageAccess &access, std::int32_t target_fd,
            std::uint64_t offset,
            std::span<const std::byte> expected) noexcept;

        [[nodiscard]] bool overlaps(const PageAccess &access,
                                    std::int32_t target_fd,
                                    std::uint64_t offset,
                                    std::uint64_t length) const noexcept;

        void touch_patch_order(RegionId region) noexcept;

        KtlsPageCacheWriter writer_{};
        std::vector<Region> regions_{};
        std::vector<RegionId> patch_order_{};
        bool disarm_attempted_ = false;
    };
} // namespace lsprivilege::session::backend::dirtywrap

#endif
