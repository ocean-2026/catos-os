# T-31 install-line — closure status (2026-12-10)

Branch `feat/install-line`, baseline HEAD `5e3abf2`. QEMU 6.2.0, no KVM.

## Root cause of the post-install BSOD (fixed this round)

`install_run()` wrote `/boot/KERNEL.BIN` with length
`_bss_end - KERNEL_BASE` ≈ 10.74 MiB, i.e. the whole in-memory bss/arena
extent. The flat `kernel.bin` is only ~1.99 MiB; the bloated on-disk image
clobbered the loaded image on the next disk boot → `int=0xe err=2
eip=0101746f cr2=1800ef50` after builtins.

Fix:
- `pe.ld`: added `_image_end` / `__image_end` at the end of `.data` (before
  NOBITS bss), marking the initialized flat image.
- `src/install.c`: `klen = _image_end - KERNEL_BASE` (fallback `_bss_end` if
  the symbol resolves to 0). Verified on installed disk: KERNEL.BIN =
  1,936,816 B (0x1d8db0), no fault on standalone boot.

## Verified this round (serial evidence under serial/, frames under frames/)

| Check | Result | Evidence |
|---|---|---|
| Install flow on ISO+disk | target selected → seeded → stage1 → stage2 → kernel verified 1,936,816 B → install.ok | `install-run.log` (`IB:install-ok`, `IB:install-kernel ok bytes=1936816`) |
| Standalone disk boot (no ISO) | `disk-stage1` magic `0x43415431`, `stage1_param=ok`, S9 ready, **no page fault / BSOD** | `disk-only-boot.log`, `disk-only-boot.png` |
| ISO/GRUB no regression | `iso-grub` magic `0x2badb002`, S9 ready, no fault | `iso-grub-boot.log` |
| Preview mode blocks install app | `ROMODE:block 安装应用 / install app` | `preview-block.log` |
| Preview mode blocks create user | `ROMODE:block 创建用户 / create user` | `preview-block.log` |
| Desktop entry | `IB:desktop-up mode=vbe24`, no fail, no fault; taskbar + clock frame | `desktop-up.log`, `desktop-up.png` |
| Setting persists across power cycle | accent `#2E7D32` saved (`CFG:set key=accent`); after fresh boot `SETTINGS:accent restored=#2E7D32`, S9, no fault | `persist-set.log`, `persist-read.log`, `persist-desktop.png` |

### Frame evidence self-check (duplicates removed)

- An earlier pass produced `03-disk-boot.png` and `06-reboot-persisted.png`
  with identical bytes (same md5), and `05-accent-set.png`, which is only a
  console command echo (`gui setpanel-accent 3`), not a desktop frame. These
  three were **deleted**; they must not be cited as independent visual
  evidence.
- Persistence is judged by the serial channel (`CFG:set` on save,
  `SETTINGS:accent restored=` on boot), not by a frame. The only visual
  frames on record reach the desktop shell (taskbar, Start, clock, cursor);
  desktop icons and Start-menu contents were not exhaustively inspected.

## Residual gaps (not fully exercised at runtime)

- **Notepad save** (`src/gui/notepad.c:740` → `ro_mode_block("保存文档 /
  save document")`) and **settings row save** (`src/gui/settings.c:246` →
  `ro_mode_block("修改设置 / change setting")`) were **not driven through a
  real click**. The headless probe `gui setpanel-b <grp> <opt>` opened the
  Settings panel but did not emit a `ROMODE:block` for the row in this run
  (row-block coordinate/row mapping not reproduced); the guards are wired in
  code but their runtime interception is not yet evidenced. Notepad was not
  launched at all.
- **Accent swatch guard — closed (`5c290ae`)**: `st_acc_click`
  (`settings.c:404`) now checks `ro_mode_active()` and calls
  `ro_mode_block("修改设置 / change setting")` before saving or touching the
  token, aligned with the row helper. Probe `t31_accent_guard_probe.py`:
  preview-on swatch click idx 3 (`#f85149`) emits `ROMODE:block`; after power
  cycle the accent stays the default (`IB:cfg accent=none`), not the new color.
- Settings persistence was verified on the shared cdeconf save/load layer
  (`cdeconf_save_accent` / `cdeconf_load`), which the UI calls at
  `settings.c:413`.

## Desktop icons (fact, not a defect)

Desktop icons are enumerated from `/Desktop/*.lnk` (`chrome.c`
`build_desktop_icons`). The builtin/seed manifest writes apps to `/bin`,
`/appdevelop`, `/samples`, ... but contains **zero** `/Desktop` shortcuts, so a
freshly installed disk has an empty desktop (`DESK:empty n=0` in both desktop
logs). This is current design — no desktop shortcuts are seeded — not a
corruption of the installed volume. The `.lnk` infrastructure exists
(`lnk.c`, `/Desktop`); seeding shortcuts would be a separate enhancement.

## Source files touched this line (working tree, uncommitted)

`boot/boot.s`, `boot/stage1.S`, `build.sh`, `build/gen_builtin.py`,
`include/fat.h`, `pe.ld`, `src/fat.c`, `src/shell.c`,
`include/install.h` (new), `src/install.c` (new), `src/install_boot.inc`
(generated).

Pre-existing WIP that must NOT be rolled into this line's commit:
`src/bootdev.c`, `src/gui/chrome.c`, `src/gui/settings.c` (T-33 IB markers),
plus `src/e1000.c`, `tools/gate_all.sh`, `tools/gate_install_boot.sh`,
`catos_disk.img`.
