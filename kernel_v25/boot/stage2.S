/*
 * stage2.S -- CatOS disk boot stage 2 (loaded by boot/stage1.S).
 *
 * WHERE IT IS DELIVERED (decision, see stage1.S header too)
 *   stage2 is NOT a file on the FAT32 volume.  It is stored in the FAT32
 *   *reserved* sectors of the partition at absolute LBA 9..32 (volume
 *   sectors 8..31, i.e. RESERVED=32 minus DBR/FSInfo/backup-DBR), which
 *   fat_mkfs() zeroes and no FAT table or directory ever points at.
 *   Judgement used to pick this over "/boot/stage2.bin":
 *     - stage1 has 446 bytes; a second FAT directory walk to load stage2
 *       does not fit, while one constant-LBA read does;
 *     - the reserved area is already "boot code" by FAT32 convention, so
 *       nothing in the filesystem contract changes;
 *     - mkdisk.py writes it together with the volume, no extra file entry
 *       to keep consistent with fat_mkfs()'s directory layout.
 *
 * WHAT IT DOES
 *   1. in real mode: asks the BIOS (INT 15h/E801) for the memory size and
 *      enables A20, then switches to flat 32-bit protected mode -- no
 *      unreal-mode trickery, because the kernel copy must reach 0x1000000+
 *      anyway and flat 32-bit segments make that a plain store loop,
 *   2. walks the kernel's FAT cluster chain from stage1's parameter block
 *      (0x0500) and reads each cluster straight to 0x1000000+ through the
 *      ATA PIO driver below.  PIO instead of int13 on purpose: the BIOS
 *      disk handler cannot be used from a 32-bit flat context, and using
 *      it from unreal mode returned CF on the first transfer,
 *   3. zeroes [load_end, bss_end) if the image asks for it,
 *   4. builds a minimal multiboot-info block at 0x7000 (flags=1,
 *      mem_lower/mem_upper) so the kernel's paging sizing works exactly
 *      like on the GRUB path,
 *   5. calls the kernel entry address from the multiboot header, passing
 *      the CatOS stage2 boot magic 0x43415431 ("CAT1") in EAX.  That magic
 *      is the primary T-32 boot-device signal (src/bootdev.c); GRUB passes
 *      0x2BADB002 instead.
 *
 * Serial trace bytes ('A'..'H', 'X' on read failure) go to COM1 so a
 * failed disk boot is diagnosable from a serial log, not a black screen.
 */
.macro S2PUTC val
    pushal
    movb    $\val, %al
    movw    $0x3F8, %dx
    outb    %al, %dx
    popal
.endm

.code16
.section .text
.globl _start
_start:
    .ascii  "CSC2"                     /* stage1 verifies this dword     */
    jmp     s2_real

.set PARAM,       0x0500               /* stage1 parameter block          */
.set FATBUF,      0x1C00
.set MBINFO,      0x7000
.set KERNEL_BASE, 0x1000000
.set S2MAGIC,     0x43415431           /* "CAT1": booted by disk stage2   */

s2_real:
    S2PUTC 0x41                        /* 'A': stage2 entered            */
    cli
    xorw    %ax, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %ss
    movw    $0x7C00, %sp

    /* --- memory size from the BIOS, while we are still real ------------ */
    movw    $0xE801, %ax
    int     $0x15
    jc      1f
    movzwl  %cx, %eax                  /* 1..16 MiB, in KiB              */
    movzwl  %dx, %edx                  /* 64 KiB blocks above 16 MiB     */
    shll    $6, %edx
    addl    %edx, %eax
    testl   %eax, %eax
    jz      1f
    movl    %eax, var_mem_upper
1:  movzwl  0x413, %eax                /* KiB below 1 MiB                */
    movl    %eax, var_mem_lower

    /* --- A20 ------------------------------------------------------------ */
    inb     $0x92, %al
    testb   $0x02, %al
    jnz     2f
    orb     $0x02, %al
    andb    $0xFE, %al
    outb    %al, $0x92
2:
    /* --- go flat 32-bit ------------------------------------------------- */
    lgdt    gdt_desc
    movl    %cr0, %eax
    orl     $0x01, %eax
    movl    %eax, %cr0
    ljmp    $0x08, $pm32
.code32
pm32:
    movw    $0x10, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %fs
    movw    %ax, %gs
    movw    %ax, %ss
    movl    $0x90000, %esp
    cld
    S2PUTC 0x50                        /* 'P': protected mode, flat      */

    /* --- read the kernel image cluster by cluster ----------------------- */
    S2PUTC 0x43                        /* 'C': starting the cluster copy */
    movl    PARAM+20, %eax             /* first cluster                  */
    movl    %eax, var_clus
    movl    $KERNEL_BASE, %eax
    movl    %eax, var_dest
    movl    PARAM+24, %eax             /* file size in bytes             */
    movl    %eax, var_rem
load_loop:
    cmpl    $0, var_rem
    jle     load_done
    movl    var_clus, %eax
    subl    $2, %eax
    movzbl  PARAM+4, %ecx              /* spc                            */
    imull   %ecx, %eax
    addl    PARAM+16, %eax             /* data_lba + (c-2)*spc           */
    movzwl  PARAM+4, %ecx
    movl    var_dest, %edi
    call    ata_read
    jc      s2_fail

    movzwl  PARAM+4, %eax
    shll    $9, %eax
    addl    %eax, var_dest
    subl    %eax, var_rem

    movl    var_clus, %eax
    call    next_clus
    testl   %eax, %eax
    jz      load_done
    movl    %eax, var_clus
    jmp     load_loop

load_done:
    S2PUTC 0x44                        /* 'D': kernel image copied       */

    /* --- minimal multiboot info: memory only (flags bit 0) -------------- */
    movl    $1, MBINFO+0
    movl    var_mem_lower, %eax
    movl    %eax, MBINFO+4
    movl    var_mem_upper, %eax
    testl   %eax, %eax
    jnz     3f
    movl    $64512, %eax               /* fallback: 63 MiB               */
3:  movl    %eax, MBINFO+8
    S2PUTC 0x45                        /* 'E': multiboot info built      */

    cmpl    $0x1BADB002, KERNEL_BASE   /* multiboot header must be there */
    jne     s2_bad
    /* zero [load_end, bss_end): the flat image already carries its bss,
     * this only matters if the layout ever gains a NOLOAD bss. */
    movl    KERNEL_BASE+0x14, %esi     /* load_end_addr                  */
    movl    KERNEL_BASE+0x18, %ecx     /* bss_end_addr                   */
    cmpl    %esi, %ecx
    jbe     4f
    subl    %esi, %ecx
    shrl    $2, %ecx
    movl    %esi, %edi
    xorl    %eax, %eax
    rep stosl
4:
    S2PUTC 0x47                        /* 'G': calling the kernel        */
    movl    $MBINFO, %ebx              /* multiboot info -> EBX          */
    movl    $S2MAGIC, %eax             /* "CAT1" magic -> EAX (boot.s    */
                                       /* forwards EAX/EBX to            */
                                       /* kernel_main(magic, info))      */
    pushl   %ebx
    pushl   %eax
    movl    KERNEL_BASE+0x1C, %ecx     /* entry_addr (ECX: keep EAX)     */
    call    *%ecx
    S2PUTC 0x48                        /* 'H': kernel returned (bad)     */
    jmp     s2_bad

/* ata_read: eax = LBA28, ecx = sector count, edi = destination.
 * Primary-bus master only (boot drive 0x80, stage1's contract).
 * Carry set on error. */
ata_read:
    pushal
    movl    %eax, %esi
    movb    %cl, %bl                   /* sector counter                 */
    movw    $0x1F6, %dx                /* drive/head: master, LBA[27:24] */
    movl    %esi, %eax
    shrl    $24, %eax
    andb    $0x0F, %al
    orb     $0xE0, %al
    outb    %al, %dx
    movw    $0x1F7, %dx                /* 400 ns: four status reads      */
    inb     %dx, %al
    inb     %dx, %al
    inb     %dx, %al
    inb     %dx, %al
    movw    $0x1F2, %dx                /* sector count                   */
    movb    %cl, %al
    outb    %al, %dx
    movw    $0x1F3, %dx                /* LBA[7:0]                       */
    movl    %esi, %eax
    outb    %al, %dx
    movw    $0x1F4, %dx                /* LBA[15:8]                      */
    movl    %esi, %eax
    shrl    $8, %eax
    outb    %al, %dx
    movw    $0x1F5, %dx                /* LBA[23:16]                     */
    movl    %esi, %eax
    shrl    $16, %eax
    outb    %al, %dx
    movw    $0x1F7, %dx                /* READ SECTORS                   */
    movb    $0x20, %al
    outb    %al, %dx
ara_sector:
    movw    $0x1F7, %dx
ara_wait:
    inb     %dx, %al
    testb   $0x80, %al                 /* BSY                            */
    jnz     ara_wait
    testb   $0x08, %al                 /* DRQ                            */
    jz      ara_err
    movw    $0x1F0, %dx
    movl    $256, %ecx
ara_word:
    inw     %dx, %ax
    movw    %ax, (%edi)
    addl    $2, %edi
    decl    %ecx
    jnz     ara_word
    decb    %bl
    jnz     ara_sector
    clc
    jmp     ara_out
ara_err:
    stc
ara_out:
    popal
    ret

/* next_clus: eax = cluster -> eax = next cluster (0 at EOC). */
next_clus:
    pushal
    shll    $2, %eax
    movl    %eax, %ebp                 /* byte offset in the FAT         */
    shrl    $9, %eax                   /* FAT sector index               */
    addl    PARAM+12, %eax
    movl    $1, %ecx
    movl    $FATBUF, %edi
    call    ata_read
    jc      nc_eoc
    andl    $511, %ebp
    movl    FATBUF(%ebp), %eax
    andl    $0x0FFFFFFF, %eax
    cmpl    $0x0FFFFFF8, %eax
    jb      nc_out
nc_eoc:
    xorl    %eax, %eax
nc_out:
    movl    %eax, var_next             /* popal would undo an EAX result */
    popal
    movl    var_next, %eax
    ret

s2_bad:
    movl    $0xB8000, %edi
    movw    $0x0C53, (%edi)            /* red 'S': bad kernel image      */
s2_fail:
    S2PUTC 0x58                        /* 'X': failure                   */
    cli
1:  hlt
    jmp     1b

.align 8
gdt:
    .quad   0x0000000000000000
    .quad   0x00CF9A000000FFFF          /* 0x08: 32-bit flat code, 4 GiB  */
    .quad   0x00CF92000000FFFF          /* 0x10: flat data, 4 GiB         */
gdt_desc:
    .word   23
    .long   gdt

.align 4
var_clus:       .long 0
var_dest:       .long 0
var_rem:        .long 0
var_mem_lower:  .long 0
var_mem_upper:  .long 0
var_next:       .long 0
