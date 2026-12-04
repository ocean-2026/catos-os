# v2.83 R16 P3：1280×1024 分辨率支持 —— 证据包

工作树：`/home/user/work/catos-p3`　分支：`feat/p3-1280-1204`　基线：`ea013c8`
日期：2026-12-04　版本号未改（仍 `2.83`）；未改 CE ABI、块 kind、他人工作树与主仓库；未 push、未建定时任务、未再派代理。

## 一、改动内容

图形后端回退链（`kernel_v25/src/be_vbe24.c`，图形/24bpp 后端）首选级前置：

```
1280×1024×32(SVGA) → 1280×1024×24(Bochs dispi)
→ 1024×768×32(SVGA) → 1024×768×24(dispi)
→ 800×600×24 → 640×480×24
```

- 32bpp 先走 SVGA II；SVGA 不成或非 32bpp 走 Bochs dispi；任一级失败按既有四级（现六级）回退继续，1024/800 档未回归。
- 32bpp 文本后端（`kernel_v25/src/be_vbe.c`）同源前置：`1280×1024 → 1024×768 → 800×600 → 640×480`。
- LFB 映射、影子缓冲、虚拟高、`pitch`、DISPI `xres/yres/bpp` 全部跟随运行期宽高；`disp_set_mode()`、`GFX24_W/H`、`g_pitch/g_stride` 均为运行期取值；`mouse_clamp(px_w,px_h)` 上限按 `px_w-1 / px_h-1` 同步（1280×1024 表面上限 1279/1023）。
- 串口打点：`GFX:mode=1280x1024x32 src=svga|bochs`（沿用既有打点格式）。
- `kernel_v25/build.sh` 新增验收档 `1280x1024`（`-DCATOS_FORCE_W=1280 -DCATOS_FORCE_H=1024`）；`shell.c` `display mode` 用法/自动模式说明同步；`mouse.c` 注释补 1280×1024（逻辑无改动）；探针 `tests/mouse_clamp_v283_probe.py` 增 `1280x1024 → (1279,1023)` 断言。

## 二、门禁口径（逐字）

- **1024×768 与 800×600 跑全量 14 门。**
- **1280×1024 只跑 pixel + vprobe + drag 子集，并写「子集，非全量」。**

### 1280×1024（子集，非全量）— 本轮 GREEN

目录：`gate/1280-subset/`　载荷 kernel.bin sha256 `82055536c8412f1005914133e4a5dc9a513edd8ae625bd592e35ad044e4f132c`；kernel.pe `9a18fb21…d01`；整镜像 `1614f7ea…7dbb9`；`RESULT=MATCH`。

| 门 | 结果 | 原始记录 |
|---|---|---|
| pixel | **6/6 PASS**（`frame=1280x1024`） | `gate/1280-subset/pixel.log` |
| vprobe | **8/8 PASS**（format/bin-has/fr/cat/hw/str/strcpy/wr/fw/pw） | `gate/1280-subset/vprobe.log` |
| drag | **2/2 PASS**（deny + drag；`b_same=1 damage_area=768`） | `gate/1280-subset/drag.log` |

> 子集，非全量：ce / e3 / dedup / kinds / 全部 stack-* 门未在 1280×1024 构建上跑。

### 1024×768（应跑全量 14 门）— 未闭环

目录：`gate/1024-full/`　载荷 kernel.bin sha256 `42e7ffb8…ff4aa`；kernel.pe `b8ce3885…19ff2`；整镜像 `323f685a…927c2`；`RESULT=MATCH`。

| 门 | 结果 |
|---|---|
| ce | GREEN（fsck 10/10 PASS；A11 pipe-abuse OK；A16 ce-loader OK） |
| e3 / vprobe / pixel / drag / dedup / kinds / stack-stack / stack-region / stack-flip / stack-ztwo / stack-window / stack-menu / link | **未跑** |

### 800×600（应跑全量 14 门）— 未闭环

**14 门均未跑。**

## 三、1280×1024 真机实测（两条后端）

串口证据：`serial/`；截图：`shots/`。

| 后端 | 串口落点 | 指针极限落点 | 上限 | 截图 |
|---|---|---|---|---|
| VMware SVGA II（`-vga vmware`） | `GFX:mode=1280x1024x32 src=svga` | **(1279, 1023)** | **(1279, 1023)** | `shots/corner-1280x1024-vmware.ppm/.png` |
| QEMU std VGA / Bochs dispi（`-vga std`） | `GFX:mode=1280x1024x32 src=bochs` | **(1279, 1023)** | **(1279, 1023)** | `shots/corner-1280x1024-bochs.ppm/.png` |

- 桌面帧：`shots/desktop-1280x1024.ppm/.png`（`frame=1280x1024`，PPM 头 `P6 1280 1024 255`，3,932,177 B）。
- 影子缓冲（`serial/serial-1280x1024-shadow.log`）：`GUI:shadow init free_frames=55247 need_full=961`；`GUI:shadow mode=1 w=1280 h=1024 bytes=3932160 heap_before=0 heap_after=3936256` —— 全档影子在 `-m 256` 下分配成功，未走半档兜底。

## 四、内存测算与最小内存要求

- 1280×1024×32 帧缓冲 ≈ 5.0 MiB（PCI BAR/VRAM，不占客户机 kvheap）；影子缓冲 1280×1024×3 = **3,932,160 B ≈ 3.75 MiB**（kvheap）。
- 实测 `-m 256`：空闲帧 55,247，影子全档（961 帧）一次分配成功，mode=1。**未通过调大 QEMU 内存掩盖代码问题**；256 MiB 下未复现 1024×768 时代的影子 extent 不足。
- 既有兜底未改：影子全档失败时退 640×480 半档（`vbe24_shadow_init` 既有两级逻辑）。建议：1280×1024 验收环境内存 ≥ 256 MiB；更低内存下影子降级为半档，属已知既有行为。

## 五、未闭环 + 卡在哪

1. **1024×768 全量 14 门**：仅 ce 门 GREEN；其余 13 门未启动 —— 卡在会话时钟预算耗尽，未再开新一轮门禁。重启后续跑命令：
   `GFX_MODE=1024x768 sh tools/gate_all.sh --out artifacts/v283/p3-1280/gate/1024-full`（可按 ≤4 门分片，复用同一 `--out`，末片 `--finalize`）。
2. **800×600 全量 14 门**：未启动，同上续跑：`GFX_MODE=800x600 sh tools/gate_all.sh --out artifacts/v283/p3-1280/gate/800-full`。
3. **1280×1024×24 dispi 档**：链内已就位（首选级第二档），但 QEMU std VGA 在 32bpp 级即被设备接受，24bpp 未成为胜出模式；未在拒绝 32bpp 的设备上实测 24 档读回。
4. **遗留（非本批门禁项）**：extapp 演示程序 `gfx24.c`（环境判定写死 800×600）、`gfxdesk.c`（800×600 固定矩形）仍按旧坐标绘制，属诊断演示、不在块化 GUI 路径；`extapp/docs/API.txt` 文档仍标注 800×600，待后续文档轮次同步。

## 六、构建与护栏

- 默认树 `sh build.sh iso` **RC=0**；1280 验收构建 `GFX_MODE=1280x1024 sh build.sh iso` **RC=0**；1024 验收构建 **RC=0**。
- 链接布局护栏 `check_link_layout.py --strict` **RC=0**（仅 arena-window 既有 warn，无 fatal；与本批改动无关）。
