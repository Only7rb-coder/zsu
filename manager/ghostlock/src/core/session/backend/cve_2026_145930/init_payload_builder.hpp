#ifndef LSPRIVILEGE_INIT_PAYLOAD_BUILDER_HPP
#define LSPRIVILEGE_INIT_PAYLOAD_BUILDER_HPP

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace lsprivilege::session::backend::dirtywrap {
    struct InitPayloadTemplateMetadata final {
        std::uint64_t entry_offset = 0;
        std::uint64_t mutex_path_offset = 0;
        std::uint64_t mutex_path_capacity = 0;
        std::uint64_t ko_target_path_offset = 0;
        std::uint64_t ko_target_path_capacity = 0;
        std::uint64_t relocated_instruction_offset = 0;
        std::uint64_t return_branch_offset = 0;
    };

    struct InitPayloadPaths final {
        std::string_view mutex_path{};
        std::string_view ko_target_path{};
    };

    struct InitPayloadBuildRequest final {
        std::span<const std::byte> template_bytes{};
        InitPayloadTemplateMetadata metadata{};
        InitPayloadPaths paths{};
        std::uint64_t payload_vaddr = 0;
        std::uint64_t hook_vaddr = 0;
        std::uint32_t relocated_instruction = 0;
    };

    struct BuiltInitPayload final {
        std::uint32_t hook_branch = 0;
        std::vector<std::byte> payload{};
    };

    enum class InitPayloadError : std::uint8_t {
        Ok = 0,
        EntryUnaligned,
        EntryOverflow,
        EntryOutOfRange,
        PathFieldOverflow,
        PathFieldOutOfRange,
        PathFieldOverlap,
        PathEmpty,
        PathEmbeddedNul,
        PathTooLong,
        InstructionSlotUnaligned,
        InstructionSlotOverflow,
        InstructionSlotOutOfRange,
        FieldOverlap,
        AddressOverflow,
        BranchUnaligned,
        BranchOutOfRange,
    };

    /* Build a patched init-payload copy from a caller-provided template span.
     * Metadata offsets and capacities must stay within the template without
     * overflow; the two path fields and the two 4-byte instruction slots must
     * be aligned, unique, and nonoverlapping (entry must also not alias a
     * mutable field). Both paths must be nonempty, NUL-free, and fit with a
     * trailing NUL. The hook branch (hook_vaddr -> payload_vaddr +
     * entry_offset) and return branch (payload_vaddr + return_branch_offset ->
     * hook_vaddr + 4) are produced only through Elf64Image::encode_branch.
     * Every validation and branch encoding completes before the template is
     * copied or modified, so failures are atomic. */
    [[nodiscard]] std::expected<BuiltInitPayload, InitPayloadError>
    build_init_payload(const InitPayloadBuildRequest &request);
} // namespace lsprivilege::session::backend::dirtywrap

#endif
