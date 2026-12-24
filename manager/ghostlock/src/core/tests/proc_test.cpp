/* Host behavior test for the bounded child wait: success, non-zero exit,
 * invalid tokens, and timeout kill/reap. Uses real forked children. */

#include "../platform/proc.hpp"

#include <cassert>
#include <cerrno>
#include <cstdio>
#include <sys/wait.h>
#include <unistd.h>

using namespace lsprivilege;

int32_t main(void) {
    errno = 0;
    assert(platform::wait_child_zero(0, 10) == -1 && errno == EINVAL);
    errno = 0;
    assert(platform::wait_child_zero(-4, 10) == -1 && errno == EINVAL);

    pid_t child = ::fork();
    assert(child >= 0);
    if (child == 0) _exit(0);
    assert(platform::wait_child_zero(child, 5000) == 0);

    child = ::fork();
    assert(child >= 0);
    if (child == 0) _exit(3);
    errno = 0;
    assert(platform::wait_child_zero(child, 5000) == -1 && errno == EIO);

    child = ::fork();
    assert(child >= 0);
    if (child == 0) {
        for (;;) ::pause();
    }
    errno = 0;
    assert(platform::wait_child_zero(child, 50) == -1 && errno == ETIMEDOUT);
    /* The timed-out child was killed and reaped by the wait itself. */
    int32_t status = 0;
    const pid_t reaped = ::waitpid(child, &status, WNOHANG);
    assert(reaped == -1 && errno == ECHILD);

    puts("proc_test: ok");
    return 0;
}
