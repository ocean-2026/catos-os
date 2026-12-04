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

## 门禁结论（L1 收口轮，2026-12-04 21:01–21:20）

- 全量 14/14 **GREEN**（ce e3 vprobe pixel drag dedup kinds stack-stack
  stack-region stack-flip stack-ztwo stack-window stack-menu link）。
- 链接布局护栏 `check_link_layout.py --strict` **RC=0**（仅 arena-window
  既有 warn，无 fatal；与本修复无关的 `cells/tmp_cells` 等见 T-2026-12-04-03）。
- 门禁目录：`artifacts/gate/20261204-210128/`；`logs verified = 14/14`，
  SUMMARY 记录 source HEAD `2cacf6e` 与工作树脏/净摘要（L5 自证）。
- 门禁载荷（kernel.bin）sha256 `2dcaf2b53ca668d3b44abf79ef6c9707cf9c8a0c089976a5f4cdee589903902c`；
  kernel.pe sha256 `582dd4eec8b3e9ca6436a388c89540c0564b19b2b484442045cff8804c92dda6`。
- 交付 ISO：仓库根目录 `catos-v2.83.iso`，12,517,376 B，
  sha256 `a8ab05d5bdba08df3c5083e1128d759ab1959a83b8a1412d619b3a06ee3a6856`。
  `verify_iso_payload.py` → `RESULT=MATCH`，内嵌 blob == `2dcaf2b5…903902c`，
  `ISO_BLOB_OFFSET=10725376`、`SIZE=1749276`。
- 受已知内核构建非确定性（T-2026-12-04-02）影响，ISO 内嵌 blob sha 与门禁
  载荷 sha 理论上可能不同；本次实测二者一致，未为此改源码。
- **上一版作废**：L1 收口前的交付 ISO `f7a32246…51fd23c`（载荷
  `5dfa8413…b9853b`，门禁目录 `artifacts/gate/20261204-200514/`）已被本轮
  L1 重建覆盖，作废不再交付。

## 已知不修改项

- **L4（精灵原点裁剪，既有渲染约定，非本次引入，不改）**：12×12 光标精灵在
  `be_vbe24.c:417-418, 450-451` 把精灵原点裁到 `W-12 / H-12`，即画面右/下缘
  可见箭头尖端距边缘约 11px。这是既有的精灵放置约定，与本次指针坐标钳位修复
  无关；命中测试用的是内核维护的落点坐标（`mouse_get_state` 快照），不受精灵
  裁剪影响。如需贴边可见，另议精灵热点/裁剪策略，不在本 P0 范围。

## 产物 sha 留存（收口补记，M1 / L3）

| 构建 | 产物 | 整镜像 ISO sha256 | 内核产物 sha | 留存状态 |
|---|---|---|---|---|
| 交付 / 门禁（1024×768，L1 收口轮） | `catos-v2.83.iso`、`kernel_v25/build/kernel.bin` | `a8ab05d5…3a6856` | kernel.bin `2dcaf2b5…903902c`；kernel.pe `582dd4ee…c92dda6` | ✅ 入库 / build 目录留存；备份见 `after-l1/build-backup/` |
| 修复后 800×600 验收构建 | `kernel_v25/catos.iso`（验收后已回填 1024 主构建） | `cadf423e…7f383f` | kernel.bin `fc1fe219…828baa2d`；kernel.pe `affe9db1…68be0c6` | ✅ blob/pe sha 已留存；构建时间 2026-12-04 21:21:45 (+08)，串口 `GFX:mode=800x600x32 src=svga`；探针 corner (799,599)、ceiling (799,599)，fails=0 |
| 上一版（L1 收口前，已作废） | 旧 `/tmp` 与门禁目录 `20261204-200514/` | 旧 ISO `f7a32246…51fd23c` | 旧 kernel.bin `5dfa8413…b9853b`；旧 kernel.pe `b9b0c584…afe0e7f` | ❌ 被 L1 重建覆盖，仅作作废注记，不交付、不复用 |
| 修复前 prefix（1024×768） | 原 ISO / kernel.bin / kernel.pe | — | — | ❌ **原产物已覆盖，不可回溯**：修复前对照是在修复会话早期直接对旧构建引导取证，当时未按收口流程留存修复前 ISO/kernel.bin/kernel.pe 的 sha256；随后门禁一轮重建覆盖了 `kernel_v25/build/` 产物，旧 /tmp ISO 亦未保留。仅留 `prefix/` 行为日志与截图旁证（行为 (799,599) 与修复前源码语义一致），未伪造缺失指纹 |

> `/tmp` 产物不入库、重启后可能丢失；上表整镜像 sha 仅作收口时点旁证，未伪造
> 不可得的内核产物 sha。
