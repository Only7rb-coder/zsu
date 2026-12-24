#include "support/bytes.hpp"

#include <cstring>

namespace lsprivilege::support {
    void put64(unsigned char *p, std::size_t off, std::uint64_t value) {
        std::memcpy(p + off, &value, sizeof(value));
    }

    void put32(unsigned char *p, std::size_t off, std::uint32_t value) {
        std::memcpy(p + off, &value, sizeof(value));
    }
} // namespace lsprivilege::support
