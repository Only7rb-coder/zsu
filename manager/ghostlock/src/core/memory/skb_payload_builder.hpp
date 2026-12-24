#ifndef LSPRIVILEGE_MEMORY_SKB_PAYLOAD_BUILDER_HPP
#define LSPRIVILEGE_MEMORY_SKB_PAYLOAD_BUILDER_HPP

#include "memory/payload_builder.h"

#include <cstdint>

namespace lsprivilege::memory {
    int32_t prepare_skb_payload(uintptr_t base, const WriteRequest *request);
} // namespace lsprivilege::memory

#endif
