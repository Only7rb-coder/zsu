#ifndef LSPRIVILEGE_SUPPORT_BYTES_HPP
#define LSPRIVILEGE_SUPPORT_BYTES_HPP

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>

namespace lsprivilege::support {
    /* Bounds-checked little-endian load/store for cold parsing paths. */
    template<std::unsigned_integral T>
    [[nodiscard]] bool read_le(std::span<const std::byte> bytes,
                               std::size_t offset, T &out) noexcept {
        if (offset > bytes.size() || bytes.size() - offset < sizeof(T)) {
            return false;
        }
        std::uint64_t value = 0;
        for (unsigned int index = 0; index < sizeof(T); ++index) {
            value |= static_cast<std::uint64_t>(
                    std::to_integer<unsigned int>(bytes[offset + index]))
                     << (8U * index);
        }
        out = static_cast<T>(value);
        return true;
    }

    template<std::unsigned_integral T>
    [[nodiscard]] bool write_le(std::span<std::byte> bytes,
                                std::size_t offset, T value) noexcept {
        if (offset > bytes.size() || bytes.size() - offset < sizeof(T)) {
            return false;
        }
        for (unsigned int index = 0; index < sizeof(T); ++index) {
            bytes[offset + index] = static_cast<std::byte>(
                    (value >> (8U * index)) & 0xFFU);
        }
        return true;
    }

    /* Unchecked variable-width wire helpers: the caller has already validated
     * the available range (PRIV1 codec). */
    [[nodiscard]] inline std::uint64_t read_le_bytes(
            const std::uint8_t *bytes, std::size_t width) noexcept {
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < width; i++) {
            value |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
        }
        return value;
    }

    inline void write_le_bytes(std::uint8_t *bytes, std::uint64_t value,
                               std::size_t width) noexcept {
        for (std::size_t i = 0; i < width; i++) {
            bytes[i] = static_cast<std::uint8_t>(value >> (8 * i));
        }
    }

    /* Native-endian stores for the payload writers; the callers have already
     * validated the destination range. Out-of-line to keep the original call
     * shape on the attack path. */
    void put32(unsigned char *p, std::size_t off, std::uint32_t value);

    void put64(unsigned char *p, std::size_t off, std::uint64_t value);
} // namespace lsprivilege::support

#endif
