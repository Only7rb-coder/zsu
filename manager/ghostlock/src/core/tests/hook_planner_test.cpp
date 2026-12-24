/* Host tests for the pure hook placement planner. */

#include "session/backend/cve_2026_145930/hook_planner.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace lsprivilege::session::backend::dirtywrap;
using namespace lsprivilege::session::backend::dirtywrap::elf;

namespace {
    constexpr std::uint64_t kDynstrOffset = 0x300;
    constexpr std::uint64_t kDynsymOffset = 0x340;
    constexpr std::uint64_t kShstrtabOffset = 0x3A0;
    constexpr std::uint64_t kSectionHeaderOffset = 0x400;
    constexpr std::uint64_t kProgramHeaderOffset = 0x40;

    constexpr std::uint32_t kStpWord = 0xA9BF7BFDU;
    constexpr std::uint32_t kNopWord = 0xD503201FU;
    constexpr std::uint32_t kBtiC = 0xD503245FU;
    constexpr std::uint32_t kPaciasp = 0xD503233FU;
    constexpr std::uint32_t kPacibsp = 0xD503237FU;
    constexpr std::uint32_t kSubSp = 0xD10043FFU;

    void put_u8(std::vector<std::byte> &bytes, std::uint64_t offset,
                std::uint32_t value) {
        assert(offset < bytes.size());
        bytes[static_cast<std::size_t>(offset)] =
                static_cast<std::byte>(value & 0xFFU);
    }

    void put_u16(std::vector<std::byte> &bytes, std::uint64_t offset,
                 std::uint32_t value) {
        put_u8(bytes, offset, value & 0xFFU);
        put_u8(bytes, offset + 1, (value >> 8) & 0xFFU);
    }

    void put_u32(std::vector<std::byte> &bytes, std::uint64_t offset,
                 std::uint32_t value) {
        for (unsigned int index = 0; index < 4; ++index) {
            put_u8(bytes, offset + index,
                   (value >> (8U * index)) & 0xFFU);
        }
    }

    void put_u64(std::vector<std::byte> &bytes, std::uint64_t offset,
                 std::uint64_t value) {
        for (unsigned int index = 0; index < 8; ++index) {
            put_u8(bytes, offset + index,
                   static_cast<std::uint32_t>(
                           (value >> (8U * index)) & 0xFFULL));
        }
    }

    void put_text(std::vector<std::byte> &bytes, std::uint64_t offset,
                  std::string_view text) {
        for (std::size_t index = 0; index < text.size(); ++index) {
            put_u8(bytes, offset + index,
                   static_cast<unsigned char>(text[index]));
        }
    }

    void fill_range(std::vector<std::byte> &bytes, std::uint64_t offset,
                    std::uint64_t length, unsigned char value) {
        assert(offset + length <= bytes.size());
        std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                  bytes.begin() +
                          static_cast<std::ptrdiff_t>(offset + length),
                  static_cast<std::byte>(value));
    }

    struct SegmentSpec final {
        std::uint32_t flags = 5;
        std::uint64_t offset = 0;
        std::uint64_t vaddr = 0;
        std::uint64_t filesz = 0;
        std::uint64_t memsz = 0;
        std::uint64_t align = 0x1000;
    };

    struct FixtureOptions final {
        std::uint64_t image_size = 0x2000;
        std::vector<SegmentSpec> segments{};
        std::uint64_t text_offset = 0x800;
        std::uint64_t text_size = 0x800;
        std::uint64_t symbol_file_offset = 0xC00;
        std::uint64_t symbol_vaddr = 0x401400;
        std::uint64_t symbol_size = 8;
        std::vector<std::uint32_t> words{};
        std::vector<std::pair<std::uint64_t, std::uint64_t>>
                zero_ranges{};
    };

    void write_phdr(std::vector<std::byte> &bytes, std::uint64_t phoff,
                    std::uint64_t index, const SegmentSpec &segment) {
        const std::uint64_t base = phoff + index * 56;
        put_u32(bytes, base, 1);
        put_u32(bytes, base + 4, segment.flags);
        put_u64(bytes, base + 8, segment.offset);
        put_u64(bytes, base + 16, segment.vaddr);
        put_u64(bytes, base + 32, segment.filesz);
        put_u64(bytes, base + 40, segment.memsz);
        put_u64(bytes, base + 48, segment.align);
    }

    void write_shdr(std::vector<std::byte> &bytes, std::uint64_t shoff,
                    std::uint64_t index, std::uint32_t name,
                    std::uint32_t type, std::uint64_t offset,
                    std::uint64_t size, std::uint32_t link,
                    std::uint64_t entsize) {
        const std::uint64_t base = shoff + index * 64;
        put_u32(bytes, base, name);
        put_u32(bytes, base + 4, type);
        put_u64(bytes, base + 24, offset);
        put_u64(bytes, base + 32, size);
        put_u32(bytes, base + 40, link);
        put_u64(bytes, base + 56, entsize);
    }

    void write_symbol(std::vector<std::byte> &bytes, std::uint64_t base,
                      std::uint32_t name, std::uint16_t shndx,
                      std::uint64_t value, std::uint64_t size) {
        put_u32(bytes, base, name);
        put_u16(bytes, base + 6, shndx);
        put_u64(bytes, base + 8, value);
        put_u64(bytes, base + 16, size);
    }

    std::vector<std::byte> build_fixture(const FixtureOptions &options) {
        std::vector<std::byte> bytes(
                static_cast<std::size_t>(options.image_size),
                static_cast<std::byte>(0xCC));

        put_u8(bytes, 0, 0x7F);
        put_u8(bytes, 1, 'E');
        put_u8(bytes, 2, 'L');
        put_u8(bytes, 3, 'F');
        put_u8(bytes, 4, 2);
        put_u8(bytes, 5, 1);
        put_u8(bytes, 6, 1);
        put_u16(bytes, 16, 2);
        put_u16(bytes, 18, 183);
        put_u32(bytes, 20, 1);
        put_u64(bytes, 24, options.symbol_vaddr);
        put_u64(bytes, 32, kProgramHeaderOffset);
        put_u64(bytes, 40, kSectionHeaderOffset);
        put_u16(bytes, 52, 64);
        put_u16(bytes, 54, 56);
        put_u16(bytes, 56,
                static_cast<std::uint16_t>(options.segments.size()));
        put_u16(bytes, 58, 64);
        put_u16(bytes, 60, 5);
        put_u16(bytes, 62, 4);

        for (std::size_t index = 0; index < options.segments.size();
             ++index) {
            write_phdr(bytes, kProgramHeaderOffset, index,
                       options.segments[index]);
        }

        std::string dynstr(1, '\0');
        auto add_dyn = [&](std::string_view text) {
            const std::size_t offset = dynstr.size();
            dynstr.append(text);
            dynstr.push_back('\0');
            return static_cast<std::uint32_t>(offset);
        };
        const std::uint32_t target_name = add_dyn("target");
        const std::uint32_t absent_name = add_dyn("absent");
        const std::uint32_t undef_name = add_dyn("undef");
        put_text(bytes, kDynstrOffset, dynstr);
        write_symbol(bytes, kDynsymOffset, 0, 0, 0, 0);
        write_symbol(bytes, kDynsymOffset + 24, target_name, 1,
                     options.symbol_vaddr, options.symbol_size);
        write_symbol(bytes, kDynsymOffset + 48, undef_name, 0, 0, 0);
        (void) absent_name;

        std::string shstr(1, '\0');
        auto add_sh = [&](std::string_view text) {
            const std::size_t offset = shstr.size();
            shstr.append(text);
            shstr.push_back('\0');
            return static_cast<std::uint32_t>(offset);
        };
        const std::uint32_t text_name = add_sh(".text");
        const std::uint32_t dynstr_name = add_sh(".dynstr");
        const std::uint32_t dynsym_name = add_sh(".dynsym");
        const std::uint32_t shstr_name = add_sh(".shstrtab");
        put_text(bytes, kShstrtabOffset, shstr);

        write_shdr(bytes, kSectionHeaderOffset, 0, 0, 0, 0, 0, 0, 0);
        write_shdr(bytes, kSectionHeaderOffset, 1, text_name, 1,
                   options.text_offset, options.text_size, 0, 0);
        write_shdr(bytes, kSectionHeaderOffset, 2, dynstr_name, 3,
                   kDynstrOffset, dynstr.size(), 0, 0);
        write_shdr(bytes, kSectionHeaderOffset, 3, dynsym_name, 11,
                   kDynsymOffset, 3 * 24, 2, 24);
        write_shdr(bytes, kSectionHeaderOffset, 4, shstr_name, 3,
                   kShstrtabOffset, shstr.size(), 0, 0);

        for (const auto &range : options.zero_ranges) {
            fill_range(bytes, range.first, range.second, 0x00);
        }
        for (std::size_t index = 0; index < options.words.size(); ++index) {
            put_u32(bytes, options.symbol_file_offset + index * 4,
                    options.words[index]);
        }
        return bytes;
    }

    FixtureOptions standard_options(std::uint64_t symbol_file_offset,
                                    std::uint64_t symbol_size,
                                    std::vector<std::uint32_t> words) {
        FixtureOptions options;
        options.segments.push_back(
                SegmentSpec{5, 0x800, 0x401000, 0x800, 0x800, 0x1000});
        options.text_offset = 0x800;
        options.text_size = 0x800;
        options.symbol_file_offset = symbol_file_offset;
        options.symbol_vaddr =
                0x401000 + (symbol_file_offset - 0x800);
        options.symbol_size = symbol_size;
        options.words = std::move(words);
        options.zero_ranges.emplace_back(0xA00, 0x100);
        return options;
    }

    Elf64Image parse_ok(const std::vector<std::byte> &bytes) {
        std::expected<Elf64Image, ElfError> parsed =
                Elf64Image::parse(std::span<const std::byte>(
                        bytes.data(), bytes.size()));
        assert(parsed.has_value());
        return std::move(*parsed);
    }

    std::uint32_t read_u32_array(
        const std::array<std::byte, kHookBlockSize> &bytes,
        std::size_t offset) {
        std::uint32_t value = 0;
        for (unsigned int index = 0; index < 4; ++index) {
            value |= std::to_integer<std::uint32_t>(
                             bytes[offset + index])
                     << (8U * index);
        }
        return value;
    }

    void check_block(const std::vector<std::byte> &image_bytes,
                     const HookPlacementPlan &plan) {
        const std::uint64_t block_offset =
                plan.hook_file_offset & ~(kHookBlockSize - 1);
        assert(plan.trampoline_file_offset == block_offset);
        assert(plan.in_block_position ==
               plan.hook_file_offset - block_offset);
        assert(plan.in_block_position % 4 == 0);
        assert(plan.hook_vaddr ==
               plan.symbol.virtual_address +
                       plan.landing_pads_skipped * 4ULL);
        assert(plan.hook_file_offset ==
               plan.symbol.file_offset +
                       plan.landing_pads_skipped * 4ULL);
        for (std::size_t index = 0; index < kHookBlockSize; ++index) {
            assert(plan.original_block[index] ==
                   image_bytes[static_cast<std::size_t>(block_offset) +
                               index]);
        }
        const std::size_t position = plan.in_block_position;
        for (std::size_t index = 0; index < kHookBlockSize; ++index) {
            if (index >= position && index < position + 4) continue;
            assert(plan.patched_block[index] ==
                   plan.original_block[index]);
        }
        assert(read_u32_array(plan.patched_block, position) ==
               plan.hook_branch);
    }

    void test_alignment_boundaries() {
        for (std::uint64_t file_offset :
             {std::uint64_t{0xC00}, std::uint64_t{0xC04},
              std::uint64_t{0xC08}, std::uint64_t{0xC0C}}) {
            const FixtureOptions options =
                    standard_options(file_offset, 8, {kStpWord, kNopWord});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const std::vector<std::byte> before =
                    std::vector<std::byte>(image.bytes().begin(),
                                           image.bytes().end());
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(plan.has_value());
            assert(plan->landing_pads_skipped == 0);
            assert(plan->original_instruction == kStpWord);
            assert(plan->hook_file_offset == file_offset);
            assert(plan->hook_vaddr == options.symbol_vaddr);
            assert(plan->trampoline_file_offset ==
                   (file_offset & ~std::uint64_t{15}));
            assert(plan->in_block_position == file_offset % 16);
            assert(plan->code_cave.file_offset == 0xA00);
            assert(plan->code_cave.virtual_address == 0x401200);
            assert(plan->code_cave.length == 0x100);
            check_block(bytes, *plan);
            const std::uint32_t expected_branch =
                    *Elf64Image::encode_branch(plan->hook_vaddr, 0x401200);
            assert(plan->hook_branch == expected_branch);
            assert(std::vector<std::byte>(image.bytes().begin(),
                                          image.bytes().end()) == before);
        }
    }

    void test_landing_pad_cases() {
        struct Case final {
            std::vector<std::uint32_t> words;
            std::uint8_t pads;
        };
        const std::array<Case, 6> cases{{
                {{kStpWord, kNopWord}, 0},
                {{kBtiC, kStpWord}, 1},
                {{kPaciasp, kStpWord}, 1},
                {{kPacibsp, kStpWord}, 1},
                {{kBtiC, kPaciasp, kStpWord}, 2},
                {{kPacibsp, kBtiC, kStpWord}, 2},
        }};
        for (const Case &test : cases) {
            const FixtureOptions options = standard_options(
                    0xC00, test.words.size() * 4, test.words);
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(plan.has_value());
            assert(plan->landing_pads_skipped == test.pads);
            assert(plan->original_instruction == kStpWord);
            assert(plan->hook_file_offset ==
                    options.symbol_file_offset +
                            static_cast<std::uint64_t>(test.pads) * 4);
            assert(plan->hook_vaddr ==
                    options.symbol_vaddr +
                            static_cast<std::uint64_t>(test.pads) * 4);
            check_block(bytes, *plan);
        }

        {
            const FixtureOptions options = standard_options(
                    0xC0C, 8, {kBtiC, kStpWord});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(plan.has_value());
            assert(plan->hook_file_offset == 0xC10);
            assert(plan->trampoline_file_offset == 0xC10);
            assert(plan->in_block_position == 0);
            check_block(bytes, *plan);
        }
        {
            const FixtureOptions options = standard_options(
                    0xC00, 16,
                    {kBtiC, kPaciasp, kPacibsp, kStpWord});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::TooManyLandingPads);
        }
        {
            const FixtureOptions options = standard_options(
                    0xC00, 8, {kBtiC, kPaciasp});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::SymbolTooShort);
        }
    }

    void test_symbol_errors() {
        {
            const FixtureOptions options =
                    standard_options(0xC00, 2, {});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::SymbolTooShort);
        }
        {
            const FixtureOptions options =
                    standard_options(0xC00, 4, {kBtiC});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::SymbolTooShort);
        }
        {
            const FixtureOptions options =
                    standard_options(0xC00, 8, {kStpWord});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto missing = plan_hook_placement(
                    image, "absent", 0x40, 0x1000);
            assert(!missing.has_value());
            assert(missing.error() == HookPlanError::SymbolNotFound);
            const auto undef = plan_hook_placement(
                    image, "undef", 0x40, 0x1000);
            assert(!undef.has_value());
            assert(undef.error() == HookPlanError::SymbolUndefined);
        }
        {
            FixtureOptions options = standard_options(0xC02, 4, {kStpWord});
            options.symbol_vaddr = 0x401402;
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::HookUnaligned);
        }
        {
            const FixtureOptions options =
                    standard_options(0xC00, 8, {kStpWord});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto too_short = plan_hook_placement(
                    image, "target", 0, 0x1000);
            assert(!too_short.has_value());
            assert(too_short.error() ==
                   HookPlanError::InvalidPayloadLength);
            const auto bad_page = plan_hook_placement(
                    image, "target", 0x40, 3000);
            assert(!bad_page.has_value());
            assert(bad_page.error() == HookPlanError::InvalidPageSize);
        }
    }

    void test_relocation_predicate() {
        const std::array<std::uint32_t, 17> unsafe{{
                0x14000000U, 0x94000000U, 0x54000000U, 0x34000000U,
                0x35000000U, 0x36000000U, 0x37000000U, 0x10000000U,
                0x90000000U, 0x58000000U, 0x1C000000U, 0xD8000000U,
                0xD61F0000U, 0xD63F0000U, 0xD65F0000U, 0xD65F0BFFU,
                0xD4000001U,
        }};
        const std::array<std::uint32_t, 7> safe{{
                kNopWord, kStpWord, 0xAA0103E0U, 0xD10043FFU,
                0x91000400U, 0xF9400000U, 0xB9000000U,
        }};
        for (const std::uint32_t word : unsafe) {
            assert(!hook_instruction_relocatable(word));
            const FixtureOptions options =
                    standard_options(0xC00, 4, {word});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::UnsupportedRelocation);
        }
        for (const std::uint32_t word : safe) {
            assert(hook_instruction_relocatable(word));
        }
    }

    void test_overlap_and_block_bounds() {
        {
            FixtureOptions options;
            options.image_size = 0x2000;
            options.segments.push_back(
                    SegmentSpec{5, 0x800, 0x401000, 0x800, 0x800, 0x1000});
            options.text_offset = 0x800;
            options.text_size = 0x800;
            options.symbol_file_offset = 0xFE0;
            options.symbol_vaddr = 0x4017E0;
            options.symbol_size = 4;
            options.words = {kStpWord};
            options.zero_ranges.emplace_back(0xFE4, 4);
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 4, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::CaveOverlap);
        }
        {
            FixtureOptions options;
            options.image_size = 0xC0C;
            options.segments.push_back(
                    SegmentSpec{5, 0x800, 0x401000, 0x40C, 0x40C, 0x1000});
            options.text_offset = 0x800;
            options.text_size = 0x40C;
            options.symbol_file_offset = 0xC08;
            options.symbol_vaddr = 0x401408;
            options.symbol_size = 4;
            options.words = {kStpWord};
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::BlockOutOfRange);
        }
    }

    void test_trampoline_block_segment_bounds() {
        {
            FixtureOptions options;
            options.image_size = 0x2000;
            options.segments.push_back(
                    SegmentSpec{5, 0x808, 0x401008, 0x400, 0x400,
                                0x1000});
            options.text_offset = 0x808;
            options.text_size = 0x400;
            options.symbol_file_offset = 0x80C;
            options.symbol_vaddr = 0x40100C;
            options.symbol_size = 4;
            options.words = {kStpWord};
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            assert(!image.file_range_in_executable_segment(0x800, 16));
            assert(image.file_range_in_executable_segment(0x808, 16));
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::BlockOutOfRange);
        }
        {
            FixtureOptions options;
            options.image_size = 0x2000;
            options.segments.push_back(
                    SegmentSpec{5, 0x800, 0x401000, 0x1F8, 0x1F8,
                                0x1000});
            options.text_offset = 0x800;
            options.text_size = 0x1F8;
            options.symbol_file_offset = 0x9F4;
            options.symbol_vaddr = 0x4011F4;
            options.symbol_size = 4;
            options.words = {kStpWord};
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            assert(!image.file_range_in_executable_segment(0x9F0, 16));
            assert(image.file_range_in_executable_segment(0x9E0, 16));
            const auto plan = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(!plan.has_value());
            assert(plan.error() == HookPlanError::BlockOutOfRange);
        }
    }

    void test_tail_slack_cave_preserved() {
        FixtureOptions options;
        options.image_size = 0x2000;
        options.segments.push_back(
                SegmentSpec{5, 0x800, 0x401000, 0x400, 0x400, 0x1000});
        options.text_offset = 0x800;
        options.text_size = 0x400;
        options.symbol_file_offset = 0x900;
        options.symbol_vaddr = 0x401100;
        options.symbol_size = 8;
        options.words = {kStpWord, kNopWord};
        const std::vector<std::byte> bytes = build_fixture(options);
        const Elf64Image image = parse_ok(bytes);
        const auto plan = plan_hook_placement(
                image, "target", 0x40, 0x1000);
        assert(plan.has_value());
        assert(plan->code_cave.file_offset == 0xC00);
        assert(plan->code_cave.virtual_address == 0x401400);
        assert(plan->code_cave.length == 0x400);
        assert(plan->trampoline_file_offset == 0x900);
        check_block(bytes, *plan);
    }

    void test_hook_target_plan_fits_image() {
        {
            FixtureOptions options;
            options.image_size = 0x2000;
            options.segments.push_back(
                    SegmentSpec{5, 0x800, 0x401000, 0x200, 0x200,
                                0x1000});
            options.text_offset = 0x800;
            options.text_size = 0x200;
            options.symbol_file_offset = 0x880;
            options.symbol_vaddr = 0x401080;
            options.symbol_size = 8;
            options.words = {kPaciasp, kSubSp};
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto plan = plan_hook_placement(
                    image, "target", 0x600, 0x1000);
            assert(plan.has_value());
            assert(plan->landing_pads_skipped == 1);
            assert(plan->original_instruction == kSubSp);
            assert(plan->code_cave.file_offset == 0xA00);
            assert(plan->code_cave.length == 0x600);
            assert(hook_plan_fits_image(image, *plan, 0x600));
            assert(!hook_plan_fits_image(image, *plan, 0x601));
            assert(!hook_plan_fits_image(image, *plan, 0));
        }
        {
            const FixtureOptions options =
                    standard_options(0xC00, 8, {kStpWord, kNopWord});
            const std::vector<std::byte> bytes = build_fixture(options);
            const Elf64Image image = parse_ok(bytes);
            const auto planned = plan_hook_placement(
                    image, "target", 0x40, 0x1000);
            assert(planned.has_value());
            const HookPlacementPlan plan = *planned;
            assert(hook_plan_fits_image(image, plan, 0x40));
            const std::uint64_t image_size =
                    static_cast<std::uint64_t>(image.bytes().size());

            HookPlacementPlan mutated = plan;
            mutated.code_cave.length = 0x3F;
            assert(!hook_plan_fits_image(image, mutated, 0x40));
            mutated = plan;
            mutated.code_cave.file_offset = image_size;
            assert(!hook_plan_fits_image(image, mutated, 0x40));
            mutated = plan;
            mutated.code_cave.file_offset = image_size - 0x10;
            assert(!hook_plan_fits_image(image, mutated, 0x40));
            mutated = plan;
            mutated.trampoline_file_offset = image_size;
            assert(!hook_plan_fits_image(image, mutated, 0x40));
            mutated = plan;
            mutated.trampoline_file_offset = image_size - 8;
            assert(!hook_plan_fits_image(image, mutated, 0x40));
            mutated = plan;
            mutated.in_block_position = 13;
            assert(!hook_plan_fits_image(image, mutated, 0x40));
        }
    }

    void test_branch_out_of_range() {
        FixtureOptions options;
        options.image_size = 0x1200;
        options.segments.push_back(
                SegmentSpec{5, 0x800, 0x401000, 0x800, 0x800, 0x1000});
        options.segments.push_back(
                SegmentSpec{5, 0x1000, 0x40000000, 0x200, 0x200, 0x1000});
        options.text_offset = 0x800;
        options.text_size = 0x800;
        options.symbol_file_offset = 0x1000;
        options.symbol_vaddr = 0x40000000;
        options.symbol_size = 8;
        options.words = {kStpWord, kNopWord};
        options.zero_ranges.emplace_back(0xA00, 0x100);
        const std::vector<std::byte> bytes = build_fixture(options);
        const Elf64Image image = parse_ok(bytes);
        const auto plan = plan_hook_placement(
                image, "target", 0x40, 0x1000);
        assert(!plan.has_value());
        assert(plan.error() == HookPlanError::BranchOutOfRange);
    }
} // namespace

int main() {
    test_alignment_boundaries();
    test_landing_pad_cases();
    test_symbol_errors();
    test_relocation_predicate();
    test_overlap_and_block_bounds();
    test_trampoline_block_segment_bounds();
    test_tail_slack_cave_preserved();
    test_hook_target_plan_fits_image();
    test_branch_out_of_range();
    return 0;
}
