/*
 * stage1.S -- CatOS 512-byte disk boot sector (MBR code area).
 *
 * WHAT THIS IS
 *   The real boot code that lives in sector 0 of catos_disk.img.  It is
 *   NOT kernel_v25/boot/boot.s (that file only carries the multiboot
 *   header for the GRUB/ISO path).  This file is assembled to a raw
 *   512-byte blob and written into the MBR by build/mkdisk.py; the
 *   partition table at offset 0x1BE and the 0x55AA signature are written
 *   by mkdisk.py and MUST stay untouched, so the code area is limited to
 *   446 bytes (0x000..0x1BD).  build/mkboot.py enforces that bound.
 *
 * WHAT IT DOES
 *   1. reads the partition's DBR at LBA 1 and parses the FAT32 BPB,
 *   2. walks the FAT32 root directory (cluster 2) to find the "BOOT"
 *      directory, then its "KERNEL.BIN" entry,
 *   3. records spc/fatsz/fat_lba/data_lba/first-cluster/size in a boot
 *      parameter block at 0x0500,
 *   4. loads stage2 from the FAT32 *reserved* area (fixed LBA 9, 24
 *      sectors) and jumps to it.
 *
 * DIRECTORY DEPTH / SIZE CONTRACT (deliberate, keeps this inside 446 B):
 *   stage1 scans exactly ONE cluster of the root directory and ONE
 *   cluster of /boot -- it does not follow directory cluster chains.
 *   mkdisk.py enforces the matching invariants (root <= spc*16 entries,
 *   /boot <= spc*16 entries, both single-cluster), which is how fat_mkfs()
 *   builds every CatOS volume.  The kernel *file* chain (multi-cluster)
 *   is walked by stage2, not here.
 *
 * WHY STAGE2 LIVES IN THE RESERVED AREA (decision):
 *   RESERVED=32 sectors are (vol) 0=DBR, 1=FSInfo, 6=backup DBR, rest
 *   zero.  fat_mkfs() zeroes 3..5 and 8..31, mkdisk.py leaves them zero
 *   too, so vol 8..31 (absolute LBA 9..32) is dead space that no FAT
 *   table or directory ever references.  Putting stage2 there means
 *   stage1 needs exactly one int13 read with a constant LBA -- no second
 *   FAT chain walk -- which is what keeps this code inside 446 bytes.
 *   The FAT32 layout constants (PART_START=1, RESERVED=32, NUM_FATS=2,
 *   ROOT_CLUS=2, partition type 0x0C) MUST stay in sync with
 *   src/fat.c fat_mkfs(); build/mkboot.py greps both sides and fails the
 *   build on any divergence.
 *
 * The "CATS1" bytes at offset 3 are the durable fingerprint the kernel's
 * T-32 boot-device probe looks for when it reads LBA 0 (src/bootdev.c).
 */
.code16
.section .text
.globl _start
_start:
    jmp     s1_main
    nop
    .ascii  "CATS1"             /* T-32 fingerprint @ offset 3 (do not move) */
    .byte   0

/* ---- fixed memory map (all in segment 0) -------------------------------- */
.set DAP,        0x0400        /* disk address packet (16 bytes)           */
.set PARAM,      0x0500        /* boot parameter block handed to stage2    */
.set DBRBUF,     0x0600        /* one sector: the partition DBR / BPB      */
.set DIRBUF,     0x0800        /* one FAT32 cluster: directory under scan   */
.set STAGE2_ADDR,0x8000        /* stage2 load address                      */
.set STAGE2_LBA, 9             /* PART_START(1) + first free reserved = 9  */
.set STAGE2_SECS,24            /* vol sectors 8..31 == LBA 9..32           */

s1_main:
    cli
    xorw    %ax, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movw    %ax, %ss
    movw    $0x7C00, %sp
    movb    %dl, drive
    sti

    /* 1) DBR at LBA 1 ---------------------------------------------------- */
    movl    $1, %eax
    movw    $1, %cx
    movw    $DBRBUF, %di
    call    rs
    jc      s1_fail
    cmpw    $0xAA55, DBRBUF+510
    jne     s1_fail

    /* 2) BPB -> parameter block ------------------------------------------ */
    movzbl  DBRBUF+0x0D, %eax            /* sectors per cluster            */
    movl    %eax, PARAM+4
    movzwl  DBRBUF+0x0E, %ebx            /* reserved sectors               */
    movzbl  DBRBUF+0x10, %ecx            /* number of FATs                 */
    movl    DBRBUF+0x24, %eax            /* FAT size (32-bit)              */
    movl    %eax, PARAM+8
    leal    1(%ebx), %eax                /* fat_lba = PART_START + reserved */
    movl    %eax, PARAM+12
    movl    PARAM+8, %eax                /* fatsz                          */
    imull   %ecx, %eax                   /* nfats * fatsz                  */
    addl    PARAM+12, %eax
    movl    %eax, PARAM+16               /* data_lba                       */
    movb    drive, %al
    movb    %al, PARAM+28
    movl    $0x31425343, PARAM+0      /* "CSB1" param-block signature @ +0  */

    /* 3) root dir -> "BOOT" ---------------------------------------------- */
    movl    DBRBUF+0x2C, %eax            /* root cluster                   */
    movw    $name_boot, %si
    call    fde
    jc      s1_fail
    testb   $0x10, %dl                   /* must be a directory            */
    jz      s1_fail

    /* 4) /boot -> "KERNEL.BIN" ------------------------------------------- */
    movw    $name_kernel, %si
    call    fde
    jc      s1_fail
    testb   $0x10, %dl                   /* must NOT be a directory        */
    jnz     s1_fail
    movl    %eax, PARAM+20               /* first cluster                  */
    movl    %edi, PARAM+24               /* size in bytes                  */

    /* 5) stage2 from the reserved area ----------------------------------- */
    movl    $STAGE2_LBA, %eax
    movw    $STAGE2_SECS, %cx
    movw    $STAGE2_ADDR, %di
    call    rs
    jc      s1_fail
    cmpl    $0x32435343, STAGE2_ADDR      /* stage2 magic "CSC2" @ +0      */
    jne     s1_fail

    movw    $PARAM, %si
    /* +4: stage2 starts with the "CSC2" fingerprint dword, then a jmp */
    ljmp    $0x0000, $(STAGE2_ADDR + 4)

s1_fail:
    movw    $msg_err, %si
s1_print:
    lodsb
    testb   %al, %al
    jz      s1_halt
    movb    $0x0E, %ah
    movw    $0x0007, %bx
    int     $0x10
    jmp     s1_print
s1_halt:
    cli
    hlt
    jmp     s1_halt

/* rs: eax = LBA, cx = sector count, di = dest offset (segment 0).
 * Preserves all general registers; carry set on failure. */
rs:
    pushaw
    movw    %di, DAP+4
    movw    $0, DAP+6
    movw    %cx, DAP+2
    movl    %eax, DAP+8
    movl    $0, DAP+12
    movw    $DAP, %si
    movb    drive, %dl
    movb    $0x42, %ah
    int     $0x13
    popaw
    ret

/* fde: eax = directory's first cluster, si = 11-byte 8.3 name.
 * Scans ONE cluster (see the contract above).  Returns eax = child first
 * cluster, edi = size dword, dl = attribute byte; carry set if absent. */
fde:
    pushl   %ebx
    subl    $2, %eax
    movzbl  PARAM+4, %ecx                /* spc                            */
    imull   %ecx, %eax
    addl    PARAM+16, %eax               /* data_lba + (c-2)*spc           */
    movw    $DIRBUF, %di
    call    rs
    jc      fde_miss
    movw    $DIRBUF, %di
    movzwl  PARAM+4, %ebx
    shll    $4, %ebx                     /* spc * 16 entries               */
fde_scan:
    testw   %bx, %bx
    jz      fde_miss
    cmpb    $0, (%di)
    je      fde_miss                     /* end-of-directory marker        */
    cmpb    $0xE5, (%di)
    je      fde_skip
    testb   $0x08, 11(%di)               /* volume label: never a match    */
    jnz     fde_skip
    pushl   %esi
    pushw   %cx
    movw    $11, %cx
    pushw   %di
    repe cmpsb
    popw    %di
    popw    %cx
    popl    %esi
    je      fde_hit
fde_skip:
    addw    $32, %di
    decw    %bx
    jmp     fde_scan
fde_hit:
    movzwl  20(%di), %eax
    shll    $16, %eax
    movzwl  26(%di), %edx
    orl     %edx, %eax
    movl    28(%di), %edi
    movb    11(%di), %dl
    clc
    jmp     fde_out
fde_miss:
    stc
fde_out:
    popl    %ebx
    ret

drive:      .byte 0
name_boot:  .ascii "BOOT       "
name_kernel:.ascii "KERNEL  BIN"
msg_err:    .asciz "S1ERR\r\n"

/* 446-byte hard bound is enforced by build/mkboot.py; anything after
 * 0x1BE is overwritten by mkdisk.py with the partition table. */
