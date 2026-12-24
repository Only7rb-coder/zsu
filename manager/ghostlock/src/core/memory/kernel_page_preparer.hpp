#ifndef LSPRIVILEGE_MEMORY_KERNEL_PAGE_PREPARER_HPP
#define LSPRIVILEGE_MEMORY_KERNEL_PAGE_PREPARER_HPP

#include "memory/payload_builder.h"

#include <cstdint>

namespace lsprivilege::memory {
    uintptr_t prepare_kernel_page(const WriteRequest *request);

    uintptr_t prepare_good_kernel_page(const WriteRequest &request);
} // namespace lsprivilege::memory

#endif
