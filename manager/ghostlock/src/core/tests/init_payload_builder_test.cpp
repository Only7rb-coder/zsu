/* Host tests for the pure init payload builder. */

#include "session/backend/cve_2026_145930/init_payload_builder.hpp"
#include "session/backend/cve_2026_145930/init_payload_linked_adapter.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

using namespace lsprivilege::session::backend::dirtywrap;

namespace {
    constexpr std::uint64_t kU64Max =
            std::numeric_limits<std::uint64_t>::max();
    constexpr std::size_t kTemplateSize = 0x80;
    constexpr std::uint64_t kEntryOffset = 0x08;
    constexpr std::uint64_t kMutexOffset = 0x20;
    constexpr std::uint64_t kMutexCapacity = 0x20;
    constexpr std::uint64_t kKoOffset = 0x40;
    constexpr std::uint64_t kKoCapacity = 0x20;
    constexpr std::uint64_t kRelocatedOffset = 0x60;
    constexpr std::uint64_t kReturnOffset = 0x64;
    constexpr std::uint64_t kPayloadVaddr = 0x500000;
    constexpr std::uint64_t kHookVaddr = 0x400000;
    constexpr std::uint32_t kRelocatedInstruction = 0xA9BF7BFDU;
    constexpr std::string_view kMutexPath = "/data/local/tmp/dw.mutex";
    constexpr std::string_view kKoPath = "/vendor/lib/modules/dw.ko";

    using AdapterFn = decltype(
            &read_linked_init_payload_template);
    static_assert(std::is_same_v<
                  AdapterFn,
                  std::expected<LinkedInitPayloadTemplate,
                                InitPayloadAdapterError> (*)() noexcept>);
    using BuildFn = decltype(&build_init_payload);
    static_assert(std::is_same_v<
                  BuildFn,
                  std::expected<BuiltInitPayload, InitPayloadError> (*)(
                          const InitPayloadBuildRequest &)>);

    std::vector<std::byte> make_template() {
        return std::vector<std::byte>(kTemplateSize,
                                      static_cast<std::byte>(0xAA));
    }

    InitPayloadTemplateMetadata default_metadata() {
        InitPayloadTemplateMetadata metadata;
        metadata.entry_offset = kEntryOffset;
        metadata.mutex_path_offset = kMutexOffset;
        metadata.mutex_path_capacity = kMutexCapacity;
        metadata.ko_target_path_offset = kKoOffset;
        metadata.ko_target_path_capacity = kKoCapacity;
        metadata.relocated_instruction_offset = kRelocatedOffset;
        metadata.return_branch_offset = kReturnOffset;
        return metadata;
    }

    InitPayloadBuildRequest base_request(
        std::span<const std::byte> template_bytes) {
        InitPayloadBuildRequest request;
        request.template_bytes = template_bytes;
        request.metadata = default_metadata();
        request.paths = InitPayloadPaths{kMutexPath, kKoPath};
        request.payload_vaddr = kPayloadVaddr;
        request.hook_vaddr = kHookVaddr;
        request.relocated_instruction = kRelocatedInstruction;
        return request;
    }

    std::uint32_t read_u32(const std::vector<std::byte> &bytes,
                           std::uint64_t offset) {
        std::uint32_t value = 0;
        for (unsigned int index = 0; index < 4; ++index) {
            value |= std::to_integer<std::uint32_t>(
                             bytes[static_cast<std::size_t>(offset) + index])
                     << (8U * index);
        }
        return value;
    }

    std::uint64_t branch_target(std::uint32_t word, std::uint64_t pc) {
        assert((word & 0xFC000000U) == 0x14000000U);
        std::int32_t immediate =
                static_cast<std::int32_t>(word & 0x03FFFFFFU);
        if ((immediate & 0x02000000) != 0) {
            immediate -= 0x04000000;
        }
        const std::int64_t delta =
                static_cast<std::int64_t>(immediate) * 4;
        return static_cast<std::uint64_t>(
                static_cast<std::int64_t>(pc) + delta);
    }

    void expect_field(const std::vector<std::byte> &bytes,
                      std::uint64_t offset, std::uint64_t capacity,
                      std::string_view path) {
        for (std::size_t index = 0; index < path.size(); ++index) {
            assert(bytes[static_cast<std::size_t>(offset) + index] ==
                   static_cast<std::byte>(
                           static_cast<unsigned char>(path[index])));
        }
        for (std::size_t index = path.size();
             index < static_cast<std::size_t>(capacity); ++index) {
            assert(bytes[static_cast<std::size_t>(offset) + index] ==
                   std::byte{0});
        }
    }

    void test_success_and_layout() {
        const std::vector<std::byte> template_bytes = make_template();
        const InitPayloadBuildRequest request =
                base_request(std::span<const std::byte>(template_bytes));
        const auto built = build_init_payload(request);
        assert(built.has_value());
        assert(built->payload.size() == kTemplateSize);

        const std::vector<std::byte> &payload = built->payload;
        expect_field(payload, kMutexOffset, kMutexCapacity, kMutexPath);
        expect_field(payload, kKoOffset, kKoCapacity, kKoPath);
        assert(read_u32(payload, kRelocatedOffset) ==
               kRelocatedInstruction);

        const std::uint64_t entry_vaddr =
                kPayloadVaddr + kEntryOffset;
        const std::uint64_t return_source =
                kPayloadVaddr + kReturnOffset;
        assert(branch_target(built->hook_branch, kHookVaddr) ==
               entry_vaddr);
        const std::uint32_t return_branch =
                read_u32(payload, kReturnOffset);
        assert(branch_target(return_branch, return_source) ==
               kHookVaddr + 4);

        for (std::size_t index = 0; index < kTemplateSize; ++index) {
            const bool in_mutex = index >= kMutexOffset &&
                                  index < kMutexOffset + kMutexCapacity;
            const bool in_ko =
                    index >= kKoOffset && index < kKoOffset + kKoCapacity;
            const bool in_reloc = index >= kRelocatedOffset &&
                                  index < kRelocatedOffset + 4;
            const bool in_return = index >= kReturnOffset &&
                                   index < kReturnOffset + 4;
            if (!in_mutex && !in_ko && !in_reloc && !in_return) {
                assert(payload[index] == template_bytes[index]);
            }
        }
    }

    void test_full_capacity_paths() {
        const std::vector<std::byte> template_bytes = make_template();
        const std::string full(kMutexCapacity - 1, 'm');
        InitPayloadBuildRequest request =
                base_request(std::span<const std::byte>(template_bytes));
        request.paths.mutex_path = full;
        request.paths.ko_target_path = full;
        const auto built = build_init_payload(request);
        assert(built.has_value());
        expect_field(built->payload, kMutexOffset, kMutexCapacity, full);
        expect_field(built->payload, kKoOffset, kKoCapacity, full);
    }

    void test_atomic_failures() {
        const std::vector<std::byte> template_bytes = make_template();
        const std::span<const std::byte> template_span(template_bytes);

        auto expect_error = [&](InitPayloadBuildRequest request,
                                InitPayloadError error) {
            const std::vector<std::byte> before = template_bytes;
            const auto built = build_init_payload(request);
            assert(!built.has_value());
            assert(built.error() == error);
            assert(template_bytes == before);
        };

        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.entry_offset = 0x0A;
            expect_error(request, InitPayloadError::EntryUnaligned);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.entry_offset = kTemplateSize;
            expect_error(request, InitPayloadError::EntryOutOfRange);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.entry_offset = kU64Max - 3;
            expect_error(request, InitPayloadError::EntryOverflow);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.mutex_path_offset = kU64Max - 0x10;
            expect_error(request, InitPayloadError::PathFieldOverflow);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.mutex_path_offset = 0x70;
            expect_error(request, InitPayloadError::PathFieldOutOfRange);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.ko_target_path_offset = 0x30;
            expect_error(request, InitPayloadError::PathFieldOverlap);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.relocated_instruction_offset = 0x3C;
            expect_error(request, InitPayloadError::FieldOverlap);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.return_branch_offset = kRelocatedOffset;
            expect_error(request, InitPayloadError::FieldOverlap);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.relocated_instruction_offset = 0x62;
            expect_error(request,
                         InitPayloadError::InstructionSlotUnaligned);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.return_branch_offset = kTemplateSize;
            expect_error(request,
                         InitPayloadError::InstructionSlotOutOfRange);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.metadata.return_branch_offset = kU64Max - 3;
            expect_error(request,
                         InitPayloadError::InstructionSlotOverflow);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.paths.mutex_path = "";
            expect_error(request, InitPayloadError::PathEmpty);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            const std::string embedded("a\0b", 3);
            request.paths.ko_target_path = embedded;
            expect_error(request, InitPayloadError::PathEmbeddedNul);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            const std::string too_long(kMutexCapacity, 'x');
            request.paths.mutex_path = too_long;
            expect_error(request, InitPayloadError::PathTooLong);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.hook_vaddr = kHookVaddr + 1;
            expect_error(request, InitPayloadError::BranchUnaligned);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.payload_vaddr = kHookVaddr + (1ULL << 27);
            expect_error(request, InitPayloadError::BranchOutOfRange);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.payload_vaddr = kU64Max - 3;
            expect_error(request, InitPayloadError::AddressOverflow);
        }
        {
            InitPayloadBuildRequest request = base_request(template_span);
            request.hook_vaddr = kU64Max - 3;
            expect_error(request, InitPayloadError::AddressOverflow);
        }
    }
} // namespace

int main() {
    test_success_and_layout();
    test_full_capacity_paths();
    test_atomic_failures();
    return 0;
}
