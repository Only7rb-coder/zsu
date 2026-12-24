#ifndef LSPRIVILEGE_KTLS_PLATFORM_HPP
#define LSPRIVILEGE_KTLS_PLATFORM_HPP

#include <cstddef>
#include <cstdint>

namespace lsprivilege::session::backend::dirtywrap::platform {
    /* Low-level side-effect seam for the kTLS page-cache writer. The Android
 * implementation lives in ktls_platform_linux.cpp; host tests link scripted
 * fakes instead. Functions returning an fd return -1 on failure, functions
 * returning an int32_t status return 0 on success or -1 on failure, and
 * byte-count functions return a non-negative count or -1 on failure. Failures
 * set errno. */
    [[nodiscard]] std::int64_t query_page_size() noexcept;

    [[nodiscard]] std::int32_t open_tcp_socket() noexcept;

    [[nodiscard]] std::int32_t bind_listen_loopback(std::int32_t listener_fd,
                                                   std::uint16_t *port) noexcept;

    [[nodiscard]] std::int32_t connect_loopback(std::int32_t fd,
                                               std::uint16_t port) noexcept;

    [[nodiscard]] std::int32_t accept_client(std::int32_t listener_fd) noexcept;

    [[nodiscard]] std::int32_t enable_tls_tx(std::int32_t fd) noexcept;

    [[nodiscard]] std::int32_t open_unix_stream_pair(std::int32_t fds[2]) noexcept;

    [[nodiscard]] std::int32_t create_pipe(std::int32_t fds[2]) noexcept;

    /* Consume enough of the task's shared socket page-frag cache through the
     * AF_UNIX linear-splice path that the next kTLS page-frag refill starts
     * on a fresh compound page at offset zero. page_size must be a power of
     * two. Returns 0 on success or -1 on failure with errno set. */
    [[nodiscard]] std::int32_t reset_task_page_frag(
        std::uint64_t page_size) noexcept;

    void close_fd(std::int32_t fd) noexcept;

    [[nodiscard]] std::int64_t send_bytes(std::int32_t fd, const void *data,
                                         std::size_t length, bool more) noexcept;

    [[nodiscard]] std::int64_t recv_nonblocking(std::int32_t fd, void *buffer,
                                               std::size_t length) noexcept;

    [[nodiscard]] std::int64_t splice_bytes(std::int32_t in_fd,
                                           std::int64_t *in_offset,
                                           std::int32_t out_fd,
                                           std::int64_t *out_offset,
                                           std::size_t length,
                                           bool more) noexcept;

    [[nodiscard]] std::int64_t pread_bytes(std::int32_t fd, void *buffer,
                                          std::size_t length,
                                          std::int64_t offset) noexcept;

    [[nodiscard]] std::int64_t read_bytes(std::int32_t fd, void *buffer,
                                         std::size_t length) noexcept;
} // namespace lsprivilege::session::backend::dirtywrap::platform

#endif
