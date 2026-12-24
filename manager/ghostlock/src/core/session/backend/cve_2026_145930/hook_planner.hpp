#ifndef LSPRIVILEGE_HOOK_PLANNER_HPP
#define LSPRIVILEGE_HOOK_PLANNER_HPP

#include "session/backend/cve_2026_145930/elf64_aarch64.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

namespace lsprivilege::session::backend::dirtywrap {
    inline constexpr std::uint64_t kHookBlockSize = 16;
    inline constexpr std::uint32_t kMaxHookLandingPads = 2;

    enum class HookPlanError : std::uint8_t {
        Ok = 0,
        InvalidPayloadLength,
        InvalidPageSize,
        InvalidImage,
        SymbolTableMissing,
        SymbolNotFound,
        SymbolAmbiguous,
        SymbolUndefined,
        SymbolNotExecutable,
        SymbolNotFileBacked,
        SymbolTooShort,
        TooManyLandingPads,
        UnsupportedRelocation,
        HookUnaligned,
        BlockOutOfRange,
        CodeCaveNotFound,
        CaveOverlap,
        BranchUnaligned,
        BranchOutOfRange,
        AddressOverflow,
    };

    struct HookPlacementPlan final {
        elf::ElfSymbol symbol{};
        std::uint8_t landing_pads_skipped = 0;
        std::uint32_t original_instruction = 0;
        std::uint64_t hook_vaddr = 0;
        std::uint64_t hook_file_offset = 0;
        /* Aligned-down 16-byte patch block containing the hook site and the
         * hook word's byte position inside that block (0, 4, 8, or 12). */
        std::uint64_t trampoline_file_offset = 0;
        std::uint64_t trampoline_vaddr = 0;
        std::uint8_t in_block_position = 0;
        std::array<std::byte, kHookBlockSize> original_block{};
        std::array<std::byte, kHookBlockSize> patched_block{};
        elf::ElfCodeCave code_cave{};
        /* Branch hook_vaddr -> code_cave.virtual_address, matching a payload
         * whose entry sits at the start of the selected cave. */
        std::uint32_t hook_branch = 0;
    };

    /* Conservative AArch64 verbatim-relocation rejection predicate. It rejects
     * B/BL, B.cond/BC.cond, CBZ/CBNZ, TBZ/TBNZ, ADR/ADRP, literal LDR/PRFM,
     * register branches/returns/authenticated variants, and exception
     * generating instructions. Acceptance is only "no recognized PC-relative
     * or control-flow encoding", not full AArch64 relocation support. */
    [[nodiscard]] bool hook_instruction_relocatable(
        std::uint32_t instruction) noexcept;

    /* Resolve dynamic_symbol in image, skip up to two leading landing-pad
     * instructions (BTI C, PACIASP, PACIBSP), and plan a 4-byte hook site in
     * the symbol. The selected cave holds payload_length bytes and must not
     * overlap the hook site or its 16-byte trampoline block. Branch range is
     * checked conservatively across every 4-byte slot of the payload region so
     * a later payload build using any valid slot offsets stays encodable. */
    [[nodiscard]] std::expected<HookPlacementPlan, HookPlanError>
    plan_hook_placement(const elf::Elf64Image &image,
                        std::string_view dynamic_symbol,
                        std::uint64_t payload_length,
                        std::uint64_t page_size) noexcept;

    /* True when the plan's cave payload range, trampoline block, hook word,
     * and payload length stay within image bounds. */
    [[nodiscard]] bool hook_plan_fits_image(
        const elf::Elf64Image &image,
        const HookPlacementPlan &plan,
        std::uint64_t payload_length) noexcept;
} // namespace lsprivilege::session::backend::dirtywrap

#endif
