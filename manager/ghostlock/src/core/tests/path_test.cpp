/* Host fixed-vector test for strict protocol-path validation, joining, and
 * bounded copying. The legacy truncating RuntimeConfig rules are intentionally
 * covered by runtime_paths_test instead. */

#include "../support/path.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>

#include <string>
#include <string_view>

using namespace lsprivilege;

int32_t main(void) {
    using support::PathError;

    assert(support::validate_path("", 256) == PathError::Empty);
    assert(support::validate_path(std::string_view("a\0b", 3), 256) ==
           PathError::EmbeddedNul);
    assert(support::validate_path("/a", 0) == PathError::TooLong);
    assert(support::validate_path("/a", 2) == PathError::TooLong);
    assert(support::validate_path("/a", 3) == PathError::Ok);

    const auto joined = support::join_path("/data/local/tmp", "artifact", 256);
    assert(joined.has_value());
    assert(*joined == "/data/local/tmp/artifact");
    const auto joined_slash =
            support::join_path("/data/local/tmp/", "artifact", 256);
    assert(joined_slash.has_value());
    assert(*joined_slash == "/data/local/tmp/artifact");
    assert(support::join_path("", "artifact", 256).error() == PathError::Empty);
    assert(support::join_path("/data", "", 256).error() == PathError::Empty);
    assert(support::join_path("/data", std::string_view("a\0", 2), 256)
                   .error() == PathError::EmbeddedNul);

    // "/data" + "/" + "x" is 7 bytes; capacity 8 fits with the NUL, 7 does not.
    const auto exact = support::join_path("/data", "x", 8);
    assert(exact.has_value());
    assert(*exact == "/data/x");
    assert(support::join_path("/data", "x", 7).error() == PathError::TooLong);
    const auto exact_slash = support::join_path("/data/", "x", 8);
    assert(exact_slash.has_value() && *exact_slash == "/data/x");
    assert(support::join_path("/data/", "x", 7).error() == PathError::TooLong);

    std::array<char, 8> destination{};
    const auto copied = support::copy_path(destination, "/data/x");
    assert(copied.has_value());
    assert(std::string_view(destination.data()) == "/data/x");
    assert(support::copy_path(destination, "").error() == PathError::Empty);
    assert(support::copy_path(destination, std::string_view("a\0", 2))
                   .error() == PathError::EmbeddedNul);
    assert(support::copy_path(destination, "/data/xy").error() ==
           PathError::TooLong);
    std::array<char, 1> tiny{};
    assert(support::copy_path(tiny, "a").error() == PathError::TooLong);
    const auto empty_copy = support::copy_path(destination, "ok");
    assert(empty_copy.has_value());
    assert(destination[0] == 'o' && destination[1] == 'k' &&
           destination[2] == '\0');

    puts("path_test: ok");
    return 0;
}
