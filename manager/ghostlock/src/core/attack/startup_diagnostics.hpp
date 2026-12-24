#ifndef LSPRIVILEGE_ATTACK_STARTUP_DIAGNOSTICS_HPP
#define LSPRIVILEGE_ATTACK_STARTUP_DIAGNOSTICS_HPP

#include <cstddef>

namespace lsprivilege::attack {
    void read_first_line(const char *path, char *buf, std::size_t len);

    void log_startup_context(void);

    void init_p0_profile(void);
} // namespace lsprivilege::attack

#endif
