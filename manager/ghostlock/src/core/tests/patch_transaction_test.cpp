/* Host tests for the reversible direct-fd patch transaction. Production
 * transaction and writer logic are compiled unchanged against the shared
 * scripted platform fake. */

#include "ktls_platform_fake.hpp"

#include "session/backend/cve_2026_145930/patch_transaction.hpp"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <span>
#include <utility>
#include <vector>

using namespace lsprivilege::session::backend::dirtywrap;
using namespace lsprivilege::session::backend::dirtywrap::test_fake;

namespace {
    constexpr std::uint64_t kMaxInt64 =
            static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max());

    std::vector<std::byte> uniform_bytes(std::size_t length,
                                         unsigned char value) {
        return std::vector<std::byte>(length, static_cast<std::byte>(value));
    }

    void place_bytes(std::size_t offset,
                     std::span<const std::byte> bytes) {
        std::copy(bytes.begin(), bytes.end(),
                  fake().file.begin() +
                          static_cast<std::ptrdiff_t>(offset));
    }

    std::vector<std::int64_t> file_splices_since(std::size_t begin) {
        std::vector<std::int64_t> offsets;
        for (std::size_t i = begin; i < fake().splices.size(); ++i) {
            const SpliceCall &call = fake().splices[i];
            if (call.op == Op::SpliceFileToPipe) {
                offsets.push_back(call.offset);
            }
        }
        return offsets;
    }

    void fail_create_pipe_budget() {
        for (std::uint32_t i = 0; i < kDefaultAttemptBudget; ++i) {
            fail_next(Op::CreatePipe, EMFILE);
        }
    }

    void test_registration_validation_and_overlaps() {
        reset_fake(4096, 256, 0x5A);
        PatchTransaction tx;

        RegisterResult result = tx.register_region(-1, 0, 16);
        assert(!result.ok());
        assert(result.error == PatchError::InvalidRegion);
        assert(result.error_number == EBADF);
        assert(result.id == kInvalidRegionId);

        result = tx.register_region(kTargetFd, 0, 0);
        assert(!result.ok());
        assert(result.error == PatchError::InvalidRegion);
        assert(result.error_number == EINVAL);

        result = tx.register_region(
                kTargetFd, std::numeric_limits<std::uint64_t>::max(), 1);
        assert(!result.ok());
        assert(result.error == PatchError::InvalidRegion);
        assert(result.error_number == EOVERFLOW);

        result = tx.register_region(
                kTargetFd, 0, std::numeric_limits<std::uint64_t>::max());
        assert(!result.ok());
        assert(result.error == PatchError::InvalidRegion);
        assert(result.error_number == EOVERFLOW);

        result = tx.register_region(kTargetFd, kMaxInt64 - 4, 8);
        assert(!result.ok());
        assert(result.error == PatchError::InvalidRegion);
        assert(result.error_number == EOVERFLOW);

        assert(fake().verify_read_calls == 0);
        assert(fake().splices.empty());

        /* Snapshot that ends before the requested length is rejected. */
        reset_fake(4096, 32, 0x22);
        PatchTransaction short_tx;
        result = short_tx.register_region(kTargetFd, 20, 16);
        assert(!result.ok());
        assert(result.error == PatchError::SnapshotShortRead);
        assert(result.error_number == EIO);
        assert(result.id == kInvalidRegionId);

        result = short_tx.register_region(kTargetFd, 32, 1);
        assert(!result.ok());
        assert(result.error == PatchError::SnapshotShortRead);

        /* Snapshot read failure preserves the error. */
        reset_fake(4096, 64, 0x33);
        fail_next(Op::Pread, EIO);
        PatchTransaction read_tx;
        result = read_tx.register_region(kTargetFd, 0, 16);
        assert(!result.ok());
        assert(result.error == PatchError::SnapshotReadFailed);
        assert(result.error_number == EIO);
        assert(result.id == kInvalidRegionId);

        /* Non-overlapping regions on the same target are accepted; every
         * overlapping variant is rejected without another read. */
        reset_fake(4096, 256, 0x44);
        PatchTransaction overlap_tx;
        const RegisterResult base = overlap_tx.register_region(kTargetFd, 100, 20);
        assert(base.ok());
        assert(base.id == 0);

        const std::int32_t reads_before = fake().verify_read_calls;
        const std::pair<std::uint64_t, std::uint64_t> overlaps[] = {
                {100, 1}, {119, 2}, {90, 20}, {90, 100}, {105, 5}, {0, 200},
        };
        for (const auto &[offset, length] : overlaps) {
            const RegisterResult bad =
                    overlap_tx.register_region(kTargetFd, offset, length);
            assert(!bad.ok());
            assert(bad.error == PatchError::Overlap);
            assert(bad.error_number == EEXIST);
            assert(bad.id == kInvalidRegionId);
        }
        assert(fake().verify_read_calls == reads_before);

        const RegisterResult right = overlap_tx.register_region(kTargetFd, 120, 10);
        assert(right.ok());
        assert(right.id == 1);
        const RegisterResult left = overlap_tx.register_region(kTargetFd, 80, 20);
        assert(left.ok());
        assert(left.id == 2);
        const RegisterResult far_left = overlap_tx.register_region(kTargetFd, 0, 80);
        assert(far_left.ok());
        assert(far_left.id == 3);
        assert(!fake().protocol_violation);
    }

    void test_patch_success_and_idempotent_disarm() {
        reset_fake(4096, 1024, 0x11);
        constexpr std::size_t kOffset = 300;
        const std::vector<std::byte> original = make_payload(48, 9);
        place_bytes(kOffset, original);
        const std::vector<std::byte> replacement = make_payload(48, 11);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        assert(tx.prepared());
        const RegisterResult reg =
                tx.register_region(kTargetFd, kOffset, original.size());
        assert(reg.ok());
        assert(file_matches(fake(), kOffset, original));

        const PatchResult patched =
                tx.patch(reg.id, original, replacement);
        assert(patched.ok());
        assert(patched.error_number == 0);
        assert(patched.writer_step == WriterStep::None);
        assert(file_matches(fake(), kOffset, replacement));
        assert(fake().pipes_created == 1);
        assert(fake().records_flushed == 1);

        const std::size_t splices_before_disarm = fake().splices.size();
        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 1);
        assert(disarmed.skipped == 0);
        assert(disarmed.dirty_regions.empty());
        assert(file_matches(fake(), kOffset, original));
        const std::vector<std::int64_t> restore_splices =
                file_splices_since(splices_before_disarm);
        assert(restore_splices.size() == 1);
        assert(restore_splices[0] == static_cast<std::int64_t>(kOffset));
        assert(fake().open_fds.size() == 4);

        const std::size_t splices_after_disarm = fake().splices.size();
        const DisarmResult second = tx.disarm();
        assert(second.clean());
        assert(second.restored == 0);
        assert(second.skipped == 0);
        assert(second.dirty_regions.empty());
        assert(fake().splices.size() == splices_after_disarm);

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_stale_expected_and_patch_validation() {
        reset_fake(4096, 512, 0x00);
        constexpr std::size_t kOffset = 64;
        const std::vector<std::byte> original = make_payload(16, 4);
        place_bytes(kOffset, original);
        const std::vector<std::byte> replacement = make_payload(16, 5);

        PatchTransaction tx;
        const RegisterResult reg =
                tx.register_region(kTargetFd, kOffset, original.size());
        assert(reg.ok());

        PatchResult result = tx.patch(reg.id, original, replacement);
        assert(!result.ok());
        assert(result.error == PatchError::NotPrepared);
        assert(result.writer_step == WriterStep::NotPrepared);
        assert(fake().pipes_created == 0);
        assert(fake().splices.empty());

        assert(tx.prepare() == 0);

        result = tx.patch(reg.id + 10, original, replacement);
        assert(!result.ok());
        assert(result.error == PatchError::RegionNotFound);
        assert(result.error_number == EINVAL);

        const std::span<const std::byte> short_expected(original.data(), 8);
        result = tx.patch(reg.id, short_expected, replacement);
        assert(!result.ok());
        assert(result.error == PatchError::SizeMismatch);
        assert(result.error_number == EINVAL);

        const std::span<const std::byte> short_replacement(replacement.data(), 8);
        result = tx.patch(reg.id, original, short_replacement);
        assert(!result.ok());
        assert(result.error == PatchError::SizeMismatch);

        fail_next(Op::Pread, EIO);
        result = tx.patch(reg.id, original, replacement);
        assert(!result.ok());
        assert(result.error == PatchError::ExpectedReadFailed);
        assert(result.error_number == EIO);
        assert(fake().pipes_created == 0);

        fake().file.resize(kOffset + 8);
        result = tx.patch(reg.id, original, replacement);
        assert(!result.ok());
        assert(result.error == PatchError::ExpectedShortRead);
        assert(result.error_number == EIO);
        assert(fake().pipes_created == 0);
        assert(!file_matches(fake(), kOffset, replacement));

        /* Restore the complete file, then make the current bytes stale. */
        fake().file.assign(512, std::byte{0});
        place_bytes(kOffset, original);
        fake().file[kOffset + 3] ^= std::byte{0xFF};
        result = tx.patch(reg.id, original, replacement);
        assert(!result.ok());
        assert(result.error == PatchError::StaleExpected);
        assert(result.error_number == 0);
        assert(fake().pipes_created == 0);
        assert(fake().splices.empty());
        assert(!file_matches(fake(), kOffset, replacement));

        fake().file[kOffset + 3] ^= std::byte{0xFF};
        result = tx.patch(reg.id, original, replacement);
        assert(result.ok());
        assert(file_matches(fake(), kOffset, replacement));

        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 1);
        assert(disarmed.skipped == 0);
        assert(file_matches(fake(), kOffset, original));

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_original_bytes_accessor() {
        reset_fake(4096, 512, 0x00);
        constexpr std::size_t kOffset = 80;
        const std::vector<std::byte> original = make_payload(32, 17);
        place_bytes(kOffset, original);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        const RegisterResult reg =
                tx.register_region(kTargetFd, kOffset, original.size());
        assert(reg.ok());

        const std::span<const std::byte> snapshot =
                tx.original_bytes(reg.id);
        assert(snapshot.size() == original.size());
        assert(std::equal(snapshot.begin(), snapshot.end(),
                          original.begin(), original.end()));

        const std::int32_t reads_before = fake().verify_read_calls;
        assert(tx.original_bytes(reg.id + 1).empty());
        assert(tx.original_bytes(kInvalidRegionId).empty());
        assert(fake().verify_read_calls == reads_before);

        const std::vector<std::byte> replacement = make_payload(32, 18);
        assert(tx.patch(reg.id, snapshot, replacement).ok());
        assert(file_matches(fake(), kOffset, replacement));

        const std::span<const std::byte> retained =
                tx.original_bytes(reg.id);
        assert(retained.size() == original.size());
        assert(std::equal(retained.begin(), retained.end(),
                          original.begin(), original.end()));

        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 1);
        assert(file_matches(fake(), kOffset, original));
        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_multiple_regions_restore_in_reverse_patch_order() {
        reset_fake(4096, 2048, 0x55);
        const std::vector<std::byte> original = uniform_bytes(32, 0x55);
        const std::vector<std::byte> replacement_a = make_payload(32, 1);
        const std::vector<std::byte> replacement_b = make_payload(32, 2);
        const std::vector<std::byte> replacement_c = make_payload(32, 3);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        const RegisterResult a = tx.register_region(kTargetFd, 100, 32);
        const RegisterResult b = tx.register_region(kTargetFd, 200, 32);
        const RegisterResult c = tx.register_region(kTargetFd, 300, 32);
        assert(a.ok() && b.ok() && c.ok());

        assert(tx.patch(a.id, original, replacement_a).ok());
        assert(tx.patch(b.id, original, replacement_b).ok());
        assert(tx.patch(c.id, original, replacement_c).ok());
        assert(file_matches(fake(), 100, replacement_a));
        assert(file_matches(fake(), 200, replacement_b));
        assert(file_matches(fake(), 300, replacement_c));

        const std::size_t splices_before_disarm = fake().splices.size();
        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 3);
        assert(disarmed.skipped == 0);
        assert(disarmed.dirty_regions.empty());

        const std::vector<std::int64_t> restore_splices =
                file_splices_since(splices_before_disarm);
        assert(restore_splices.size() == 3);
        assert(restore_splices[0] == 300);
        assert(restore_splices[1] == 200);
        assert(restore_splices[2] == 100);
        assert(file_matches(fake(), 100, original));
        assert(file_matches(fake(), 200, original));
        assert(file_matches(fake(), 300, original));

        const std::size_t splices_after_disarm = fake().splices.size();
        const DisarmResult second = tx.disarm();
        assert(second.clean());
        assert(second.restored == 0);
        assert(second.skipped == 0);
        assert(fake().splices.size() == splices_after_disarm);

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_repeated_patch_restores_original_and_reorders() {
        reset_fake(4096, 1024, 0x00);
        constexpr std::size_t kOffsetA = 64;
        constexpr std::size_t kOffsetB = 256;
        const std::vector<std::byte> original_a = make_payload(24, 1);
        const std::vector<std::byte> original_b = make_payload(24, 2);
        place_bytes(kOffsetA, original_a);
        place_bytes(kOffsetB, original_b);
        const std::vector<std::byte> middle_a = make_payload(24, 3);
        const std::vector<std::byte> final_a = make_payload(24, 4);
        const std::vector<std::byte> replacement_b = make_payload(24, 5);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        const RegisterResult a =
                tx.register_region(kTargetFd, kOffsetA, 24);
        const RegisterResult b =
                tx.register_region(kTargetFd, kOffsetB, 24);
        assert(a.ok() && b.ok());

        assert(tx.patch(a.id, original_a, middle_a).ok());
        assert(tx.patch(b.id, original_b, replacement_b).ok());
        assert(tx.patch(a.id, middle_a, final_a).ok());
        assert(file_matches(fake(), kOffsetA, final_a));
        assert(file_matches(fake(), kOffsetB, replacement_b));

        const std::size_t splices_before_disarm = fake().splices.size();
        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 2);
        assert(disarmed.skipped == 0);

        const std::vector<std::int64_t> restore_splices =
                file_splices_since(splices_before_disarm);
        assert(restore_splices.size() == 2);
        assert(restore_splices[0] == static_cast<std::int64_t>(kOffsetA));
        assert(restore_splices[1] == static_cast<std::int64_t>(kOffsetB));
        /* The original snapshot is restored, not the intermediate patch. */
        assert(file_matches(fake(), kOffsetA, original_a));
        assert(!file_matches(fake(), kOffsetA, middle_a));
        assert(file_matches(fake(), kOffsetB, original_b));

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_writer_clean_failure_and_unnecessary_restore() {
        reset_fake(4096, 1024, 0x44);
        constexpr std::size_t kOffset = 128;
        const std::vector<std::byte> original = uniform_bytes(16, 0x44);
        const std::vector<std::byte> replacement = make_payload(16, 6);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        const RegisterResult reg =
                tx.register_region(kTargetFd, kOffset, 16);
        assert(reg.ok());

        fail_create_pipe_budget();
        PatchResult result = tx.patch(reg.id, original, replacement);
        assert(!result.ok());
        assert(result.error == PatchError::WriterCleanFailure);
        assert(result.error_number == EMFILE);
        assert(result.writer_step == WriterStep::Pipe);
        assert(fake().pipes_created == 0);
        assert(file_matches(fake(), kOffset, original));

        const std::size_t splices_before_disarm = fake().splices.size();
        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 0);
        assert(disarmed.skipped == 1);
        assert(disarmed.dirty_regions.empty());
        assert(fake().splices.size() == splices_before_disarm);
        assert(file_matches(fake(), kOffset, original));

        /* A successful patch that leaves the original bytes in place is still
         * tracked, but disarm skips the unnecessary restore write. */
        result = tx.patch(reg.id, original, original);
        assert(result.ok());
        assert(file_matches(fake(), kOffset, original));
        const std::size_t splices_after_patch = fake().splices.size();
        const DisarmResult noop = tx.disarm();
        assert(noop.clean());
        assert(noop.restored == 0);
        assert(noop.skipped == 1);
        assert(fake().splices.size() == splices_after_patch);

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_partial_corruption_is_restored_after_indeterminate_patch() {
        reset_fake(4096, 1024, 0x00);
        constexpr std::size_t kOffset = 160;
        const std::vector<std::byte> original = make_payload(40, 7);
        const std::vector<std::byte> replacement = make_payload(40, 8);
        place_bytes(kOffset, original);
        fake().corrupt_offset = static_cast<std::int64_t>(kOffset + 17);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        const RegisterResult reg =
                tx.register_region(kTargetFd, kOffset, 40);
        assert(reg.ok());
        const PatchResult result = tx.patch(reg.id, original, replacement);
        assert(!result.ok());
        assert(result.error == PatchError::WriterIndeterminate);
        assert(result.writer_step == WriterStep::VerifyMismatch);
        assert(result.error_number == 0);
        assert(!file_matches(fake(), kOffset, replacement));
        assert(!file_matches(fake(), kOffset, original));

        fake().corrupt_offset = -1;
        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 1);
        assert(disarmed.skipped == 0);
        assert(file_matches(fake(), kOffset, original));

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_restore_failure_continues_and_retries() {
        reset_fake(4096, 2048, 0x66);
        const std::vector<std::byte> original = uniform_bytes(16, 0x66);
        const std::vector<std::byte> replacement_a = make_payload(16, 1);
        const std::vector<std::byte> replacement_b = make_payload(16, 2);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        const RegisterResult a = tx.register_region(kTargetFd, 100, 16);
        const RegisterResult b = tx.register_region(kTargetFd, 200, 16);
        assert(a.ok() && b.ok());
        assert(tx.patch(a.id, original, replacement_a).ok());
        assert(tx.patch(b.id, original, replacement_b).ok());

        fail_create_pipe_budget();
        const DisarmResult first = tx.disarm();
        assert(!first.clean());
        assert(first.restored == 1);
        assert(first.skipped == 0);
        assert(first.dirty_regions.size() == 1);
        assert(first.dirty_regions[0] == b.id);
        assert(file_matches(fake(), 100, original));
        assert(file_matches(fake(), 200, replacement_b));

        /* A dirty region blocks destroy() and keeps writer resources alive for
         * the retry below. */
        assert(!tx.destroy());
        assert(tx.prepared());
        assert(fake().open_fds.size() == 4);

        const std::size_t splices_before_retry = fake().splices.size();
        const DisarmResult second = tx.disarm();
        assert(second.clean());
        assert(second.restored == 1);
        assert(second.skipped == 0);
        assert(second.dirty_regions.empty());
        assert(file_matches(fake(), 100, original));
        assert(file_matches(fake(), 200, original));
        const std::vector<std::int64_t> retry_splices =
                file_splices_since(splices_before_retry);
        assert(retry_splices.size() == 1);
        assert(retry_splices[0] == 200);

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_readback_proves_clean_after_writer_error() {
        reset_fake(4096, 1024, 0x12);
        constexpr std::size_t kOffset = 96;
        const std::vector<std::byte> original = uniform_bytes(32, 0x12);
        const std::vector<std::byte> replacement = make_payload(32, 9);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        const RegisterResult reg =
                tx.register_region(kTargetFd, kOffset, 32);
        assert(reg.ok());
        assert(tx.patch(reg.id, original, replacement).ok());
        assert(file_matches(fake(), kOffset, replacement));

        /* Drain fails after the restore record was flushed; the original bytes
         * are already on disk, so read-back decides the region is clean. */
        fail_next(Op::RecvNonblock, EIO);
        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 1);
        assert(disarmed.skipped == 0);
        assert(disarmed.dirty_regions.empty());
        assert(file_matches(fake(), kOffset, original));

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* A failed pre-check and a failed restore write still report clean
         * when read-back proves the bytes are original. */
        reset_fake(4096, 1024, 0x00);
        constexpr std::size_t kOffset2 = 192;
        const std::vector<std::byte> original2 = make_payload(32, 10);
        place_bytes(kOffset2, original2);
        PatchTransaction tx2;
        assert(tx2.prepare() == 0);
        const RegisterResult reg2 =
                tx2.register_region(kTargetFd, kOffset2, 32);
        assert(reg2.ok());
        /* Patch with identical bytes so the region is tracked while the file
         * still holds the original snapshot. */
        assert(tx2.patch(reg2.id, original2, original2).ok());
        fail_next(Op::Pread, EIO);
        fail_next(Op::SendTlsFlush, EPIPE);
        const DisarmResult proven = tx2.disarm();
        assert(proven.clean());
        assert(proven.restored == 1);
        assert(proven.skipped == 0);
        assert(proven.dirty_regions.empty());
        assert(file_matches(fake(), kOffset2, original2));

        assert(tx2.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_fd_ownership_and_destroy_gate() {
        reset_fake(4096, 512, 0x00);
        constexpr std::size_t kOffset = 128;
        const std::vector<std::byte> original = uniform_bytes(16, 0x00);
        const std::vector<std::byte> replacement = make_payload(16, 3);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        assert(fake().open_fds.size() == 4);
        const RegisterResult reg =
                tx.register_region(kTargetFd, kOffset, 16);
        assert(reg.ok());
        assert(tx.patch(reg.id, original, replacement).ok());

        /* destroy() before disarm() is refused and releases nothing. */
        assert(!tx.destroy());
        assert(fake().open_fds.size() == 4);

        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 1);
        assert(file_matches(fake(), kOffset, original));
        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        for (const std::int32_t fd : fake().closed_fds) {
            assert(fd != kTargetFd);
        }
        assert(!fake().protocol_violation);

        /* The destructor may close writer-owned fds but cannot report disarm. */
        reset_fake(4096, 512, 0x22);
        {
            PatchTransaction scoped;
            assert(scoped.prepare() == 0);
            const RegisterResult scoped_reg =
                    scoped.register_region(kTargetFd, kOffset, 16);
            assert(scoped_reg.ok());
            assert(fake().open_fds.size() == 4);
            /* No disarm() and no destroy() in this scope. */
        }
        assert(fake().open_fds.empty());
        assert(fake().closed_fds.size() == 5);
        assert(!fake().double_close);
        for (const std::int32_t fd : fake().closed_fds) {
            assert(fd != kTargetFd);
        }
        assert(!fake().protocol_violation);
    }

    constexpr std::size_t kAccessTraceCapacity = 32;

    struct TransactionAccessState final {
        std::int32_t target_fd = kTargetFd;
        std::size_t stage_calls = 0;
        std::size_t read_calls = 0;
        std::size_t stage_fail_remaining = 0;
        std::int32_t stage_error = EIO;
        std::size_t read_fail_after =
                std::numeric_limits<std::size_t>::max();
        std::int32_t read_error = EIO;
        std::size_t read_cap = 0;
        std::uint64_t stage_offsets[kAccessTraceCapacity]{};
        std::size_t stage_lengths[kAccessTraceCapacity]{};
        std::uint64_t read_offsets[kAccessTraceCapacity]{};
        std::size_t read_lengths[kAccessTraceCapacity]{};
        std::int64_t read_results[kAccessTraceCapacity]{};
    };

    std::int64_t transaction_stage(void *context, std::uint64_t file_offset,
                                   std::int32_t pipe_write_fd,
                                   std::size_t length) noexcept {
        auto *state = static_cast<TransactionAccessState *>(context);
        const std::size_t slot = state->stage_calls++;
        if (slot < kAccessTraceCapacity) {
            state->stage_offsets[slot] = file_offset;
            state->stage_lengths[slot] = length;
        }
        if (state->stage_fail_remaining > 0) {
            --state->stage_fail_remaining;
            errno = state->stage_error;
            return -1;
        }
        std::int64_t offset = static_cast<std::int64_t>(file_offset);
        return platform::splice_bytes(state->target_fd, &offset,
                                      pipe_write_fd, nullptr, length, false);
    }

    std::int64_t transaction_read(void *context, void *buffer,
                                  std::size_t length,
                                  std::uint64_t file_offset) noexcept {
        auto *state = static_cast<TransactionAccessState *>(context);
        const std::size_t slot = state->read_calls++;
        if (slot < kAccessTraceCapacity) {
            state->read_offsets[slot] = file_offset;
            state->read_lengths[slot] = length;
        }
        if (slot >= state->read_fail_after) {
            errno = state->read_error;
            if (slot < kAccessTraceCapacity) {
                state->read_results[slot] = -1;
            }
            return -1;
        }
        const std::size_t wanted =
                state->read_cap != 0 ? std::min(length, state->read_cap)
                                     : length;
        const std::int64_t result = platform::pread_bytes(
                state->target_fd, buffer, wanted,
                static_cast<std::int64_t>(file_offset));
        if (slot < kAccessTraceCapacity) {
            state->read_results[slot] = result;
        }
        return result;
    }

    void test_custom_access_registration_and_overlap_identity() {
        reset_fake(4096, 512, 0x3C);
        PatchTransaction tx;
        TransactionAccessState a;
        TransactionAccessState b;
        const PageAccess access_a{&a, &transaction_stage, &transaction_read};
        const PageAccess access_b{&b, &transaction_stage, &transaction_read};

        /* Partial custom access is rejected before any read. */
        PageAccess partial{};
        partial.context = &a;
        partial.stage_exact = &transaction_stage;
        RegisterResult result = tx.register_region(-1, 100, 20, partial);
        assert(!result.ok());
        assert(result.error == PatchError::InvalidRegion);
        assert(result.error_number == EINVAL);
        assert(result.id == kInvalidRegionId);

        partial = PageAccess{};
        partial.context = &a;
        partial.read_at = &transaction_read;
        result = tx.register_region(-1, 100, 20, partial);
        assert(!result.ok());
        assert(result.error == PatchError::InvalidRegion);
        assert(result.error_number == EINVAL);
        assert(a.read_calls == 0);
        assert(b.read_calls == 0);
        assert(fake().verify_read_calls == 0);

        /* Custom access needs no real target fd and snapshots through read_at. */
        result = tx.register_region(-1, 100, 20, access_a);
        assert(result.ok());
        assert(result.id == 0);
        assert(a.read_calls == 1);
        assert(a.read_offsets[0] == 100);
        assert(a.read_lengths[0] == 20);
        assert(a.read_results[0] == 20);

        /* The same context collides even when the supplied fd differs. */
        RegisterResult overlap = tx.register_region(-1, 105, 5, access_a);
        assert(!overlap.ok());
        assert(overlap.error == PatchError::Overlap);
        assert(overlap.error_number == EEXIST);
        assert(overlap.id == kInvalidRegionId);
        assert(a.read_calls == 1);

        overlap = tx.register_region(777, 100, 20, access_a);
        assert(!overlap.ok());
        assert(overlap.error == PatchError::Overlap);
        assert(overlap.error_number == EEXIST);
        assert(a.read_calls == 1);

        /* A different context is a different target at the same range/fd. */
        result = tx.register_region(-1, 100, 20, access_b);
        assert(result.ok());
        assert(result.id == 1);
        assert(b.read_calls == 1);
        assert(b.read_offsets[0] == 100);
        assert(b.read_lengths[0] == 20);

        /* Adjacent region in the same custom context is accepted. */
        result = tx.register_region(-1, 120, 10, access_a);
        assert(result.ok());
        assert(result.id == 2);
        assert(a.read_calls == 2);
        assert(a.read_offsets[1] == 120);
        assert(a.read_lengths[1] == 10);

        /* Direct access with the same range is a distinct target identity. */
        result = tx.register_region(kTargetFd, 100, 20);
        assert(result.ok());
        assert(result.id == 3);
        assert(fake().verify_read_calls == 4);

        /* Direct overlap on the same fd is still rejected without another
         * read. */
        overlap = tx.register_region(kTargetFd, 110, 20);
        assert(!overlap.ok());
        assert(overlap.error == PatchError::Overlap);
        assert(overlap.error_number == EEXIST);
        assert(fake().verify_read_calls == 4);

        /* Direct access with fd < 0 remains invalid. */
        result = tx.register_region(-1, 400, 4);
        assert(!result.ok());
        assert(result.error == PatchError::InvalidRegion);
        assert(result.error_number == EBADF);
        assert(!fake().protocol_violation);
    }

    void test_custom_access_routes_full_transaction() {
        reset_fake(4096, 1024, 0x11);
        constexpr std::size_t kOffset = 300;
        const std::vector<std::byte> original = make_payload(48, 9);
        place_bytes(kOffset, original);
        const std::vector<std::byte> replacement = make_payload(48, 11);
        TransactionAccessState state;
        const PageAccess access{&state, &transaction_stage, &transaction_read};

        const std::int32_t owned_fd = allocate_fd(fake());
        assert(fake().open_fds.contains(owned_fd));

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        assert(fake().open_fds.size() == 5);
        const RegisterResult reg =
                tx.register_region(-1, kOffset, original.size(), access);
        assert(reg.ok());
        assert(reg.id == 0);
        assert(state.read_calls == 1);
        assert(state.read_offsets[0] == kOffset);
        assert(state.read_lengths[0] == 48);
        assert(state.read_results[0] == 48);
        assert(state.stage_calls == 0);

        const PatchResult patched = tx.patch(reg.id, original, replacement);
        assert(patched.ok());
        assert(patched.error_number == 0);
        assert(patched.writer_step == WriterStep::None);
        assert(file_matches(fake(), kOffset, replacement));
        assert(state.read_calls == 3);
        assert(state.read_offsets[1] == kOffset);
        assert(state.read_lengths[1] == 48);
        assert(state.read_offsets[2] == kOffset);
        assert(state.read_lengths[2] == 48);
        assert(state.stage_calls == 1);
        assert(state.stage_offsets[0] == kOffset);
        assert(state.stage_lengths[0] == 48);
        assert(fake().pipes_created == 1);
        assert(fake().records_flushed == 1);

        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 1);
        assert(disarmed.skipped == 0);
        assert(disarmed.dirty_regions.empty());
        assert(file_matches(fake(), kOffset, original));
        assert(state.read_calls == 6);
        assert(state.stage_calls == 2);
        assert(state.stage_offsets[1] == kOffset);
        assert(state.stage_lengths[1] == 48);
        assert(fake().pipes_created == 2);
        assert(fake().records_flushed == 2);

        const std::size_t reads_after_disarm = state.read_calls;
        const std::size_t stages_after_disarm = state.stage_calls;
        const DisarmResult second = tx.disarm();
        assert(second.clean());
        assert(second.restored == 0);
        assert(second.skipped == 0);
        assert(state.read_calls == reads_after_disarm);
        assert(state.stage_calls == stages_after_disarm);
        assert(file_matches(fake(), kOffset, original));

        assert(tx.destroy());
        assert(fake().open_fds.size() == 1);
        assert(fake().open_fds.contains(owned_fd));
        for (const std::int32_t fd : fake().closed_fds) {
            assert(fd != owned_fd);
        }
        assert(tx.destroy());
        assert(fake().open_fds.size() == 1);
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_custom_access_short_reads_are_looped() {
        reset_fake(4096, 512, 0x00);
        constexpr std::size_t kOffset = 50;
        const std::vector<std::byte> original = make_payload(30, 2);
        const std::vector<std::byte> replacement = make_payload(30, 3);
        place_bytes(kOffset, original);
        TransactionAccessState state;
        state.read_cap = 7;
        const PageAccess access{&state, &transaction_stage, &transaction_read};

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        const RegisterResult reg =
                tx.register_region(-1, kOffset, original.size(), access);
        assert(reg.ok());
        assert(state.read_calls == 5);
        assert(state.read_results[0] == 7);
        assert(state.read_results[1] == 7);
        assert(state.read_results[2] == 7);
        assert(state.read_results[3] == 7);
        assert(state.read_results[4] == 2);
        assert(state.read_offsets[0] == 50);
        assert(state.read_offsets[1] == 57);
        assert(state.read_offsets[2] == 64);
        assert(state.read_offsets[3] == 71);
        assert(state.read_offsets[4] == 78);
        assert(state.read_lengths[0] == 30);
        assert(state.read_lengths[1] == 23);
        assert(state.read_lengths[4] == 2);

        const PatchResult patched = tx.patch(reg.id, original, replacement);
        assert(patched.ok());
        assert(file_matches(fake(), kOffset, replacement));
        assert(state.stage_calls == 1);
        assert(state.stage_offsets[0] == kOffset);
        assert(state.stage_lengths[0] == 30);
        assert(state.read_calls == 15);

        const DisarmResult disarmed = tx.disarm();
        assert(disarmed.clean());
        assert(disarmed.restored == 1);
        assert(disarmed.skipped == 0);
        assert(file_matches(fake(), kOffset, original));
        assert(state.stage_calls == 2);
        assert(state.read_calls == 30);

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_custom_access_clean_and_indeterminate_failures() {
        /* Persistent staging failure is a clean writer failure and leaves the
         * region clean for disarm. */
        reset_fake(4096, 1024, 0x44);
        constexpr std::size_t kOffset = 128;
        const std::vector<std::byte> original = uniform_bytes(16, 0x44);
        const std::vector<std::byte> replacement = make_payload(16, 6);
        TransactionAccessState clean_state;
        clean_state.stage_fail_remaining = 1000;
        clean_state.stage_error = EBUSY;
        const PageAccess clean_access{&clean_state, &transaction_stage,
                                      &transaction_read};
        PatchTransaction clean_tx;
        assert(clean_tx.prepare() == 0);
        const RegisterResult clean_reg =
                clean_tx.register_region(-1, kOffset, 16, clean_access);
        assert(clean_reg.ok());
        const PatchResult clean_patch =
                clean_tx.patch(clean_reg.id, original, replacement);
        assert(!clean_patch.ok());
        assert(clean_patch.error == PatchError::WriterCleanFailure);
        assert(clean_patch.error_number == EBUSY);
        assert(clean_patch.writer_step == WriterStep::TargetToPipe);
        assert(clean_state.stage_calls ==
               static_cast<std::size_t>(kDefaultAttemptBudget));
        assert(fake().records_flushed == 0);
        assert(file_matches(fake(), kOffset, original));

        const DisarmResult clean_disarm = clean_tx.disarm();
        assert(clean_disarm.clean());
        assert(clean_disarm.restored == 0);
        assert(clean_disarm.skipped == 1);
        assert(clean_state.stage_calls ==
               static_cast<std::size_t>(kDefaultAttemptBudget));
        assert(clean_tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* A custom read failure during post-write verification is
         * indeterminate; a later disarm restores through the same access. */
        reset_fake(4096, 1024, 0x00);
        constexpr std::size_t kOffset2 = 96;
        const std::vector<std::byte> original2 = make_payload(32, 12);
        const std::vector<std::byte> replacement2 = make_payload(32, 13);
        place_bytes(kOffset2, original2);
        TransactionAccessState read_state;
        read_state.read_fail_after = 2;
        read_state.read_error = EIO;
        const PageAccess read_access{&read_state, &transaction_stage,
                                     &transaction_read};
        PatchTransaction read_tx;
        assert(read_tx.prepare() == 0);
        const RegisterResult read_reg =
                read_tx.register_region(-1, kOffset2, 32, read_access);
        assert(read_reg.ok());
        const PatchResult read_patch =
                read_tx.patch(read_reg.id, original2, replacement2);
        assert(!read_patch.ok());
        assert(read_patch.error == PatchError::WriterIndeterminate);
        assert(read_patch.writer_step == WriterStep::VerifyRead);
        assert(read_patch.error_number == EIO);
        assert(read_state.read_calls == 3);
        assert(read_state.stage_calls == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), kOffset2, replacement2));
        assert(read_state.read_results[0] == 32);
        assert(read_state.read_results[1] == 32);
        assert(read_state.read_results[2] == -1);

        read_state.read_fail_after = std::numeric_limits<std::size_t>::max();
        const DisarmResult read_disarm = read_tx.disarm();
        assert(read_disarm.clean());
        assert(read_disarm.restored == 1);
        assert(read_disarm.skipped == 0);
        assert(file_matches(fake(), kOffset2, original2));
        assert(read_state.stage_calls == 2);
        assert(read_state.stage_offsets[1] == kOffset2);
        assert(read_state.read_calls == 6);
        assert(read_tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* Custom verification mismatch after a corrupted flush is
         * indeterminate and disarm restores the original bytes. */
        reset_fake(4096, 1024, 0x00);
        constexpr std::size_t kOffset3 = 160;
        const std::vector<std::byte> original3 = make_payload(40, 7);
        const std::vector<std::byte> replacement3 = make_payload(40, 8);
        place_bytes(kOffset3, original3);
        fake().corrupt_offset = static_cast<std::int64_t>(kOffset3 + 17);
        TransactionAccessState mismatch_state;
        const PageAccess mismatch_access{&mismatch_state, &transaction_stage,
                                         &transaction_read};
        PatchTransaction mismatch_tx;
        assert(mismatch_tx.prepare() == 0);
        const RegisterResult mismatch_reg =
                mismatch_tx.register_region(-1, kOffset3, 40,
                                            mismatch_access);
        assert(mismatch_reg.ok());
        const PatchResult mismatch_patch =
                mismatch_tx.patch(mismatch_reg.id, original3, replacement3);
        assert(!mismatch_patch.ok());
        assert(mismatch_patch.error == PatchError::WriterIndeterminate);
        assert(mismatch_patch.writer_step == WriterStep::VerifyMismatch);
        assert(mismatch_patch.error_number == 0);
        assert(mismatch_state.stage_calls == 1);
        assert(!file_matches(fake(), kOffset3, original3));
        assert(!file_matches(fake(), kOffset3, replacement3));

        fake().corrupt_offset = -1;
        const DisarmResult mismatch_disarm = mismatch_tx.disarm();
        assert(mismatch_disarm.clean());
        assert(mismatch_disarm.restored == 1);
        assert(mismatch_disarm.skipped == 0);
        assert(file_matches(fake(), kOffset3, original3));
        assert(mismatch_state.stage_calls == 2);
        assert(mismatch_tx.destroy());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }
} // namespace

int main() {
    test_registration_validation_and_overlaps();
    test_patch_success_and_idempotent_disarm();
    test_stale_expected_and_patch_validation();
    test_original_bytes_accessor();
    test_multiple_regions_restore_in_reverse_patch_order();
    test_repeated_patch_restores_original_and_reorders();
    test_writer_clean_failure_and_unnecessary_restore();
    test_partial_corruption_is_restored_after_indeterminate_patch();
    test_restore_failure_continues_and_retries();
    test_readback_proves_clean_after_writer_error();
    test_fd_ownership_and_destroy_gate();
    test_custom_access_registration_and_overlap_identity();
    test_custom_access_routes_full_transaction();
    test_custom_access_short_reads_are_looped();
    test_custom_access_clean_and_indeterminate_failures();
    std::puts("patch_transaction_test: ok");
    return 0;
}
