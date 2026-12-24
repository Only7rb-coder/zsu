/* Host tests for the clean-room read-only ELF64/AArch64 parser and code-cave
 * selector. Production code is compiled unchanged; parse_fd tests reuse the
 * shared scripted platform fake for pread only. */

#include "ktls_platform_fake.hpp"

#include "session/backend/cve_2026_145930/elf64_aarch64.hpp"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <expected>
#include <initializer_list>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

using namespace lsprivilege::session::backend::dirtywrap::elf;
using namespace lsprivilege::session::backend::dirtywrap::test_fake;

namespace {
    constexpr std::uint64_t kU64Max =
            std::numeric_limits<std::uint64_t>::max();

    constexpr std::uint64_t kCodeOffset = 0x400;
    constexpr std::uint64_t kCodeFilesz = 0x200;
    constexpr std::uint64_t kCodeMemsz = 0x240;
    constexpr std::uint64_t kCodeVaddr = 0x401000;
    constexpr std::uint64_t kDataOffset = 0x700;
    constexpr std::uint64_t kDataSize = 0x80;
    constexpr std::uint64_t kDataVaddr = 0x402000;
    constexpr std::uint64_t kDynstrOffset = 0x280;
    constexpr std::uint64_t kDynstrSize = 0x28;
    constexpr std::uint64_t kDynsymOffset = 0x2C0;
    constexpr std::uint64_t kDynsymSize = 0xD8;
    constexpr std::uint64_t kShstrtabOffset = 0x3C0;
    constexpr std::uint64_t kShstrtabSize = 0x27;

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
        for (std::uint32_t index = 0; index < 4; ++index) {
            put_u8(bytes, offset + index,
                   (value >> (8U * index)) & 0xFFU);
        }
    }

    void put_u64(std::vector<std::byte> &bytes, std::uint64_t offset,
                 std::uint64_t value) {
        for (std::uint32_t index = 0; index < 8; ++index) {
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
        std::fill(bytes.begin() +
                          static_cast<std::ptrdiff_t>(offset),
                  bytes.begin() +
                          static_cast<std::ptrdiff_t>(offset + length),
                  static_cast<std::byte>(value));
    }

    struct HeaderSpec final {
        std::uint16_t type = 2;
        std::uint16_t machine = 183;
        std::uint32_t version = 1;
        std::uint64_t entry = 0;
        std::uint64_t phoff = 0;
        std::uint64_t shoff = 0;
        std::uint16_t ehsize = 64;
        std::uint16_t phentsize = 56;
        std::uint16_t phnum = 0;
        std::uint16_t shentsize = 64;
        std::uint16_t shnum = 0;
        std::uint16_t shstrndx = 0;
    };

    void write_header(std::vector<std::byte> &bytes,
                      const HeaderSpec &header) {
        put_u8(bytes, 0, 0x7F);
        put_u8(bytes, 1, 'E');
        put_u8(bytes, 2, 'L');
        put_u8(bytes, 3, 'F');
        put_u8(bytes, 4, 2);
        put_u8(bytes, 5, 1);
        put_u8(bytes, 6, 1);
        put_u16(bytes, 16, header.type);
        put_u16(bytes, 18, header.machine);
        put_u32(bytes, 20, header.version);
        put_u64(bytes, 24, header.entry);
        put_u64(bytes, 32, header.phoff);
        put_u64(bytes, 40, header.shoff);
        put_u16(bytes, 52, header.ehsize);
        put_u16(bytes, 54, header.phentsize);
        put_u16(bytes, 56, header.phnum);
        put_u16(bytes, 58, header.shentsize);
        put_u16(bytes, 60, header.shnum);
        put_u16(bytes, 62, header.shstrndx);
    }

    std::vector<std::byte> minimal_image(std::size_t size = 64) {
        std::vector<std::byte> bytes(size, std::byte{0});
        HeaderSpec header;
        header.phentsize = 0;
        header.shentsize = 0;
        write_header(bytes, header);
        return bytes;
    }

    void write_phdr(std::vector<std::byte> &bytes, std::uint64_t phoff,
                    std::uint64_t index, std::uint32_t type,
                    std::uint32_t flags, std::uint64_t offset,
                    std::uint64_t vaddr, std::uint64_t filesz,
                    std::uint64_t memsz, std::uint64_t align = 0) {
        const std::uint64_t base = phoff + index * 56;
        put_u32(bytes, base, type);
        put_u32(bytes, base + 4, flags);
        put_u64(bytes, base + 8, offset);
        put_u64(bytes, base + 16, vaddr);
        put_u64(bytes, base + 32, filesz);
        put_u64(bytes, base + 40, memsz);
        put_u64(bytes, base + 48, align);
    }

    void write_shdr(std::vector<std::byte> &bytes, std::uint64_t shoff,
                    std::uint64_t index, std::uint32_t name,
                    std::uint32_t type, std::uint64_t offset,
                    std::uint64_t size, std::uint32_t link = 0,
                    std::uint64_t entsize = 0) {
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

    struct SegmentSpec final {
        std::uint32_t type = 1;
        std::uint32_t flags = 5;
        std::uint64_t offset = 0;
        std::uint64_t vaddr = 0;
        std::uint64_t filesz = 0;
        std::uint64_t memsz = 0;
        std::uint64_t align = 0;
    };

    std::vector<std::byte> make_image(
        std::size_t image_size,
        std::initializer_list<SegmentSpec> segments,
        unsigned char fill = 0xCC, std::uint64_t phoff = 0x40) {
        std::vector<std::byte> bytes(image_size,
                                     static_cast<std::byte>(fill));
        HeaderSpec header;
        header.phoff = phoff;
        header.phnum = static_cast<std::uint16_t>(segments.size());
        header.shentsize = 0;
        write_header(bytes, header);
        std::uint64_t index = 0;
        for (const SegmentSpec &segment : segments) {
            write_phdr(bytes, phoff, index, segment.type, segment.flags,
                       segment.offset, segment.vaddr, segment.filesz,
                       segment.memsz, segment.align);
            ++index;
        }
        return bytes;
    }

    std::span<const std::byte> span_of(
        const std::vector<std::byte> &bytes) {
        return std::span<const std::byte>(bytes.data(), bytes.size());
    }

    Elf64Image parse_ok(const std::vector<std::byte> &bytes) {
        std::expected<Elf64Image, ElfError> parsed =
                Elf64Image::parse(span_of(bytes));
        assert(parsed.has_value());
        return std::move(*parsed);
    }

    void expect_parse_error(const std::vector<std::byte> &bytes,
                            ElfError error) {
        std::expected<Elf64Image, ElfError> parsed =
                Elf64Image::parse(span_of(bytes));
        assert(!parsed.has_value());
        assert(parsed.error() == error);
    }

    struct BuiltImage final {
        std::vector<std::byte> bytes;
    };

    BuiltImage build_full_image() {
        BuiltImage built;
        built.bytes.assign(0x1000, std::byte{0});
        std::vector<std::byte> &bytes = built.bytes;
        fill_range(bytes, kCodeOffset, kCodeFilesz, 0xA7);
        fill_range(bytes, kDataOffset, kDataSize, 0x5C);

        HeaderSpec header;
        header.entry = kCodeVaddr + 0x10;
        header.phoff = 0x40;
        header.phnum = 2;
        header.shoff = 0x100;
        header.shnum = 6;
        header.shstrndx = 5;
        write_header(bytes, header);
        write_phdr(bytes, 0x40, 0, 1, 5, kCodeOffset, kCodeVaddr,
                   kCodeFilesz, kCodeMemsz, 0x1000);
        write_phdr(bytes, 0x40, 1, 1, 6, kDataOffset, kDataVaddr,
                   kDataSize, kDataSize, 0x1000);

        put_text(bytes, kShstrtabOffset, "");
        put_text(bytes, kShstrtabOffset + 1, ".text");
        put_text(bytes, kShstrtabOffset + 7, ".data");
        put_text(bytes, kShstrtabOffset + 13, ".dynstr");
        put_text(bytes, kShstrtabOffset + 21, ".dynsym");
        put_text(bytes, kShstrtabOffset + 29, ".shstrtab");
        write_shdr(bytes, 0x100, 0, 0, 0, 0, 0);
        write_shdr(bytes, 0x100, 1, 1, 1, kCodeOffset, kCodeFilesz);
        write_shdr(bytes, 0x100, 2, 7, 1, kDataOffset, kDataSize);
        write_shdr(bytes, 0x100, 3, 13, 3, kDynstrOffset,
                   kDynstrSize);
        write_shdr(bytes, 0x100, 4, 21, 11, kDynsymOffset,
                   kDynsymSize, 3, 24);
        write_shdr(bytes, 0x100, 5, 29, 3, kShstrtabOffset,
                   kShstrtabSize);

        put_text(bytes, kDynstrOffset, "");
        put_text(bytes, kDynstrOffset + 1, "foo");
        put_text(bytes, kDynstrOffset + 5, "bar");
        put_text(bytes, kDynstrOffset + 9, "dup");
        put_text(bytes, kDynstrOffset + 13, "undef");
        put_text(bytes, kDynstrOffset + 19, "bss");
        put_text(bytes, kDynstrOffset + 23, "data_sym");
        put_text(bytes, kDynstrOffset + 32, "abs_sym");

        const std::uint64_t sym = kDynsymOffset;
        write_symbol(bytes, sym + 0 * 24, 0, 0, 0, 0);
        write_symbol(bytes, sym + 1 * 24, 1, 1, kCodeVaddr + 0x10,
                     0x18);
        write_symbol(bytes, sym + 2 * 24, 5, 1, kCodeVaddr + 0x1FC, 4);
        write_symbol(bytes, sym + 3 * 24, 9, 1, kCodeVaddr + 0x20, 4);
        write_symbol(bytes, sym + 4 * 24, 9, 1, kCodeVaddr + 0x30, 4);
        write_symbol(bytes, sym + 5 * 24, 13, 0, 0, 0);
        write_symbol(bytes, sym + 6 * 24, 19, 1, kCodeVaddr + 0x210,
                     0x10);
        write_symbol(bytes, sym + 7 * 24, 23, 2, kDataVaddr + 0x10,
                     0x10);
        write_symbol(bytes, sym + 8 * 24, 32, 0xFFF2, kCodeVaddr + 0x40,
                     4);
        return built;
    }

    void test_header_validation() {
        expect_parse_error(std::vector<std::byte>{},
                           ElfError::Truncated);
        expect_parse_error(std::vector<std::byte>(63, std::byte{0}),
                           ElfError::Truncated);

        const BuiltImage full = build_full_image();
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u8(bytes, 0, 0x7E);
            expect_parse_error(bytes, ElfError::BadMagic);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u8(bytes, 3, 0x44);
            expect_parse_error(bytes, ElfError::BadMagic);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u8(bytes, 4, 1);
            expect_parse_error(bytes, ElfError::BadClass);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u8(bytes, 5, 2);
            expect_parse_error(bytes, ElfError::BadData);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u8(bytes, 6, 2);
            expect_parse_error(bytes, ElfError::BadVersion);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u32(bytes, 20, 2);
            expect_parse_error(bytes, ElfError::BadVersion);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u16(bytes, 18, 62);
            expect_parse_error(bytes, ElfError::BadMachine);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u16(bytes, 16, 1);
            expect_parse_error(bytes, ElfError::BadType);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u16(bytes, 16, 4);
            expect_parse_error(bytes, ElfError::BadType);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u16(bytes, 52, 63);
            expect_parse_error(bytes, ElfError::BadHeader);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u16(bytes, 16, 3);
            parse_ok(bytes);
        }

        Elf64Image minimal = parse_ok(minimal_image());
        const std::expected<std::uint64_t, ElfError> entry =
                minimal.entry_file_offset();
        assert(!entry.has_value());
        assert(entry.error() == ElfError::EntryNotExecutable);
        const std::expected<ElfSymbol, ElfError> symbol =
                minimal.resolve_dynamic_symbol("foo");
        assert(!symbol.has_value());
        assert(symbol.error() == ElfError::NoSymbolTable);
        const std::expected<ElfCodeCave, ElfError> cave =
                minimal.find_code_cave(4, 4096);
        assert(!cave.has_value());
        assert(cave.error() == ElfError::NoExecutableSegment);
    }

    void test_table_validation() {
        auto header_bytes = [](std::size_t size,
                               const HeaderSpec &header) {
            std::vector<std::byte> bytes(size, std::byte{0});
            write_header(bytes, header);
            return bytes;
        };
        {
            HeaderSpec header;
            header.phnum = 1;
            header.phoff = 0x40;
            header.phentsize = 0;
            header.shentsize = 0;
            expect_parse_error(header_bytes(0x78, header),
                               ElfError::BadTableEntrySize);
        }
        {
            HeaderSpec header;
            header.phnum = 1;
            header.phoff = 0x40;
            header.phentsize = 57;
            header.shentsize = 0;
            expect_parse_error(header_bytes(0x78, header),
                               ElfError::BadTableEntrySize);
        }
        {
            HeaderSpec header;
            header.phoff = 0x40;
            header.phentsize = 56;
            header.shentsize = 0;
            expect_parse_error(header_bytes(0x78, header),
                               ElfError::BadHeader);
        }
        {
            HeaderSpec header;
            header.phentsize = 0;
            header.shentsize = 0;
            parse_ok(header_bytes(64, header));
        }
        {
            HeaderSpec header;
            header.phnum = 0xFFFF;
            header.phoff = 0x40;
            header.phentsize = 56;
            header.shentsize = 0;
            expect_parse_error(header_bytes(0x40 + 56, header),
                               ElfError::BadHeader);
        }
        {
            HeaderSpec header;
            header.phnum = 1;
            header.phoff = 0x40;
            header.phentsize = 56;
            header.shentsize = 0;
            parse_ok(header_bytes(0x40 + 56, header));
            expect_parse_error(header_bytes(0x40 + 55, header),
                               ElfError::TableOutOfRange);
        }
        {
            HeaderSpec header;
            header.phnum = 1;
            header.phoff = kU64Max;
            header.phentsize = 56;
            header.shentsize = 0;
            expect_parse_error(header_bytes(0x40 + 56, header),
                               ElfError::TableOutOfRange);
        }
        {
            HeaderSpec header;
            header.phoff = 0x40;
            header.phentsize = 56;
            header.shentsize = 0;
            expect_parse_error(header_bytes(0x80, header),
                               ElfError::BadHeader);
        }
        {
            HeaderSpec header;
            header.shnum = 1;
            header.shoff = 0x40;
            header.phentsize = 0;
            header.shentsize = 0;
            expect_parse_error(header_bytes(0x80, header),
                               ElfError::BadTableEntrySize);
        }
        {
            HeaderSpec header;
            header.shnum = 1;
            header.shoff = 0x40;
            header.phentsize = 0;
            header.shentsize = 63;
            expect_parse_error(header_bytes(0x80, header),
                               ElfError::BadTableEntrySize);
        }
        {
            HeaderSpec header;
            header.shnum = 1;
            header.shoff = 0x40;
            header.phentsize = 0;
            header.shentsize = 64;
            parse_ok(header_bytes(0x40 + 64, header));
            expect_parse_error(header_bytes(0x40 + 63, header),
                               ElfError::TableOutOfRange);
        }
        {
            HeaderSpec header;
            header.shnum = 1;
            header.shoff = kU64Max;
            header.phentsize = 0;
            header.shentsize = 64;
            expect_parse_error(header_bytes(0x80, header),
                               ElfError::TableOutOfRange);
        }
        {
            HeaderSpec header;
            header.shstrndx = 1;
            header.phentsize = 0;
            header.shentsize = 0;
            expect_parse_error(header_bytes(64, header),
                               ElfError::InvalidSectionTable);
        }
        {
            HeaderSpec header;
            header.shnum = 1;
            header.shoff = 0x40;
            header.shstrndx = 1;
            header.phentsize = 0;
            header.shentsize = 64;
            expect_parse_error(header_bytes(0x80, header),
                               ElfError::InvalidSectionTable);
        }
    }

    void test_segment_validation() {
        const BuiltImage full = build_full_image();
        {
            std::vector<std::byte> bytes = full.bytes;
            write_phdr(bytes, 0x40, 0, 1, 5, 0xFF0, kCodeVaddr,
                       kCodeFilesz, kCodeMemsz);
            expect_parse_error(bytes, ElfError::SegmentOutOfRange);
        }
        {
            const std::vector<std::byte> bytes = make_image(
                    0x40 + 56,
                    {SegmentSpec{4, 4, 0x78, 0x1000, 0, 0}});
            parse_ok(bytes);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_phdr(bytes, 0x40, 1, 1, 6, kDataOffset, kDataVaddr,
                       0x100, 0x80);
            expect_parse_error(bytes, ElfError::SegmentOutOfRange);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_phdr(bytes, 0x40, 1, 4, 6, kDataOffset, kDataVaddr,
                       0x100, 0x80);
            parse_ok(bytes);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_phdr(bytes, 0x40, 1, 1, 6, kDataOffset,
                       kU64Max - 0x10, 0x80, 0x80);
            expect_parse_error(bytes, ElfError::SegmentOverflow);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_phdr(bytes, 0x40, 1, 4, 6, kDataOffset,
                       kU64Max - 0x10, 0x20, 0);
            expect_parse_error(bytes, ElfError::SegmentOverflow);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_phdr(bytes, 0x40, 1, 1, 6, kDataOffset,
                       kU64Max - 0x80, 0x80, 0x80);
            parse_ok(bytes);
        }
    }

    void test_section_and_symbol_parse_validation() {
        const BuiltImage full = build_full_image();
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 1, 1, 1, 0xFF0, 0x20);
            expect_parse_error(bytes, ElfError::SectionOutOfRange);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 1, 1, 1, 0x1001, 0);
            expect_parse_error(bytes, ElfError::SectionOutOfRange);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 1, 1, 1, kU64Max - 0x10, 0x20);
            expect_parse_error(bytes, ElfError::SectionOverflow);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 1, 1, 8, 0x1000, 0x123456789ULL);
            parse_ok(bytes);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 1, 1, 8, 0x1001, 0);
            expect_parse_error(bytes, ElfError::SectionOutOfRange);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 4, 21, 11, kDynsymOffset,
                       kDynsymSize, 3, 16);
            expect_parse_error(bytes, ElfError::BadTableEntrySize);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 4, 21, 11, kDynsymOffset,
                       kDynsymSize + 1, 3, 24);
            expect_parse_error(bytes, ElfError::InvalidSymbolTable);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 2, 7, 11, kDynsymOffset, 24, 3, 24);
            expect_parse_error(bytes, ElfError::InvalidSectionTable);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 4, 21, 11, kDynsymOffset,
                       kDynsymSize, 6, 24);
            expect_parse_error(bytes, ElfError::InvalidSymbolTable);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 4, 21, 11, kDynsymOffset,
                       kDynsymSize, 1, 24);
            expect_parse_error(bytes, ElfError::InvalidStringTable);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 3, 13, 1, kDynstrOffset,
                       kDynstrSize);
            expect_parse_error(bytes, ElfError::InvalidStringTable);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 5, 29, 1, kShstrtabOffset,
                       kShstrtabSize);
            expect_parse_error(bytes, ElfError::InvalidSectionTable);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 1, 39, 1, kCodeOffset, kCodeFilesz);
            expect_parse_error(bytes, ElfError::StringIndexOutOfRange);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u8(bytes, kShstrtabOffset + kShstrtabSize - 1, 'X');
            expect_parse_error(bytes, ElfError::StringIndexOutOfRange);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_symbol(bytes, kDynsymOffset + 1 * 24, 40, 1,
                         kCodeVaddr + 0x10, 0x18);
            expect_parse_error(bytes, ElfError::StringIndexOutOfRange);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            put_u8(bytes, kDynstrOffset + kDynstrSize - 1, 'X');
            expect_parse_error(bytes, ElfError::StringNotTerminated);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_symbol(bytes, kDynsymOffset + 1 * 24, 1, 6,
                         kCodeVaddr + 0x10, 0x18);
            expect_parse_error(bytes, ElfError::InvalidSymbolTable);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_symbol(bytes, kDynsymOffset + 1 * 24, 1, 0xFFFF,
                         kCodeVaddr + 0x10, 0x18);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfSymbol, ElfError> foo =
                    image.resolve_dynamic_symbol("foo");
            assert(!foo.has_value());
            assert(foo.error() == ElfError::SymbolNotExecutable);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 4, 21, 11, kDynsymOffset, 0, 3, 24);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfSymbol, ElfError> foo =
                    image.resolve_dynamic_symbol("foo");
            assert(!foo.has_value());
            assert(foo.error() == ElfError::SymbolNotFound);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_shdr(bytes, 0x100, 4, 21, 1, kDynsymOffset,
                       kDynsymSize, 3, 24);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfSymbol, ElfError> foo =
                    image.resolve_dynamic_symbol("foo");
            assert(!foo.has_value());
            assert(foo.error() == ElfError::NoSymbolTable);
        }
    }

    void test_symbol_and_entry_resolution() {
        const BuiltImage full = build_full_image();
        Elf64Image image = parse_ok(full.bytes);

        const std::expected<std::uint64_t, ElfError> entry =
                image.entry_file_offset();
        assert(entry.has_value());
        assert(*entry == kCodeOffset + 0x10);

        const std::expected<ElfSymbol, ElfError> foo =
                image.resolve_dynamic_symbol("foo");
        assert(foo.has_value());
        assert(foo->file_offset == kCodeOffset + 0x10);
        assert(foo->virtual_address == kCodeVaddr + 0x10);
        assert(foo->size == 0x18);

        const std::expected<ElfSymbol, ElfError> bar =
                image.resolve_dynamic_symbol("bar");
        assert(bar.has_value());
        assert(bar->file_offset == kCodeOffset + 0x1FC);
        assert(bar->virtual_address == kCodeVaddr + 0x1FC);
        assert(bar->size == 4);

        const std::expected<ElfSymbol, ElfError> missing =
                image.resolve_dynamic_symbol("nope");
        assert(!missing.has_value());
        assert(missing.error() == ElfError::SymbolNotFound);

        const std::expected<ElfSymbol, ElfError> dup =
                image.resolve_dynamic_symbol("dup");
        assert(!dup.has_value());
        assert(dup.error() == ElfError::SymbolAmbiguous);

        const std::expected<ElfSymbol, ElfError> undef =
                image.resolve_dynamic_symbol("undef");
        assert(!undef.has_value());
        assert(undef.error() == ElfError::SymbolUndefined);

        const std::expected<ElfSymbol, ElfError> empty_name =
                image.resolve_dynamic_symbol("");
        assert(!empty_name.has_value());
        assert(empty_name.error() == ElfError::SymbolUndefined);

        const std::expected<ElfSymbol, ElfError> bss =
                image.resolve_dynamic_symbol("bss");
        assert(!bss.has_value());
        assert(bss.error() == ElfError::SymbolNotFileBacked);

        const std::expected<ElfSymbol, ElfError> data_sym =
                image.resolve_dynamic_symbol("data_sym");
        assert(!data_sym.has_value());
        assert(data_sym.error() == ElfError::SymbolNotExecutable);

        const std::expected<ElfSymbol, ElfError> abs_sym =
                image.resolve_dynamic_symbol("abs_sym");
        assert(!abs_sym.has_value());
        assert(abs_sym.error() == ElfError::SymbolNotExecutable);

        auto entry_from = [&](std::uint64_t value) {
            std::vector<std::byte> bytes = full.bytes;
            put_u64(bytes, 24, value);
            return parse_ok(bytes).entry_file_offset();
        };
        {
            const std::expected<std::uint64_t, ElfError> result =
                    entry_from(kCodeVaddr);
            assert(result.has_value() && *result == kCodeOffset);
        }
        {
            const std::expected<std::uint64_t, ElfError> result =
                    entry_from(kCodeVaddr + kCodeFilesz - 1);
            assert(result.has_value() &&
                   *result == kCodeOffset + kCodeFilesz - 1);
        }
        {
            const std::expected<std::uint64_t, ElfError> result =
                    entry_from(kCodeVaddr + kCodeFilesz);
            assert(!result.has_value());
            assert(result.error() == ElfError::EntryNotFileBacked);
        }
        {
            const std::expected<std::uint64_t, ElfError> result =
                    entry_from(kCodeVaddr + kCodeMemsz);
            assert(!result.has_value());
            assert(result.error() == ElfError::EntryNotExecutable);
        }
        {
            const std::expected<std::uint64_t, ElfError> result =
                    entry_from(kCodeVaddr - 1);
            assert(!result.has_value());
            assert(result.error() == ElfError::EntryNotExecutable);
        }
        {
            const std::expected<std::uint64_t, ElfError> result =
                    entry_from(kDataVaddr);
            assert(!result.has_value());
            assert(result.error() == ElfError::EntryNotExecutable);
        }

        {
            std::vector<std::byte> bytes = full.bytes;
            put_u16(bytes, 16, 3);
            Elf64Image dyn = parse_ok(bytes);
            const std::expected<std::uint64_t, ElfError> dyn_entry =
                    dyn.entry_file_offset();
            assert(dyn_entry.has_value());
            assert(*dyn_entry == kCodeOffset + 0x10);
        }

        {
            std::vector<std::byte> source = full.bytes;
            Elf64Image owned = parse_ok(source);
            std::fill(source.begin(), source.end(), std::byte{0});
            const std::expected<ElfSymbol, ElfError> after =
                    owned.resolve_dynamic_symbol("foo");
            assert(after.has_value());
            assert(after->file_offset == kCodeOffset + 0x10);
        }

        {
            std::vector<std::byte> bytes = full.bytes;
            write_symbol(bytes, kDynsymOffset + 5 * 24, 1, 0, 0, 0);
            Elf64Image with_undef = parse_ok(bytes);
            const std::expected<ElfSymbol, ElfError> resolved =
                    with_undef.resolve_dynamic_symbol("foo");
            assert(resolved.has_value());
            assert(resolved->file_offset == kCodeOffset + 0x10);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_symbol(bytes, kDynsymOffset + 5 * 24, 1, 1,
                         kCodeVaddr + 0x40, 4);
            Elf64Image with_two_defs = parse_ok(bytes);
            const std::expected<ElfSymbol, ElfError> resolved =
                    with_two_defs.resolve_dynamic_symbol("foo");
            assert(!resolved.has_value());
            assert(resolved.error() == ElfError::SymbolAmbiguous);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_symbol(bytes, kDynsymOffset + 1 * 24, 1, 0,
                         kCodeVaddr + 0x10, 0x18);
            Elf64Image only_undef = parse_ok(bytes);
            const std::expected<ElfSymbol, ElfError> resolved =
                    only_undef.resolve_dynamic_symbol("foo");
            assert(!resolved.has_value());
            assert(resolved.error() == ElfError::SymbolUndefined);
        }
        {
            std::vector<std::byte> bytes = full.bytes;
            write_symbol(bytes, kDynsymOffset + 1 * 24, 13, 0,
                         kCodeVaddr + 0x10, 0x18);
            write_symbol(bytes, kDynsymOffset + 5 * 24, 13, 0, 0, 0);
            Elf64Image two_undefs = parse_ok(bytes);
            const std::expected<ElfSymbol, ElfError> resolved =
                    two_undefs.resolve_dynamic_symbol("undef");
            assert(!resolved.has_value());
            assert(resolved.error() == ElfError::SymbolUndefined);
        }
    }

    void test_code_cave_tail() {
        {
            std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, 0x400000, 0x150, 0x150}},
                    0xCC);
            fill_range(bytes, 0x200, 0x100, 0x00);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(0x80, 0x1000);
            assert(cave.has_value());
            assert(cave->file_offset == 0x350);
            assert(cave->virtual_address == 0x400150);
            assert(cave->length == 0xCB0);
            const std::expected<ElfCodeCave, ElfError> exact =
                    image.find_code_cave(0xCB0, 0x1000);
            assert(exact.has_value());
            assert(exact->file_offset == 0x350);
            assert(exact->virtual_address == 0x400150);
            assert(exact->length == 0xCB0);
            const std::expected<ElfCodeCave, ElfError> too_big =
                    image.find_code_cave(0xCB1, 0x1000);
            assert(!too_big.has_value());
            assert(too_big.error() == ElfError::CaveNotFound);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, 0x400003, 0x150, 0x150}},
                    0xCC);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(0xCAB, 0x1000, 8);
            assert(cave.has_value());
            assert(cave->file_offset == 0x355);
            assert(cave->virtual_address == 0x400158);
            assert(cave->length == 0xCAB);
            const std::expected<ElfCodeCave, ElfError> too_big =
                    image.find_code_cave(0xCAC, 0x1000, 8);
            assert(!too_big.has_value());
            assert(too_big.error() == ElfError::CaveNotFound);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x380,
                    {SegmentSpec{1, 5, 0x100, 0x500100, 0x100, 0x100}},
                    0xCC);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(0x180, 0x1000);
            assert(cave.has_value());
            assert(cave->file_offset == 0x200);
            assert(cave->virtual_address == 0x500200);
            assert(cave->length == 0x180);
            const std::expected<ElfCodeCave, ElfError> too_big =
                    image.find_code_cave(0x181, 0x1000);
            assert(!too_big.has_value());
            assert(too_big.error() == ElfError::CaveNotFound);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x800,
                    {SegmentSpec{1, 5, 0x200, 0x500000, 0x200, 0x200}},
                    0xCC);
            fill_range(bytes, 0x280, 0x20, 0x00);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(0x20, 0x400);
            assert(cave.has_value());
            assert(cave->file_offset == 0x280);
            assert(cave->virtual_address == 0x500080);
            assert(cave->length == 0x20);
            const std::expected<ElfCodeCave, ElfError> too_big =
                    image.find_code_cave(0x21, 0x400);
            assert(!too_big.has_value());
            assert(too_big.error() == ElfError::CaveNotFound);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x800,
                    {SegmentSpec{1, 5, 0x200, 0x500000, 0x200, 0x200}},
                    0xCC);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(4, 0x400);
            assert(!cave.has_value());
            assert(cave.error() == ElfError::CaveNotFound);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x800,
                    {SegmentSpec{1, 5, 0x200, 0x500002, 0x200, 0x200}},
                    0xCC);
            fill_range(bytes, 0x280, 0x10, 0x00);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(0x0E, 0x400);
            assert(cave.has_value());
            assert(cave->file_offset == 0x282);
            assert(cave->virtual_address == 0x500084);
            assert(cave->length == 0x0E);
            const std::expected<ElfCodeCave, ElfError> too_big =
                    image.find_code_cave(0x0F, 0x400);
            assert(!too_big.has_value());
            assert(too_big.error() == ElfError::CaveNotFound);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x800,
                    {SegmentSpec{1, 5, 0x200, 0x500000, 0x200, 0x200}},
                    0xCC);
            fill_range(bytes, 0x3FE, 2, 0x00);
            fill_range(bytes, 0x400, 0x20, 0x00);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> crossing =
                    image.find_code_cave(4, 0x400);
            assert(!crossing.has_value());
            assert(crossing.error() == ElfError::CaveNotFound);
            fill_range(bytes, 0x3F0, 0x10, 0x00);
            Elf64Image exact_image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> exact =
                    exact_image.find_code_cave(4, 0x400);
            assert(exact.has_value());
            assert(exact->file_offset == 0x3F0);
            assert(exact->virtual_address == 0x5001F0);
            assert(exact->length == 0x10);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x800,
                    {SegmentSpec{1, 6, 0x200, 0x500000, 0x150, 0x150}},
                    0xCC);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(4, 0x1000);
            assert(!cave.has_value());
            assert(cave.error() == ElfError::NoExecutableSegment);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 6, 0x100, 0x300000, 0x80, 0x80},
                     SegmentSpec{1, 5, 0x200, 0x400000, 0x150, 0x150}},
                    0xCC);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(4, 0x1000);
            assert(cave.has_value());
            assert(cave->file_offset == 0x350);
            assert(cave->virtual_address == 0x400150);
            assert(cave->length == 0xCB0);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x400,
                    {SegmentSpec{1, 5, 0x100, 0x400000, 0x80, 0x80},
                     SegmentSpec{1, 5, 0x200, 0x400200, 0x80, 0x80}},
                    0xCC);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(0xA0, 0x200);
            assert(cave.has_value());
            assert(cave->file_offset == 0x280);
            assert(cave->virtual_address == 0x400280);
            assert(cave->length == 0x180);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, 0x400000, 0x150, 0x150}},
                    0xCC);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> zero_length =
                    image.find_code_cave(0, 0x1000);
            assert(!zero_length.has_value());
            assert(zero_length.error() == ElfError::InvalidLength);
            const std::expected<ElfCodeCave, ElfError> bad_page_zero =
                    image.find_code_cave(4, 0);
            assert(!bad_page_zero.has_value());
            assert(bad_page_zero.error() == ElfError::InvalidPageSize);
            const std::expected<ElfCodeCave, ElfError> bad_page =
                    image.find_code_cave(4, 0x3000);
            assert(!bad_page.has_value());
            assert(bad_page.error() == ElfError::InvalidPageSize);
            const std::expected<ElfCodeCave, ElfError> bad_align_zero =
                    image.find_code_cave(4, 0x1000, 0);
            assert(!bad_align_zero.has_value());
            assert(bad_align_zero.error() ==
                   ElfError::InvalidAlignment);
            const std::expected<ElfCodeCave, ElfError> bad_align =
                    image.find_code_cave(4, 0x1000, 6);
            assert(!bad_align.has_value());
            assert(bad_align.error() == ElfError::InvalidAlignment);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, kU64Max - 0x100, 0x100,
                                 0x100}},
                    0xCC);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(4, 0x1000, 4);
            assert(!cave.has_value());
            assert(cave.error() == ElfError::SegmentOverflow);
        }
    }

    void test_code_cave_collisions() {
        {
            const std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, 0x400000, 0x150, 0x150},
                     SegmentSpec{1, 6, 0x700, 0x600000, 0x80, 0x80}},
                    0xCC);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(0x20, 0x1000);
            assert(!cave.has_value());
            assert(cave.error() == ElfError::CaveNotFound);
        }
        {
            const std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, 0x400000, 0x150, 0x150},
                     SegmentSpec{1, 5, 0x700, 0x600000, 0x80, 0x80}},
                    0x00);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(0x20, 0x1000);
            assert(cave.has_value());
            assert(cave->file_offset == 0x780);
            assert(cave->virtual_address == 0x600080);
            assert(cave->length == 0x880);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, 0x400000, 0x150, 0x150}},
                    0xCC);
            HeaderSpec header;
            header.phoff = 0x40;
            header.phnum = 1;
            header.shoff = 0x800;
            header.shnum = 1;
            write_header(bytes, header);
            write_shdr(bytes, 0x800, 0, 0, 0, 0, 0);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(4, 0x1000);
            assert(!cave.has_value());
            assert(cave.error() == ElfError::CaveNotFound);
        }
        {
            const std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, 0x400000, 0x150, 0x150}},
                    0xCC, 0x800);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(4, 0x1000);
            assert(!cave.has_value());
            assert(cave.error() == ElfError::CaveNotFound);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, 0x400000, 0x150, 0x150}},
                    0xCC);
            HeaderSpec header;
            header.phoff = 0x40;
            header.phnum = 1;
            header.shoff = 0x100;
            header.shnum = 2;
            write_header(bytes, header);
            write_shdr(bytes, 0x100, 0, 0, 0, 0, 0);
            write_shdr(bytes, 0x100, 1, 0, 1, 0x500, 0x40);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(4, 0x1000);
            assert(!cave.has_value());
            assert(cave.error() == ElfError::CaveNotFound);
        }
        {
            std::vector<std::byte> bytes = make_image(
                    0x1000,
                    {SegmentSpec{1, 5, 0x200, 0x400000, 0x150, 0x150}},
                    0xCC);
            HeaderSpec header;
            header.phoff = 0x40;
            header.phnum = 1;
            header.shoff = 0x100;
            header.shnum = 2;
            write_header(bytes, header);
            write_shdr(bytes, 0x100, 0, 0, 0, 0, 0);
            write_shdr(bytes, 0x100, 1, 0, 8, 0x500, 0x40);
            Elf64Image image = parse_ok(bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(4, 0x1000);
            assert(cave.has_value());
            assert(cave->file_offset == 0x350);
            assert(cave->virtual_address == 0x400150);
            assert(cave->length == 0xCB0);
        }
        {
            const BuiltImage full = build_full_image();
            Elf64Image image = parse_ok(full.bytes);
            const std::expected<ElfCodeCave, ElfError> cave =
                    image.find_code_cave(4, 4096);
            assert(!cave.has_value());
            assert(cave.error() == ElfError::CaveNotFound);
        }
    }

    void test_branch_encoding() {
        auto expect_word = [](std::uint64_t from, std::uint64_t to,
                              std::uint32_t word) {
            const std::expected<std::uint32_t, ElfError> encoded =
                    Elf64Image::encode_branch(from, to);
            assert(encoded.has_value());
            assert(*encoded == word);
        };
        auto expect_error = [](std::uint64_t from, std::uint64_t to,
                               ElfError error) {
            const std::expected<std::uint32_t, ElfError> encoded =
                    Elf64Image::encode_branch(from, to);
            assert(!encoded.has_value());
            assert(encoded.error() == error);
        };

        expect_word(0, 0, 0x14000000U);
        expect_word(0x1000, 0x1004, 0x14000001U);
        expect_word(0x1000, 0x100C, 0x14000003U);
        expect_word(0x1000, 0x0FFC, 0x17FFFFFFU);
        expect_word(0x1000, 0x0FF8, 0x17FFFFFEU);
        expect_word(0x1000, 0x08000FFCU, 0x15FFFFFFU);
        expect_word(0x08001000, 0x1000, 0x16000000U);
        expect_word(0xFFFFFFFFFFFFFFFCULL, 0xFFFFFFFFFFFFFFFCULL,
                    0x14000000U);
        expect_word(0xFFFFFFFFFFFFFFFCULL, 0xFFFFFFFFFFFFFFF8ULL,
                    0x17FFFFFFU);
        expect_word(0xFFFFFFFFFFFFFFF8ULL, 0xFFFFFFFFFFFFFFFCULL,
                    0x14000001U);

        expect_error(0x1000, 0x08001000, ElfError::BranchOutOfRange);
        expect_error(0x08001004, 0x1000, ElfError::BranchOutOfRange);
        expect_error(0, 0xFFFFFFFFFFFFFFFCULL,
                     ElfError::BranchOutOfRange);
        expect_error(0xFFFFFFFFFFFFFFFCULL, 0,
                     ElfError::BranchOutOfRange);
        expect_error(2, 0, ElfError::BranchUnaligned);
        expect_error(0, 3, ElfError::BranchUnaligned);
    }

    void test_parse_fd() {
        const BuiltImage full = build_full_image();
        {
            reset_fake();
            fake().file = full.bytes;
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd);
            assert(parsed.has_value());
            const std::expected<ElfSymbol, ElfError> foo =
                    parsed->resolve_dynamic_symbol("foo");
            assert(foo.has_value());
            assert(foo->file_offset == kCodeOffset + 0x10);
            assert(fake().verify_read_calls >= 2);
            assert(!fake().protocol_violation);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            fail_next(Op::Pread, EINTR);
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd);
            assert(parsed.has_value());
            assert(fake().verify_read_calls >= 2);
            assert(!fake().protocol_violation);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            short_next(Op::Pread, 7);
            short_next(Op::Pread, 13);
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd);
            assert(parsed.has_value());
            const std::expected<ElfSymbol, ElfError> foo =
                    parsed->resolve_dynamic_symbol("foo");
            assert(foo.has_value());
            assert(foo->file_offset == kCodeOffset + 0x10);
            assert(fake().verify_read_calls >= 3);
            assert(!fake().protocol_violation);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            fail_next(Op::Pread, EIO);
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd);
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::FdReadFailed);
            assert(fake().verify_read_calls == 0);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(-1);
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::FdReadFailed);
            assert(fake().verify_read_calls == 0);
            assert(!fake().protocol_violation);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(1234);
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::FdReadFailed);
            assert(fake().protocol_violation);
        }
        {
            reset_fake();
            fake().file.assign(10, std::byte{0});
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd);
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::Truncated);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            short_next(Op::Pread, 0);
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd);
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::Truncated);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd, full.bytes.size());
            assert(parsed.has_value());
            assert(fake().verify_read_calls >= 2);
            assert(!fake().protocol_violation);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            fake().file.push_back(std::byte{0});
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd, full.bytes.size());
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::FileTooLarge);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd, 16);
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::FileTooLarge);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd, 0);
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::FileTooLarge);
        }
        {
            reset_fake();
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd, 0);
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::Truncated);
        }
        {
            reset_fake();
            fake().file = full.bytes;
            normal_next(Op::Pread);
            fail_next(Op::Pread, EIO);
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd, full.bytes.size());
            assert(!parsed.has_value());
            assert(parsed.error() == ElfError::FdReadFailed);
            assert(fake().verify_read_calls == 1);
        }
        {
            std::vector<std::byte> big(70000, std::byte{0});
            HeaderSpec header;
            header.phentsize = 0;
            header.shentsize = 0;
            write_header(big, header);
            reset_fake();
            fake().file = big;
            const std::expected<Elf64Image, ElfError> parsed =
                    Elf64Image::parse_fd(kTargetFd);
            assert(parsed.has_value());
            assert(fake().verify_read_calls >= 3);
            assert(!fake().protocol_violation);
        }
    }
} // namespace

int main() {
    test_header_validation();
    test_table_validation();
    test_segment_validation();
    test_section_and_symbol_parse_validation();
    test_symbol_and_entry_resolution();
    test_code_cave_tail();
    test_code_cave_collisions();
    test_branch_encoding();
    test_parse_fd();
    std::puts("elf64_aarch64_test: ok");
    return 0;
}
