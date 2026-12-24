#include "ktls_platform_fake.hpp"

namespace lsprivilege::session::backend::dirtywrap::platform {
    using namespace lsprivilege::session::backend::dirtywrap::test_fake;

    std::int64_t query_page_size() noexcept {
        FakePlatform &f = fake();
        if (f.page_size_value <= 0) {
            errno = f.page_size_errno != 0 ? f.page_size_errno : EINVAL;
            return -1;
        }
        return f.page_size_value;
    }

    std::int32_t open_tcp_socket() noexcept {
        FakePlatform &f = fake();
        const Override value = take_override(Op::OpenTcp);
        if (scripted_failure(value)) return -1;
        return allocate_fd(f);
    }

    std::int32_t bind_listen_loopback(std::int32_t listener_fd,
                                             std::uint16_t *port) noexcept {
        FakePlatform &f = fake();
        const Override value = take_override(Op::BindListen);
        if (scripted_failure(value)) return -1;
        if (!is_open(f, listener_fd) || port == nullptr) {
            f.protocol_violation = true;
            errno = EBADF;
            return -1;
        }
        *port = 41234;
        return 0;
    }

    std::int32_t connect_loopback(std::int32_t fd,
                                         std::uint16_t port) noexcept {
        FakePlatform &f = fake();
        const Override value = take_override(Op::Connect);
        if (scripted_failure(value)) return -1;
        if (!is_open(f, fd) || port == 0) {
            f.protocol_violation = true;
            errno = EINVAL;
            return -1;
        }
        return 0;
    }

    std::int32_t accept_client(std::int32_t listener_fd) noexcept {
        FakePlatform &f = fake();
        const Override value = take_override(Op::Accept);
        if (scripted_failure(value)) return -1;
        if (!is_open(f, listener_fd)) {
            f.protocol_violation = true;
            errno = EBADF;
            return -1;
        }
        const std::int32_t fd = allocate_fd(f);
        f.peer_fd = fd;
        return fd;
    }

    std::int32_t enable_tls_tx(std::int32_t fd) noexcept {
        FakePlatform &f = fake();
        const Override value = take_override(Op::TlsEnable);
        if (scripted_failure(value)) return -1;
        if (!is_open(f, fd)) {
            f.protocol_violation = true;
            errno = EBADF;
            return -1;
        }
        f.tls_fd = fd;
        ++f.tls_enabled;
        return 0;
    }

    std::int32_t open_unix_stream_pair(
        std::int32_t fds[2]) noexcept {
        FakePlatform &f = fake();
        const Override value = take_override(Op::UnixPair);
        if (scripted_failure(value)) return -1;
        if (fds == nullptr) {
            f.protocol_violation = true;
            errno = EINVAL;
            return -1;
        }
        f.filler_read_fd = allocate_fd(f);
        f.filler_write_fd = allocate_fd(f);
        f.filler_queue.clear();
        fds[0] = f.filler_read_fd;
        fds[1] = f.filler_write_fd;
        ++f.unix_pairs_created;
        return 0;
    }

    std::int32_t create_pipe(std::int32_t fds[2]) noexcept {
        FakePlatform &f = fake();
        const Override value = take_override(Op::CreatePipe);
        if (scripted_failure(value)) return -1;
        if (fds == nullptr) {
            f.protocol_violation = true;
            errno = EINVAL;
            return -1;
        }
        auto pipe = std::make_shared<PipeState>();
        pipe->read_fd = allocate_fd(f);
        pipe->write_fd = allocate_fd(f);
        f.pipe_endpoints.emplace(pipe->read_fd, pipe);
        f.pipe_endpoints.emplace(pipe->write_fd, pipe);
        fds[0] = pipe->read_fd;
        fds[1] = pipe->write_fd;
        ++f.pipes_created;
        return 0;
    }

    std::int32_t reset_task_page_frag(std::uint64_t page_size) noexcept {
        FakePlatform &f = fake();
        ++f.task_frag_reset_calls;
        const Override value = take_override(Op::ResetTaskFrag);
        if (scripted_failure(value)) return -1;
        if (page_size == 0 || (page_size & (page_size - 1)) != 0) {
            f.protocol_violation = true;
            errno = EINVAL;
            return -1;
        }
        f.task_frag_reset_page_sizes.push_back(page_size);
        f.task_frag_reset_stage_counts.push_back(
                splices_of(Op::SpliceFileToPipe).size());
        f.task_frag_reset_tls_counts.push_back(
                splices_of(Op::SplicePipeToTls).size());
        return 0;
    }

    void close_fd(std::int32_t fd) noexcept {
        FakePlatform &f = fake();
        if (fd < 0) return;
        if (f.open_fds.erase(fd) == 0) {
            f.double_close = true;
            return;
        }
        f.closed_fds.push_back(fd);
        if (f.pipe_endpoints.contains(fd)) {
            const auto pipe = pipe_for(f, fd);
            if (pipe != nullptr) {
                if (pipe->write_fd == fd) pipe->write_closed = true;
                if (pipe->read_fd == fd) pipe->read_closed = true;
            }
            if (f.pending_active) reset_pending(f);
            f.pipe_endpoints.erase(fd);
        }
        if (fd == f.tls_fd) {
            f.tls_fd = -1;
            reset_pending(f);
        }
        if (fd == f.peer_fd) {
            f.peer_fd = -1;
            f.peer_rx.clear();
        }
        if (fd == f.filler_read_fd) {
            f.filler_read_fd = -1;
            f.filler_queue.clear();
        }
        if (fd == f.filler_write_fd) {
            f.filler_write_fd = -1;
            f.filler_queue.clear();
        }
    }

    std::int64_t send_bytes(std::int32_t fd, const void *data,
                                   std::size_t length, bool more) noexcept {
        FakePlatform &f = fake();
        Op op = Op::Count;
        if (fd == f.filler_write_fd) {
            op = Op::SendFiller;
        } else if (fd == f.tls_fd && more) {
            op = Op::SendTlsMore;
        } else if (fd == f.tls_fd && !more) {
            op = Op::SendTlsFlush;
        } else {
            f.protocol_violation = true;
            errno = EBADF;
            return -1;
        }
        SendCall call;
        call.op = op;
        call.fd = fd;
        call.more = more;
        if (data != nullptr && length != 0) {
            const auto *bytes = static_cast<const std::byte *>(data);
            call.data.assign(bytes, bytes + length);
        }

        const Override value = take_override(op);
        const bool failed = scripted_failure(value);
        const std::size_t limit =
                failed ? 0 : scripted_limit(value, length);
        call.accepted = limit;
        f.sends.push_back(std::move(call));
        if (failed) return -1;
        if (limit == 0) return 0;

        if (op == Op::SendFiller) {
            const auto *bytes = static_cast<const std::byte *>(data);
            f.filler_queue.insert(f.filler_queue.end(), bytes,
                                  bytes + limit);
            return static_cast<std::int64_t>(limit);
        }
        if (op == Op::SendTlsMore) {
            if (!f.pending_active) f.protocol_violation = true;
            const auto *bytes = static_cast<const std::byte *>(data);
            f.pending_payload.insert(f.pending_payload.end(), bytes,
                                     bytes + limit);
            return static_cast<std::int64_t>(limit);
        }

        if (limit != 1 || length != 1) {
            f.protocol_violation = true;
            errno = EINVAL;
            return -1;
        }
        if (!f.pending_active ||
            f.pending_payload.size() != f.pending_target_length ||
            f.pending_record_length != f.pending_target_length + 16) {
            f.protocol_violation = true;
        }
        if (!f.pending_payload.empty()) {
            const std::size_t offset =
                    static_cast<std::size_t>(f.pending_target_offset);
            const std::size_t size = f.pending_payload.size();
            if (offset + size > f.file.size()) f.file.resize(offset + size);
            std::copy(f.pending_payload.begin(), f.pending_payload.end(),
                      f.file.begin() + static_cast<std::ptrdiff_t>(offset));
            if (f.corrupt_offset >= static_cast<std::int64_t>(offset) &&
                f.corrupt_offset <
                        static_cast<std::int64_t>(offset + size)) {
                f.file[static_cast<std::size_t>(f.corrupt_offset)] ^=
                        std::byte{0xFF};
            }
        }
        reset_pending(f);
        ++f.records_flushed;
        f.peer_rx.insert(f.peer_rx.end(), 5000, std::byte{0});
        return 1;
    }

    std::int64_t recv_nonblocking(std::int32_t fd, void *buffer,
                                         std::size_t length) noexcept {
        FakePlatform &f = fake();
        if (fd != f.peer_fd) {
            f.protocol_violation = true;
            errno = EBADF;
            return -1;
        }
        const Override value = take_override(Op::RecvNonblock);
        if (scripted_failure(value)) return -1;
        if (f.peer_rx.empty()) {
            errno = EAGAIN;
            return -1;
        }
        const std::size_t count =
                std::min(scripted_limit(value, length), f.peer_rx.size());
        if (count == 0) return 0;
        auto *bytes = static_cast<std::byte *>(buffer);
        for (std::size_t i = 0; i < count; ++i) {
            bytes[i] = f.peer_rx.front();
            f.peer_rx.pop_front();
        }
        return static_cast<std::int64_t>(count);
    }

    std::int64_t splice_bytes(std::int32_t in_fd,
                                     std::int64_t *in_offset,
                                     std::int32_t out_fd,
                                     std::int64_t *out_offset,
                                     std::size_t length,
                                     bool more) noexcept {
        FakePlatform &f = fake();
        Op op = Op::Count;
        if (in_fd == kTargetFd && is_pipe_write(f, out_fd)) {
            op = Op::SpliceFileToPipe;
        } else if (is_pipe_read(f, in_fd) && out_fd == f.tls_fd) {
            op = Op::SplicePipeToTls;
        } else if (in_fd == f.filler_read_fd && is_pipe_write(f, out_fd)) {
            op = Op::SplicePairToPipe;
        } else {
            f.protocol_violation = true;
            errno = EINVAL;
            return -1;
        }
        SpliceCall call;
        call.op = op;
        call.in_fd = in_fd;
        call.out_fd = out_fd;
        call.length = length;
        call.more = more;
        if (in_offset != nullptr) call.offset = *in_offset;
        f.splices.push_back(call);

        const Override value = take_override(op);
        if (scripted_failure(value)) return -1;
        const std::size_t limit = scripted_limit(value, length);
        if (limit == 0) return 0;

        if (op == Op::SpliceFileToPipe) {
            if (in_offset == nullptr) {
                f.protocol_violation = true;
                errno = EINVAL;
                return -1;
            }
            if (*in_offset < 0) {
                errno = EINVAL;
                return -1;
            }
            const auto offset = static_cast<std::size_t>(*in_offset);
            if (offset >= f.file.size()) return 0;
            const std::size_t count =
                    std::min(limit, f.file.size() - offset);
            if (!f.pending_active) {
                f.pending_active = true;
                f.pending_target_offset = *in_offset;
                f.pending_target_length = 0;
                f.pending_record_length = 0;
            }
            auto pipe = pipe_for(f, out_fd);
            pipe->data.insert(pipe->data.end(),
                              f.file.begin() +
                                      static_cast<std::ptrdiff_t>(offset),
                              f.file.begin() + static_cast<std::ptrdiff_t>(
                                                       offset + count));
            f.pending_target_length += count;
            *in_offset += static_cast<std::int64_t>(count);
            return static_cast<std::int64_t>(count);
        }
        if (op == Op::SplicePipeToTls) {
            auto pipe = pipe_for(f, in_fd);
            const std::size_t count = std::min(limit, pipe->data.size());
            if (count == 0) return 0;
            pipe->data.erase(
                    pipe->data.begin(),
                    pipe->data.begin() + static_cast<std::ptrdiff_t>(count));
            f.pending_record_length += count;
            return static_cast<std::int64_t>(count);
        }
        if (out_offset != nullptr) {
            f.protocol_violation = true;
            errno = EINVAL;
            return -1;
        }
        const std::size_t count = std::min(limit, f.filler_queue.size());
        if (count == 0) return 0;
        auto pipe = pipe_for(f, out_fd);
        for (std::size_t i = 0; i < count; ++i) {
            pipe->data.push_back(f.filler_queue.front());
            f.filler_queue.pop_front();
        }
        return static_cast<std::int64_t>(count);
    }

    std::int64_t pread_bytes(std::int32_t fd, void *buffer,
                                    std::size_t length,
                                    std::int64_t offset) noexcept {
        FakePlatform &f = fake();
        if (fd != kTargetFd) {
            f.protocol_violation = true;
            errno = EBADF;
            return -1;
        }
        const Override value = take_override(Op::Pread);
        if (scripted_failure(value)) return -1;
        ++f.verify_read_calls;
        if (offset < 0) {
            errno = EINVAL;
            return -1;
        }
        const auto start = static_cast<std::size_t>(offset);
        if (start >= f.file.size()) return 0;
        const std::size_t count =
                std::min(scripted_limit(value, length),
                         f.file.size() - start);
        if (count == 0) return 0;
        auto *bytes = static_cast<std::byte *>(buffer);
        for (std::size_t i = 0; i < count; ++i) {
            bytes[i] = f.file[start + i];
        }
        return static_cast<std::int64_t>(count);
    }

    std::int64_t read_bytes(std::int32_t fd, void *buffer,
                            std::size_t length) noexcept {
        FakePlatform &f = fake();
        const auto pipe = pipe_for(f, fd);
        if (pipe == nullptr || pipe->read_fd != fd) {
            f.protocol_violation = true;
            errno = EBADF;
            return -1;
        }
        if (!pipe->write_closed) f.read_while_write_open = true;
        ++f.read_calls;
        const Override value = take_override(Op::ReadPipe);
        if (scripted_failure(value)) return -1;
        if (length == 0) return 0;
        if (buffer == nullptr) {
            f.protocol_violation = true;
            errno = EFAULT;
            return -1;
        }
        if (pipe->data.empty()) {
            if (pipe->write_closed) return 0;
            errno = EAGAIN;
            return -1;
        }
        const std::size_t count =
                std::min(scripted_limit(value, length), pipe->data.size());
        if (count == 0) return 0;
        auto *bytes = static_cast<std::byte *>(buffer);
        for (std::size_t i = 0; i < count; ++i) {
            bytes[i] = pipe->data.front();
            pipe->data.pop_front();
        }
        return static_cast<std::int64_t>(count);
    }
} // namespace lsprivilege::session::backend::dirtywrap::platform
