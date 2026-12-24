#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "session/backend/cve_2026_145930/ktls_platform.hpp"

#include <fcntl.h>
#include <linux/tls.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>

#ifndef SOL_TLS
#define SOL_TLS 282
#endif

namespace lsprivilege::session::backend::dirtywrap::platform {
    namespace {
        struct tls12_crypto_info_aes_gcm_128 make_crypto_info() noexcept {
            tls12_crypto_info_aes_gcm_128 crypto{};
            crypto.info.version = static_cast<decltype(crypto.info.version)>(TLS_1_2_VERSION);
            crypto.info.cipher_type =
                    static_cast<decltype(crypto.info.cipher_type)>(TLS_CIPHER_AES_GCM_128);
            return crypto;
        }

        void fill_loopback(sockaddr_in &address, std::uint16_t port) noexcept {
            std::memset(&address, 0, sizeof(address));
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = htons(port);
        }
    } // namespace

    std::int64_t query_page_size() noexcept {
        const long value = sysconf(_SC_PAGESIZE);
        if (value <= 0) {
            if (errno == 0) errno = EINVAL;
            return -1;
        }
        return static_cast<std::int64_t>(value);
    }

    std::int32_t open_tcp_socket() noexcept {
        return socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    }

    std::int32_t bind_listen_loopback(std::int32_t listener_fd,
                                      std::uint16_t *port) noexcept {
        if (port == nullptr) {
            errno = EINVAL;
            return -1;
        }
        const int32_t one = 1;
        (void) setsockopt(listener_fd, SOL_SOCKET, SO_REUSEADDR, &one,
                          static_cast<socklen_t>(sizeof(one)));
        sockaddr_in address{};
        fill_loopback(address, 0);
        if (bind(listener_fd, reinterpret_cast<const sockaddr *>(&address),
                 static_cast<socklen_t>(sizeof(address))) != 0 ||
            listen(listener_fd, 1) != 0) {
            return -1;
        }
        socklen_t address_length = static_cast<socklen_t>(sizeof(address));
        if (getsockname(listener_fd,
                        reinterpret_cast<sockaddr *>(&address),
                        &address_length) != 0) {
            return -1;
        }
        if (address.sin_port == 0) {
            errno = EADDRNOTAVAIL;
            return -1;
        }
        *port = ntohs(address.sin_port);
        return 0;
    }

    std::int32_t connect_loopback(std::int32_t fd, std::uint16_t port) noexcept {
        sockaddr_in address{};
        fill_loopback(address, port);
        return connect(fd, reinterpret_cast<const sockaddr *>(&address),
                       static_cast<socklen_t>(sizeof(address)));
    }

    std::int32_t accept_client(std::int32_t listener_fd) noexcept {
        return accept4(listener_fd, nullptr, nullptr, SOCK_CLOEXEC);
    }

    std::int32_t enable_tls_tx(std::int32_t fd) noexcept {
        constexpr char kUlip[] = "tls";
        if (setsockopt(fd, IPPROTO_TCP, TCP_ULP, kUlip,
                       static_cast<socklen_t>(sizeof(kUlip))) != 0) {
            return -1;
        }
        const tls12_crypto_info_aes_gcm_128 crypto = make_crypto_info();
        return setsockopt(fd, SOL_TLS, TLS_TX, &crypto,
                          static_cast<socklen_t>(sizeof(crypto)));
    }

    std::int32_t open_unix_stream_pair(std::int32_t fds[2]) noexcept {
        if (fds == nullptr) {
            errno = EINVAL;
            return -1;
        }
        return socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds);
    }

    std::int32_t create_pipe(std::int32_t fds[2]) noexcept {
        if (fds == nullptr) {
            errno = EINVAL;
            return -1;
        }
        return pipe2(fds, O_CLOEXEC);
    }

    std::int32_t reset_task_page_frag(std::uint64_t page_size) noexcept {
        constexpr std::size_t kChunkLength = 2048;
        constexpr std::size_t kPipeCount = 8;
        /* SKB_FRAG_PAGE_ORDER is get_order(32768), so the cached compound
         * page is PAGE_SIZE << get_order(32768), i.e. max(PAGE_SIZE, 32768)
         * for every power-of-two page size. Consuming that many bytes
         * guarantees at least one rollover to a freshly allocated page. */
        constexpr std::uint64_t kMinimumFragBytes = 32768;

        if (page_size == 0 || (page_size & (page_size - 1)) != 0) {
            errno = EINVAL;
            return -1;
        }
        const std::uint64_t target = std::max(page_size, kMinimumFragBytes);

        std::int32_t pair_fds[2] = {-1, -1};
        std::int32_t pipes[kPipeCount][2];
        for (auto &pipe : pipes) {
            pipe[0] = -1;
            pipe[1] = -1;
        }
        const auto cleanup = [&]() noexcept {
            for (auto &pipe : pipes) {
                close_fd(pipe[1]);
                close_fd(pipe[0]);
            }
            close_fd(pair_fds[1]);
            close_fd(pair_fds[0]);
        };

        if (open_unix_stream_pair(pair_fds) != 0) {
            cleanup();
            return -1;
        }
        for (auto &pipe : pipes) {
            if (create_pipe(pipe) != 0) {
                cleanup();
                return -1;
            }
        }

        std::array<std::byte, kChunkLength> chunk_bytes{};
        std::uint64_t remaining = target;
        std::size_t pipe_index = 0;
        while (remaining > 0) {
            const std::size_t chunk = static_cast<std::size_t>(
                std::min<std::uint64_t>(
                    remaining,
                    static_cast<std::uint64_t>(kChunkLength)));
            const std::int64_t sent = send_bytes(
                pair_fds[1], chunk_bytes.data(), chunk, false);
            if (sent != static_cast<std::int64_t>(chunk)) {
                if (sent >= 0) errno = EIO;
                cleanup();
                return -1;
            }
            const std::int64_t spliced = splice_bytes(
                pair_fds[0], nullptr, pipes[pipe_index][1], nullptr, chunk,
                false);
            if (spliced != static_cast<std::int64_t>(chunk)) {
                if (spliced >= 0) errno = EIO;
                cleanup();
                return -1;
            }
            remaining -= chunk;
            pipe_index = (pipe_index + 1) % kPipeCount;
        }
        cleanup();
        return 0;
    }

    void close_fd(std::int32_t fd) noexcept {
        if (fd < 0) return;
        const int32_t saved_errno = errno;
        (void) close(fd);
        errno = saved_errno;
    }

    std::int64_t send_bytes(std::int32_t fd, const void *data,
                            std::size_t length, bool more) noexcept {
        int flags = MSG_NOSIGNAL;
        if (more) flags |= MSG_MORE;
        return static_cast<std::int64_t>(send(fd, data, length, flags));
    }

    std::int64_t recv_nonblocking(std::int32_t fd, void *buffer,
                                  std::size_t length) noexcept {
        return static_cast<std::int64_t>(recv(fd, buffer, length, MSG_DONTWAIT));
    }

    std::int64_t splice_bytes(std::int32_t in_fd, std::int64_t *in_offset,
                              std::int32_t out_fd, std::int64_t *out_offset,
                              std::size_t length, bool more) noexcept {
        off64_t in_value = 0;
        off64_t out_value = 0;
        off64_t *in_pointer = nullptr;
        off64_t *out_pointer = nullptr;
        if (in_offset != nullptr) {
            in_value = static_cast<off64_t>(*in_offset);
            in_pointer = &in_value;
        }
        if (out_offset != nullptr) {
            out_value = static_cast<off64_t>(*out_offset);
            out_pointer = &out_value;
        }
        const unsigned int flags = more ? SPLICE_F_MORE : 0;
        const ssize_t result = splice(in_fd, in_pointer, out_fd, out_pointer,
                                      length, flags);
        if (result >= 0) {
            if (in_offset != nullptr) {
                *in_offset = static_cast<std::int64_t>(in_value);
            }
            if (out_offset != nullptr) {
                *out_offset = static_cast<std::int64_t>(out_value);
            }
        }
        return static_cast<std::int64_t>(result);
    }

    std::int64_t pread_bytes(std::int32_t fd, void *buffer,
                             std::size_t length, std::int64_t offset) noexcept {
        return static_cast<std::int64_t>(
            pread(fd, buffer, length, static_cast<off_t>(offset)));
    }

    std::int64_t read_bytes(std::int32_t fd, void *buffer,
                            std::size_t length) noexcept {
        return static_cast<std::int64_t>(read(fd, buffer, length));
    }
} // namespace lsprivilege::session::backend::dirtywrap::platform
