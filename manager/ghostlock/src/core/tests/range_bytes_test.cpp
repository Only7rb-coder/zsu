/* Host fixed-vector test for checked arithmetic, half-open range overlap, and
 * little-endian load/store helpers. */

#include "../support/bytes.hpp"
#include "../support/range.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>

using namespace lsprivilege;

int32_t main(void) {
    std::uint64_t sum64 = 0;
    assert(support::checked_add(std::uint64_t{1}, std::uint64_t{2}, sum64) &&
           sum64 == 3);
    constexpr std::uint64_t kMax64 =
            std::numeric_limits<std::uint64_t>::max();
    assert(support::checked_add(kMax64 - 1, std::uint64_t{1}, sum64) &&
           sum64 == kMax64);
    assert(!support::checked_add(kMax64, std::uint64_t{1}, sum64));
    assert(sum64 == kMax64);

    std::size_t sum_size = 0;
    assert(!support::checked_add(std::numeric_limits<std::size_t>::max(),
                                 std::size_t{2}, sum_size));

    assert(support::ranges_overlap(std::uint64_t{0}, std::uint64_t{4},
                                   std::uint64_t{2}, std::uint64_t{6}));
    assert(!support::ranges_overlap(std::uint64_t{0}, std::uint64_t{4},
                                    std::uint64_t{4}, std::uint64_t{6}));
    assert(support::ranges_overlap(std::uint64_t{0}, std::uint64_t{8},
                                   std::uint64_t{2}, std::uint64_t{3}));
    assert(!support::ranges_overlap(std::uint64_t{5}, std::uint64_t{6},
                                    std::uint64_t{0}, std::uint64_t{4}));
    assert(support::ranges_overlap(std::size_t{3}, std::size_t{5},
                                   std::size_t{0}, std::size_t{4}));

    std::array<std::byte, 16> bytes{};
    assert(support::write_le(bytes, 0, std::uint16_t{0x1234}));
    assert(bytes[0] == std::byte{0x34} && bytes[1] == std::byte{0x12});
    assert(support::write_le(bytes, 2, std::uint32_t{0x89ABCDEF}));
    assert(bytes[2] == std::byte{0xEF} && bytes[3] == std::byte{0xCD} &&
           bytes[4] == std::byte{0xAB} && bytes[5] == std::byte{0x89});
    assert(support::write_le(bytes, 8, std::uint64_t{0x0102030405060708}));
    assert(bytes[8] == std::byte{0x08} && bytes[15] == std::byte{0x01});

    std::uint16_t value16 = 0;
    std::uint32_t value32 = 0;
    std::uint64_t value64 = 0;
    const std::span<const std::byte> view(bytes);
    assert(support::read_le(view, 0, value16) && value16 == 0x1234);
    assert(support::read_le(view, 2, value32) && value32 == 0x89ABCDEF);
    assert(support::read_le(view, 8, value64) &&
           value64 == 0x0102030405060708);

    assert(!support::read_le(view, 15, value16));
    assert(!support::read_le(view, 16, value16));
    assert(!support::read_le(view, 14, value32));
    assert(!support::read_le(view, 9, value64));
    assert(!support::write_le(bytes, 15, std::uint16_t{1}));
    assert(!support::write_le(bytes, 13, std::uint32_t{1}));
    assert(!support::write_le(bytes, 9, std::uint64_t{1}));

    std::array<std::uint8_t, 8> wire{};
    support::write_le_bytes(wire.data(), 0x1122334455667788ULL, 8);
    assert(wire[0] == 0x88 && wire[7] == 0x11);
    assert(support::read_le_bytes(wire.data(), 8) == 0x1122334455667788ULL);
    support::write_le_bytes(wire.data(), 0xA1B2, 2);
    assert(wire[0] == 0xB2 && wire[1] == 0xA1);
    assert(support::read_le_bytes(wire.data(), 2) == 0xA1B2);
    support::write_le_bytes(wire.data(), 0xCAFEBABE, 4);
    assert(support::read_le_bytes(wire.data(), 4) == 0xCAFEBABE);

    puts("range_bytes_test: ok");
    return 0;
}
