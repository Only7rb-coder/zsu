#include "platform/selinux.hpp"

#include "support/native_resource.hpp"

#include <array>
#include <fcntl.h>
#include <unistd.h>

namespace lsprivilege::platform {
    EnforceStatus read_enforce_at(const char *path) noexcept {
        support::UniqueFd fd(::open(path, O_RDONLY | O_CLOEXEC));
        if (!fd.valid()) return EnforceStatus::OpenFailed;
        std::array<char, 4> buffer{};
        const ssize_t count = ::read(fd.get(), buffer.data(), buffer.size());
        if (count <= 0) return EnforceStatus::ReadFailed;
        if (buffer[0] == '0') return EnforceStatus::Permissive;
        if (buffer[0] == '1') return EnforceStatus::Enforcing;
        return EnforceStatus::Unexpected;
    }

    EnforceStatus read_enforce() noexcept {
        return read_enforce_at("/sys/fs/selinux/enforce");
    }
} // namespace lsprivilege::platform
