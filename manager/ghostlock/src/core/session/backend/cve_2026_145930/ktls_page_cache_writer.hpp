#ifndef LSPRIVILEGE_KTLS_PAGE_CACHE_WRITER_HPP
#define LSPRIVILEGE_KTLS_PAGE_CACHE_WRITER_HPP

#include "session/backend/cve_2026_145930/page_access.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace lsprivilege::session::backend::dirtywrap {
    inline constexpr std::uint32_t kDefaultAttemptBudget = 128;

    struct WriteRequest final {
        /* target_fd is borrowed and used only by the default direct access
         * adapter. With custom access it is ignored and may be -1. The access
         * value and its context are borrowed and must outlive every write()
         * using this request. */
        std::int32_t target_fd = -1;
        std::uint64_t file_offset = 0;
        std::span<const std::byte> payload{};
        PageAccess access = PageAccess::direct();
    };

    enum class WriteOutcome : std::uint8_t {
        Completed = 0,
        /* Failure before the failing chunk's payload transmission began. Any
         * prefix in verified_bytes was read back exactly; the rest is untouched. */
        CleanFailure = 1,
        /* Payload transmission started (or was verified unsuccessfully); the
         * target must be restored from a snapshot before reuse. */
        Indeterminate = 2,
    };

    enum class WriterStep : std::int32_t {
        None = 0,
        InvalidRequest,
        NotPrepared,
        AttemptBudgetExhausted,
        PageSize,
        TcpSocket,
        BindListen,
        Connect,
        Accept,
        TlsEnable,
        SocketPair,
        Pipe,
        TargetToPipe,
        FragExhaust,
        TargetToTls,
        FillerSend,
        FillerToPipe,
        FillerToTls,
        PayloadSend,
        FlushSend,
        DrainReceive,
        VerifyRead,
        VerifyMismatch,
        TransportReset,
    };

    struct WriteResult final {
        WriteOutcome outcome = WriteOutcome::CleanFailure;
        std::uint64_t verified_bytes = 0;
        std::uint32_t attempts = 0;
        WriterStep step = WriterStep::None;
        std::int32_t error_number = 0;

        [[nodiscard]] constexpr bool completed() const noexcept {
            return outcome == WriteOutcome::Completed;
        }

        [[nodiscard]] constexpr bool clean_failure() const noexcept {
            return outcome == WriteOutcome::CleanFailure;
        }

        [[nodiscard]] constexpr bool indeterminate() const noexcept {
            return outcome == WriteOutcome::Indeterminate;
        }
    };

    /* Owns one connected IPv4 loopback TCP socket with the tls ULP and TLS 1.2
 * AES-GCM-128 TX enabled, its loopback peer for nonblocking receive draining,
 * and one Unix stream socketpair sourcing the fixed 16-byte filler. Lifetime is
 * prepare() -> write() -> destroy(). Target file access goes through the
 * request's borrowed PageAccess. The writer performs no heap allocation during
 * write attempts. */
    class KtlsPageCacheWriter final {
    public:
        KtlsPageCacheWriter() noexcept = default;

        ~KtlsPageCacheWriter() noexcept;

        KtlsPageCacheWriter(const KtlsPageCacheWriter &) = delete;

        KtlsPageCacheWriter &operator=(const KtlsPageCacheWriter &) = delete;

        KtlsPageCacheWriter(KtlsPageCacheWriter &&) = delete;

        KtlsPageCacheWriter &operator=(KtlsPageCacheWriter &&) = delete;

        /* Acquire and validate the runtime page size, then every socket. Returns
         * 0 on success or -1 with last_step()/last_error() set; all partially
         * acquired fds are closed on failure. */
        [[nodiscard]] std::int32_t prepare() noexcept;

        /* Write the request in page-bounded chunks whose length leaves room
         * in each page for the TLS record overhead and filler. attempt_budget
         * bounds the total number of chunk attempts for the whole request. */
        [[nodiscard]] WriteResult write(
            const WriteRequest &request,
            std::uint32_t attempt_budget = kDefaultAttemptBudget) noexcept;

        /* Close every owned fd once. Idempotent. */
        void destroy() noexcept;

        [[nodiscard]] bool prepared() const noexcept { return prepared_; }
        [[nodiscard]] std::uint64_t page_size() const noexcept { return page_size_; }
        [[nodiscard]] WriterStep last_step() const noexcept { return last_step_; }
        [[nodiscard]] std::int32_t last_error() const noexcept { return last_error_; }

    private:
        struct AttemptResult final {
            WriteOutcome outcome = WriteOutcome::CleanFailure;
            WriterStep step = WriterStep::None;
            std::int32_t error_number = 0;
            bool tls_record_dirty = false;
            bool filler_residue = false;
        };

        [[nodiscard]] bool open_tls_connection() noexcept;

        [[nodiscard]] bool open_filler_pair() noexcept;

        [[nodiscard]] bool reset_transport(bool reset_tls,
                                           bool reset_filler) noexcept;

        [[nodiscard]] AttemptResult run_attempt(
            const PageAccess &access, std::int32_t target_fd,
            std::uint64_t offset,
            std::span<const std::byte> payload) noexcept;

        static void close_owned(std::int32_t &fd) noexcept;

        void record_prepare_failure(WriterStep step,
                                    std::int32_t error_number) noexcept;

        std::int32_t tls_fd_ = -1;
        std::int32_t peer_fd_ = -1;
        std::int32_t filler_read_fd_ = -1;
        std::int32_t filler_write_fd_ = -1;
        std::uint64_t page_size_ = 0;
        WriterStep last_step_ = WriterStep::None;
        std::int32_t last_error_ = 0;
        bool prepared_ = false;
    };
} // namespace lsprivilege::session::backend::dirtywrap

#endif
