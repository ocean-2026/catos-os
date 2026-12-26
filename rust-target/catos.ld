/* catos.ld — CatOS Linux-ABI ELF32 i386 静态链接脚本
 *
 * 对应 kernel_v25/src/task.c 的 ELF32 loader：
 *   - ET_EXEC 被映射进 USER_EXEC_BASE..USER_EXEC_END (0x08000000..0x08800000)；
 *   - 入口 = base + e_entry；
 *   - syscall 走 int 0x80 Linux i386 ABI（1=exit, 3=read, 4=write）。
 *
 * 本脚本不链接任何 libc / crt：可执行段从 0x08048000 起，与基线夹具
 * tests/gen_lxhello.py 的地址约定一致。
 */

ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5) ;   /* R-X */
    data PT_LOAD FLAGS(6) ;   /* RW-  */
}

SECTIONS
{
    . = 0x08048000;

    .text : {
        *(.text.startup*)
        *(.text*)
    } :text

    .rodata : {
        *(.rodata*)
    } :data

    . = ALIGN(4096);
    .data : {
        *(.data*)
    } :data

    .bss : {
        *(.bss*)
        *(COMMON)
    } :data
}
