# P0 修复取证：带盘启动 `vbe24_shadow_init` 越界写（2026-12-05）

## 根因（一支）
`be_vbe24.c` 的影子缓冲按 **3 B/px** 分配（`full = W*H*3`），但 pitch 却取设备 pitch：
`g_shadow_pitch = GFX24_PITCH`，而 `GFX24_PITCH = W * v24_stride_now()`。在 1280×1024 的 32bpp 路径上
（dispi 选 32bpp，stride=4），pitch = 5120，行基址 = `y*5120`，而缓冲只有 `1280*1024*3 = 3,932,160` B。
`shadow_seed_from_lfb()` 逐行写到 y≈780 时就越过 extent 尾部，落进未映射的 KVHEAP 窗口槽：
`KVHEAP_BASE=0x18000000`，cr2=0x183ce410 → 槽 974.25（extent 只映射 961 槽）→ `#PF err=2 PTE=0` → BSOD。

与 `kvmalloc` 判空无关：分配成功（`mode=1 bytes=3932160`），是**用错 pitch 的越界写**。

## 修复
`kernel_v25/src/be_vbe24.c`：`g_shadow_pitch = (uint32_t)GFX24_W * 3u;`
影子永远是 3 B/px 布局，设备 stride 只用于 LFB 侧（`g_stride`/`g_pitch`），两者不再混用。

## 判据与结果
| 判据 | 结果 |
|---|---|
| 带盘启动到桌面（`-m 256`） | 通过：`GUI:shadow mode=1 w=1280 h=1024 bytes=3932160`，无 `#PF`，`m256.ppm/png` 为 1280×1024 桌面（6 色，底色 30,30,38） |
| 带盘启动到桌面（`-m 512`） | 通过：`free_frames=120785`，同样 `mode=1`，无 panic，`m512.ppm/png` 与 256 一致 |
| `check_link_layout.py --strict` | RC=0 |
| 全量 14 门（无 `--subset`） | **GREEN 14/14**，payload sha256=`dd744e78a3ecd08caa6f68b774e889b59917383c1edcc9ab67fd1f2765272c8e` |

门禁原始日志在 `artifacts/gate/20261205-p0-shadow/`（该目录被 `.gitignore` 排除，不入库；SUMMARY.txt 为 GREEN 14/14、source HEAD 5c099e5）。

## 文件
- `forensics/m256.log` / `m512.log`：串口全量（含 shadow init 两行、无 panic）
- `forensics/m256.png` / `m512.png`：带盘启动桌面帧
- 对照（修复前）：`artifacts/v283/b1-shell-chain/forensics/head-pristine-with-disk-serial.log`
