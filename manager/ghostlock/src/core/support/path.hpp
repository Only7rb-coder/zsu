#ifndef LSPRIVILEGE_SUPPORT_PATH_HPP
#define LSPRIVILEGE_SUPPORT_PATH_HPP

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace lsprivilege::support {
    /* Strict protocol-path validation: non-empty, no embedded NUL, and short
     * enough to leave room for the trailing NUL within capacity. No truncation
     * and no canonicalization; RuntimeConfig's legacy snprintf semantics stay
     * in session/runtime_paths.h. */
    enum class PathError : std::uint8_t {
        Ok = 0,
        Empty,
        EmbeddedNul,
        TooLong,
    };

    [[nodiscard]] inline PathError validate_path(
            std::string_view path, std::size_t capacity) noexcept {
        if (path.empty()) return PathError::Empty;
        if (path.find('\0') != std::string_view::npos) {
            return PathError::EmbeddedNul;
        }
        if (capacity == 0 || path.size() >= capacity) {
            return PathError::TooLong;
        }
        return PathError::Ok;
    }

    [[nodiscard]] inline std::expected<std::string, PathError> join_path(
            std::string_view base, std::string_view leaf,
            std::size_t capacity) {
        if (const PathError error = validate_path(base, capacity);
            error != PathError::Ok) {
            return std::unexpected(error);
        }
        if (const PathError error = validate_path(leaf, capacity);
            error != PathError::Ok) {
            return std::unexpected(error);
        }
        const bool needs_separator = base.back() != '/';
        const std::size_t fixed =
                base.size() + (needs_separator ? 1U : 0U);
        if (fixed >= capacity || leaf.size() >= capacity - fixed) {
            return std::unexpected(PathError::TooLong);
        }
        std::string result;
        result.reserve(fixed + leaf.size());
        result.append(base.data(), base.size());
        if (needs_separator) result.push_back('/');
        result.append(leaf.data(), leaf.size());
        return result;
    }

    [[nodiscard]] inline std::expected<void, PathError> copy_path(
            std::span<char> destination, std::string_view source) noexcept {
        if (const PathError error =
                    validate_path(source, destination.size());
            error != PathError::Ok) {
            return std::unexpected(error);
        }
        for (std::size_t i = 0; i < source.size(); ++i) {
            destination[i] = source[i];
        }
        destination[source.size()] = '\0';
        return {};
    }
} // namespace lsprivilege::support

#endif
