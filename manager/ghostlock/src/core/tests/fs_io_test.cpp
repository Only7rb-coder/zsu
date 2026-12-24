/* Host behavior test for the platform filesystem and complete-I/O primitives.
 * Runs against a real temporary directory on the host. */

#include "../platform/fs.hpp"
#include "../platform/io.hpp"

#include <array>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <unistd.h>
#include <vector>

using namespace lsprivilege;

namespace {
    std::string make_temp_dir() {
        char pattern[] = "/tmp/lsp_fs_io_test_XXXXXX";
        const char *created = mkdtemp(pattern);
        assert(created != nullptr);
        return std::string(created);
    }

    void write_file(const std::string &path, const std::string &contents) {
        const int32_t fd = ::open(path.c_str(),
                                  O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
                                  0600);
        assert(fd >= 0);
        const std::string data = contents;
        const ssize_t written = ::write(fd, data.data(), data.size());
        assert(written == static_cast<ssize_t>(data.size()));
        assert(::close(fd) == 0);
    }
} // namespace

int32_t main(void) {
    const std::string root = make_temp_dir();
    const std::string file = root + "/marker";
    const std::string subdir = root + "/gate";

    auto state = platform::path_state(file.c_str());
    assert(state.has_value() && *state == platform::PathState::Missing);
    write_file(file, "x");
    state = platform::path_state(file.c_str());
    assert(state.has_value() && *state == platform::PathState::Present);

    assert(platform::create_directory_exclusive(subdir.c_str(), 0700)
                   .has_value());
    const auto duplicate =
            platform::create_directory_exclusive(subdir.c_str(), 0700);
    assert(!duplicate.has_value() &&
           duplicate.error().code.value() == EEXIST);

    const std::string marker = subdir + "/ready";
    assert(platform::create_marker(marker.c_str()).has_value());
    assert(platform::create_marker(marker.c_str()).has_value());
    state = platform::path_state(marker.c_str());
    assert(state.has_value() && *state == platform::PathState::Present);

    const std::string payload = "complete-io";
    const std::string io_path = subdir + "/payload";
    const int32_t fd = ::open(io_path.c_str(),
                              O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    assert(fd >= 0);
    const std::span<const std::byte> out_bytes(
            reinterpret_cast<const std::byte *>(payload.data()),
            payload.size());
    assert(platform::write_all(fd, out_bytes).has_value());
    assert(::lseek(fd, 0, SEEK_SET) == 0);
    std::array<std::byte, 16> in_bytes{};
    assert(platform::read_exact(
                   fd, std::span<std::byte>(in_bytes).first(payload.size()))
                   .has_value());
    assert(std::memcmp(in_bytes.data(), payload.data(), payload.size()) == 0);
    const auto short_read = platform::read_exact(fd, in_bytes);
    assert(!short_read.has_value() &&
           short_read.error().code.value() == EIO);
    assert(::close(fd) == 0);

    std::vector<std::byte> contents;
    std::int32_t error_number = 0;
    assert(platform::read_file_bounded(io_path, 64, contents, error_number) ==
           platform::BoundedReadError::Ok);
    assert(contents.size() == payload.size());
    assert(platform::read_file_bounded(io_path, 4, contents, error_number) ==
           platform::BoundedReadError::TooLarge);
    assert(error_number == EFBIG);
    const std::string empty_path = subdir + "/empty";
    write_file(empty_path, "");
    assert(platform::read_file_bounded(empty_path, 64, contents,
                                       error_number) ==
           platform::BoundedReadError::Empty);
    assert(platform::read_file_bounded(subdir + "/missing", 64, contents,
                                       error_number) ==
           platform::BoundedReadError::OpenFailed);

    assert(platform::remove_file_if_exists(file.c_str()).has_value());
    assert(platform::remove_file_if_exists(file.c_str()).has_value());
    state = platform::path_state(file.c_str());
    assert(state.has_value() && *state == platform::PathState::Missing);
    assert(platform::remove_file_if_exists(marker.c_str()).has_value());
    assert(platform::remove_file_if_exists(io_path.c_str()).has_value());
    assert(platform::remove_file_if_exists(empty_path.c_str()).has_value());
    assert(platform::remove_directory_if_exists(subdir.c_str()).has_value());
    assert(platform::remove_directory_if_exists(subdir.c_str()).has_value());
    assert(platform::remove_directory_if_exists(root.c_str()).has_value());

    puts("fs_io_test: ok");
    return 0;
}
