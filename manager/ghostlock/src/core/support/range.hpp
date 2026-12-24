#ifndef LSPRIVILEGE_SUPPORT_RANGE_HPP
#define LSPRIVILEGE_SUPPORT_RANGE_HPP

#include <concepts>
#include <limits>

namespace lsprivilege::support {
    template<std::unsigned_integral T>
    [[nodiscard]] bool checked_add(T left, T right, T &out) noexcept {
        if (left > std::numeric_limits<T>::max() - right) return false;
        out = static_cast<T>(left + right);
        return true;
    }

    /* Half-open [begin, end) overlap; callers validate the bounds first. */
    template<std::unsigned_integral T>
    [[nodiscard]] constexpr bool ranges_overlap(
            T begin_a, T end_a, T begin_b, T end_b) noexcept {
        return begin_a < end_b && begin_b < end_a;
    }
} // namespace lsprivilege::support

#endif
