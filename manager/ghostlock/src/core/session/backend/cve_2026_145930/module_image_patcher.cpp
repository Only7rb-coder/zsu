#include "session/backend/cve_2026_145930/module_image_patcher.hpp"

#include "support/path.hpp"
#include "support/range.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <string_view>

namespace lsprivilege::session::backend::dirtywrap {
    namespace {
        using support::ranges_overlap;

        [[nodiscard]] std::expected<void, ModuleImagePatchError> validate_path(
            std::string_view path) noexcept {
            switch (support::validate_path(path, kModulePathCapacity)) {
                case support::PathError::Ok:
                    return {};
                case support::PathError::Empty:
                    return std::unexpected(ModuleImagePatchError::EmptyPath);
                case support::PathError::EmbeddedNul:
                    return std::unexpected(ModuleImagePatchError::EmbeddedNul);
                case support::PathError::TooLong:
                    return std::unexpected(ModuleImagePatchError::PathTooLong);
            }
            return std::unexpected(ModuleImagePatchError::PathTooLong);
        }

        [[nodiscard]] std::expected<std::size_t, ModuleImagePatchError>
        locate_field(std::span<const std::byte> image,
                     std::string_view token) noexcept {
            std::size_t found = 0;
            bool seen = false;
            if (token.size() <= image.size()) {
                const std::size_t limit = image.size() - token.size();
                for (std::size_t position = 0; position <= limit;
                     ++position) {
                    if (std::memcmp(image.data() + position, token.data(),
                                    token.size()) != 0) {
                        continue;
                    }
                    if (seen) {
                        return std::unexpected(
                                ModuleImagePatchError::PlaceholderDuplicate);
                    }
                    seen = true;
                    found = position;
                }
            }
            if (!seen) {
                return std::unexpected(
                        ModuleImagePatchError::PlaceholderMissing);
            }
            if (found >
                std::numeric_limits<std::size_t>::max() -
                        kModulePathCapacity) {
                return std::unexpected(
                        ModuleImagePatchError::ArithmeticOverflow);
            }
            if (image.size() - found < kModulePathCapacity) {
                return std::unexpected(
                        ModuleImagePatchError::TruncatedField);
            }
            return found;
        }
    } // namespace

    std::expected<void, ModuleImagePatchError> patch_module_image_paths(
        std::span<std::byte> image, const ModuleImagePaths &paths) noexcept {
        if (const auto validation = validate_path(paths.forwarder_path);
            !validation.has_value()) {
            return std::unexpected(validation.error());
        }
        if (const auto validation = validate_path(paths.root_script_path);
            !validation.has_value()) {
            return std::unexpected(validation.error());
        }
        if (const auto validation = validate_path(paths.gate_dir_path);
            !validation.has_value()) {
            return std::unexpected(validation.error());
        }

        const std::span<const std::byte> const_image = image;
        const auto forwarder = locate_field(
                const_image, kModuleForwarderPathPlaceholder);
        if (!forwarder.has_value()) {
            return std::unexpected(forwarder.error());
        }
        const auto root_script = locate_field(
                const_image, kModuleRootScriptPathPlaceholder);
        if (!root_script.has_value()) {
            return std::unexpected(root_script.error());
        }
        const auto gate_dir = locate_field(
                const_image, kModuleGateDirPathPlaceholder);
        if (!gate_dir.has_value()) {
            return std::unexpected(gate_dir.error());
        }

        const std::array<std::size_t, 3> offsets{
                *forwarder, *root_script, *gate_dir};
        for (std::size_t left = 0; left < offsets.size(); ++left) {
            for (std::size_t right = left + 1; right < offsets.size();
                 ++right) {
                if (ranges_overlap(offsets[left],
                                   offsets[left] + kModulePathCapacity,
                                   offsets[right],
                                   offsets[right] + kModulePathCapacity)) {
                    return std::unexpected(
                            ModuleImagePatchError::FieldOverlap);
                }
            }
        }

        const std::array<std::string_view, 3> replacement{
                paths.forwarder_path, paths.root_script_path,
                paths.gate_dir_path};
        for (std::size_t index = 0; index < offsets.size(); ++index) {
            const std::size_t field_offset = offsets[index];
            std::fill_n(image.begin() +
                                static_cast<std::ptrdiff_t>(field_offset),
                        kModulePathCapacity, std::byte{0});
            std::memcpy(image.data() + field_offset,
                        replacement[index].data(),
                        replacement[index].size());
        }
        return {};
    }
} // namespace lsprivilege::session::backend::dirtywrap
