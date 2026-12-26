/* Freestanding i386 entry point: call harness_main(), exit with its return
 * value via Linux int 0x80.  No libc, no CRT. */
.global _start
_start:
    call harness_main
    movl %eax, %ebx
    movl $1, %eax
    int $0x80
