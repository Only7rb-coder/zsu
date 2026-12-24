#include "session/backend/cve_2026_145930/patch_transaction.hpp"

#include "session/backend/cve_2026_145930/ktls_platform.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <limits>

namespace lsprivilege::session::backend::dirtywrap {
    namespace {
        constexpr std::size_t kIoBlockLength = 256;
        constexpr std::uint64_t kMaxFileOffset = static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max());

        [[nodiscard]] std::int32_t current_errno_or(
            std::int32_t fallback) noexcept {
            const std::int32_t value = errno;
            return value != 0 ? value : fallback;
        }

        enum class IoOutcome : std::uint8_t {
            Ok = 0,
            ReadFailed,
            ShortRead,
        };

        struct IoResult final {
            IoOutcome outcome = IoOutcome::ReadFailed;
            std::int32_t error_number = 0;
        };

        [[nodiscard]] IoResult read_exact(
            const PageAccess &access, std::int32_t target_fd,
            std::uint64_t offset, std::span<std::byte> destination) noexcept {
            std::size_t got = 0;
            while (got < destination.size()) {
                const std::uint64_t position =
                        offset + static_cast<std::uint64_t>(got);
                const std::int64_t read = page_access::read_at(
                        access, target_fd, destination.data() + got,
                        destination.size() - got, position);
                if (read < 0) {
                    if (errno == EINTR) continue;
                    return {IoOutcome::ReadFailed, current_errno_or(EIO)};
                }
                if (read == 0) return {IoOutcome::ShortRead, EIO};
                got += static_cast<std::size_t>(read);
            }
            return {IoOutcome::Ok, 0};
        }
    } // namespace

    std::int32_t PatchTransaction::prepare() noexcept {
        return writer_.prepare();
    }

    bool PatchTransaction::prepared() const noexcept {
        return writer_.prepared();
    }

    bool PatchTransaction::overlaps(const PageAccess &access,
                                    std::int32_t target_fd,
                                    std::uint64_t offset,
                                    std::uint64_t length) const noexcept {
        for (const Region &region : regions_) {
            if (!region.access.same_target(access, region.target_fd,
                                           target_fd)) {
                continue;
            }
            if (offset < region.offset + region.length &&
                region.offset < offset + length) {
                return true;
            }
        }
        return false;
    }

    RegisterResult PatchTransaction::register_region(std::int32_t target_fd,
                                                     std::uint64_t offset,
                                                     std::uint64_t length,
                                                     PageAccess access) {
        if (!access.valid()) {
            return {kInvalidRegionId, PatchError::InvalidRegion, EINVAL};
        }
        if (access.is_direct() && target_fd < 0) {
            return {kInvalidRegionId, PatchError::InvalidRegion, EBADF};
        }
        if (length == 0) {
            return {kInvalidRegionId, PatchError::InvalidRegion, EINVAL};
        }
        if (offset > kMaxFileOffset || length > kMaxFileOffset ||
            offset > kMaxFileOffset - length ||
            length > static_cast<std::uint64_t>(
                             std::numeric_limits<std::size_t>::max())) {
            return {kInvalidRegionId, PatchError::InvalidRegion, EOVERFLOW};
        }
        if (overlaps(access, target_fd, offset, length)) {
            return {kInvalidRegionId, PatchError::Overlap, EEXIST};
        }
        if (regions_.size() >=
            static_cast<std::size_t>(kInvalidRegionId)) {
            return {kInvalidRegionId, PatchError::InvalidRegion, ENOSPC};
        }

        const std::size_t byte_length = static_cast<std::size_t>(length);
        Region region;
        region.target_fd = target_fd;
        region.offset = offset;
        region.length = length;
        region.access = access;
        region.original.resize(byte_length);

        std::size_t copied = 0;
        while (copied < byte_length) {
            const std::size_t chunk =
                    std::min(kIoBlockLength, byte_length - copied);
            std::array<std::byte, kIoBlockLength> buffer{};
            const IoResult read = read_exact(
                    access, target_fd,
                    offset + static_cast<std::uint64_t>(copied),
                    std::span<std::byte>(buffer.data(), chunk));
            if (read.outcome != IoOutcome::Ok) {
                return {kInvalidRegionId,
                        read.outcome == IoOutcome::ShortRead
                                ? PatchError::SnapshotShortRead
                                : PatchError::SnapshotReadFailed,
                        read.error_number};
            }
            std::memcpy(region.original.data() + copied, buffer.data(), chunk);
            copied += chunk;
        }

        const RegionId id = static_cast<RegionId>(regions_.size());
        regions_.push_back(std::move(region));
        if (patch_order_.capacity() < regions_.capacity()) {
            patch_order_.reserve(regions_.capacity());
        }
        return {id, PatchError::Ok, 0};
    }

    PatchTransaction::CompareResult PatchTransaction::compare_bytes(
        const PageAccess &access, std::int32_t target_fd,
        std::uint64_t offset,
        std::span<const std::byte> expected) noexcept {
        std::size_t compared = 0;
        while (compared < expected.size()) {
            const std::size_t chunk =
                    std::min(kIoBlockLength, expected.size() - compared);
            std::array<std::byte, kIoBlockLength> buffer{};
            const IoResult read = read_exact(
                    access, target_fd,
                    offset + static_cast<std::uint64_t>(compared),
                    std::span<std::byte>(buffer.data(), chunk));
            if (read.outcome == IoOutcome::ReadFailed) {
                return {CompareOutcome::ReadError, read.error_number};
            }
            if (read.outcome == IoOutcome::ShortRead) {
                return {CompareOutcome::ShortRead, read.error_number};
            }
            if (std::memcmp(buffer.data(), expected.data() + compared,
                            chunk) != 0) {
                return {CompareOutcome::Mismatch, 0};
            }
            compared += chunk;
        }
        return {CompareOutcome::Match, 0};
    }

    void PatchTransaction::touch_patch_order(RegionId region) noexcept {
        /* patch_order_ is pre-reserved to regions_.capacity() at registration
         * and holds unique IDs, so erase/push_back never reallocates here. */
        const auto found =
                std::find(patch_order_.begin(), patch_order_.end(), region);
        if (found != patch_order_.end()) patch_order_.erase(found);
        patch_order_.push_back(region);
    }

    PatchResult PatchTransaction::patch(
        RegionId region_id, std::span<const std::byte> expected_current,
        std::span<const std::byte> replacement) noexcept {
        if (static_cast<std::size_t>(region_id) >= regions_.size()) {
            return {PatchError::RegionNotFound, EINVAL, WriterStep::None};
        }
        Region &region = regions_[region_id];
        if (expected_current.size() != region.original.size() ||
            replacement.size() != region.original.size()) {
            return {PatchError::SizeMismatch, EINVAL, WriterStep::None};
        }
        if (!writer_.prepared()) {
            return {PatchError::NotPrepared, 0, WriterStep::NotPrepared};
        }

        const CompareResult current = compare_bytes(
                region.access, region.target_fd, region.offset,
                expected_current);
        if (current.outcome == CompareOutcome::Mismatch) {
            return {PatchError::StaleExpected, 0, WriterStep::None};
        }
        if (current.outcome == CompareOutcome::ReadError) {
            return {PatchError::ExpectedReadFailed, current.error_number,
                    WriterStep::None};
        }
        if (current.outcome == CompareOutcome::ShortRead) {
            return {PatchError::ExpectedShortRead, current.error_number,
                    WriterStep::None};
        }

        const WriteResult result = writer_.write(
                {region.target_fd, region.offset, replacement,
                 region.access});
        touch_patch_order(region_id);
        if (result.completed()) {
            return {PatchError::Ok, 0, WriterStep::None};
        }
        if (result.clean_failure()) {
            return {PatchError::WriterCleanFailure, result.error_number,
                    result.step};
        }
        return {PatchError::WriterIndeterminate, result.error_number,
                result.step};
    }

    std::span<const std::byte> PatchTransaction::original_bytes(
        RegionId region_id) const noexcept {
        if (static_cast<std::size_t>(region_id) >= regions_.size()) {
            return {};
        }
        return std::span<const std::byte>(regions_[region_id].original.data(),
                                          regions_[region_id].original.size());
    }

    DisarmResult PatchTransaction::disarm() {
        disarm_attempted_ = true;
        DisarmResult result;
        std::size_t index = patch_order_.size();
        while (index > 0) {
            --index;
            const RegionId id = patch_order_[index];
            Region &region = regions_[id];
            const CompareResult current = compare_bytes(
                    region.access, region.target_fd, region.offset,
                    region.original);
            if (current.outcome == CompareOutcome::Match) {
                ++result.skipped;
                patch_order_.erase(
                        patch_order_.begin() +
                        static_cast<std::ptrdiff_t>(index));
                continue;
            }

            (void) writer_.write(
                    {region.target_fd, region.offset, region.original,
                     region.access});
            const CompareResult after = compare_bytes(
                    region.access, region.target_fd, region.offset,
                    region.original);
            if (after.outcome == CompareOutcome::Match) {
                ++result.restored;
                patch_order_.erase(
                        patch_order_.begin() +
                        static_cast<std::ptrdiff_t>(index));
            } else {
                result.dirty_regions.push_back(id);
            }
        }
        return result;
    }

    bool PatchTransaction::destroy() noexcept {
        if (!disarm_attempted_ || !patch_order_.empty()) return false;
        writer_.destroy();
        return true;
    }
} // namespace lsprivilege::session::backend::dirtywrap
