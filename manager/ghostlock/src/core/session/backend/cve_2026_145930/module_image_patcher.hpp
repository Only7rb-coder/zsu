#ifndef LSPRIVILEGE_MODULE_IMAGE_PATCHER_HPP
#define LSPRIVILEGE_MODULE_IMAGE_PATCHER_HPP

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace lsprivilege::session::backend::dirtywrap {
    inline constexpr std::size_t kModulePathCapacity = 256;
    inline constexpr std::string_view kModuleForwarderPathPlaceholder =
            "DIRTYWRAP_PLACEHOLDER_FORWARDER_PATH";
    inline constexpr std::string_view kModuleRootScriptPathPlaceholder =
            "DIRTYWRAP_PLACEHOLDER_ROOT_SCRIPT_PATH";
    inline constexpr std::string_view kModuleGateDirPathPlaceholder =
            "DIRTYWRAP_PLACEHOLDER_GATE_DIR_PATH";

    struct ModuleImagePaths final {
        std::string_view forwarder_path{};
        std::string_view root_script_path{};
        std::string_view gate_dir_path{};
    };

    enum class ModuleImagePatchError : std::uint8_t {
        Ok = 0,
        EmptyPath,
        EmbeddedNul,
        PathTooLong,
        PlaceholderMissing,
        PlaceholderDuplicate,
        TruncatedField,
        FieldOverlap,
        ArithmeticOverflow,
    };

    /* Patch a copied .ko image in place. Each placeholder token must occur
     * exactly once and must be followed by a full 256-byte path field. All
     * three paths and all three field locations are validated before any byte
     * is written, so any failure leaves image untouched. Each field is zeroed,
     * then filled with the nonempty path bytes and one trailing NUL. */
    [[nodiscard]] std::expected<void, ModuleImagePatchError>
    patch_module_image_paths(std::span<std::byte> image,
                             const ModuleImagePaths &paths) noexcept;
} // namespace lsprivilege::session::backend::dirtywrap

#endif
