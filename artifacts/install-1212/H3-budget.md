# H3 — 设置窗 surface 预算分配策略（只分配策略，不碰 clip）

> 块目标：先量可用内存，按窗尺寸分档或提高池；**只做分配策略，不改 clip / 矩形裁剪**。
> 工作树 `feat/shell-1212b`；strict RC=0，`_bss_end=0x01a2dc28`。

## 1. 实测（1280×1024，QEMU `-m 256`，REPRO 3 轮）

串口探针：`RENDER: mem_free_frames=<free>/<total> heap_inuse=<B> surf_pool=<used>/<budget> last_req=<w>x<h> bytes=<B> fail[slot,budget,nomem]`。

### 改预算前（旧池 1.8MB）
```
alloc_ok=0 alloc_fail=34 surf_win=0 deg_win=1
mem_free_frames=52734/58802 heap_inuse=16380416 surf_pool=0/1800000
last_req=1280x1024 bytes=3932160 fail[slot=0,budget=34,nomem=0]
```
- 空闲物理 52734 帧 × 4096 ≈ **206.0 MiB**；托管总量 58802 帧 ≈ 240.7 MiB。
- kvheap 在用 16.38 MB；背景缓存（全屏 3.93 MiB）已计入。
- 每次请求的面是 **1280×1024×3 = 3,932,160 B（整屏）**，旧池 1.8MB 装不下：`budget` 类失败，`slot=0`（不是槽位耗尽）、`nomem=0`（不是物理内存不足）。
- 池内 `surf_pool=0`：没有任何面分配成功，全部降级直画。

### 改预算后（池 8MB + 单面 4MB 上限）
```
alloc_ok=1 alloc_fail=0 surf_win=1 deg_win=0
mem_free_frames=51772/58802 heap_inuse=20316672 surf_pool=3932160/8000000
last_req=1280x1024 bytes=3932160 fail[slot=0,budget=0,nomem=0]
```
- 分配成功 1 幅，`alloc_fail=0`，无崩溃；池占用 3.93/8.00 MiB。
- 堆在用 20.32 MB（+4.7MB ≈ 该全屏面 + 元数据）；空闲物理 51772 帧 ≈ **202.0 MiB**，仍留 >190 MiB。

## 2. 取值依据（不拍脑袋）

| 量 | 值 |
|----|----|
| 单幅全屏离屏（1280×1024×3） | 3.93 MiB |
| 池上限 `SURF_BUDGET_BYTES` | **8,000,000 B（≈7.63 MiB）** |
| 单幅上限 `SURF_SINGLE_MAX` | **4,000,000 B（≈3.81 MiB）** |

- 8MB ≈ **两幅全屏帧**（2×3.93=7.86MB）+ 余量；约占空闲物理 3.7%，分配后仍留 >190 MiB。
- 单幅 >4MB 视为异常大面，直接降级直画，不允许一幅吃掉半池。
- 槽位维持 `SURF_MAX=12`。

## 3. 改动（`kernel_v25/src/gui/render_surf.c`）

- `SURF_BUDGET_BYTES` 1.8MB → **8,000,000**；新增 `SURF_SINGLE_MAX=4,000,000`。
- `surf_acquire` 增加单面上限守卫：超 4MB 判 `budget` 类失败降级；池总量仍按 8MB 封顶。
- `surf_report` 补内存/池占用/最后请求几何/失败分类打点（只读取证）。
- **未改**：clip 矩形、合成顺序、z 序、窗口矩形归属。

## 4. 仍属 H4（本块不做）

- 全屏根块被纳入 `roots`，导致每帧为整屏申请 surface；窗口自身（设置窗 800×600=1.37MB）尚未拿到独立 surface。矩形归属/裁剪归 H4。
- 降级直画的 clip 限制在窗口矩形、1280×1024 真实序列复现、`.22` 同宏对照定性，留 H4。
- 探针 `dbg_fail_*` / `last_req` 计数为本块临时取证，H4 收尾前移除（BSS 暂增 64B）。

## 5. 证据路径

- 串口：`artifacts/install-1212/serial/serial-h3-repro.log`（改预算后 18 条 RENDER）
- 测量脚本：`artifacts/install-1212/h3_measure.py`
- 报告：`artifacts/install-1212/H3-budget.md`（本文件）
