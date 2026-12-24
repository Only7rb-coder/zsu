#include "session/backend/cve_2026_145930/elf64_aarch64.hpp"

#include "session/backend/cve_2026_145930/ktls_platform.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <limits>

namespace lsprivilege::session::backend::dirtywrap::elf {
    namespace {
        constexpr std::uint64_t kElfHeaderSize = 64;
        constexpr std::uint64_t kProgramHeaderSize = 56;
        constexpr std::uint64_t kSectionHeaderSize = 64;
        constexpr std::uint64_t kSymbolSize = 24;
        constexpr std::size_t kFdReadBlock = std::size_t{64} * 1024;

        constexpr std::uint16_t kTypeExec = 2;
        constexpr std::uint16_t kTypeDyn = 3;
        constexpr std::uint16_t kMachineAarch64 = 183;
        constexpr std::uint16_t kPhnumXnum = 0xFFFF;

        constexpr std::uint32_t kPtLoad = 1;
        constexpr std::uint32_t kPfExec = 1;
        constexpr std::uint32_t kShtStrtab = 3;
        constexpr std::uint32_t kShtNobits = 8;
        constexpr std::uint32_t kShtDynsym = 11;
        constexpr std::uint16_t kShnUndef = 0;
        constexpr std::uint16_t kShnLoreserve = 0xFF00;

        [[nodiscard]] std::uint8_t byte_value(std::byte value) noexcept {
            return std::to_integer<std::uint8_t>(value);
        }

        [[nodiscard]] bool read_u16(std::span<const std::byte> image,
                                    std::uint64_t offset,
                                    std::uint16_t &out) noexcept {
            if (offset > image.size() || image.size() - offset < 2) {
                return false;
            }
            const auto *bytes =
                    image.data() + static_cast<std::size_t>(offset);
            const std::uint32_t low =
                    std::to_integer<std::uint32_t>(bytes[0]);
            const std::uint32_t high =
                    std::to_integer<std::uint32_t>(bytes[1]);
            out = static_cast<std::uint16_t>(low | (high << 8));
            return true;
        }

        [[nodiscard]] bool read_u32(std::span<const std::byte> image,
                                    std::uint64_t offset,
                                    std::uint32_t &out) noexcept {
            if (offset > image.size() || image.size() - offset < 4) {
                return false;
            }
            const auto *bytes =
                    image.data() + static_cast<std::size_t>(offset);
            std::uint32_t value = 0;
            for (unsigned int index = 0; index < 4; ++index) {
                value |= std::to_integer<std::uint32_t>(bytes[index])
                         << (8U * index);
            }
            out = value;
            return true;
        }

        [[nodiscard]] bool read_u64(std::span<const std::byte> image,
                                    std::uint64_t offset,
                                    std::uint64_t &out) noexcept {
            if (offset > image.size() || image.size() - offset < 8) {
                return false;
            }
            const auto *bytes =
                    image.data() + static_cast<std::size_t>(offset);
            std::uint64_t value = 0;
            for (unsigned int index = 0; index < 8; ++index) {
                value |= std::to_integer<std::uint64_t>(bytes[index])
                         << (8U * index);
            }
            out = value;
            return true;
        }

        struct HeaderFields final {
            std::uint16_t type = 0;
            std::uint16_t machine = 0;
            std::uint32_t version = 0;
            std::uint64_t entry = 0;
            std::uint64_t phoff = 0;
            std::uint64_t shoff = 0;
            std::uint16_t ehsize = 0;
            std::uint16_t phentsize = 0;
            std::uint16_t phnum = 0;
            std::uint16_t shentsize = 0;
            std::uint16_t shnum = 0;
            std::uint16_t shstrndx = 0;
        };

        [[nodiscard]] bool read_header(std::span<const std::byte> image,
                                       HeaderFields &out) noexcept {
            return read_u16(image, 16, out.type) &&
                   read_u16(image, 18, out.machine) &&
                   read_u32(image, 20, out.version) &&
                   read_u64(image, 24, out.entry) &&
                   read_u64(image, 32, out.phoff) &&
                   read_u64(image, 40, out.shoff) &&
                   read_u16(image, 52, out.ehsize) &&
                   read_u16(image, 54, out.phentsize) &&
                   read_u16(image, 56, out.phnum) &&
                   read_u16(image, 58, out.shentsize) &&
                   read_u16(image, 60, out.shnum) &&
                   read_u16(image, 62, out.shstrndx);
        }

        struct ProgramHeader final {
            std::uint32_t type = 0;
            std::uint32_t flags = 0;
            std::uint64_t offset = 0;
            std::uint64_t vaddr = 0;
            std::uint64_t filesz = 0;
            std::uint64_t memsz = 0;
        };

        [[nodiscard]] bool read_program_header(
            std::span<const std::byte> image, std::uint64_t base,
            ProgramHeader &out) noexcept {
            return read_u32(image, base, out.type) &&
                   read_u32(image, base + 4, out.flags) &&
                   read_u64(image, base + 8, out.offset) &&
                   read_u64(image, base + 16, out.vaddr) &&
                   read_u64(image, base + 32, out.filesz) &&
                   read_u64(image, base + 40, out.memsz);
        }

        struct SectionHeader final {
            std::uint32_t name = 0;
            std::uint32_t type = 0;
            std::uint64_t offset = 0;
            std::uint64_t size = 0;
            std::uint32_t link = 0;
            std::uint64_t entsize = 0;
        };

        [[nodiscard]] bool read_section_header(
            std::span<const std::byte> image, std::uint64_t base,
            SectionHeader &out) noexcept {
            return read_u32(image, base, out.name) &&
                   read_u32(image, base + 4, out.type) &&
                   read_u64(image, base + 24, out.offset) &&
                   read_u64(image, base + 32, out.size) &&
                   read_u32(image, base + 40, out.link) &&
                   read_u64(image, base + 56, out.entsize);
        }

        struct DynamicSymbol final {
            std::uint32_t name = 0;
            std::uint16_t shndx = 0;
            std::uint64_t value = 0;
            std::uint64_t size = 0;
        };

        [[nodiscard]] bool read_dynamic_symbol(
            std::span<const std::byte> image, std::uint64_t base,
            DynamicSymbol &out) noexcept {
            return read_u32(image, base, out.name) &&
                   read_u16(image, base + 6, out.shndx) &&
                   read_u64(image, base + 8, out.value) &&
                   read_u64(image, base + 16, out.size);
        }

        [[nodiscard]] ElfError validate_table(
            std::uint64_t offset, std::uint64_t count,
            std::uint64_t entry_size, std::uint64_t image_size) noexcept {
            if (count == 0) return ElfError::Ok;
            if (entry_size == 0) return ElfError::BadTableEntrySize;
            if (count >
                std::numeric_limits<std::uint64_t>::max() / entry_size) {
                return ElfError::TableOverflow;
            }
            const std::uint64_t bytes = count * entry_size;
            if (offset > image_size || bytes > image_size - offset) {
                return ElfError::TableOutOfRange;
            }
            return ElfError::Ok;
        }

        [[nodiscard]] bool string_is_terminated(
            std::span<const std::byte> image, std::uint64_t start,
            std::uint64_t end) noexcept {
            for (std::uint64_t position = start; position < end; ++position) {
                if (byte_value(
                            image[static_cast<std::size_t>(position)]) == 0) {
                    return true;
                }
            }
            return false;
        }
    } // namespace

    std::expected<Elf64Image, ElfError> Elf64Image::parse(
        std::span<const std::byte> input) {
        const std::uint64_t image_size =
                static_cast<std::uint64_t>(input.size());
        if (image_size < kElfHeaderSize) {
            return std::unexpected(ElfError::Truncated);
        }
        if (byte_value(input[0]) != 0x7F || byte_value(input[1]) != 0x45 ||
            byte_value(input[2]) != 0x4C || byte_value(input[3]) != 0x46) {
            return std::unexpected(ElfError::BadMagic);
        }
        if (byte_value(input[4]) != 2) {
            return std::unexpected(ElfError::BadClass);
        }
        if (byte_value(input[5]) != 1) {
            return std::unexpected(ElfError::BadData);
        }
        if (byte_value(input[6]) != 1) {
            return std::unexpected(ElfError::BadVersion);
        }

        HeaderFields header;
        if (!read_header(input, header)) {
            return std::unexpected(ElfError::Truncated);
        }
        if (header.version != 1) {
            return std::unexpected(ElfError::BadVersion);
        }
        if (header.machine != kMachineAarch64) {
            return std::unexpected(ElfError::BadMachine);
        }
        if (header.type != kTypeExec && header.type != kTypeDyn) {
            return std::unexpected(ElfError::BadType);
        }
        if (header.ehsize != kElfHeaderSize) {
            return std::unexpected(ElfError::BadHeader);
        }

        if (header.phnum == kPhnumXnum) {
            return std::unexpected(ElfError::BadHeader);
        }
        if (header.phnum == 0 && header.phoff != 0) {
            return std::unexpected(ElfError::BadHeader);
        }
        if (header.phnum != 0 || header.phoff != 0 ||
            header.phentsize != 0) {
            if (header.phentsize != kProgramHeaderSize) {
                return std::unexpected(ElfError::BadTableEntrySize);
            }
        }
        if (const ElfError error = validate_table(
                    header.phoff, header.phnum, kProgramHeaderSize,
                    image_size);
            error != ElfError::Ok) {
            return std::unexpected(error);
        }
        for (std::uint64_t index = 0; index < header.phnum; ++index) {
            ProgramHeader program;
            const std::uint64_t base =
                    header.phoff + index * kProgramHeaderSize;
            if (!read_program_header(input, base, program)) {
                return std::unexpected(ElfError::TableOutOfRange);
            }
            if (program.offset > image_size ||
                program.filesz > image_size - program.offset) {
                return std::unexpected(ElfError::SegmentOutOfRange);
            }
            if (program.filesz > program.memsz &&
                program.type == kPtLoad) {
                return std::unexpected(ElfError::SegmentOutOfRange);
            }
            if (program.vaddr >
                        std::numeric_limits<std::uint64_t>::max() -
                                program.memsz ||
                program.vaddr >
                        std::numeric_limits<std::uint64_t>::max() -
                                program.filesz) {
                return std::unexpected(ElfError::SegmentOverflow);
            }
        }

        if (header.shnum == 0 && header.shoff != 0) {
            return std::unexpected(ElfError::BadHeader);
        }
        if (header.shnum != 0 || header.shoff != 0 ||
            header.shentsize != 0) {
            if (header.shentsize != kSectionHeaderSize) {
                return std::unexpected(ElfError::BadTableEntrySize);
            }
        }
        if (const ElfError error = validate_table(
                    header.shoff, header.shnum, kSectionHeaderSize,
                    image_size);
            error != ElfError::Ok) {
            return std::unexpected(error);
        }
        if (header.shnum == 0 && header.shstrndx != 0) {
            return std::unexpected(ElfError::InvalidSectionTable);
        }
        if (header.shnum != 0 && header.shstrndx != 0 &&
            header.shstrndx >= header.shnum) {
            return std::unexpected(ElfError::InvalidSectionTable);
        }

        bool has_dynsym = false;
        std::uint32_t dynsym_index = 0;
        std::uint32_t dynsym_link = 0;
        for (std::uint64_t index = 0; index < header.shnum; ++index) {
            SectionHeader section;
            const std::uint64_t base =
                    header.shoff + index * kSectionHeaderSize;
            if (!read_section_header(input, base, section)) {
                return std::unexpected(ElfError::TableOutOfRange);
            }
            if (section.size >
                std::numeric_limits<std::uint64_t>::max() -
                        section.offset) {
                return std::unexpected(ElfError::SectionOverflow);
            }
            if (section.offset > image_size) {
                return std::unexpected(ElfError::SectionOutOfRange);
            }
            if (section.type != kShtNobits &&
                section.size > image_size - section.offset) {
                return std::unexpected(ElfError::SectionOutOfRange);
            }
            if (section.type == kShtDynsym) {
                if (has_dynsym) {
                    return std::unexpected(ElfError::InvalidSectionTable);
                }
                has_dynsym = true;
                dynsym_index = static_cast<std::uint32_t>(index);
                dynsym_link = section.link;
                if (section.entsize != kSymbolSize) {
                    return std::unexpected(ElfError::BadTableEntrySize);
                }
                if (section.size % kSymbolSize != 0) {
                    return std::unexpected(ElfError::InvalidSymbolTable);
                }
            }
        }

        if (header.shstrndx != 0) {
            SectionHeader shstrtab;
            if (!read_section_header(
                        input,
                        header.shoff +
                                static_cast<std::uint64_t>(
                                        header.shstrndx) *
                                        kSectionHeaderSize,
                        shstrtab)) {
                return std::unexpected(ElfError::TableOutOfRange);
            }
            if (shstrtab.type != kShtStrtab) {
                return std::unexpected(ElfError::InvalidSectionTable);
            }
            for (std::uint64_t index = 0; index < header.shnum; ++index) {
                SectionHeader section;
                if (!read_section_header(
                            input,
                            header.shoff + index * kSectionHeaderSize,
                            section)) {
                    return std::unexpected(ElfError::TableOutOfRange);
                }
                if (section.name >= shstrtab.size ||
                    !string_is_terminated(
                            input, shstrtab.offset + section.name,
                            shstrtab.offset + shstrtab.size)) {
                    return std::unexpected(ElfError::StringIndexOutOfRange);
                }
            }
        }

        std::uint64_t dynsym_offset = 0;
        std::uint64_t dynsym_size = 0;
        std::uint64_t dynstr_offset = 0;
        std::uint64_t dynstr_size = 0;
        if (has_dynsym) {
            if (dynsym_link >= header.shnum) {
                return std::unexpected(ElfError::InvalidSymbolTable);
            }
            SectionHeader dynsym;
            SectionHeader dynstr;
            if (!read_section_header(
                        input,
                        header.shoff +
                                static_cast<std::uint64_t>(dynsym_index) *
                                        kSectionHeaderSize,
                        dynsym) ||
                !read_section_header(
                        input,
                        header.shoff +
                                static_cast<std::uint64_t>(dynsym_link) *
                                        kSectionHeaderSize,
                        dynstr)) {
                return std::unexpected(ElfError::TableOutOfRange);
            }
            if (dynstr.type != kShtStrtab) {
                return std::unexpected(ElfError::InvalidStringTable);
            }
            dynsym_offset = dynsym.offset;
            dynsym_size = dynsym.size;
            dynstr_offset = dynstr.offset;
            dynstr_size = dynstr.size;

            const std::uint64_t symbol_count = dynsym_size / kSymbolSize;
            for (std::uint64_t index = 0; index < symbol_count; ++index) {
                DynamicSymbol symbol;
                const std::uint64_t base =
                        dynsym_offset + index * kSymbolSize;
                if (!read_dynamic_symbol(input, base, symbol)) {
                    return std::unexpected(ElfError::TableOutOfRange);
                }
                if (symbol.name >= dynstr_size) {
                    return std::unexpected(ElfError::StringIndexOutOfRange);
                }
                if (!string_is_terminated(
                            input, dynstr_offset + symbol.name,
                            dynstr_offset + dynstr_size)) {
                    return std::unexpected(ElfError::StringNotTerminated);
                }
                if (header.shnum != 0) {
                    if (symbol.shndx != kShnUndef &&
                        symbol.shndx >= header.shnum &&
                        symbol.shndx < kShnLoreserve) {
                        return std::unexpected(ElfError::InvalidSymbolTable);
                    }
                } else if (symbol.shndx != kShnUndef &&
                           symbol.shndx < kShnLoreserve) {
                    return std::unexpected(ElfError::InvalidSymbolTable);
                }
            }
        }

        Elf64Image result;
        result.entry_ = header.entry;
        result.phoff_ = header.phoff;
        result.phnum_ = header.phnum;
        result.shoff_ = header.shoff;
        result.shnum_ = header.shnum;
        result.has_dynsym_ = has_dynsym;
        result.dynsym_offset_ = dynsym_offset;
        result.dynsym_size_ = dynsym_size;
        result.dynstr_offset_ = dynstr_offset;
        result.dynstr_size_ = dynstr_size;
        result.image_.assign(input.begin(), input.end());
        return result;
    }

    std::expected<Elf64Image, ElfError> Elf64Image::parse_fd(
        std::int32_t fd, std::uint64_t max_bytes) {
        if (fd < 0) {
            return std::unexpected(ElfError::FdReadFailed);
        }
        std::vector<std::byte> bytes;
        std::array<std::byte, kFdReadBlock> buffer{};
        std::uint64_t total = 0;
        for (;;) {
            if (total >
                static_cast<std::uint64_t>(
                        std::numeric_limits<std::int64_t>::max())) {
                return std::unexpected(ElfError::FileTooLarge);
            }
            if (total == max_bytes) {
                std::byte probe{};
                std::int64_t read = 0;
                do {
                    read = platform::pread_bytes(
                            fd, &probe, 1, static_cast<std::int64_t>(total));
                } while (read < 0 && errno == EINTR);
                if (read < 0) {
                    return std::unexpected(ElfError::FdReadFailed);
                }
                if (read > 0) {
                    return std::unexpected(ElfError::FileTooLarge);
                }
                break;
            }
            const std::uint64_t remaining = max_bytes - total;
            const std::size_t want = static_cast<std::size_t>(
                    std::min<std::uint64_t>(kFdReadBlock, remaining));
            std::int64_t read = 0;
            do {
                read = platform::pread_bytes(
                        fd, buffer.data(), want,
                        static_cast<std::int64_t>(total));
            } while (read < 0 && errno == EINTR);
            if (read < 0) {
                return std::unexpected(ElfError::FdReadFailed);
            }
            if (read == 0) break;
            const std::size_t count = static_cast<std::size_t>(read);
            if (count > want) {
                return std::unexpected(ElfError::FdReadFailed);
            }
            bytes.insert(bytes.end(), buffer.begin(),
                         buffer.begin() +
                                 static_cast<std::ptrdiff_t>(count));
            total += static_cast<std::uint64_t>(count);
        }
        return parse(std::span<const std::byte>(bytes.data(), bytes.size()));
    }

    std::span<const std::byte> Elf64Image::bytes() const noexcept {
        return image_span();
    }

    bool Elf64Image::file_range_in_executable_segment(
        std::uint64_t file_offset, std::uint64_t length) const noexcept {
        if (length == 0) return false;
        if (file_offset > std::numeric_limits<std::uint64_t>::max() - length) {
            return false;
        }
        const std::span<const std::byte> image = image_span();
        const std::uint64_t image_size =
                static_cast<std::uint64_t>(image.size());
        if (file_offset > image_size || length > image_size - file_offset) {
            return false;
        }
        for (std::uint64_t index = 0; index < phnum_; ++index) {
            ProgramHeader program;
            const std::uint64_t base =
                    phoff_ + index * kProgramHeaderSize;
            if (!read_program_header(image, base, program)) {
                return false;
            }
            if (program.type != kPtLoad ||
                (program.flags & kPfExec) == 0 || program.filesz == 0) {
                continue;
            }
            if (file_offset < program.offset) continue;
            const std::uint64_t delta = file_offset - program.offset;
            if (delta >= program.filesz) continue;
            if (length <= program.filesz - delta) return true;
        }
        return false;
    }

    std::expected<std::uint64_t, ElfError>
    Elf64Image::map_executable_vaddr(std::uint64_t vaddr,
                                     ElfError no_segment_error,
                                     ElfError not_file_error) const noexcept {
        const std::span<const std::byte> image = image_span();
        for (std::uint64_t index = 0; index < phnum_; ++index) {
            ProgramHeader program;
            const std::uint64_t base =
                    phoff_ + index * kProgramHeaderSize;
            if (!read_program_header(image, base, program)) {
                return std::unexpected(ElfError::TableOutOfRange);
            }
            if (program.type != kPtLoad ||
                (program.flags & kPfExec) == 0) {
                continue;
            }
            if (vaddr < program.vaddr) continue;
            const std::uint64_t delta = vaddr - program.vaddr;
            if (delta >= program.memsz) continue;
            if (delta >= program.filesz) {
                return std::unexpected(not_file_error);
            }
            if (delta > std::numeric_limits<std::uint64_t>::max() -
                                program.offset) {
                return std::unexpected(ElfError::SegmentOverflow);
            }
            return program.offset + delta;
        }
        return std::unexpected(no_segment_error);
    }

    std::expected<std::uint64_t, ElfError>
    Elf64Image::entry_file_offset() const noexcept {
        return map_executable_vaddr(entry_, ElfError::EntryNotExecutable,
                                    ElfError::EntryNotFileBacked);
    }

    std::expected<ElfSymbol, ElfError>
    Elf64Image::resolve_dynamic_symbol(std::string_view name) const noexcept {
        if (!has_dynsym_) {
            return std::unexpected(ElfError::NoSymbolTable);
        }
        const std::span<const std::byte> image = image_span();
        const std::uint64_t image_size =
                static_cast<std::uint64_t>(image.size());
        if (dynsym_offset_ > image_size ||
            dynsym_size_ > image_size - dynsym_offset_ ||
            dynstr_offset_ > image_size ||
            dynstr_size_ > image_size - dynstr_offset_) {
            return std::unexpected(ElfError::InvalidSymbolTable);
        }

        bool found = false;
        bool saw_undefined = false;
        DynamicSymbol match;
        const std::uint64_t symbol_count = dynsym_size_ / kSymbolSize;
        for (std::uint64_t index = 0; index < symbol_count; ++index) {
            DynamicSymbol symbol;
            const std::uint64_t base =
                    dynsym_offset_ + index * kSymbolSize;
            if (!read_dynamic_symbol(image, base, symbol)) {
                return std::unexpected(ElfError::InvalidSymbolTable);
            }
            if (symbol.name >= dynstr_size_) {
                return std::unexpected(ElfError::StringIndexOutOfRange);
            }
            const std::uint64_t string_start = dynstr_offset_ + symbol.name;
            const std::uint64_t max_length = dynstr_size_ - symbol.name;
            std::uint64_t length = 0;
            while (length < max_length &&
                   byte_value(image[static_cast<std::size_t>(
                           string_start + length)]) != 0) {
                ++length;
            }
            if (length == max_length) {
                return std::unexpected(ElfError::StringNotTerminated);
            }
            if (length != name.size()) continue;
            if (length != 0 &&
                std::memcmp(image.data() +
                                    static_cast<std::size_t>(string_start),
                            name.data(), static_cast<std::size_t>(length)) !=
                        0) {
                continue;
            }
            if (symbol.shndx == kShnUndef) {
                saw_undefined = true;
                continue;
            }
            if (found) {
                return std::unexpected(ElfError::SymbolAmbiguous);
            }
            found = true;
            match = symbol;
        }
        if (!found) {
            return std::unexpected(saw_undefined
                                           ? ElfError::SymbolUndefined
                                           : ElfError::SymbolNotFound);
        }
        if (match.shndx >= kShnLoreserve) {
            return std::unexpected(ElfError::SymbolNotExecutable);
        }
        const std::expected<std::uint64_t, ElfError> offset =
                map_executable_vaddr(match.value,
                                     ElfError::SymbolNotExecutable,
                                     ElfError::SymbolNotFileBacked);
        if (!offset.has_value()) {
            return std::unexpected(offset.error());
        }
        return ElfSymbol{*offset, match.value, match.size};
    }

    std::expected<ElfCodeCave, ElfError> Elf64Image::find_code_cave(
        std::uint64_t required_length, std::uint64_t page_size,
        std::uint64_t alignment) const noexcept {
        if (required_length == 0) {
            return std::unexpected(ElfError::InvalidLength);
        }
        if (page_size == 0 || (page_size & (page_size - 1)) != 0) {
            return std::unexpected(ElfError::InvalidPageSize);
        }
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
            return std::unexpected(ElfError::InvalidAlignment);
        }
        const std::span<const std::byte> image = image_span();
        const std::uint64_t image_size =
                static_cast<std::uint64_t>(image.size());

        auto alignment_bias = [alignment](const ProgramHeader &program) {
            const std::uint64_t vaddr_remainder =
                    program.vaddr % alignment;
            const std::uint64_t offset_remainder =
                    program.offset % alignment;
            return vaddr_remainder >= offset_remainder
                           ? vaddr_remainder - offset_remainder
                           : alignment - (offset_remainder - vaddr_remainder);
        };
        auto aligned_start = [alignment](std::uint64_t start,
                                         std::uint64_t bias,
                                         std::uint64_t &result) {
            const std::uint64_t remainder =
                    ((start % alignment) + bias) % alignment;
            const std::uint64_t pad =
                    remainder == 0 ? 0 : alignment - remainder;
            if (pad > std::numeric_limits<std::uint64_t>::max() - start) {
                return false;
            }
            result = start + pad;
            return true;
        };
        auto make_cave = [](const ProgramHeader &program,
                                std::uint64_t file_offset,
                                std::uint64_t length)
                -> std::expected<ElfCodeCave, ElfError> {
            const std::uint64_t delta = file_offset - program.offset;
            if (delta >
                std::numeric_limits<std::uint64_t>::max() -
                        program.vaddr) {
                return std::unexpected(ElfError::SegmentOverflow);
            }
            return ElfCodeCave{file_offset,
                               program.vaddr + delta, length};
        };
        auto ranges_overlap = [](std::uint64_t begin_a, std::uint64_t end_a,
                                 std::uint64_t begin_b,
                                 std::uint64_t end_b) {
            return begin_a < end_b && begin_b < end_a;
        };
        auto tail_range_conflicts = [&](std::uint64_t segment_index,
                                        std::uint64_t begin,
                                        std::uint64_t end)
                -> std::expected<bool, ElfError> {
            if (ranges_overlap(begin, end, 0, kElfHeaderSize)) {
                return true;
            }
            if (phnum_ != 0) {
                const std::uint64_t phdr_end =
                        phoff_ + static_cast<std::uint64_t>(phnum_) *
                                         kProgramHeaderSize;
                if (ranges_overlap(begin, end, phoff_, phdr_end)) {
                    return true;
                }
            }
            if (shnum_ != 0) {
                const std::uint64_t shdr_end =
                        shoff_ + static_cast<std::uint64_t>(shnum_) *
                                         kSectionHeaderSize;
                if (ranges_overlap(begin, end, shoff_, shdr_end)) {
                    return true;
                }
            }
            for (std::uint64_t index = 0; index < phnum_; ++index) {
                if (index == segment_index) continue;
                ProgramHeader other;
                if (!read_program_header(
                            image, phoff_ + index * kProgramHeaderSize,
                            other)) {
                    return std::unexpected(ElfError::TableOutOfRange);
                }
                if (other.filesz == 0) continue;
                if (ranges_overlap(begin, end, other.offset,
                                   other.offset + other.filesz)) {
                    return true;
                }
            }
            for (std::uint64_t index = 0; index < shnum_; ++index) {
                SectionHeader section;
                if (!read_section_header(
                            image, shoff_ + index * kSectionHeaderSize,
                            section)) {
                    return std::unexpected(ElfError::TableOutOfRange);
                }
                if (section.type == kShtNobits || section.size == 0) {
                    continue;
                }
                if (ranges_overlap(begin, end, section.offset,
                                   section.offset + section.size)) {
                    return true;
                }
            }
            return false;
        };

        for (std::uint64_t index = 0; index < phnum_; ++index) {
            ProgramHeader program;
            if (!read_program_header(
                        image, phoff_ + index * kProgramHeaderSize,
                        program)) {
                return std::unexpected(ElfError::TableOutOfRange);
            }
            if (program.type != kPtLoad ||
                (program.flags & kPfExec) == 0) {
                continue;
            }
            const std::uint64_t segment_end =
                    program.offset + program.filesz;
            const std::uint64_t page_remainder =
                    segment_end % page_size;
            if (page_remainder == 0) continue;
            const std::uint64_t page_room = page_size - page_remainder;
            const std::uint64_t limit =
                    page_room >= image_size - segment_end
                            ? image_size
                            : segment_end + page_room;
            const std::uint64_t bias = alignment_bias(program);
            std::uint64_t start = 0;
            if (!aligned_start(segment_end, bias, start)) continue;
            if (start > limit) continue;
            const std::uint64_t available = limit - start;
            if (available >= required_length) {
                const std::expected<bool, ElfError> conflicts =
                        tail_range_conflicts(index, start, limit);
                if (!conflicts.has_value()) {
                    return std::unexpected(conflicts.error());
                }
                if (*conflicts) continue;
                return make_cave(program, start, available);
            }
        }

        bool has_executable = false;
        for (std::uint64_t index = 0; index < phnum_; ++index) {
            ProgramHeader program;
            if (!read_program_header(
                        image, phoff_ + index * kProgramHeaderSize,
                        program)) {
                return std::unexpected(ElfError::TableOutOfRange);
            }
            if (program.type != kPtLoad ||
                (program.flags & kPfExec) == 0) {
                continue;
            }
            has_executable = true;
            const std::uint64_t segment_begin = program.offset;
            const std::uint64_t segment_end =
                    program.offset + program.filesz;
            const std::uint64_t bias = alignment_bias(program);
            std::uint64_t cursor = segment_begin;
            while (cursor < segment_end) {
                while (cursor < segment_end &&
                       byte_value(image[static_cast<std::size_t>(cursor)]) !=
                               0) {
                    ++cursor;
                }
                if (cursor >= segment_end) break;
                const std::uint64_t run_start = cursor;
                while (cursor < segment_end &&
                       byte_value(image[static_cast<std::size_t>(cursor)]) ==
                               0) {
                    ++cursor;
                }
                const std::uint64_t run_end = cursor;
                std::uint64_t candidate = 0;
                if (!aligned_start(run_start, bias, candidate)) continue;
                if (candidate < run_end &&
                    run_end - candidate >= required_length) {
                    return make_cave(program, candidate,
                                     run_end - candidate);
                }
            }
        }
        if (!has_executable) {
            return std::unexpected(ElfError::NoExecutableSegment);
        }
        return std::unexpected(ElfError::CaveNotFound);
    }

    std::expected<std::uint32_t, ElfError> Elf64Image::encode_branch(
        std::uint64_t from_vaddr, std::uint64_t to_vaddr) noexcept {
        if ((from_vaddr & 3ULL) != 0 || (to_vaddr & 3ULL) != 0) {
            return std::unexpected(ElfError::BranchUnaligned);
        }
        constexpr std::uint64_t kMaxForward = (1ULL << 27) - 4;
        constexpr std::uint64_t kMaxBackward = 1ULL << 27;
        std::int64_t immediate = 0;
        if (to_vaddr >= from_vaddr) {
            const std::uint64_t difference = to_vaddr - from_vaddr;
            if (difference > kMaxForward) {
                return std::unexpected(ElfError::BranchOutOfRange);
            }
            immediate = static_cast<std::int64_t>(difference / 4);
        } else {
            const std::uint64_t difference = from_vaddr - to_vaddr;
            if (difference > kMaxBackward) {
                return std::unexpected(ElfError::BranchOutOfRange);
            }
            immediate = -static_cast<std::int64_t>(difference / 4);
        }
        const std::uint32_t immediate_bits =
                static_cast<std::uint32_t>(immediate) & 0x03FFFFFFU;
        return 0x14000000U | immediate_bits;
    }
} // namespace lsprivilege::session::backend::dirtywrap::elf
