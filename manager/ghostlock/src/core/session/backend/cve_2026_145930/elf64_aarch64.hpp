#ifndef LSPRIVILEGE_ELF64_AARCH64_HPP
#define LSPRIVILEGE_ELF64_AARCH64_HPP

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace lsprivilege::session::backend::dirtywrap::elf {
    enum class ElfError : std::uint8_t {
        Ok = 0,
        Truncated,
        BadMagic,
        BadClass,
        BadData,
        BadVersion,
        BadType,
        BadMachine,
        BadHeader,
        BadTableEntrySize,
        TableOverflow,
        TableOutOfRange,
        SegmentOverflow,
        SegmentOutOfRange,
        SectionOverflow,
        SectionOutOfRange,
        InvalidSectionTable,
        InvalidSymbolTable,
        InvalidStringTable,
        StringIndexOutOfRange,
        StringNotTerminated,
        NoSymbolTable,
        NoExecutableSegment,
        EntryNotExecutable,
        EntryNotFileBacked,
        SymbolNotFound,
        SymbolAmbiguous,
        SymbolUndefined,
        SymbolNotExecutable,
        SymbolNotFileBacked,
        InvalidLength,
        InvalidPageSize,
        InvalidAlignment,
        CaveNotFound,
        BranchUnaligned,
        BranchOutOfRange,
        FdReadFailed,
        FileTooLarge,
    };

    struct ElfSymbol final {
        std::uint64_t file_offset = 0;
        std::uint64_t virtual_address = 0;
        std::uint64_t size = 0;
    };

    struct ElfCodeCave final {
        std::uint64_t file_offset = 0;
        std::uint64_t virtual_address = 0;
        /* Available bytes from file_offset; always >= the requested length. */
        std::uint64_t length = 0;
    };

    /* Read-only, bounds-checked ELF64 little-endian AArch64 image parser.
     * Construction validates the ELF header, every program/section table
     * range, every loadable segment range, the .dynsym/.dynstr relationship
     * and every dynamic symbol name index before any lookup or cave scan. No
     * logging is performed here. */
    class Elf64Image final {
    public:
        inline static constexpr std::uint64_t kDefaultMaxFdBytes =
                64ULL * 1024ULL * 1024ULL;

        [[nodiscard]] static std::expected<Elf64Image, ElfError> parse(
            std::span<const std::byte> image);

        [[nodiscard]] static std::expected<Elf64Image, ElfError> parse_fd(
            std::int32_t fd,
            std::uint64_t max_bytes = kDefaultMaxFdBytes);

        /* Read-only view of the bytes held by this parsed image. */
        [[nodiscard]] std::span<const std::byte> bytes() const noexcept;

        /* True only when the non-empty range [file_offset,
         * file_offset + length) lies wholly inside the file-backed range of
         * one executable PT_LOAD segment. */
        [[nodiscard]] bool file_range_in_executable_segment(
            std::uint64_t file_offset,
            std::uint64_t length) const noexcept;

        /* Resolve e_entry through its containing executable PT_LOAD. */
        [[nodiscard]] std::expected<std::uint64_t, ElfError>
        entry_file_offset() const noexcept;

        /* Resolve a unique defined .dynsym symbol through its containing
         * executable PT_LOAD. Undefined entries are ignored while searching
         * for definitions: a name that only appears undefined yields
         * SymbolUndefined, an absent name yields SymbolNotFound, and multiple
         * defined entries yield SymbolAmbiguous. */
        [[nodiscard]] std::expected<ElfSymbol, ElfError>
        resolve_dynamic_symbol(std::string_view name) const noexcept;

        /* Select executable space: tail-page slack of executable PT_LOAD
         * segments first (in program header order), rejecting any slack range
         * that overlaps the ELF header, program/section header tables,
         * another file-backed segment, or a file-backed section; then the
         * first aligned zero run of sufficient length inside an executable
         * PT_LOAD file range. */
        [[nodiscard]] std::expected<ElfCodeCave, ElfError> find_code_cave(
            std::uint64_t required_length, std::uint64_t page_size,
            std::uint64_t alignment = 4) const noexcept;

        /* Encode an unconditional AArch64 B instruction word (little-endian
         * when stored). Both addresses must be 4-byte aligned and the byte
         * displacement must fit the signed imm26 << 2 range. */
        [[nodiscard]] static std::expected<std::uint32_t, ElfError>
        encode_branch(std::uint64_t from_vaddr,
                      std::uint64_t to_vaddr) noexcept;

    private:
        Elf64Image() = default;

        [[nodiscard]] std::span<const std::byte> image_span() const noexcept {
            return std::span<const std::byte>(image_.data(), image_.size());
        }

        [[nodiscard]] std::expected<std::uint64_t, ElfError>
        map_executable_vaddr(std::uint64_t vaddr,
                             ElfError no_segment_error,
                             ElfError not_file_error) const noexcept;

        std::vector<std::byte> image_{};
        std::uint64_t entry_ = 0;
        std::uint64_t phoff_ = 0;
        std::uint16_t phnum_ = 0;
        std::uint64_t shoff_ = 0;
        std::uint16_t shnum_ = 0;
        bool has_dynsym_ = false;
        std::uint64_t dynsym_offset_ = 0;
        std::uint64_t dynsym_size_ = 0;
        std::uint64_t dynstr_offset_ = 0;
        std::uint64_t dynstr_size_ = 0;
    };
} // namespace lsprivilege::session::backend::dirtywrap::elf

#endif
