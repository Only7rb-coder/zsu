/* Host tests for CrashDumpBridge. Production bridge logic is compiled
 * unchanged against the shared scripted kTLS/platform fake, with the runner
 * seam replaced by a scripted fake in this file. */

#include "ktls_platform_fake.hpp"

#include "platform/proc.hpp"
#include "session/backend/cve_2026_145930/crash_dump_bridge.hpp"
#include "session/backend/cve_2026_145930/crash_dump_runner.hpp"
#include "session/backend/cve_2026_145930/patch_transaction.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace lsprivilege::session::backend::dirtywrap;
using namespace lsprivilege::session::backend::dirtywrap::test_fake;

namespace test_bridge {
    struct SpawnedChild {
        std::int64_t token = 0;
        std::int32_t output_fd = -1;
        std::vector<std::string> argv{};
    };

    struct RunnerState {
        bool spawn_failure = false;
        std::int32_t spawn_error = EAGAIN;
        bool timeout = false;
        std::int32_t wait_error = 0;
        bool use_scripted_output = false;
        std::vector<std::byte> scripted_output{};
        std::int32_t spawn_calls = 0;
        std::int32_t wait_calls = 0;
        std::uint32_t last_timeout_ms = 0;
        bool protocol_error = false;
        bool read_before_wait = false;
        std::int32_t read_calls_at_spawn = 0;
        std::int32_t fail_s_spawn_error = 0;
        std::int64_t next_token = 5000;
        std::vector<SpawnedChild> spawns{};
        std::set<std::int64_t> live_children{};
        std::vector<std::int64_t> killed_children{};
        std::vector<std::int64_t> reaped_children{};
    };

    RunnerState &runner() noexcept {
        static RunnerState state;
        return state;
    }

    void reset_runner() noexcept { runner() = RunnerState{}; }

    void reset_all(std::size_t file_size = 0, unsigned char fill = 0xA5) {
        reset_fake(4096, file_size, fill);
        reset_runner();
    }

    std::uint64_t parse_decimal(const std::string &text) noexcept {
        std::uint64_t value = 0;
        for (const char character : text) {
            if (character < '0' || character > '9') return 0;
            value = value * 10 +
                    static_cast<std::uint64_t>(character - '0');
        }
        return value;
    }

    void place_payload(std::uint64_t offset,
                       const std::vector<std::byte> &payload) {
        std::copy(payload.begin(), payload.end(),
                  fake().file.begin() +
                          static_cast<std::ptrdiff_t>(offset));
    }
} // namespace test_bridge

namespace lsprivilege::session::backend::dirtywrap::crash_dump_runner {
    std::int32_t spawn_helper(
        char *const *argv, std::int32_t output_fd,
        std::int64_t &child_token) noexcept {
        using namespace test_bridge;
        RunnerState &state = runner();
        child_token = 0;
        ++state.spawn_calls;
        if (state.spawn_failure) {
            errno = state.spawn_error != 0 ? state.spawn_error : EAGAIN;
            return -1;
        }
        if (argv == nullptr || argv[0] == nullptr || output_fd < 0) {
            state.protocol_error = true;
            errno = EINVAL;
            return -1;
        }
        SpawnedChild child;
        child.token = state.next_token++;
        child.output_fd = output_fd;
        bool terminated = false;
        for (std::size_t i = 0; i < 8; ++i) {
            if (argv[i] == nullptr) {
                terminated = true;
                break;
            }
            child.argv.emplace_back(argv[i]);
        }
        if (!terminated) {
            state.protocol_error = true;
            errno = E2BIG;
            return -1;
        }
        const bool stage_mode =
                child.argv.size() >= 5 && child.argv[4] == "s";
        if (stage_mode && state.fail_s_spawn_error != 0) {
            errno = state.fail_s_spawn_error;
            return -1;
        }
        std::uint64_t offset = 0;
        std::uint64_t length = 0;
        if (child.argv.size() >= 4) {
            offset = parse_decimal(child.argv[1]);
            length = parse_decimal(child.argv[3]);
        }
        std::vector<std::byte> output;
        if (state.use_scripted_output) {
            output = state.scripted_output;
        } else if (child.argv.size() >= 4) {
            const auto &file = fake().file;
            if (offset < file.size()) {
                const auto start = static_cast<std::size_t>(offset);
                const auto available = static_cast<std::uint64_t>(
                        file.size() - start);
                const auto count = static_cast<std::size_t>(
                        std::min(length, available));
                for (std::size_t i = 0; i < count; ++i) {
                    output.push_back(file[start + i]);
                }
            }
        }
        if (!output.empty()) {
            const auto pipe = pipe_for(fake(), output_fd);
            if (pipe == nullptr || pipe->write_fd != output_fd) {
                state.protocol_error = true;
                errno = EBADF;
                return -1;
            }
            pipe->data.insert(pipe->data.end(), output.begin(),
                              output.end());
            /* A real helper splices target bytes into the writer pipe, which
             * also arms the fake TLS record geometry for the flush below. */
            if (stage_mode) {
                if (!fake().pending_active) {
                    fake().pending_active = true;
                    fake().pending_target_offset =
                            static_cast<std::int64_t>(offset);
                    fake().pending_target_length = 0;
                    fake().pending_record_length = 0;
                }
                fake().pending_target_length += output.size();
            }
        }
        const std::int64_t token = child.token;
        state.spawns.push_back(std::move(child));
        state.live_children.insert(token);
        state.read_calls_at_spawn = fake().read_calls;
        child_token = token;
        return 0;
    }
} // namespace lsprivilege::session::backend::dirtywrap::crash_dump_runner

namespace lsprivilege::platform {
    std::int32_t wait_child_zero(
        std::int64_t child_token, std::uint32_t timeout_ms) noexcept {
        using namespace test_bridge;
        RunnerState &state = runner();
        ++state.wait_calls;
        state.last_timeout_ms = timeout_ms;
        if (fake().read_calls != state.read_calls_at_spawn) {
            state.read_before_wait = true;
        }
        if (state.live_children.erase(child_token) == 0) {
            state.protocol_error = true;
            errno = ECHILD;
            return -1;
        }
        state.reaped_children.push_back(child_token);
        if (state.timeout) {
            state.killed_children.push_back(child_token);
            errno = ETIMEDOUT;
            return -1;
        }
        if (state.wait_error != 0) {
            errno = state.wait_error;
            return -1;
        }
        return 0;
    }
} // namespace lsprivilege::platform

namespace {
    void test_stage_exact_success_and_arguments() {
        test_bridge::reset_all(256, 0x00);
        const std::uint64_t offset = 41;
        const std::size_t length = 37;
        const std::vector<std::byte> payload = make_payload(length, 5);
        test_bridge::place_payload(offset, payload);

        std::int32_t pipe_fds[2] = {-1, -1};
        assert(platform::create_pipe(pipe_fds) == 0);
        const std::int32_t read_fd = pipe_fds[0];
        const std::int32_t borrowed_write_fd = pipe_fds[1];

        CrashDumpBridge bridge(
                "/system/bin/crash_dump_bridge",
                "/data/local/tmp/target.elf", 321);
        assert(bridge.valid());
        assert(bridge.timeout_ms() == 321);
        PageAccess access = bridge.access();
        assert(access.valid());
        assert(!access.is_direct());
        assert(access.context == &bridge);
        assert(access.stage_exact != nullptr);
        assert(access.read_at != nullptr);
        const PageAccess same = bridge.access();
        assert(access.same_target(same, -1, -1));

        errno = 0;
        const std::int64_t staged = page_access::stage_exact(
                access, -1, offset, borrowed_write_fd, length);
        assert(staged == static_cast<std::int64_t>(length));
        assert(errno == 0);
        assert(!test_bridge::runner().protocol_error);
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().last_timeout_ms == 321);
        assert(test_bridge::runner().reaped_children.size() == 1);
        assert(test_bridge::runner().killed_children.empty());
        assert(test_bridge::runner().live_children.empty());
        const auto &spawn = test_bridge::runner().spawns[0];
        assert(spawn.output_fd == borrowed_write_fd);
        assert(spawn.argv.size() == 5);
        assert(spawn.argv[0] == "/system/bin/crash_dump_bridge");
        assert(spawn.argv[1] == std::to_string(offset));
        assert(spawn.argv[2] == "/data/local/tmp/target.elf");
        assert(spawn.argv[3] == std::to_string(length));
        assert(spawn.argv[4] == "s");

        const auto pipe = pipe_for(fake(), read_fd);
        assert(pipe != nullptr);
        assert(pipe->data.size() == payload.size());
        assert(std::equal(payload.begin(), payload.end(),
                          pipe->data.begin()));
        assert(is_open(fake(), read_fd));
        assert(is_open(fake(), borrowed_write_fd));
        assert(fake().closed_fds.empty());
        assert(!fake().double_close);
        platform::close_fd(read_fd);
        platform::close_fd(borrowed_write_fd);
        assert(!fake().double_close);

        test_bridge::reset_all(0, 0x00);
        assert(platform::create_pipe(pipe_fds) == 0);
        CrashDumpBridge edge_bridge("/helper", "/target", 9);
        PageAccess edge_access = edge_bridge.access();
        constexpr std::uint64_t kMaxInt64 =
                static_cast<std::uint64_t>(
                        std::numeric_limits<std::int64_t>::max());
        assert(page_access::stage_exact(
                       edge_access, -1, kMaxInt64, pipe_fds[1], 1) == 1);
        assert(test_bridge::runner().spawns[0].argv[1] ==
               "9223372036854775807");
        assert(test_bridge::runner().spawns[0].argv[3] == "1");
        assert(is_open(fake(), pipe_fds[0]));
        assert(is_open(fake(), pipe_fds[1]));
        platform::close_fd(pipe_fds[0]);
        platform::close_fd(pipe_fds[1]);
        assert(!fake().double_close);
    }

    void test_read_at_success_and_pipe_ownership() {
        test_bridge::reset_all(512, 0xCC);
        const std::uint64_t offset = 123;
        const std::size_t length = 64;
        const std::vector<std::byte> payload = make_payload(length, 9);
        test_bridge::place_payload(offset, payload);

        CrashDumpBridge bridge("/system/bin/helper", "/data/target", 250);
        PageAccess access = bridge.access();
        std::array<std::byte, length> buffer{};
        errno = 0;
        const std::int64_t got = page_access::read_at(
                access, -1, buffer.data(), buffer.size(), offset);
        assert(got == static_cast<std::int64_t>(length));
        assert(errno == 0);
        assert(std::memcmp(buffer.data(), payload.data(),
                           payload.size()) == 0);
        assert(!test_bridge::runner().protocol_error);
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().last_timeout_ms == 250);
        assert(test_bridge::runner().reaped_children.size() == 1);
        assert(test_bridge::runner().killed_children.empty());
        assert(test_bridge::runner().live_children.empty());
        const auto &spawn = test_bridge::runner().spawns[0];
        assert(spawn.argv.size() == 5);
        assert(spawn.argv[0] == "/system/bin/helper");
        assert(spawn.argv[1] == std::to_string(offset));
        assert(spawn.argv[2] == "/data/target");
        assert(spawn.argv[3] == std::to_string(length));
        assert(spawn.argv[4] == "r");

        assert(fake().pipes_created == 1);
        assert(fake().opened_fds.size() == 2);
        const std::int32_t read_fd = fake().opened_fds[0];
        const std::int32_t write_fd = fake().opened_fds[1];
        assert(spawn.output_fd == write_fd);
        assert(fake().closed_fds.size() == 2);
        assert(std::find(fake().closed_fds.begin(),
                         fake().closed_fds.end(),
                         read_fd) != fake().closed_fds.end());
        assert(std::find(fake().closed_fds.begin(),
                         fake().closed_fds.end(),
                         write_fd) != fake().closed_fds.end());
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
        assert(!fake().read_while_write_open);
        assert(!test_bridge::runner().read_before_wait);
        assert(fake().read_calls >= 1);
    }

    void test_helper_nonzero_and_spawn_failures() {
        test_bridge::reset_all(128, 0x00);
        std::int32_t pipe_fds[2] = {-1, -1};
        assert(platform::create_pipe(pipe_fds) == 0);
        CrashDumpBridge bridge("/helper", "/target", 111);
        PageAccess access = bridge.access();
        test_bridge::runner().wait_error = EIO;
        errno = 0;
        assert(page_access::stage_exact(
                       access, -1, 10, pipe_fds[1], 8) == -1);
        assert(errno == EIO);
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().reaped_children.size() == 1);
        assert(test_bridge::runner().killed_children.empty());
        assert(is_open(fake(), pipe_fds[0]));
        assert(is_open(fake(), pipe_fds[1]));
        assert(fake().closed_fds.empty());
        platform::close_fd(pipe_fds[0]);
        platform::close_fd(pipe_fds[1]);
        assert(!fake().double_close);

        test_bridge::reset_all(64, 0x33);
        test_bridge::runner().wait_error = ENXIO;
        std::array<std::byte, 16> buffer{};
        CrashDumpBridge read_bridge("/helper", "/target", 111);
        errno = 0;
        assert(page_access::read_at(read_bridge.access(), -1,
                                    buffer.data(), buffer.size(), 0) == -1);
        assert(errno == ENXIO);
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().reaped_children.size() == 1);
        assert(test_bridge::runner().killed_children.empty());
        assert(fake().pipes_created == 1);
        assert(fake().open_fds.empty());
        assert(fake().closed_fds.size() == 2);
        assert(!fake().double_close);
        assert(!fake().read_while_write_open);
        assert(!test_bridge::runner().read_before_wait);
        assert(fake().read_calls == 0);

        test_bridge::reset_all(32, 0x00);
        assert(platform::create_pipe(pipe_fds) == 0);
        CrashDumpBridge spawn_bridge("/helper", "/target", 111);
        test_bridge::runner().spawn_failure = true;
        test_bridge::runner().spawn_error = EAGAIN;
        errno = 0;
        assert(page_access::stage_exact(
                       spawn_bridge.access(), -1, 0, pipe_fds[1], 4) == -1);
        assert(errno == EAGAIN);
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 0);
        assert(test_bridge::runner().spawns.empty());
        assert(is_open(fake(), pipe_fds[0]));
        assert(is_open(fake(), pipe_fds[1]));
        assert(fake().closed_fds.empty());
        platform::close_fd(pipe_fds[0]);
        platform::close_fd(pipe_fds[1]);
        assert(!fake().double_close);

        test_bridge::reset_all(32, 0x00);
        test_bridge::runner().spawn_failure = true;
        test_bridge::runner().spawn_error = ENOMEM;
        CrashDumpBridge read_spawn_bridge("/helper", "/target", 111);
        errno = 0;
        assert(page_access::read_at(read_spawn_bridge.access(), -1,
                                    buffer.data(), buffer.size(), 0) == -1);
        assert(errno == ENOMEM);
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 0);
        assert(fake().pipes_created == 1);
        assert(fake().open_fds.empty());
        assert(fake().closed_fds.size() == 2);
        assert(!fake().double_close);

        test_bridge::reset_all(64, 0x44);
        fail_next(Op::ReadPipe, EIO);
        CrashDumpBridge read_error_bridge("/helper", "/target", 111);
        errno = 0;
        assert(page_access::read_at(read_error_bridge.access(), -1,
                                    buffer.data(), buffer.size(), 0) == -1);
        assert(errno == EIO);
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().reaped_children.size() == 1);
        assert(test_bridge::runner().killed_children.empty());
        assert(fake().open_fds.empty());
        assert(fake().closed_fds.size() == 2);
        assert(!fake().double_close);
        assert(!fake().read_while_write_open);
    }

    void test_timeout_kills_and_reaps() {
        test_bridge::reset_all(64, 0x00);
        std::int32_t pipe_fds[2] = {-1, -1};
        assert(platform::create_pipe(pipe_fds) == 0);
        CrashDumpBridge bridge("/helper", "/target", 77);
        test_bridge::runner().timeout = true;
        errno = 0;
        assert(page_access::stage_exact(
                       bridge.access(), -1, 0, pipe_fds[1], 16) == -1);
        assert(errno == ETIMEDOUT);
        assert(test_bridge::runner().last_timeout_ms == 77);
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().killed_children.size() == 1);
        assert(test_bridge::runner().reaped_children.size() == 1);
        assert(test_bridge::runner().spawns.size() == 1);
        assert(test_bridge::runner().killed_children[0] ==
               test_bridge::runner().spawns[0].token);
        assert(test_bridge::runner().killed_children[0] ==
               test_bridge::runner().reaped_children[0]);
        assert(test_bridge::runner().live_children.empty());
        assert(is_open(fake(), pipe_fds[0]));
        assert(is_open(fake(), pipe_fds[1]));
        assert(fake().closed_fds.empty());
        platform::close_fd(pipe_fds[0]);
        platform::close_fd(pipe_fds[1]);
        assert(!fake().double_close);

        test_bridge::reset_all(64, 0x55);
        test_bridge::runner().timeout = true;
        test_bridge::runner().use_scripted_output = true;
        test_bridge::runner().scripted_output.assign(5, std::byte{0xA7});
        std::array<std::byte, 16> buffer{};
        CrashDumpBridge read_bridge("/helper", "/target", 55);
        errno = 0;
        assert(page_access::read_at(read_bridge.access(), -1,
                                    buffer.data(), buffer.size(), 0) == -1);
        assert(errno == ETIMEDOUT);
        assert(test_bridge::runner().last_timeout_ms == 55);
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().killed_children.size() == 1);
        assert(test_bridge::runner().reaped_children.size() == 1);
        assert(test_bridge::runner().live_children.empty());
        assert(!test_bridge::runner().read_before_wait);
        for (const std::byte byte : buffer) {
            assert(byte == std::byte{0});
        }
        assert(fake().read_calls == 0);
        assert(fake().open_fds.empty());
        assert(fake().closed_fds.size() == 2);
        assert(!fake().double_close);
        assert(!fake().read_while_write_open);
    }

    void test_short_and_eintr_pipe_reads() {
        test_bridge::reset_all(128, 0x00);
        const std::uint64_t offset = 7;
        const std::size_t length = 64;
        const std::vector<std::byte> payload = make_payload(length, 13);
        test_bridge::place_payload(offset, payload);
        short_next(Op::ReadPipe, 7);
        fail_next(Op::ReadPipe, EINTR);
        short_next(Op::ReadPipe, 5);
        short_next(Op::ReadPipe, 11);
        short_next(Op::ReadPipe, 1);
        normal_next(Op::ReadPipe);

        CrashDumpBridge bridge("/helper", "/target", 200);
        std::array<std::byte, length> buffer{};
        errno = 0;
        const std::int64_t got = page_access::read_at(
                bridge.access(), -1, buffer.data(), buffer.size(), offset);
        assert(got == static_cast<std::int64_t>(length));
        assert(fake().read_calls == 6);
        assert(std::memcmp(buffer.data(), payload.data(),
                           payload.size()) == 0);
        assert(fake().open_fds.empty());
        assert(fake().closed_fds.size() == 2);
        assert(!fake().double_close);
        assert(!fake().read_while_write_open);
        assert(!test_bridge::runner().protocol_error);
        assert(!test_bridge::runner().read_before_wait);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().reaped_children.size() == 1);

        test_bridge::reset_all(128, 0x00);
        test_bridge::runner().use_scripted_output = true;
        test_bridge::runner().scripted_output.assign(10, std::byte{0x7E});
        CrashDumpBridge short_bridge("/helper", "/target", 200);
        std::array<std::byte, 20> short_buffer{};
        errno = 0;
        const std::int64_t got_short = page_access::read_at(
                short_bridge.access(), -1, short_buffer.data(),
                short_buffer.size(), 0);
        assert(got_short == 10);
        assert(errno == 0);
        for (std::size_t i = 0; i < 10; ++i) {
            assert(short_buffer[i] == std::byte{0x7E});
        }
        assert(short_buffer[10] == std::byte{0});
        assert(fake().read_calls == 2);
        assert(fake().open_fds.empty());
        assert(fake().closed_fds.size() == 2);
        assert(!fake().double_close);
        assert(!fake().read_while_write_open);
        assert(!test_bridge::runner().read_before_wait);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().reaped_children.size() == 1);
    }

    void test_invalid_inputs() {
        test_bridge::reset_all(64, 0x00);
        std::array<std::byte, 8> buffer{};

        CrashDumpBridge no_helper("", "/target", 10);
        assert(!no_helper.valid());
        PageAccess no_helper_access = no_helper.access();
        errno = 0;
        assert(page_access::stage_exact(
                       no_helper_access, -1, 0, -1, 4) == -1);
        assert(errno == EINVAL);
        errno = 0;
        assert(page_access::read_at(
                       no_helper_access, -1, buffer.data(),
                       buffer.size(), 0) == -1);
        assert(errno == EINVAL);

        CrashDumpBridge no_target("/helper", "", 10);
        assert(!no_target.valid());
        errno = 0;
        assert(page_access::stage_exact(
                       no_target.access(), -1, 0, -1, 4) == -1);
        assert(errno == EINVAL);
        errno = 0;
        assert(page_access::read_at(
                       no_target.access(), -1, buffer.data(),
                       buffer.size(), 0) == -1);
        assert(errno == EINVAL);

        const char embedded_nul[] = {'/', 'h', '\0', 'x'};
        CrashDumpBridge embedded_helper(
                std::string_view(embedded_nul, sizeof(embedded_nul)),
                "/target", 10);
        assert(!embedded_helper.valid());
        errno = 0;
        assert(page_access::stage_exact(
                       embedded_helper.access(), -1, 0, -1, 4) == -1);
        assert(errno == EINVAL);

        const std::string too_long(CrashDumpBridge::kMaxPathLength, 'a');
        CrashDumpBridge long_bridge(too_long, "/target", 10);
        assert(!long_bridge.valid());
        errno = 0;
        assert(page_access::stage_exact(
                       long_bridge.access(), -1, 0, -1, 4) == -1);
        assert(errno == ENAMETOOLONG);

        const std::string max_path(
                CrashDumpBridge::kMaxPathLength - 1, 'a');
        CrashDumpBridge max_bridge(max_path, "/target", 10);
        assert(max_bridge.valid());

        std::int32_t pipe_fds[2] = {-1, -1};
        assert(platform::create_pipe(pipe_fds) == 0);
        CrashDumpBridge valid_bridge("/helper", "/target", 10);
        PageAccess valid_access = valid_bridge.access();
        constexpr std::uint64_t kMaxInt64 =
                static_cast<std::uint64_t>(
                        std::numeric_limits<std::int64_t>::max());

        errno = 0;
        assert(page_access::stage_exact(
                       valid_access, -1, 0, pipe_fds[1], 0) == -1);
        assert(errno == EINVAL);
        errno = 0;
        assert(page_access::stage_exact(
                       valid_access, -1, kMaxInt64 + 1,
                       pipe_fds[1], 4) == -1);
        assert(errno == EOVERFLOW);
        errno = 0;
        assert(page_access::stage_exact(
                       valid_access, -1, 0, -1, 4) == -1);
        assert(errno == EBADF);
        if (std::numeric_limits<std::size_t>::max() >
            static_cast<std::size_t>(kMaxInt64)) {
            const auto too_much_length =
                    static_cast<std::size_t>(kMaxInt64) + 1;
            errno = 0;
            assert(page_access::stage_exact(
                           valid_access, -1, 0, pipe_fds[1],
                           too_much_length) == -1);
            assert(errno == EOVERFLOW);
            errno = 0;
            assert(page_access::read_at(
                           valid_access, -1, buffer.data(),
                           too_much_length, 0) == -1);
            assert(errno == EOVERFLOW);
        }

        errno = 0;
        assert(page_access::read_at(
                       valid_access, -1, nullptr, buffer.size(), 0) == -1);
        assert(errno == EINVAL);
        errno = 0;
        assert(page_access::read_at(
                       valid_access, -1, buffer.data(), 0, 0) == -1);
        assert(errno == EINVAL);
        errno = 0;
        assert(page_access::read_at(
                       valid_access, -1, buffer.data(), buffer.size(),
                       kMaxInt64 + 1) == -1);
        assert(errno == EOVERFLOW);
        errno = 0;
        assert(CrashDumpBridge::stage_exact(
                       nullptr, 0, pipe_fds[1], 1) == -1);
        assert(errno == EINVAL);
        errno = 0;
        assert(CrashDumpBridge::read_at(
                       nullptr, buffer.data(), buffer.size(), 0) == -1);
        assert(errno == EINVAL);

        assert(test_bridge::runner().spawn_calls == 0);
        assert(test_bridge::runner().wait_calls == 0);
        assert(fake().pipes_created == 1);
        assert(is_open(fake(), pipe_fds[0]));
        assert(is_open(fake(), pipe_fds[1]));
        assert(fake().closed_fds.empty());
        assert(!fake().double_close);
        platform::close_fd(pipe_fds[0]);
        platform::close_fd(pipe_fds[1]);

        test_bridge::reset_all(64, 0x00);
        fail_next(Op::CreatePipe, EMFILE);
        CrashDumpBridge pipe_fail_bridge("/helper", "/target", 10);
        errno = 0;
        assert(page_access::read_at(
                       pipe_fail_bridge.access(), -1, buffer.data(),
                       buffer.size(), 0) == -1);
        assert(errno == EMFILE);
        assert(test_bridge::runner().spawn_calls == 0);
        assert(test_bridge::runner().wait_calls == 0);
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
    }

    void test_fd_ownership_preserves_unrelated_and_repeated_use() {
        test_bridge::reset_all(128, 0x00);
        const std::vector<std::byte> payload = make_payload(16, 21);
        test_bridge::place_payload(0, payload);
        const std::int32_t unrelated = platform::open_tcp_socket();
        assert(unrelated >= 0);
        std::int32_t pipe_fds[2] = {-1, -1};
        assert(platform::create_pipe(pipe_fds) == 0);
        const std::int32_t borrowed_read = pipe_fds[0];
        const std::int32_t borrowed_write = pipe_fds[1];
        CrashDumpBridge bridge("/helper", "/target", 100);
        PageAccess access = bridge.access();

        assert(page_access::stage_exact(
                       access, -1, 0, borrowed_write, 16) == 16);
        assert(is_open(fake(), unrelated));
        assert(is_open(fake(), borrowed_read));
        assert(is_open(fake(), borrowed_write));
        assert(fake().closed_fds.empty());

        std::array<std::byte, 16> buffer{};
        assert(page_access::read_at(
                       access, -1, buffer.data(), buffer.size(), 0) == 16);
        assert(std::memcmp(buffer.data(), payload.data(),
                           payload.size()) == 0);
        assert(is_open(fake(), unrelated));
        assert(is_open(fake(), borrowed_read));
        assert(is_open(fake(), borrowed_write));
        assert(fake().closed_fds.size() == 2);
        for (const std::int32_t closed : fake().closed_fds) {
            assert(closed != unrelated);
            assert(closed != borrowed_read);
            assert(closed != borrowed_write);
        }
        assert(fake().open_fds.size() == 3);

        assert(page_access::read_at(
                       access, -1, buffer.data(), buffer.size(), 0) == 16);
        assert(fake().closed_fds.size() == 4);
        assert(is_open(fake(), unrelated));
        assert(is_open(fake(), borrowed_read));
        assert(is_open(fake(), borrowed_write));
        assert(!fake().double_close);
        assert(!fake().read_while_write_open);
        assert(!test_bridge::runner().protocol_error);
        assert(!test_bridge::runner().read_before_wait);
        assert(test_bridge::runner().spawn_calls == 3);
        assert(test_bridge::runner().wait_calls == 3);

        platform::close_fd(unrelated);
        platform::close_fd(borrowed_read);
        platform::close_fd(borrowed_write);
        assert(fake().open_fds.empty());
        assert(!fake().double_close);
    }

    void test_bridge_patch_transaction_integration() {
        test_bridge::reset_all(1024, 0x00);
        constexpr std::uint64_t kOffset = 128;
        constexpr std::size_t kLength = 32;
        const std::vector<std::byte> original =
                make_payload(kLength, 31);
        const std::vector<std::byte> replacement =
                make_payload(kLength, 41);
        test_bridge::place_payload(kOffset, original);

        CrashDumpBridge bridge("/system/bin/crash_dump_helper",
                               "/data/local/tmp/target", 300);
        PageAccess access = bridge.access();
        assert(access.valid());
        assert(access.context == &bridge);

        PatchTransaction tx;
        assert(tx.prepare() == 0);
        const RegisterResult reg =
                tx.register_region(-1, kOffset, kLength, access);
        assert(reg.ok());
        assert(reg.id == 0);
        assert(file_matches(fake(), kOffset, original));
        assert(test_bridge::runner().spawn_calls == 1);
        assert(test_bridge::runner().wait_calls == 1);
        assert(test_bridge::runner().spawns.size() == 1);

        const std::span<const std::byte> snapshot =
                tx.original_bytes(reg.id);
        assert(snapshot.size() == original.size());
        assert(std::equal(snapshot.begin(), snapshot.end(),
                          original.begin(), original.end()));
        const PatchResult patched =
                tx.patch(reg.id, snapshot, replacement);
        assert(patched.ok());
        assert(patched.error_number == 0);
        assert(patched.writer_step == WriterStep::None);
        assert(file_matches(fake(), kOffset, replacement));
        assert(fake().records_flushed == 1);
        assert(fake().open_fds.size() == 4);
        assert(test_bridge::runner().spawn_calls == 4);
        assert(test_bridge::runner().wait_calls == 4);
        assert(test_bridge::runner().spawns.size() == 4);
        const std::vector<std::string> first_modes = {
                "r", "r", "s", "r"};
        for (std::size_t i = 0; i < first_modes.size(); ++i) {
            const test_bridge::SpawnedChild &spawn =
                    test_bridge::runner().spawns[i];
            assert(spawn.argv.size() == 5);
            assert(spawn.argv[0] == "/system/bin/crash_dump_helper");
            assert(spawn.argv[1] == "128");
            assert(spawn.argv[2] == "/data/local/tmp/target");
            assert(spawn.argv[3] == "32");
            assert(spawn.argv[4] == first_modes[i]);
        }

        /* Fail every restore helper spawn during the first disarm pass: the
         * writer exhausts its attempt budget, the region stays dirty, and
         * destroy() refuses to release the writer. */
        test_bridge::runner().fail_s_spawn_error = EIO;
        const DisarmResult failed_disarm = tx.disarm();
        assert(!failed_disarm.clean());
        assert(failed_disarm.restored == 0);
        assert(failed_disarm.skipped == 0);
        assert(failed_disarm.dirty_regions.size() == 1);
        assert(failed_disarm.dirty_regions[0] == reg.id);
        assert(file_matches(fake(), kOffset, replacement));
        assert(!tx.destroy());
        assert(tx.prepared());
        assert(fake().open_fds.size() == 4);
        assert(test_bridge::runner().spawn_calls ==
               4 + 2 + static_cast<std::int32_t>(kDefaultAttemptBudget));
        assert(test_bridge::runner().wait_calls == 6);
        assert(test_bridge::runner().spawns.size() == 6);
        assert(test_bridge::runner().spawns[4].argv[4] == "r");
        assert(test_bridge::runner().spawns[5].argv[4] == "r");
        assert(test_bridge::runner().live_children.empty());

        test_bridge::runner().fail_s_spawn_error = 0;
        const DisarmResult retried = tx.disarm();
        assert(retried.clean());
        assert(retried.restored == 1);
        assert(retried.skipped == 0);
        assert(retried.dirty_regions.empty());
        assert(file_matches(fake(), kOffset, original));
        assert(fake().records_flushed == 2);
        assert(test_bridge::runner().spawn_calls ==
               4 + 2 + static_cast<std::int32_t>(kDefaultAttemptBudget) + 4);
        assert(test_bridge::runner().wait_calls == 10);
        assert(test_bridge::runner().spawns.size() == 10);
        assert(test_bridge::runner().reaped_children.size() == 10);
        const std::vector<std::string> retry_modes = {
                "r", "s", "r", "r"};
        for (std::size_t i = 0; i < retry_modes.size(); ++i) {
            assert(test_bridge::runner().spawns[6 + i].argv[4] ==
                   retry_modes[i]);
        }

        assert(tx.destroy());
        assert(fake().open_fds.empty());
        assert(test_bridge::runner().live_children.empty());
        assert(test_bridge::runner().killed_children.empty());
        assert(!test_bridge::runner().protocol_error);
        assert(!test_bridge::runner().read_before_wait);
        assert(!fake().double_close);
        assert(!fake().protocol_violation);
        assert(!fake().read_while_write_open);
    }
} // namespace

int main() {
    test_stage_exact_success_and_arguments();
    test_read_at_success_and_pipe_ownership();
    test_helper_nonzero_and_spawn_failures();
    test_timeout_kills_and_reaps();
    test_short_and_eintr_pipe_reads();
    test_invalid_inputs();
    test_fd_ownership_preserves_unrelated_and_repeated_use();
    test_bridge_patch_transaction_integration();
    std::puts("crash_dump_bridge_test: ok");
    return 0;
}
