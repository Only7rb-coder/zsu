/* Host tests for the pure module image path patcher. */

#include "session/backend/cve_2026_145930/module_image_patcher.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace lsprivilege::session::backend::dirtywrap;

namespace {
    constexpr std::size_t kImageSize = 0x500;
    constexpr std::size_t kForwarderOffset = 0x000;
    constexpr std::size_t kRootScriptOffset = 0x100;
    constexpr std::size_t kGateDirOffset = 0x200;

    void put_bytes(std::vector<std::byte> &bytes, std::size_t offset,
                   std::string_view text) {
        assert(offset + text.size() <= bytes.size());
        for (std::size_t index = 0; index < text.size(); ++index) {
            bytes[offset + index] = static_cast<std::byte>(
                    static_cast<unsigned char>(text[index]));
        }
    }

    std::vector<std::byte> make_module_image(
        std::size_t forwarder = kForwarderOffset,
        std::size_t root_script = kRootScriptOffset,
        std::size_t gate_dir = kGateDirOffset,
        std::size_t image_size = kImageSize) {
        std::vector<std::byte> bytes(image_size,
                                     static_cast<std::byte>(0xCC));
        put_bytes(bytes, forwarder, kModuleForwarderPathPlaceholder);
        put_bytes(bytes, root_script, kModuleRootScriptPathPlaceholder);
        put_bytes(bytes, gate_dir, kModuleGateDirPathPlaceholder);
        return bytes;
    }

    ModuleImagePaths sample_paths() {
        return ModuleImagePaths{
                "/data/local/tmp/dirtywrap-forwarder",
                "/data/local/tmp/dirtywrap-root.sh",
                "/data/local/tmp/dirtywrap-gate"};
    }

    void expect_field(const std::vector<std::byte> &bytes,
                      std::size_t offset, std::string_view path) {
        for (std::size_t index = 0; index < path.size(); ++index) {
            assert(bytes[offset + index] ==
                   static_cast<std::byte>(
                           static_cast<unsigned char>(path[index])));
        }
        assert(bytes[offset + path.size()] == std::byte{0});
        for (std::size_t index = path.size() + 1;
             index < kModulePathCapacity; ++index) {
            assert(bytes[offset + index] == std::byte{0});
        }
    }

    void test_success_and_zero_padding() {
        std::vector<std::byte> image = make_module_image();
        const ModuleImagePaths paths = sample_paths();
        const auto result = patch_module_image_paths(image, paths);
        assert(result.has_value());

        expect_field(image, kForwarderOffset, paths.forwarder_path);
        expect_field(image, kRootScriptOffset, paths.root_script_path);
        expect_field(image, kGateDirOffset, paths.gate_dir_path);

        for (std::size_t offset = 0; offset < kImageSize; ++offset) {
            const bool in_forwarder =
                    offset >= kForwarderOffset &&
                    offset < kForwarderOffset + kModulePathCapacity;
            const bool in_root =
                    offset >= kRootScriptOffset &&
                    offset < kRootScriptOffset + kModulePathCapacity;
            const bool in_gate = offset >= kGateDirOffset &&
                                 offset < kGateDirOffset + kModulePathCapacity;
            if (!in_forwarder && !in_root && !in_gate) {
                assert(image[offset] == std::byte{0xCC});
            }
        }
    }

    void test_full_capacity_path() {
        std::vector<std::byte> image = make_module_image();
        const std::string long_path(kModulePathCapacity - 1, 'p');
        const ModuleImagePaths paths{long_path, long_path, long_path};
        const auto result = patch_module_image_paths(image, paths);
        assert(result.has_value());
        expect_field(image, kForwarderOffset, long_path);
        expect_field(image, kRootScriptOffset, long_path);
        expect_field(image, kGateDirOffset, long_path);
    }

    void test_atomic_failures() {
        const ModuleImagePaths good = sample_paths();

        auto expect_failure = [](std::vector<std::byte> image,
                                 const ModuleImagePaths &paths,
                                 ModuleImagePatchError error) {
            const std::vector<std::byte> before = image;
            const auto result = patch_module_image_paths(image, paths);
            assert(!result.has_value());
            assert(result.error() == error);
            assert(image == before);
        };

        {
            ModuleImagePaths paths = good;
            paths.forwarder_path = "";
            expect_failure(make_module_image(), paths,
                           ModuleImagePatchError::EmptyPath);
        }
        {
            ModuleImagePaths paths = good;
            const std::string embedded = std::string("a\0b", 3);
            paths.root_script_path = embedded;
            expect_failure(make_module_image(), paths,
                           ModuleImagePatchError::EmbeddedNul);
        }
        {
            ModuleImagePaths paths = good;
            const std::string too_long(kModulePathCapacity, 'x');
            paths.gate_dir_path = too_long;
            expect_failure(make_module_image(), paths,
                           ModuleImagePatchError::PathTooLong);
        }
        {
            std::vector<std::byte> image = make_module_image();
            put_bytes(image, kRootScriptOffset, "NOT_A_PLACEHOLDER");
            expect_failure(image, good,
                           ModuleImagePatchError::PlaceholderMissing);
        }
        {
            std::vector<std::byte> image = make_module_image();
            put_bytes(image, 0x380, kModuleForwarderPathPlaceholder);
            expect_failure(image, good,
                           ModuleImagePatchError::PlaceholderDuplicate);
        }
        {
            std::vector<std::byte> image = make_module_image(
                    0x20, 0x140, 0x300,
                    0x300 + kModuleGateDirPathPlaceholder.size() + 8);
            expect_failure(image, good,
                           ModuleImagePatchError::TruncatedField);
        }
        {
            std::vector<std::byte> image = make_module_image(
                    0x20, 0x80, 0x300);
            expect_failure(image, good,
                           ModuleImagePatchError::FieldOverlap);
        }
    }
} // namespace

int main() {
    test_success_and_zero_padding();
    test_full_capacity_path();
    test_atomic_failures();
    return 0;
}
