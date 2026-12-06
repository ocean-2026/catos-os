# A v2 前置判据与根因分析（2026-12-06，零 QEMU 窗口）

## 0. 结论摘要

| 事项 | 结论 |
|---|---|
| drag 门判据 | 已抽成宿主可跑的不变量函数 `tests/drag_invariant.py`（`damage_rects==1 && damage_area==768`），带历史红/绿两行自检 |
| A 补丁已证实的缺陷 | `desc.c:apply_spec()` 被插出 **dangling-if**：`geo_changed = 1;` 掉出 if 体变成无条件执行 → 任何 spec 提交都判「几何变了」。静态 lint `tests/lint_geom_dirty.py` 在 `6877afb` 版报红、在回退版报绿 |
| 该缺陷与 drag 0/0 的因果 | **尚未取证**（本窗口无 QEMU）。给出一发可判定的实验（§3），不做猜测式修补 |
| 四窗覆盖 | **不是「一处修全好」**：引擎共享，但 images/settings/browser 各有额外几何假设，canvas 不需要（§4） |
| 证据通道 | 定案：**全走帧缓冲**，GUI 后串口放弃；持久性证据走 FAT32 离线回读（§5） |

## 1. drag 门的前置断言（宿主可跑）

```bash
python3 tests/drag_invariant.py --selftest
#  RED   line -> 被判红 OK ['damage_rects=0(want 1)', 'damage_area=0(want 768)']
#  GREEN line -> 被判绿 OK []
python3 tests/drag_invariant.py --file artifacts/gate/<ts>/drag.log
```

不变量与 `gui_probe_drag()` 的场景常量一一对应：A 是 `LAYER_WORK` 无 `drag_mode` 的
stack → 位移必须为 0（`ax/ay=0`）；B 被手工挪到 (200,100) 且不得变（`b_same=1`）；
拖拽产生的局部损伤必须恰为 **1 条矩形、768 px²**（120×80 面板标题带），面积上限
120000 只是兜底。`frame_us/budget_ok` 只报告不判定（宿主调度抖动）。

## 2. 已证实的缺陷：desc.c 的 dangling-if

`6877afb` 在 `apply_spec()` 里插入 grow 比较时，正好插在既有 `if (...)` 与它唯一的
语句之间：

```c
if (b->pct_w != s->pct_w || ... || b->overflow != s->overflow)
if (b->grow != s->grow) geo_changed = 1;      /* 新插入：把上面这个 if 变成了它的条件 */
    geo_changed = 1;                          /* 原语句：已脱离 if，无条件执行 */
```

C 的规则下，这等价于：

```c
if (上面那个长条件)
    if (b->grow != s->grow) geo_changed = 1;
geo_changed = 1;            /* ← 每次 apply_spec 都执行 */
```

于是 `if (geo_changed) b->dirty_layout = 1;`（desc.c:125）对**每一个**经过
apply_spec 的块恒成立。

静态预检（宿主，零 QEMU）：

```bash
python3 tests/lint_geom_dirty.py --file <6877afb 的 desc.c>
# LINT_FAIL dangling-if @desc.c:10 这个 if 没有语句体（下一条 :14 与它同缩进 4）
python3 tests/lint_geom_dirty.py            # 回退后的 HEAD
# LINT_OK: 无 dangling-if，无无条件 geo_changed
```

**它是不是 drag 0/0 的元凶，本窗口不下结论。** 反证材料：若「全树每帧脏」成立，
compose 会把整屏 bbox 收成 1 条 ≈1.31 Mpx 的损伤，`damage_area` 不可能是 0。
所以这条至少**不是充分原因**，`layout_column` 那侧仍需单独排查。

## 3. 一发可判定的实验（下个窗口第一件事）

只修 §2 的嵌套（保留 grow / pct_h / anchor 全部语义，不改布局算法），重建跑 drag：

- drag **绿** → 元凶锁定 §2（那说明 grow 语义本身没问题，是脏位把一个本该局部的
  帧拍成了全屏），A 按原方案继续补四窗；
- drag **仍红** → 元凶在 `layout_column`：按下面顺序读
  1. `layout_column()` 里 grow 分配在 `child_box()/place_child()` **之前**改 `c->h`，
     而 `snap_old_rect()` 只在 `gui_set_pos/gui_set_geom` 里快照 —— grow 改高不进
     `old_*`，若某块因此高度变了却 `has_old=0`，损伤只剩「新 bbox」一条，仍非 0；
  2. 真正的 0 只可能来自「**本帧没有任何块 snap**」（compose.c:437 的
     `snap = dirty_layout||dirty_paint` 全 0）或「`dmg_full` 提前置位」；
     前者意味着拖拽的脏位在 `gui_frame()` 之前就被消费（`timer_ticks == s_last_tick`
     的 double-commit 早退，compose.c:427），要用 `stat_note_double_commit()` 取证：
     探针加一行 `double_commit=<n>` 即可判定。

## 4. 四窗覆盖：结论与依据

| 窗口 | 布局骨架 | 结论 |
|---|---|---|
| notepad | `b_column` → 标题/正文/状态 | **grow=1 + ANC_B 即可**（已实现，默认尺寸几何不变） |
| filemgr | `b_column` → 工具 row / 列表 / 状态 | 同上（已实现） |
| term | `b_column` → 标题 / 终端 / 状态 | 同上（已实现） |
| images | `b_column` + 工具 `b_row` + **视口块手工 abs 定位** | **需额外改**：视口尺寸由手算 + `gui_set_geom` 给出，与 grow 抢同一份高度；必须先把手算换成声明，否则拉高后视口与状态行互相踩 |
| browser | `b_column` → toolbar `b_row` → content `b_column`（每页重建） | **需逐页核**：content 需 grow=1，且它的 scroll 行高/页高由页面自己算；一行 grow 不够，要在 content 内部再声明 |
| settings | `b_column` → `b_row`(cat|opts 两个 `b_column`) | **双层嵌套**：要先让 row 的交叉轴 stretch、再让 opts 内部 column 吃 anchor，两层都成立才贴底 |
| canvas | `b_column` + 固定 200×160 演示 | **不改**：固定尺寸演示，无贴底语义；动它会牵动 05 已验的像素判据 |

一句话：**引擎只有一处（layout_column），但「贴底」要逐窗声明几何假设**；
3/7 是这次能安全交付的范围，剩余四窗按上表各自的额外假设单独立项，不是同一处修复。

## 5. 证据通道定案

**选帧缓冲，放弃 GUI 之后的串口。** 依据：`con_set_gui_mode(1)` 之后 COM1 固定停在
~2 KB（T-2026-12-06-02，file: 与 unix socket 均复现），而 GUI 事件都在那之后。

| 场景 | 取证据的函数 | 时刻 |
|---|---|---|
| 几何/圆角/缺口 | `q.cmd(s,"screendump <ppm>")` → `ppm_rgb()` → `border_assert()` | 动作后 `sleep 0.6`（3-tick 门控 + force frame 已过），再截一帧 |
| 动画/自走帧 | 同一动作前后各截一帧，`dev()` 逐点比，取变化 bbox | 前帧 `t0`，后帧 `t0+1.5s`（≥1 个动画帧、且不依赖鼠标） |
| 文本内容未丢（C） | 正文区「墨量」`ink = #{px: max(rgb)>150}` | 动作前后各一张，比值 ≥0.9 判内容仍在 |
| 落盘持久性（D） | `boot.staged_disk` → `fat_read()`（FAT16/32 通吃） | 断电式收机之后离线回读；**不要读调用方的种子副本**（QEMU 会 stage 到 /tmp） |
| 05b blit 取证 | 背景上屏率：窗口内「非底色像素占比」+ 方块 bbox 帧间位移 | 同「动画」两帧；背景占比阈值 ≥30%，位移 bbox 必须恰为 16×16 |
| 04 乱码取证 | 正文区行指纹：逐行 ink 列集合的哈希，hover-out→hover-in 前后必须逐行相等 | 移出前一张、移回后一张，中间不插按键 |

沿用即可：`artifacts/gui4-20261206/evidence/shots.py`（`canvas|dlg|enter|save` 四种模式，
含 `fat_read`/`border_assert`/`fat_delete_entry`）。
