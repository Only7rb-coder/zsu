/* Host fixed-vector test for the SELinux enforce reader. Callers keep their
 * own conservative mappings; this locks the raw five-state outcome. */

#include "../platform/selinux.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <unistd.h>

using namespace lsprivilege;

namespace {
    std::string make_temp_dir() {
        char pattern[] = "/tmp/lsp_selinux_test_XXXXXX";
        const char *created = mkdtemp(pattern);
        assert(created != nullptr);
        return std::string(created);
    }

    void write_file(const std::string &path, const char *contents) {
        const int32_t fd = ::open(path.c_str(),
                                  O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
                                  0600);
        assert(fd >= 0);
        const std::string data(contents);
        const ssize_t written = ::write(fd, data.data(), data.size());
        assert(written == static_cast<ssize_t>(data.size()));
        assert(::close(fd) == 0);
    }
} // namespace

int32_t main(void) {
    const std::string root = make_temp_dir();
    const std::string node = root + "/enforce";

    write_file(node, "0\n");
    assert(platform::read_enforce_at(node.c_str()) ==
           platform::EnforceStatus::Permissive);
    write_file(node, "1\n");
    assert(platform::read_enforce_at(node.c_str()) ==
           platform::EnforceStatus::Enforcing);
    write_file(node, "2\n");
    assert(platform::read_enforce_at(node.c_str()) ==
           platform::EnforceStatus::Unexpected);
    write_file(node, "");
    assert(platform::read_enforce_at(node.c_str()) ==
           platform::EnforceStatus::ReadFailed);
    assert(platform::read_enforce_at((root + "/missing").c_str()) ==
           platform::EnforceStatus::OpenFailed);

    assert(::unlink(node.c_str()) == 0);
    assert(::rmdir(root.c_str()) == 0);

    puts("selinux_test: ok");
    return 0;
}
