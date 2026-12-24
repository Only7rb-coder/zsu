#ifndef LSPRIVILEGE_TESTS_KTLS_PLATFORM_FAKE_HPP
#define LSPRIVILEGE_TESTS_KTLS_PLATFORM_FAKE_HPP

/* Scripted fake implementation of the kTLS platform seam for host tests. It
 * models loopback TCP/TLS, the Unix filler pair, pipes, and one target file at
 * test_fake::kTargetFd. Production writer/transaction logic links against this
 * header instead of ktls_platform_linux.cpp. */

#include "session/backend/cve_2026_145930/ktls_platform.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <utility>
#include <vector>

namespace lsprivilege::session::backend::dirtywrap::test_fake {
    inline constexpr std::int32_t kTargetFd = 900;

    enum class Op : std::size_t {
        OpenTcp,
        BindListen,
        Connect,
        Accept,
        TlsEnable,
        UnixPair,
        CreatePipe,
        ResetTaskFrag,
        SpliceFileToPipe,
        SplicePipeToTls,
        SplicePairToPipe,
        SendFiller,
        SendTlsMore,
        SendTlsFlush,
        RecvNonblock,
        Pread,
        ReadPipe,
        Count,
    };

    struct Override {
        enum class Kind { Normal, Short, Fail };

        Kind kind = Kind::Normal;
        std::size_t length = 0;
        std::int32_t error = 0;
    };

    struct PipeState {
        std::int32_t read_fd = -1;
        std::int32_t write_fd = -1;
        std::deque<std::byte> data{};
        bool write_closed = false;
        bool read_closed = false;
    };

    struct SpliceCall {
        Op op = Op::Count;
        std::int32_t in_fd = -1;
        std::int32_t out_fd = -1;
        std::size_t length = 0;
        bool more = false;
        std::int64_t offset = 0;
    };

    struct SendCall {
        Op op = Op::Count;
        std::int32_t fd = -1;
        bool more = false;
        std::size_t accepted = 0;
        std::vector<std::byte> data{};
    };

    struct FakePlatform {
        std::int64_t page_size_value = 4096;
        std::int32_t page_size_errno = 0;
        std::int32_t next_fd = 100;
        std::set<std::int32_t> open_fds{};
        std::vector<std::int32_t> opened_fds{};
        std::vector<std::int32_t> closed_fds{};
        bool double_close = false;
        bool protocol_violation = false;

        std::int32_t tls_fd = -1;
        std::int32_t peer_fd = -1;
        std::int32_t filler_read_fd = -1;
        std::int32_t filler_write_fd = -1;
        std::int32_t pipes_created = 0;
        std::int32_t unix_pairs_created = 0;
        std::int32_t tls_enabled = 0;
        std::int32_t task_frag_reset_calls = 0;
        std::vector<std::uint64_t> task_frag_reset_page_sizes{};
        std::vector<std::size_t> task_frag_reset_stage_counts{};
        std::vector<std::size_t> task_frag_reset_tls_counts{};
        std::int32_t records_flushed = 0;
        std::int32_t verify_read_calls = 0;
        std::int32_t read_calls = 0;
        bool read_while_write_open = false;

        std::map<std::int32_t, std::shared_ptr<PipeState> > pipe_endpoints{};
        std::deque<std::byte> filler_queue{};
        std::deque<std::byte> peer_rx{};
        std::vector<std::byte> pending_payload{};
        std::vector<std::byte> file{};
        std::int64_t pending_target_offset = -1;
        std::size_t pending_target_length = 0;
        std::size_t pending_record_length = 0;
        bool pending_active = false;
        std::int64_t corrupt_offset = -1;

        std::array<std::deque<Override>,
                   static_cast<std::size_t>(Op::Count)>
                overrides{};
        std::vector<SpliceCall> splices{};
        std::vector<SendCall> sends{};
    };

    inline FakePlatform &fake() noexcept {
        static FakePlatform instance;
        return instance;
    }

    inline void reset_pending(FakePlatform &f) {
        f.pending_payload.clear();
        f.pending_target_offset = -1;
        f.pending_target_length = 0;
        f.pending_record_length = 0;
        f.pending_active = false;
    }

    inline void reset_fake(std::int64_t page_size = 4096,
                           std::size_t file_size = 0,
                           unsigned char fill = 0xA5) {
        FakePlatform fresh{};
        fresh.page_size_value = page_size;
        fresh.file.assign(file_size, static_cast<std::byte>(fill));
        fake() = std::move(fresh);
        errno = 0;
    }

    inline void push_override(Op op, Override override_value) {
        fake().overrides[static_cast<std::size_t>(op)].push_back(
                override_value);
    }

    inline void fail_next(Op op, std::int32_t error) {
        Override value;
        value.kind = Override::Kind::Fail;
        value.error = error;
        push_override(op, value);
    }

    inline void short_next(Op op, std::size_t length) {
        Override value;
        value.kind = Override::Kind::Short;
        value.length = length;
        push_override(op, value);
    }

    inline void normal_next(Op op) {
        Override value;
        value.kind = Override::Kind::Normal;
        push_override(op, value);
    }

    inline Override take_override(Op op) {
        auto &queue = fake().overrides[static_cast<std::size_t>(op)];
        if (queue.empty()) return Override{};
        const Override value = queue.front();
        queue.pop_front();
        return value;
    }

    inline bool scripted_failure(const Override &value) {
        if (value.kind != Override::Kind::Fail) return false;
        errno = value.error != 0 ? value.error : EIO;
        return true;
    }

    inline std::size_t scripted_limit(const Override &value,
                                      std::size_t requested) {
        if (value.kind != Override::Kind::Short) return requested;
        return std::min(value.length, requested);
    }

    inline std::int32_t allocate_fd(FakePlatform &f) {
        const std::int32_t fd = f.next_fd++;
        f.open_fds.insert(fd);
        f.opened_fds.push_back(fd);
        return fd;
    }

    inline bool is_open(const FakePlatform &f, std::int32_t fd) {
        return f.open_fds.contains(fd);
    }

    inline std::shared_ptr<PipeState> pipe_for(const FakePlatform &f,
                                               std::int32_t fd) {
        const auto found = f.pipe_endpoints.find(fd);
        return found == f.pipe_endpoints.end() ? nullptr : found->second;
    }

    inline bool is_pipe_read(const FakePlatform &f, std::int32_t fd) {
        const auto pipe = pipe_for(f, fd);
        return pipe != nullptr && pipe->read_fd == fd;
    }

    inline bool is_pipe_write(const FakePlatform &f, std::int32_t fd) {
        const auto pipe = pipe_for(f, fd);
        return pipe != nullptr && pipe->write_fd == fd;
    }

    inline std::vector<std::byte> make_payload(std::size_t length,
                                               unsigned int seed) {
        std::vector<std::byte> bytes(length);
        for (std::size_t i = 0; i < length; ++i) {
            const unsigned int value =
                    static_cast<unsigned int>((i * 29U + seed * 17U + 3U) &
                                              0xFFU);
            bytes[i] = static_cast<std::byte>(value);
        }
        return bytes;
    }

    inline bool file_matches(const FakePlatform &f, std::size_t offset,
                             std::span<const std::byte> expected) {
        if (offset > f.file.size() ||
            expected.size() > f.file.size() - offset) {
            return false;
        }
        return std::memcmp(f.file.data() + offset, expected.data(),
                           expected.size()) == 0;
    }

    inline bool file_region_uniform(const FakePlatform &f, std::size_t begin,
                                    std::size_t end, unsigned char value) {
        for (std::size_t i = begin; i < end; ++i) {
            if (f.file[i] != static_cast<std::byte>(value)) return false;
        }
        return true;
    }

    inline std::vector<SpliceCall> splices_of(Op op) {
        std::vector<SpliceCall> result;
        for (const SpliceCall &call : fake().splices) {
            if (call.op == op) result.push_back(call);
        }
        return result;
    }

    inline std::size_t sends_of(Op op) {
        std::size_t count = 0;
        for (const SendCall &send : fake().sends) {
            if (send.op == op) ++count;
        }
        return count;
    }

    inline bool all_tls_splices_more() {
        for (const SpliceCall &call : fake().splices) {
            if (call.op == Op::SplicePipeToTls && !call.more) return false;
            if (call.op != Op::SplicePipeToTls && call.more) return false;
        }
        return true;
    }
} // namespace lsprivilege::session::backend::dirtywrap::test_fake

#endif
