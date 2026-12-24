/* AArch64 Linux entry and direct syscall wrappers for the freestanding
 * crash-dump helper. Syscall numbers and register usage follow the public
 * AArch64 Linux syscall ABI (x8 number, x0-x5 args, x0 result). */

    .text
    .p2align 2

    .global _start
    .type _start, %function
_start:
    mov x29, xzr
    mov x30, xzr
    ldr x0, [sp]
    add x1, sp, #8
    bl helper_entry
    mov x0, #127
    b sys_exit_group
    .size _start, .-_start

    .global sys_openat
    .type sys_openat, %function
sys_openat:
    mov x8, #56
    svc #0
    ret
    .size sys_openat, .-sys_openat

    .global sys_close
    .type sys_close, %function
sys_close:
    mov x8, #57
    svc #0
    ret
    .size sys_close, .-sys_close

    .global sys_write
    .type sys_write, %function
sys_write:
    mov x8, #64
    svc #0
    ret
    .size sys_write, .-sys_write

    .global sys_pread64
    .type sys_pread64, %function
sys_pread64:
    mov x8, #67
    svc #0
    ret
    .size sys_pread64, .-sys_pread64

    .global sys_splice
    .type sys_splice, %function
sys_splice:
    mov x8, #76
    svc #0
    ret
    .size sys_splice, .-sys_splice

    .global sys_exit_group
    .type sys_exit_group, %function
sys_exit_group:
    mov x8, #94
    svc #0
    b .
    .size sys_exit_group, .-sys_exit_group

    .section .note.GNU-stack,"",@progbits
