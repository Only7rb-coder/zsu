/* Host test for the kTLS page-cache writer. Production writer logic is
 * compiled unchanged; the platform seam is replaced by the shared scripted
 * fakes that model loopback TCP/TLS, the Unix filler pair, pipes, and the
 * target file. */

#include "ktls_platform_fake.hpp"

#include "session/backend/cve_2026_145930/ktls_page_cache_writer.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

using namespace lsprivilege::session::backend::dirtywrap;
using namespace lsprivilege::session::backend::dirtywrap::test_fake;

namespace {
    void test_prepare_and_destroy_ownership() {
        reset_fake(16384);
        {
            KtlsPageCacheWriter writer;
            assert(writer.prepare() == 0);
            assert(writer.prepared());
            assert(writer.page_size() == 16384);
            assert(writer.last_step() == WriterStep::None);
            assert(writer.last_error() == 0);
            assert(writer.prepare() == 0);
            assert(fake().open_fds.size() == 4);
            assert(fake().tls_enabled == 1);
            assert(fake().unix_pairs_created == 1);
            assert(fake().closed_fds.size() == 1);
            assert(!fake().double_close);

            writer.destroy();
            assert(!writer.prepared());
            assert(writer.page_size() == 0);
            assert(fake().open_fds.empty());
            assert(fake().closed_fds.size() == 5);
            writer.destroy();
            assert(fake().closed_fds.size() == 5);
        }
        assert(fake().open_fds.empty());
        assert(!fake().double_close);

        reset_fake(8192);
        {
            KtlsPageCacheWriter writer;
            assert(writer.prepare() == 0);
            assert(fake().open_fds.size() == 4);
        }
        assert(fake().open_fds.empty());
        assert(fake().closed_fds.size() == 5);
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_prepare_partial_failures() {
        auto check_failure = [](WriterStep step, std::int32_t error) {
            KtlsPageCacheWriter writer;
            assert(writer.prepare() == -1);
            assert(!writer.prepared());
            assert(writer.page_size() == 0);
            assert(writer.last_step() == step);
            assert(writer.last_error() == error);
            assert(fake().open_fds.empty());
            assert(!fake().double_close);
        };

        reset_fake(4096);
        fail_next(Op::OpenTcp, EMFILE);
        check_failure(WriterStep::TcpSocket, EMFILE);
        assert(fake().opened_fds.empty());

        reset_fake(4096);
        normal_next(Op::OpenTcp);
        fail_next(Op::OpenTcp, EMFILE);
        check_failure(WriterStep::TcpSocket, EMFILE);
        assert(fake().opened_fds.size() == 1);
        assert(fake().closed_fds.size() == 1);

        reset_fake(4096);
        fail_next(Op::BindListen, EACCES);
        check_failure(WriterStep::BindListen, EACCES);
        assert(fake().opened_fds.size() == 1);
        assert(fake().closed_fds.size() == 1);

        reset_fake(4096);
        fail_next(Op::Connect, ECONNREFUSED);
        check_failure(WriterStep::Connect, ECONNREFUSED);
        assert(fake().opened_fds.size() == 2);
        assert(fake().closed_fds.size() == 2);

        reset_fake(4096);
        fail_next(Op::Accept, EMFILE);
        check_failure(WriterStep::Accept, EMFILE);
        assert(fake().opened_fds.size() == 2);
        assert(fake().closed_fds.size() == 2);

        reset_fake(4096);
        fail_next(Op::TlsEnable, EPERM);
        check_failure(WriterStep::TlsEnable, EPERM);
        assert(fake().opened_fds.size() == 3);
        assert(fake().closed_fds.size() == 3);

        reset_fake(4096);
        fail_next(Op::UnixPair, EMFILE);
        check_failure(WriterStep::SocketPair, EMFILE);
        assert(fake().opened_fds.size() == 3);
        assert(fake().closed_fds.size() == 3);

        reset_fake(0);
        check_failure(WriterStep::PageSize, EINVAL);
        assert(fake().opened_fds.empty());

        reset_fake(3000);
        check_failure(WriterStep::PageSize, EINVAL);
        assert(fake().opened_fds.empty());

        reset_fake(4096);
        fake().page_size_value = -1;
        fake().page_size_errno = EPERM;
        check_failure(WriterStep::PageSize, EPERM);
        assert(fake().opened_fds.empty());
    }

    void test_request_validation() {
        reset_fake(4096, 8192, 0x5A);
        const std::vector<std::byte> payload = make_payload(200, 1);
        const WriteRequest valid{kTargetFd, 4000,
                                 std::span<const std::byte>(payload)};

        KtlsPageCacheWriter unprepared;
        const WriteResult not_ready =
                unprepared.write(valid, 4);
        assert(not_ready.clean_failure());
        assert(not_ready.step == WriterStep::NotPrepared);
        assert(fake().opened_fds.empty());

        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);

        WriteRequest invalid = valid;
        invalid.target_fd = -1;
        WriteResult result = writer.write(invalid, 4);
        assert(result.clean_failure());
        assert(result.step == WriterStep::InvalidRequest);
        assert(result.error_number == EBADF);

        WriteRequest empty = valid;
        empty.payload = {};
        result = writer.write(empty, 4);
        assert(result.clean_failure());
        assert(result.step == WriterStep::InvalidRequest);
        assert(result.error_number == EINVAL);

        WriteRequest overflow = valid;
        overflow.file_offset = std::numeric_limits<std::uint64_t>::max();
        result = writer.write(overflow, 4);
        assert(result.clean_failure());
        assert(result.step == WriterStep::InvalidRequest);
        assert(result.error_number == EOVERFLOW);

        WriteRequest edge = valid;
        edge.file_offset = static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max());
        std::array<std::byte, 2> two_bytes{};
        edge.payload = two_bytes;
        result = writer.write(edge, 4);
        assert(result.clean_failure());
        assert(result.step == WriterStep::InvalidRequest);
        assert(result.error_number == EOVERFLOW);

        result = writer.write(valid, 0);
        assert(result.clean_failure());
        assert(result.step == WriterStep::AttemptBudgetExhausted);
        assert(result.verified_bytes == 0);
        assert(result.attempts == 0);

        /* 4000 + 200 spans two pages, so a one-attempt budget is rejected
         * before any attempt runs. */
        result = writer.write(valid, 1);
        assert(result.clean_failure());
        assert(result.step == WriterStep::AttemptBudgetExhausted);
        assert(result.verified_bytes == 0);
        assert(result.attempts == 0);

        assert(fake().pipes_created == 0);
        assert(fake().records_flushed == 0);
        assert(file_region_uniform(fake(), 0, 8192, 0x5A));
        writer.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_multipage_unaligned_success() {
        reset_fake(16384, 65536, 0xEE);
        const std::vector<std::byte> payload = make_payload(20000, 2);
        const std::uint64_t offset = 16000;

        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        const WriteResult result = writer.write(
            {kTargetFd, offset, std::span<const std::byte>(payload)}, 8);
        assert(result.completed());
        assert(result.verified_bytes == payload.size());
        assert(result.attempts == 4);
        assert(result.step == WriterStep::None);
        assert(result.error_number == 0);

        const auto file_splices = splices_of(Op::SpliceFileToPipe);
        assert(file_splices.size() == 4);
        assert(file_splices[0].offset == 16000);
        assert(file_splices[0].length == 384);
        assert(file_splices[1].offset == 16384);
        assert(file_splices[1].length == 16339);
        assert(file_splices[2].offset == 32723);
        assert(file_splices[2].length == 45);
        assert(file_splices[3].offset == 32768);
        assert(file_splices[3].length == 3232);
        assert(all_tls_splices_more());

        assert(fake().pipes_created == 4);
        assert(fake().records_flushed == 4);
        assert(fake().sends.size() == 12);
        assert(fake().task_frag_reset_calls == 4);
        assert(fake().task_frag_reset_page_sizes.size() == 4);
        assert(fake().task_frag_reset_page_sizes[0] == 16384);
        for (std::size_t i = 0; i < 4; ++i) {
            assert(fake().task_frag_reset_stage_counts[i] == i + 1);
            assert(fake().task_frag_reset_tls_counts[i] == i * 2);
        }
        assert(file_matches(fake(), static_cast<std::size_t>(offset),
                            payload));
        assert(file_region_uniform(fake(), 0,
                                   static_cast<std::size_t>(offset), 0xEE));
        assert(file_region_uniform(
            fake(), static_cast<std::size_t>(offset) + payload.size(),
            65536, 0xEE));
        assert(fake().peer_rx.empty());

        writer.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_exact_page_boundaries() {
        /* Aligned full-page write is split to leave room for TLS overhead. */
        reset_fake(8192, 32768, 0x33);
        std::vector<std::byte> payload = make_payload(8192, 3);
        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        WriteResult result = writer.write(
            {kTargetFd, 8192, std::span<const std::byte>(payload)}, 2);
        assert(result.completed());
        assert(result.attempts == 2);
        auto file_splices = splices_of(Op::SpliceFileToPipe);
        assert(file_splices.size() == 2);
        assert(file_splices[0].offset == 8192);
        assert(file_splices[0].length == 8147);
        assert(file_splices[1].offset == 16339);
        assert(file_splices[1].length == 45);
        assert(file_matches(fake(), 8192, payload));
        writer.destroy();
        assert(fake().open_fds.empty());

        /* Two bytes that straddle a page boundary become two chunks. */
        reset_fake(8192, 32768, 0x44);
        std::array<std::byte, 2> straddle{std::byte{0x12}, std::byte{0x34}};
        KtlsPageCacheWriter writer2;
        assert(writer2.prepare() == 0);
        result = writer2.write(
            {kTargetFd, 8191, std::span<const std::byte>(straddle)}, 4);
        assert(result.completed());
        assert(result.attempts == 2);
        file_splices = splices_of(Op::SpliceFileToPipe);
        assert(file_splices.size() == 2);
        assert(file_splices[0].offset == 8191);
        assert(file_splices[0].length == 1);
        assert(file_splices[1].offset == 8192);
        assert(file_splices[1].length == 1);
        assert(fake().records_flushed == 2);
        assert(file_matches(fake(), 8191, straddle));
        writer2.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_tls_overhead_page_cap() {
        /* On 4K pages each chunk must leave 45 bytes for the TLS header, IV,
         * tag, and filler, and the budget precheck counts the capped chunks. */
        reset_fake(4096, 16384, 0x77);
        const std::vector<std::byte> payload = make_payload(8192, 8);
        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);

        WriteResult result = writer.write(
            {kTargetFd, 0, std::span<const std::byte>(payload)}, 3);
        assert(result.clean_failure());
        assert(result.step == WriterStep::AttemptBudgetExhausted);
        assert(result.verified_bytes == 0);
        assert(result.attempts == 0);
        assert(fake().pipes_created == 0);
        assert(fake().splices.empty());
        assert(file_region_uniform(fake(), 0, 16384, 0x77));

        result = writer.write(
            {kTargetFd, 0, std::span<const std::byte>(payload)}, 4);
        assert(result.completed());
        assert(result.verified_bytes == payload.size());
        assert(result.attempts == 4);
        const auto file_splices = splices_of(Op::SpliceFileToPipe);
        assert(file_splices.size() == 4);
        assert(file_splices[0].offset == 0);
        assert(file_splices[0].length == 4051);
        assert(file_splices[1].offset == 4051);
        assert(file_splices[1].length == 45);
        assert(file_splices[2].offset == 4096);
        assert(file_splices[2].length == 4051);
        assert(file_splices[3].offset == 8147);
        assert(file_splices[3].length == 45);
        for (const SpliceCall &call : fake().splices) {
            if (call.op == Op::SpliceFileToPipe) {
                assert(call.length <= 4051);
            }
        }
        assert(fake().records_flushed == 4);
        assert(file_matches(fake(), 0, payload));
        assert(file_region_uniform(fake(), 8192, 16384, 0x77));
        writer.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_exact_boundary_failures_and_retries() {
        const std::vector<std::byte> payload = make_payload(128, 4);
        const WriteRequest request{
                kTargetFd, 10, std::span<const std::byte>(payload)};

        /* Short target-to-pipe splice fails the attempt without looping; the
         * clean retry reuses the transport. */
        reset_fake(4096, 8192, 0x60);
        short_next(Op::SpliceFileToPipe, 7);
        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        WriteResult result = writer.write(request, 3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 1);
        assert(fake().unix_pairs_created == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 10, payload));
        auto file_splices = splices_of(Op::SpliceFileToPipe);
        assert(file_splices.size() == 2);
        assert(file_splices[0].length == 128);
        assert(file_splices[1].length == 128);
        assert(all_tls_splices_more());
        writer.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* Short target-to-tls splice dirties the TLS record; the retry resets
         * the connection and reuses the filler pair. */
        reset_fake(4096, 8192, 0x61);
        short_next(Op::SplicePipeToTls, 5);
        KtlsPageCacheWriter writer2;
        assert(writer2.prepare() == 0);
        result = writer2.write(request, 3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 2);
        assert(fake().unix_pairs_created == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 10, payload));
        auto tls_splices = splices_of(Op::SplicePipeToTls);
        assert(tls_splices.size() == 3);
        assert(tls_splices[0].length == 128);
        assert(tls_splices[1].length == 128);
        assert(tls_splices[2].length == 16);
        assert(all_tls_splices_more());
        writer2.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* Short filler send leaves filler residue and a dirty TLS record; the
         * retry resets both the TLS connection and the filler pair. */
        reset_fake(4096, 8192, 0x62);
        short_next(Op::SendFiller, 4);
        KtlsPageCacheWriter writer3;
        assert(writer3.prepare() == 0);
        result = writer3.write(request, 3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 2);
        assert(fake().unix_pairs_created == 2);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 10, payload));
        assert(sends_of(Op::SendFiller) == 2);
        assert(fake().sends[0].op == Op::SendFiller);
        assert(fake().sends[0].accepted == 4);
        assert(fake().sends[1].op == Op::SendFiller);
        assert(fake().sends[1].accepted == 16);
        writer3.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* Zero-byte pre-payload filler send is a clean failure with no filler
         * residue; the retry resets only the dirty TLS connection. */
        reset_fake(4096, 8192, 0x63);
        short_next(Op::SendFiller, 0);
        KtlsPageCacheWriter writer4;
        assert(writer4.prepare() == 0);
        result = writer4.write(request, 3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(fake().tls_enabled == 2);
        assert(fake().unix_pairs_created == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 10, payload));
        assert(sends_of(Op::SendFiller) == 2);
        assert(fake().sends[0].accepted == 0);
        assert(fake().sends[1].accepted == 16);
        writer4.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* Short filler-to-pipe splice leaves filler residue; the retry resets
         * both the TLS connection and the filler pair. */
        reset_fake(4096, 8192, 0x64);
        short_next(Op::SplicePairToPipe, 6);
        KtlsPageCacheWriter writer5;
        assert(writer5.prepare() == 0);
        result = writer5.write(request, 3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 2);
        assert(fake().unix_pairs_created == 2);
        assert(fake().records_flushed == 1);
        assert(fake().filler_queue.empty());
        assert(file_matches(fake(), 10, payload));
        auto filler_splices = splices_of(Op::SplicePairToPipe);
        assert(filler_splices.size() == 2);
        assert(filler_splices[0].length == 16);
        assert(filler_splices[1].length == 16);
        writer5.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* Short filler-to-tls splice dirties the TLS record; the retry resets
         * the connection and reuses the now-empty filler pair. */
        reset_fake(4096, 8192, 0x65);
        normal_next(Op::SplicePipeToTls);
        short_next(Op::SplicePipeToTls, 6);
        KtlsPageCacheWriter writer6;
        assert(writer6.prepare() == 0);
        result = writer6.write(request, 3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 2);
        assert(fake().unix_pairs_created == 1);
        assert(fake().records_flushed == 1);
        assert(fake().filler_queue.empty());
        assert(file_matches(fake(), 10, payload));
        tls_splices = splices_of(Op::SplicePipeToTls);
        assert(tls_splices.size() == 4);
        assert(tls_splices[0].length == 128);
        assert(tls_splices[1].length == 16);
        assert(tls_splices[2].length == 128);
        assert(tls_splices[3].length == 16);
        writer6.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_task_frag_reset_before_tls() {
        const std::vector<std::byte> payload = make_payload(128, 9);

        /* A normal attempt resets the task page-frag after staging the target
         * range and before the first pipe-to-TLS splice. */
        reset_fake(4096, 8192, 0x90);
        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        WriteResult result = writer.write(
            {kTargetFd, 10, std::span<const std::byte>(payload)}, 2);
        assert(result.completed());
        assert(result.attempts == 1);
        assert(fake().task_frag_reset_calls == 1);
        assert(fake().task_frag_reset_page_sizes.size() == 1);
        assert(fake().task_frag_reset_page_sizes[0] == 4096);
        assert(fake().task_frag_reset_stage_counts.size() == 1);
        assert(fake().task_frag_reset_stage_counts[0] == 1);
        assert(fake().task_frag_reset_tls_counts.size() == 1);
        assert(fake().task_frag_reset_tls_counts[0] == 0);
        assert(fake().pipes_created == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 10, payload));
        writer.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* A staging failure happens before the reset, so the failed attempt
         * never resets the task page-frag and the retry does. */
        reset_fake(4096, 8192, 0x91);
        short_next(Op::SpliceFileToPipe, 7);
        KtlsPageCacheWriter writer2;
        assert(writer2.prepare() == 0);
        result = writer2.write(
            {kTargetFd, 10, std::span<const std::byte>(payload)}, 3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(fake().task_frag_reset_calls == 1);
        assert(fake().task_frag_reset_page_sizes.size() == 1);
        assert(fake().task_frag_reset_stage_counts.size() == 1);
        assert(fake().task_frag_reset_stage_counts[0] == 2);
        assert(fake().task_frag_reset_tls_counts.size() == 1);
        assert(fake().task_frag_reset_tls_counts[0] == 0);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 10, payload));
        writer2.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* A reset failure is a clean pre-payload failure; the retry reuses
         * the transport and filler pair. */
        reset_fake(4096, 8192, 0x92);
        fail_next(Op::ResetTaskFrag, EBUSY);
        KtlsPageCacheWriter writer3;
        assert(writer3.prepare() == 0);
        result = writer3.write(
            {kTargetFd, 10, std::span<const std::byte>(payload)}, 3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(result.verified_bytes == payload.size());
        assert(fake().task_frag_reset_calls == 2);
        assert(fake().task_frag_reset_page_sizes.size() == 1);
        assert(fake().task_frag_reset_stage_counts.size() == 1);
        assert(fake().task_frag_reset_stage_counts[0] == 2);
        assert(fake().task_frag_reset_tls_counts.size() == 1);
        assert(fake().task_frag_reset_tls_counts[0] == 0);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 1);
        assert(fake().unix_pairs_created == 1);
        assert(fake().records_flushed == 1);
        assert(fake().filler_queue.empty());
        assert(splices_of(Op::SplicePipeToTls).size() == 2);
        assert(all_tls_splices_more());
        assert(file_matches(fake(), 10, payload));
        writer3.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);

        /* A single-attempt budget stops on the clean reset failure. */
        reset_fake(4096, 8192, 0x93);
        fail_next(Op::ResetTaskFrag, EIO);
        KtlsPageCacheWriter writer4;
        assert(writer4.prepare() == 0);
        result = writer4.write(
            {kTargetFd, 10, std::span<const std::byte>(payload)}, 1);
        assert(result.clean_failure());
        assert(result.step == WriterStep::FragExhaust);
        assert(result.error_number == EIO);
        assert(result.attempts == 1);
        assert(result.verified_bytes == 0);
        assert(fake().task_frag_reset_calls == 1);
        assert(fake().task_frag_reset_page_sizes.empty());
        assert(splices_of(Op::SplicePipeToTls).empty());
        assert(fake().records_flushed == 0);
        assert(file_region_uniform(fake(), 0, 8192, 0x93));
        writer4.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_short_verification_reads_loop() {
        reset_fake(4096, 8192, 0x66);
        const std::vector<std::byte> payload = make_payload(700, 4);
        short_next(Op::Pread, 9);

        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        const WriteResult result = writer.write(
            {kTargetFd, 123, std::span<const std::byte>(payload)}, 2);
        assert(result.completed());
        assert(result.verified_bytes == payload.size());
        assert(result.attempts == 1);
        assert(file_matches(fake(), 123, payload));
        assert(fake().verify_read_calls > 1);

        writer.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_retries_and_budget_exhaustion() {
        const std::vector<std::byte> payload = make_payload(128, 5);

        /* Clean failure before TLS record activity: pipe is recreated and the
         * socket is reused. */
        reset_fake(4096, 8192, 0x10);
        fail_next(Op::SpliceFileToPipe, EIO);
        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        WriteResult result = writer.write(
            {kTargetFd, 11, std::span<const std::byte>(payload)}, 3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(result.verified_bytes == payload.size());
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 1);
        assert(fake().unix_pairs_created == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 11, payload));
        writer.destroy();
        assert(fake().open_fds.empty());

        /* Clean failure after the target range reached kTLS: the connection is
         * reset on retry while the filler pair is reused. */
        reset_fake(4096, 8192, 0x20);
        fail_next(Op::SendFiller, EPIPE);
        KtlsPageCacheWriter writer2;
        assert(writer2.prepare() == 0);
        result = writer2.write(
            {kTargetFd, 31, std::span<const std::byte>(payload)}, 4);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 2);
        assert(fake().unix_pairs_created == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 31, payload));
        assert(fake().open_fds.size() == 4);
        writer2.destroy();
        assert(fake().open_fds.empty());

        /* Filler already written into the socketpair: retry also recreates the
         * filler pair so stale bytes cannot shift the next record. */
        reset_fake(4096, 8192, 0x30);
        fail_next(Op::SplicePairToPipe, EIO);
        KtlsPageCacheWriter writer3;
        assert(writer3.prepare() == 0);
        result = writer3.write(
            {kTargetFd, 41, std::span<const std::byte>(payload)}, 4);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 2);
        assert(fake().unix_pairs_created == 2);
        assert(fake().filler_queue.empty());
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 41, payload));
        writer3.destroy();
        assert(fake().open_fds.empty());

        /* Budget exhaustion stops after exactly the allowed attempts. */
        reset_fake(4096, 8192, 0x50);
        fail_next(Op::CreatePipe, EMFILE);
        fail_next(Op::CreatePipe, EMFILE);
        fail_next(Op::CreatePipe, EMFILE);
        KtlsPageCacheWriter writer5;
        assert(writer5.prepare() == 0);
        result = writer5.write(
            {kTargetFd, 61, std::span<const std::byte>(payload)}, 3);
        assert(result.clean_failure());
        assert(result.attempts == 3);
        assert(result.verified_bytes == 0);
        assert(result.step == WriterStep::Pipe);
        assert(result.error_number == EMFILE);
        assert(fake().pipes_created == 0);
        assert(file_region_uniform(fake(), 0, 8192, 0x50));
        writer5.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_indeterminate_failures() {
        const std::vector<std::byte> payload = make_payload(300, 6);

        /* Verification mismatch is never success and never retried. */
        reset_fake(4096, 8192, 0x70);
        fake().corrupt_offset = 100 + 17;
        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        WriteResult result = writer.write(
            {kTargetFd, 100, std::span<const std::byte>(payload)}, 5);
        assert(result.indeterminate());
        assert(result.step == WriterStep::VerifyMismatch);
        assert(result.error_number == 0);
        assert(result.verified_bytes == 0);
        assert(result.attempts == 1);
        assert(fake().records_flushed == 1);
        assert(fake().pipes_created == 1);
        assert(!file_matches(fake(), 100, payload));
        writer.destroy();
        assert(fake().open_fds.empty());

        /* Flush failure happens after payload transmission began. */
        reset_fake(4096, 8192, 0x71);
        fail_next(Op::SendTlsFlush, EPIPE);
        KtlsPageCacheWriter writer2;
        assert(writer2.prepare() == 0);
        result = writer2.write(
            {kTargetFd, 100, std::span<const std::byte>(payload)}, 4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::FlushSend);
        assert(result.error_number == EPIPE);
        assert(result.attempts == 1);
        assert(file_region_uniform(fake(), 0, 8192, 0x71));
        writer2.destroy();
        assert(fake().open_fds.empty());

        /* A short payload send is indeterminate and never retried. */
        reset_fake(4096, 8192, 0x72);
        short_next(Op::SendTlsMore, 50);
        KtlsPageCacheWriter writer3;
        assert(writer3.prepare() == 0);
        result = writer3.write(
            {kTargetFd, 100, std::span<const std::byte>(payload)}, 4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::PayloadSend);
        assert(result.error_number == EIO);
        assert(result.verified_bytes == 0);
        assert(result.attempts == 1);
        assert(fake().pipes_created == 1);
        assert(fake().tls_enabled == 1);
        assert(fake().records_flushed == 0);
        assert(sends_of(Op::SendTlsMore) == 1);
        assert(fake().sends.back().op == Op::SendTlsMore);
        assert(fake().sends.back().accepted == 50);
        assert(file_region_uniform(fake(), 0, 8192, 0x72));
        writer3.destroy();
        assert(fake().open_fds.empty());

        /* A first payload send failing with -1/EAGAIN is indeterminate and
         * never retried. */
        reset_fake(4096, 8192, 0x76);
        fail_next(Op::SendTlsMore, EAGAIN);
        KtlsPageCacheWriter writer7;
        assert(writer7.prepare() == 0);
        result = writer7.write(
            {kTargetFd, 100, std::span<const std::byte>(payload)}, 4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::PayloadSend);
        assert(result.error_number == EAGAIN);
        assert(result.verified_bytes == 0);
        assert(result.attempts == 1);
        assert(fake().pipes_created == 1);
        assert(fake().tls_enabled == 1);
        assert(fake().records_flushed == 0);
        assert(sends_of(Op::SendTlsMore) == 1);
        assert(fake().sends.back().op == Op::SendTlsMore);
        assert(fake().sends.back().accepted == 0);
        assert(file_region_uniform(fake(), 0, 8192, 0x76));
        writer7.destroy();
        assert(fake().open_fds.empty());

        /* A zero-byte first payload send result is also indeterminate and
         * never retried. */
        reset_fake(4096, 8192, 0x77);
        short_next(Op::SendTlsMore, 0);
        KtlsPageCacheWriter writer8;
        assert(writer8.prepare() == 0);
        result = writer8.write(
            {kTargetFd, 100, std::span<const std::byte>(payload)}, 4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::PayloadSend);
        assert(result.error_number == EIO);
        assert(result.verified_bytes == 0);
        assert(result.attempts == 1);
        assert(fake().pipes_created == 1);
        assert(fake().tls_enabled == 1);
        assert(fake().records_flushed == 0);
        assert(sends_of(Op::SendTlsMore) == 1);
        assert(fake().sends.back().op == Op::SendTlsMore);
        assert(fake().sends.back().accepted == 0);
        assert(file_region_uniform(fake(), 0, 8192, 0x77));
        writer8.destroy();
        assert(fake().open_fds.empty());

        /* A first payload send failing with EINTR is indeterminate and never
         * retried. */
        reset_fake(4096, 8192, 0x78);
        fail_next(Op::SendTlsMore, EINTR);
        KtlsPageCacheWriter writer9;
        assert(writer9.prepare() == 0);
        result = writer9.write(
            {kTargetFd, 100, std::span<const std::byte>(payload)}, 4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::PayloadSend);
        assert(result.error_number == EINTR);
        assert(result.verified_bytes == 0);
        assert(result.attempts == 1);
        assert(fake().pipes_created == 1);
        assert(fake().tls_enabled == 1);
        assert(fake().records_flushed == 0);
        assert(sends_of(Op::SendTlsMore) == 1);
        assert(fake().sends.back().op == Op::SendTlsMore);
        assert(fake().sends.back().accepted == 0);
        assert(file_region_uniform(fake(), 0, 8192, 0x78));
        writer9.destroy();
        assert(fake().open_fds.empty());

        /* Drain failure after the record was flushed is indeterminate. */
        reset_fake(4096, 8192, 0x73);
        fail_next(Op::RecvNonblock, EIO);
        KtlsPageCacheWriter writer4;
        assert(writer4.prepare() == 0);
        result = writer4.write(
            {kTargetFd, 100, std::span<const std::byte>(payload)}, 4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::DrainReceive);
        assert(result.error_number == EIO);
        assert(result.attempts == 1);
        assert(file_matches(fake(), 100, payload));
        writer4.destroy();
        assert(fake().open_fds.empty());

        /* Short verification read is a failure, not success. */
        reset_fake(4096, 8192, 0x74);
        short_next(Op::Pread, 0);
        KtlsPageCacheWriter writer5;
        assert(writer5.prepare() == 0);
        result = writer5.write(
            {kTargetFd, 100, std::span<const std::byte>(payload)}, 4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::VerifyRead);
        assert(result.error_number == EIO);
        assert(result.attempts == 1);
        writer5.destroy();
        assert(fake().open_fds.empty());

        /* Read error during verification is indeterminate. */
        reset_fake(4096, 8192, 0x75);
        fail_next(Op::Pread, EIO);
        KtlsPageCacheWriter writer6;
        assert(writer6.prepare() == 0);
        result = writer6.write(
            {kTargetFd, 100, std::span<const std::byte>(payload)}, 4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::VerifyRead);
        assert(result.error_number == EIO);
        assert(result.attempts == 1);
        writer6.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_clean_prepayload_failures() {
        const std::vector<std::byte> payload = make_payload(80, 7);

        /* Target splice into kTLS fails before payload transmission. */
        reset_fake(4096, 8192, 0x80);
        fail_next(Op::SplicePipeToTls, EPIPE);
        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        WriteResult result = writer.write(
            {kTargetFd, 10, std::span<const std::byte>(payload)}, 1);
        assert(result.clean_failure());
        assert(result.step == WriterStep::TargetToTls);
        assert(result.error_number == EPIPE);
        assert(result.attempts == 1);
        assert(result.verified_bytes == 0);
        assert(file_region_uniform(fake(), 0, 8192, 0x80));
        assert(fake().pipes_created == 1);
        writer.destroy();
        assert(fake().open_fds.empty());

        /* Filler splice to kTLS fails on the second pipe-to-TLS splice. */
        reset_fake(4096, 8192, 0x81);
        normal_next(Op::SplicePipeToTls);
        fail_next(Op::SplicePipeToTls, EPIPE);
        KtlsPageCacheWriter writer2;
        assert(writer2.prepare() == 0);
        result = writer2.write(
            {kTargetFd, 20, std::span<const std::byte>(payload)}, 1);
        assert(result.clean_failure());
        assert(result.step == WriterStep::FillerToTls);
        assert(result.error_number == EPIPE);
        assert(result.attempts == 1);
        assert(result.verified_bytes == 0);
        assert(file_region_uniform(fake(), 0, 8192, 0x81));
        assert(fake().records_flushed == 0);
        writer2.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    constexpr std::size_t kCustomTraceCapacity = 32;

    enum class CustomStageFailure : std::uint8_t { Short, Zero, Fail };

    enum class CustomReadFailure : std::uint8_t { Fail, Zero, Eintr };

    struct CustomAccessState final {
        std::int32_t target_fd = kTargetFd;
        std::size_t stage_calls = 0;
        std::size_t read_calls = 0;
        std::size_t stage_fault_remaining = 0;
        CustomStageFailure stage_failure = CustomStageFailure::Fail;
        std::int64_t stage_short_count = 7;
        std::int32_t stage_error = EIO;
        std::size_t read_fault_remaining = 0;
        CustomReadFailure read_failure = CustomReadFailure::Fail;
        std::int32_t read_error = EIO;
        bool read_cap_enabled = false;
        std::size_t read_cap = 0;
        bool read_corrupt = false;
        std::uint64_t stage_offsets[kCustomTraceCapacity]{};
        std::size_t stage_lengths[kCustomTraceCapacity]{};
        std::int32_t stage_pipe_fds[kCustomTraceCapacity]{};
        std::int64_t stage_results[kCustomTraceCapacity]{};
        std::uint64_t read_offsets[kCustomTraceCapacity]{};
        std::size_t read_lengths[kCustomTraceCapacity]{};
        std::int64_t read_results[kCustomTraceCapacity]{};
    };

    std::int64_t custom_stage(void *context, std::uint64_t file_offset,
                              std::int32_t pipe_write_fd,
                              std::size_t length) noexcept {
        auto *state = static_cast<CustomAccessState *>(context);
        const std::size_t slot = state->stage_calls++;
        if (slot < kCustomTraceCapacity) {
            state->stage_offsets[slot] = file_offset;
            state->stage_lengths[slot] = length;
            state->stage_pipe_fds[slot] = pipe_write_fd;
        }
        std::int64_t result = 0;
        if (state->stage_fault_remaining > 0) {
            --state->stage_fault_remaining;
            if (state->stage_failure == CustomStageFailure::Short) {
                result = state->stage_short_count;
            } else if (state->stage_failure == CustomStageFailure::Zero) {
                result = 0;
            } else {
                errno = state->stage_error;
                result = -1;
            }
        } else {
            std::int64_t offset = static_cast<std::int64_t>(file_offset);
            result = platform::splice_bytes(state->target_fd, &offset,
                                            pipe_write_fd, nullptr, length,
                                            false);
        }
        if (slot < kCustomTraceCapacity) {
            state->stage_results[slot] = result;
        }
        return result;
    }

    std::int64_t custom_read(void *context, void *buffer, std::size_t length,
                             std::uint64_t file_offset) noexcept {
        auto *state = static_cast<CustomAccessState *>(context);
        const std::size_t slot = state->read_calls++;
        if (slot < kCustomTraceCapacity) {
            state->read_offsets[slot] = file_offset;
            state->read_lengths[slot] = length;
        }
        std::int64_t result = 0;
        if (state->read_fault_remaining > 0) {
            --state->read_fault_remaining;
            if (state->read_failure == CustomReadFailure::Fail) {
                errno = state->read_error;
                result = -1;
            } else if (state->read_failure == CustomReadFailure::Zero) {
                result = 0;
            } else {
                errno = EINTR;
                result = -1;
            }
        } else {
            const std::size_t wanted =
                    state->read_cap_enabled
                            ? std::min(length, state->read_cap)
                            : length;
            result = platform::pread_bytes(
                    state->target_fd, buffer, wanted,
                    static_cast<std::int64_t>(file_offset));
            if (state->read_corrupt && result > 0) {
                static_cast<std::byte *>(buffer)[0] ^= std::byte{0xFF};
            }
        }
        if (slot < kCustomTraceCapacity) {
            state->read_results[slot] = result;
        }
        return result;
    }

    PageAccess custom_access(CustomAccessState &state) {
        return PageAccess{&state, &custom_stage, &custom_read};
    }

    void test_custom_access_validation_and_success() {
        reset_fake(4096, 8192, 0x5A);
        const std::vector<std::byte> payload = make_payload(200, 1);
        CustomAccessState state;

        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);

        PageAccess partial{};
        partial.context = &state;
        partial.stage_exact = &custom_stage;
        WriteResult result = writer.write(
                {-1, 0, std::span<const std::byte>(payload), partial}, 4);
        assert(result.clean_failure());
        assert(result.step == WriterStep::InvalidRequest);
        assert(result.error_number == EINVAL);

        partial = PageAccess{};
        partial.context = &state;
        partial.read_at = &custom_read;
        result = writer.write(
                {-1, 0, std::span<const std::byte>(payload), partial}, 4);
        assert(result.clean_failure());
        assert(result.step == WriterStep::InvalidRequest);
        assert(result.error_number == EINVAL);
        assert(fake().pipes_created == 0);
        assert(fake().splices.empty());
        assert(fake().sends.empty());

        const std::uint64_t offset = 4000;
        result = writer.write(
                {-1, offset, std::span<const std::byte>(payload),
                 custom_access(state)},
                4);
        assert(result.completed());
        assert(result.verified_bytes == payload.size());
        assert(result.attempts == 2);
        assert(result.step == WriterStep::None);
        assert(result.error_number == 0);
        assert(file_matches(fake(), static_cast<std::size_t>(offset),
                            payload));

        assert(state.stage_calls == 2);
        assert(state.stage_offsets[0] == 4000);
        assert(state.stage_lengths[0] == 96);
        assert(state.stage_results[0] == 96);
        assert(state.stage_offsets[1] == 4096);
        assert(state.stage_lengths[1] == 104);
        assert(state.stage_results[1] == 104);
        assert(state.stage_pipe_fds[0] > 0);
        assert(state.stage_pipe_fds[1] > 0);
        assert(state.stage_pipe_fds[0] != state.stage_pipe_fds[1]);

        assert(state.read_calls == 2);
        assert(state.read_offsets[0] == 4000);
        assert(state.read_lengths[0] == 96);
        assert(state.read_results[0] == 96);
        assert(state.read_offsets[1] == 4096);
        assert(state.read_lengths[1] == 104);
        assert(state.read_results[1] == 104);

        assert(fake().pipes_created == 2);
        assert(fake().records_flushed == 2);
        assert(file_region_uniform(fake(), 0,
                                   static_cast<std::size_t>(offset), 0x5A));
        assert(file_region_uniform(
                fake(), static_cast<std::size_t>(offset) + payload.size(),
                8192, 0x5A));
        assert(fake().peer_rx.empty());

        writer.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_custom_access_clean_failure_and_retry() {
        const std::vector<std::byte> payload = make_payload(128, 4);

        /* One-shot stage short result fails cleanly and retries like direct. */
        reset_fake(4096, 8192, 0x60);
        CustomAccessState state;
        state.stage_fault_remaining = 1;
        state.stage_failure = CustomStageFailure::Short;
        state.stage_short_count = 7;
        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        WriteResult result = writer.write(
                {-1, 10, std::span<const std::byte>(payload),
                 custom_access(state)},
                3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(result.verified_bytes == payload.size());
        assert(state.stage_calls == 2);
        assert(state.stage_results[0] == 7);
        assert(state.stage_results[1] == 128);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 1);
        assert(fake().unix_pairs_created == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 10, payload));
        writer.destroy();
        assert(fake().open_fds.empty());

        /* Persistent stage failure propagates the custom errno as a clean
         * failure. */
        reset_fake(4096, 8192, 0x61);
        CustomAccessState failing;
        failing.stage_fault_remaining = 8;
        failing.stage_failure = CustomStageFailure::Fail;
        failing.stage_error = EBUSY;
        KtlsPageCacheWriter writer2;
        assert(writer2.prepare() == 0);
        result = writer2.write(
                {-1, 20, std::span<const std::byte>(payload),
                 custom_access(failing)},
                1);
        assert(result.clean_failure());
        assert(result.step == WriterStep::TargetToPipe);
        assert(result.error_number == EBUSY);
        assert(result.attempts == 1);
        assert(result.verified_bytes == 0);
        assert(failing.stage_calls == 1);
        assert(failing.stage_results[0] == -1);
        assert(fake().pipes_created == 1);
        assert(fake().records_flushed == 0);
        assert(fake().splices.empty());
        assert(file_region_uniform(fake(), 0, 8192, 0x61));
        writer2.destroy();
        assert(fake().open_fds.empty());

        /* Zero-length stage result is also a clean failure with errno EIO. */
        reset_fake(4096, 8192, 0x62);
        CustomAccessState zero;
        zero.stage_fault_remaining = 1;
        zero.stage_failure = CustomStageFailure::Zero;
        KtlsPageCacheWriter writer3;
        assert(writer3.prepare() == 0);
        result = writer3.write(
                {-1, 30, std::span<const std::byte>(payload),
                 custom_access(zero)},
                1);
        assert(result.clean_failure());
        assert(result.step == WriterStep::TargetToPipe);
        assert(result.error_number == EIO);
        assert(zero.stage_calls == 1);
        assert(zero.stage_results[0] == 0);
        assert(fake().splices.empty());
        writer3.destroy();
        assert(fake().open_fds.empty());

        /* Retry after target data reached kTLS resets the connection while
         * reusing the filler pair. */
        reset_fake(4096, 8192, 0x63);
        CustomAccessState reset_state;
        short_next(Op::SplicePipeToTls, 5);
        KtlsPageCacheWriter writer4;
        assert(writer4.prepare() == 0);
        result = writer4.write(
                {-1, 40, std::span<const std::byte>(payload),
                 custom_access(reset_state)},
                3);
        assert(result.completed());
        assert(result.attempts == 2);
        assert(reset_state.stage_calls == 2);
        assert(reset_state.read_calls == 1);
        assert(fake().pipes_created == 2);
        assert(fake().tls_enabled == 2);
        assert(fake().unix_pairs_created == 1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 40, payload));
        writer4.destroy();
        assert(fake().open_fds.empty());

        /* Indeterminate payload-send failure is not retried with custom
         * access. */
        reset_fake(4096, 8192, 0x64);
        CustomAccessState payload_state;
        fail_next(Op::SendTlsMore, EAGAIN);
        KtlsPageCacheWriter writer5;
        assert(writer5.prepare() == 0);
        result = writer5.write(
                {-1, 35, std::span<const std::byte>(payload),
                 custom_access(payload_state)},
                4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::PayloadSend);
        assert(result.error_number == EAGAIN);
        assert(result.attempts == 1);
        assert(payload_state.stage_calls == 1);
        assert(payload_state.read_calls == 0);
        assert(fake().pipes_created == 1);
        assert(fake().tls_enabled == 1);
        assert(fake().records_flushed == 0);
        assert(file_region_uniform(fake(), 0, 8192, 0x64));
        writer5.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }

    void test_custom_access_verification_and_indeterminate_failures() {
        /* Short custom verification reads are looped to completion. */
        reset_fake(4096, 8192, 0x66);
        const std::vector<std::byte> payload = make_payload(700, 4);
        CustomAccessState short_state;
        short_state.read_cap_enabled = true;
        short_state.read_cap = 9;
        KtlsPageCacheWriter writer;
        assert(writer.prepare() == 0);
        WriteResult result = writer.write(
                {-1, 123, std::span<const std::byte>(payload),
                 custom_access(short_state)},
                2);
        assert(result.completed());
        assert(result.verified_bytes == payload.size());
        assert(result.attempts == 1);
        assert(file_matches(fake(), 123, payload));
        assert(short_state.stage_calls == 1);
        assert(short_state.read_calls == 79);
        assert(short_state.read_offsets[0] == 123);
        assert(short_state.read_lengths[0] == 256);
        assert(short_state.read_results[0] == 9);
        assert(short_state.read_offsets[1] == 132);
        assert(short_state.read_lengths[1] == 247);
        assert(short_state.read_results[1] == 9);
        writer.destroy();
        assert(fake().open_fds.empty());

        const std::vector<std::byte> small = make_payload(64, 5);

        /* EINTR from custom read_at is retried by the verification loop. */
        reset_fake(4096, 8192, 0x67);
        CustomAccessState eintr_state;
        eintr_state.read_fault_remaining = 1;
        eintr_state.read_failure = CustomReadFailure::Eintr;
        KtlsPageCacheWriter writer2;
        assert(writer2.prepare() == 0);
        result = writer2.write(
                {-1, 40, std::span<const std::byte>(small),
                 custom_access(eintr_state)},
                2);
        assert(result.completed());
        assert(eintr_state.read_calls == 2);
        assert(eintr_state.read_results[0] == -1);
        assert(eintr_state.read_results[1] == 64);
        assert(file_matches(fake(), 40, small));
        writer2.destroy();
        assert(fake().open_fds.empty());

        /* Custom verification read failure is indeterminate and never
         * retried. */
        reset_fake(4096, 8192, 0x68);
        CustomAccessState read_fail_state;
        read_fail_state.read_fault_remaining = 8;
        read_fail_state.read_failure = CustomReadFailure::Fail;
        read_fail_state.read_error = EIO;
        KtlsPageCacheWriter writer3;
        assert(writer3.prepare() == 0);
        result = writer3.write(
                {-1, 50, std::span<const std::byte>(small),
                 custom_access(read_fail_state)},
                4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::VerifyRead);
        assert(result.error_number == EIO);
        assert(result.attempts == 1);
        assert(read_fail_state.read_calls == 1);
        assert(read_fail_state.read_results[0] == -1);
        assert(fake().records_flushed == 1);
        assert(file_matches(fake(), 50, small));
        writer3.destroy();
        assert(fake().open_fds.empty());

        /* Zero-byte custom verification read is indeterminate VerifyRead. */
        reset_fake(4096, 8192, 0x69);
        CustomAccessState zero_state;
        zero_state.read_fault_remaining = 8;
        zero_state.read_failure = CustomReadFailure::Zero;
        KtlsPageCacheWriter writer4;
        assert(writer4.prepare() == 0);
        result = writer4.write(
                {-1, 60, std::span<const std::byte>(small),
                 custom_access(zero_state)},
                4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::VerifyRead);
        assert(result.error_number == EIO);
        assert(zero_state.read_calls == 1);
        assert(zero_state.read_results[0] == 0);
        writer4.destroy();
        assert(fake().open_fds.empty());

        /* Custom verification mismatch is indeterminate VerifyMismatch. */
        reset_fake(4096, 8192, 0x6A);
        CustomAccessState corrupt_state;
        corrupt_state.read_corrupt = true;
        KtlsPageCacheWriter writer5;
        assert(writer5.prepare() == 0);
        result = writer5.write(
                {-1, 70, std::span<const std::byte>(small),
                 custom_access(corrupt_state)},
                4);
        assert(result.indeterminate());
        assert(result.step == WriterStep::VerifyMismatch);
        assert(result.error_number == 0);
        assert(result.attempts == 1);
        assert(corrupt_state.read_calls == 1);
        assert(corrupt_state.read_results[0] == 64);
        assert(file_matches(fake(), 70, small));
        writer5.destroy();
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
    }
} // namespace

int main() {
    test_prepare_and_destroy_ownership();
    test_prepare_partial_failures();
    test_request_validation();
    test_multipage_unaligned_success();
    test_exact_page_boundaries();
    test_tls_overhead_page_cap();
    test_exact_boundary_failures_and_retries();
    test_task_frag_reset_before_tls();
    test_short_verification_reads_loop();
    test_retries_and_budget_exhaustion();
    test_indeterminate_failures();
    test_clean_prepayload_failures();
    test_custom_access_validation_and_success();
    test_custom_access_clean_failure_and_retry();
    test_custom_access_verification_and_indeterminate_failures();
    std::puts("ktls_page_cache_writer_test: ok");
    return 0;
}
