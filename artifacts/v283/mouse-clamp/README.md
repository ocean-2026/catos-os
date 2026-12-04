# v2.83 P0 指针边界钳位缺陷 —— 证据包

日期：2026-12-04　缺陷编号：T-2026-12-04-04（§17）
探针：`tests/mouse_clamp_v283_probe.py`（固定端口 4723）

## 根因

`kernel_v25/src/mouse.c` 原先用编译期常量 `MOUSE_MAX_X=799 / MOUSE_MAX_Y=599`
在 `assemble_packet()` 里钳位绝对坐标；`render.c:switch_backend()` 每次模式切换
调用的 `mouse_clamp(px_w,px_h)` 只做一次性位置钳位，**从不更新这两个上限**。
v2.83 默认图形模式已是 1024×768（`be_vbe24.c` 把 `GFX24_W` 重定义为运行期
`v24_wv`），于是指针永远到不了 x≥800 / y≥600，右下角图标点不到。

修复：把上限改为运行期变量 `m_max_x / m_max_y`，`mouse_clamp()` 在每次模式
切换时按新表面宽高同步上限，并把已越界的落点拉回新边界内；`assemble_packet()`
按运行期上限钳位。未改 ABI、未改版本号（仍 `"2.83"`）、未引入越界写。

## 实测数字（HMP `mouse_move` 推到极限后，经 monitor `xp` 读 `_abs_x/_abs_y`）

| 场景 | 表面 | 修复前 | 修复后 | 验收口径 |
|---|---|---|---|---|
| ① 极限落点 | 1024×768×32 svga | (799, 599) ❌ | **(1023, 767)** ✅ | 必须到右下角 |
| ② 800×600 构建 | 800×600×32 svga | — | **(799, 599)** ✅ | 仍钳在 799/599，无越界 |
| ③ 1024→800 切换 | 1024×768 → 800×600 | — | 切换前 (993, 707) → 切换后 **(639, 399)** ✅ | 落在 800×600 边界内 (≤799,≤599)，不越界写、客人不崩 |

> ③ 中 `con_reenter_graphics()` 先落文本后端（640×400）再重入 800×600，
> 故落点先被文本边界收到 639/399；进入 800×600 后上限升到 799/599，落点保持
> 在界内。串口 `GFX:mode=` 序列：`1024x768x32` → `800x600x32`。

## 文件清单

- `prefix/`　修复前对照（旧 ISO 构建）
  - `probe-prefix.log`　修复前探针输出：钳在 (799,599)，result=1
  - `serial-1024x768.log`　串口（GFX:mode=1024x768x32 svga）
  - `corner-1024x768.png`　修复前截图（1024×768）
- `after/`　修复后 1024×768（含运行期切到 800×600）
  - `probe-1024-switch.log`　探针输出：corner (1023,767)、switch 后 (639,399)，result=0
  - `serial-1024x768.log`　串口（1024×768 → 800×600 模式序列）
  - `corner-1024x768.png`　右下角极限落点截图
  - `switch-1024x768-to-800x600.png`　切到 800×600 后截图
- `after-800/`　修复后 800×600 构建
  - `probe-800.log`　探针输出：corner (799,599)，result=0
  - `serial-800x600.log`　串口（GFX:mode=800x600x32 svga）
  - `corner-800x600.png`　截图（800×600）
- `gate-SUMMARY.txt`　14/14 门禁 GREEN 摘要（`artifacts/gate/20261204-200514/`）

## 门禁结论

- 全量 14/14 **GREEN**（ce e3 vprobe pixel drag dedup kinds stack-stack
  stack-region stack-flip stack-ztwo stack-window stack-menu link）。
- 链接布局护栏 `check_link_layout.py --strict` **RC=0**（仅 arena-window
  既有 warn，无 fatal；与本修复无关的 `cells/tmp_cells` 等见 T-2026-12-04-03）。
- 门禁载荷（kernel.bin）sha256 `5dfa8413a74e85e9cd0f58a61bf3b6ec15dc9d3da3a260a6074131dd25b9853b`。
- 交付 ISO：仓库根目录 `catos-v2.83.iso`，12,517,376 B，
  sha256 `f7a322462d03c231a9c5cf3fb5cf446f8e6eebcf9b7bb5b4d23be90f651fd23c`。
  受已知内核构建非确定性（T-2026-12-04-02）影响，ISO 内嵌 blob sha 与门禁
  载荷 sha 可能不同，已如实记录，未为此改源码。
