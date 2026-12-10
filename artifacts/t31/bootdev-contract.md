# T-31 Boot-Device Contract (Step 2, verified 2026-12-10)

## 1. Real serial fragments (verbatim, from artifacts/t31/serial/)

| Path | Serial line (verbatim) | Evidence file |
|---|---|---|
| ISO / GRUB El Torito | `BOOTDEV:iso-grub magic=0x2badb002` | `serial/iso-grub-boot.log` |
| Disk stage1 -> stage2 | `BOOTDEV:disk-stage1 magic=0x43415431 stage1_param=ok` | `serial/disk-stage1-boot.log` |

Both branches are distinct; no cross-misjudgement observed. On the disk path
the stage1 parameter block probe reports `ok` (was `missing` before the CSB1
signature was added).

## 2. Decision criteria (判据)

### 2.1 Authoritative signal: loader magic in EAX (multiboot ABI)
The loader passes a 32-bit magic in EAX; the kernel forwards it unchanged to
`kernel_main(mb_magic, mb_info)`. A loader cannot fake this by accident, so the
magic is the decision:

| EAX magic | Value | Branch |
|---|---|---|
| GRUB multiboot | `0x2BADB002` | `BOOT_DEV_ISO_GRUB` (`iso-grub`) |
| CatOS stage2  | `0x43415431` ASCII "CAT1" | `BOOT_DEV_DISK_STAGE1` (`disk-stage1`) |

### 2.2 Corroborating signal A: stage1 parameter block signature
Physical address `0x0500`, dword at `+0x00` must equal `0x31425343`
(ASCII "CSB1"). This block is written only by the disk stage1; the GRUB path
never leaves it. On the disk branch the kernel reads it and reports
`stage1_param=ok` / `missing`.

### 2.3 Corroborating signal B: on-demand MBR fingerprint
LBA 0: bytes `510..511 = 0x55 0xAA`; bytes `3..7 = "CATS1"`. Probed lazily
by `bootdev_probe_mbr()` after `ata_scan()`; used for diagnostics, not for the
boot decision.

## 3. Offset / field layout

### 3.1 Stage1 parameter block at physical 0x0500 (segment 0)
| Offset | Type | Field | Source / note |
|---|---|---|---|
| `+0x00` | u32 | signature `0x31425343` ("CSB1") | added T-31; little-endian bytes `43 53 42 31` |
| `+0x04` | u8  | sectors per cluster (spc) | stage1.S `PARAM+4` |
| `+0x08` | u32 | FAT size (sectors per FAT, fatsz) | stage1.S `PARAM+8` |
| `+0x0C` | u32 | FAT LBA (`fat_lba`) | stage1.S `PARAM+12` |
| `+0x10` | u32 | data area LBA (`data_lba`) | stage1.S `PARAM+16` |
| `+0x14` | u32 | kernel file first cluster | stage1.S `PARAM+20` |
| `+0x18` | u32 | kernel file size in bytes | stage1.S `PARAM+24` |
| `+0x1C` | u8  | boot drive (BIOS DL) | stage1.S `PARAM+28` |

Stage2 reads `+0x04,+0x08,+0x0C,+0x10,+0x14,+0x18`; it does not clear the
block, so the `+0x00` signature survives into the kernel.

### 3.2 MBR sector 0 (512 B)
| Offset | Content |
|---|---|
| `0x000..0x002` | jump / padding |
| `0x003..0x007` | `"CATS1"` stage1 fingerprint (do not move) |
| `0x1BE..0x1FD` | partition table (4 entries x 16 B), written by mkdisk.py / mkfs |
| `0x1FE..0x1FF` | `0x55 0xAA` |

### 3.3 Multiboot info block (built by stage2 at 0x7000; GRUB provides its own)
Minimal header: `+0x00` flags, `+0x04` mem_lower, `+0x08` mem_upper,
`+0x0C` boot_device, `+0x10` cmdline pointer. The kernel parses flags bit 2
for the command line.

## 4. Reader function, file path, constants

- **Init / decision:** `void bootdev_init(uint32_t mb_magic, uint32_t mb_info)`
  - File: `kernel_v25/src/bootdev.c:38`
  - Decl: `kernel_v25/include/bootdev.h:28`
- **Call site:** `kernel_v25/src/kernel.c:51` — `bootdev_init(mb_magic, mb_info);`
- **Constants** (`kernel_v25/src/bootdev.c:8-11`):
  - `S2_BOOT_MAGIC = 0x43415431u` ("CAT1")
  - `GRUB_MAGIC    = 0x2BADB002u`
  - `PARAM_BLOCK   = 0x00000500u`
  - `PARAM_SIG     = 0x31425343u` ("CSB1")
- **Accessors:** `bootdev_get()`, `bootdev_name()`, `bootdev_cmdline()`,
  `bootdev_flag()`, `bootdev_probe_mbr()`, `bootdev_dump()` — all in
  `kernel_v25/src/bootdev.c`, declared `kernel_v25/include/bootdev.h`.
- **Magic transport:** `boot/boot.s` saves EAX -> ESI before the `rep stosl`
  bss clear (stosl only touches EDI/ECX/EAX), then pushes ESI as the first
  argument; EBX (info pointer) is pushed as the second. `kernel_main` receives
  `(mb_magic, mb_info)`.

## 5. How T-32 / installer should consume it
- `bootdev_get()` returns `BOOT_DEV_ISO_GRUB (2)` vs `BOOT_DEV_DISK_STAGE1 (1)`
  vs `BOOT_DEV_UNKNOWN (0)`.
- The installer must refuse to run / must treat the ISO as install media only
  when `bootdev_get() == BOOT_DEV_ISO_GRUB`; target selection excludes the
  El Torito volume and any zero-size / read-only device.
