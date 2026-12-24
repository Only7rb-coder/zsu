#ifndef LSPRIVILEGE_INIT_PAYLOAD_LINKED_ADAPTER_HPP
#define LSPRIVILEGE_INIT_PAYLOAD_LINKED_ADAPTER_HPP

#include "session/backend/cve_2026_145930/init_payload_builder.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace lsprivilege::session::backend::dirtywrap {
    struct LinkedInitPayloadTemplate final {
        std::uint64_t payload_length = 0;
        InitPayloadTemplateMetadata metadata{};
        std::span<const std::byte> template_bytes{};
    };

    enum class InitPayloadAdapterError : std::uint8_t {
        Ok = 0,
        SymbolUnavailable,
        InvalidRange,
    };

    /* Linked-symbol extraction for the assembled init payload. The returned
     * span borrows the read-only linked section; metadata offsets are relative
     * to that span. */
    [[nodiscard]]
    std::expected<LinkedInitPayloadTemplate, InitPayloadAdapterError>
    read_linked_init_payload_template() noexcept;
} // namespace lsprivilege::session::backend::dirtywrap

#endif
