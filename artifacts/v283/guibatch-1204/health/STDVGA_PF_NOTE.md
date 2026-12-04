# 自查：std VGA 1024×768 影子表面 #PF（未闭环，待内核/显示层定位）

## 现象
`tests/shutdown_probe.py` 默认启动（不显式 `-vga`，QEMU 走 std VGA）在
`GUI:shadow init` 后立即 #PF BSOD，三态（S3/S3b/S6rb）同址：

```
[intr] exc page fault
int=0000000e err=00000002 eip=0101cc1b cr2=1824e010 cs=00000008
[pte] CR3=01300000 VA=1824e010 PDE=02801023 PTE=00000000 -
PANIC vector=0xe #PF  eip 在 _vbe24_shadow_init 内
```

`need_full=577`（≈1024×768×3 = 2.36MB），故障表面 VA 的 PTE=0（未映射）。

## 对照基线（主仓库只读 `/home/user/work/catos-os`）
既有 R17 基线串口：`GUI:shadow mode=1 w=800 h=600 bytes=1440000`，
随后 `SHUTDOWN: result=refused reason=notepad-dirty` 通过。
即基线 std VGA 协商到 **800×600（1.44MB）**，表面落在已映射 extent 内；
本批 std VGA 协商到 **1024×768（2.36MB）**，跨进一个未映射的大 extent 页。

## 归因静态排查（按 22:20 基线判死口径）
本任务改动文件：`gui.h / chrome.c / desc.c / icons.c / notepad.c`。
- 未新增/放大任何静态数组；`icons.c` 仅交换 `ICON_GLYPH[10][16]` 槽 8/9 位图，
  数组尺寸不变。
- 未新增 `kvmalloc`/堆分配；记事本缓冲 `np_buf/np_linebuf` 为既有堆分配。
- 未改动分页、页表、arena 窗口或映射覆盖；`be_vbe24.c`（影子表面分配/种子）未触碰。
- 新增静态量仅：`np_save_err`(int)、弹窗 4 个 `block_id` + 3 个 `int`。
- 严格链接门禁 `check_link_layout.py --strict` RC=0，仅既有 arena-window warn，无 FATAL。

## 旁证
- 强制 `-vga vmware`（svga 路径）启动干净：1024×768×32 帧流动、无 panic；
  同一构建 R17 守卫探针 **6/6 PASS**（见 `02-notepad-save2/CLOSE_DIALOG.md`）。
- 因此该 #PF 与本任务 GUI 控件改动无直接因果，属显示/堆 extent 映射的既有 latent 缺陷，
  在 std VGA 协商到大分辨率时暴露。

## 未闭环
- 未在本任务修复（触及分页/表面分配属显示内核层，超出本任务允许改动范围）。
- 待现场确认：基线干净树在 std VGA + 1024×768 下是否同样 #PF；若是，则为既有缺陷；
  定位方向：`kvmalloc` 大 extent（>1.44MB）页表映射是否按需要页数建 PTE、
  影子缓冲跨 extent 时是否漏建末段 PTE。
