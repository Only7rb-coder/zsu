/* Freestanding crash-dump helper for CrashDumpBridge. No libc, allocator,
 * environment access, or mutable globals; all requests are parsed and
 * serviced with direct AArch64 Linux syscalls supplied by the assembly unit. */

typedef unsigned long ulong;
typedef long slong;
typedef unsigned long long u64;

enum {
    K_AT_FDCWD = -100,
    K_O_RDONLY_CLOEXEC = 0x80000,
    K_STDOUT_FD = 1,
    K_MAX_LENGTH = 65536,
    K_IO_CHUNK = 4096,
    K_EXIT_USAGE = 2,
    K_EXIT_OPEN = 3,
    K_EXIT_READ = 4,
    K_EXIT_WRITE = 5,
    K_EXIT_SPLICE = 6,
};

#define K_MAX_OFFSET 0x7fffffffffffffffULL
#define K_U64_MAX 0xffffffffffffffffULL

__attribute__((noreturn))
void sys_exit_group(slong status);

slong sys_openat(slong dirfd, const char *path, slong flags);
slong sys_close(slong fd);
slong sys_write(slong fd, const void *buffer, ulong count);
slong sys_pread64(slong fd, void *buffer, ulong count, slong offset);
slong sys_splice(slong fd_in, slong *off_in, slong fd_out,
                 slong *off_out, ulong length, slong flags);

static int parse_decimal(const char *text, u64 *out) {
    if (text == (const char *)0 || *text == '\0') return 0;
    u64 value = 0;
    for (const char *cursor = text; *cursor != '\0'; ++cursor) {
        if (*cursor < '0' || *cursor > '9') return 0;
        const u64 digit = (u64)(*cursor - '0');
        if (value > (K_U64_MAX - digit) / 10ULL) return 0;
        value = value * 10ULL + digit;
    }
    *out = value;
    return 1;
}

__attribute__((noreturn))
void helper_entry(slong argc, char **argv) {
    if (argc != 5 || argv == (char **)0) {
        sys_exit_group(K_EXIT_USAGE);
    }
    const char *offset_text = argv[1];
    const char *target_path = argv[2];
    const char *length_text = argv[3];
    const char *mode_text = argv[4];
    if (argv[0] == (const char *)0 || offset_text == (const char *)0 ||
        target_path == (const char *)0 || length_text == (const char *)0 ||
        mode_text == (const char *)0) {
        sys_exit_group(K_EXIT_USAGE);
    }

    u64 offset = 0;
    u64 length = 0;
    if (!parse_decimal(offset_text, &offset) || offset > K_MAX_OFFSET ||
        !parse_decimal(length_text, &length) || length == 0 ||
        length > (u64)K_MAX_LENGTH) {
        sys_exit_group(K_EXIT_USAGE);
    }

    int splice_mode = 0;
    if (mode_text[0] == 'r' && mode_text[1] == '\0') {
        splice_mode = 0;
    } else if (mode_text[0] == 's' && mode_text[1] == '\0') {
        splice_mode = 1;
    } else {
        sys_exit_group(K_EXIT_USAGE);
    }

    const slong target_fd =
            sys_openat(K_AT_FDCWD, target_path, K_O_RDONLY_CLOEXEC);
    if (target_fd < 0) {
        sys_exit_group(K_EXIT_OPEN);
    }

    if (splice_mode) {
        slong splice_offset = (slong)offset;
        const slong spliced = sys_splice(
                target_fd, &splice_offset, K_STDOUT_FD, (slong *)0,
                (ulong)length, 0);
        if (spliced != (slong)length) {
            (void)sys_close(target_fd);
            sys_exit_group(K_EXIT_SPLICE);
        }
        (void)sys_close(target_fd);
        sys_exit_group(0);
    }

    unsigned char buffer[K_IO_CHUNK];
    u64 done = 0;
    while (done < length) {
        const u64 position = offset + done;
        if (position > K_MAX_OFFSET) {
            (void)sys_close(target_fd);
            sys_exit_group(K_EXIT_READ);
        }
        const u64 remaining = length - done;
        u64 chunk = remaining < (u64)K_IO_CHUNK
                            ? remaining
                            : (u64)K_IO_CHUNK;
        const u64 offset_room = (K_MAX_OFFSET - position) + 1ULL;
        if (chunk > offset_room) chunk = offset_room;
        const slong got = sys_pread64(
                target_fd, buffer, (ulong)chunk, (slong)position);
        if (got <= 0 || (u64)got > chunk) {
            (void)sys_close(target_fd);
            sys_exit_group(K_EXIT_READ);
        }
        const u64 received = (u64)got;
        u64 sent = 0;
        while (sent < received) {
            const slong wrote = sys_write(
                    K_STDOUT_FD, buffer + (ulong)sent,
                    (ulong)(received - sent));
            if (wrote <= 0 || (u64)wrote > received - sent) {
                (void)sys_close(target_fd);
                sys_exit_group(K_EXIT_WRITE);
            }
            sent += (u64)wrote;
        }
        done += received;
    }
    (void)sys_close(target_fd);
    sys_exit_group(0);
}
