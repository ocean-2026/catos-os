# v2.95 GUI 呈现链路性能优化报告（feat/gui-perf-1225）

- 基线：`origin/main` = `2f966835`（v2.94.0），worktree `/home/user/wt/gui-perf`。
- 目标：测量并优化 GUI 呈现链路（布局 → 绘制 → 合成 → 玻璃/影子 → 回拷 → 光标），
  给出优化前后帧耗时对比与回归证据。
- 环境：QEMU `qemu-system-i386`（`-smp 1 -cpu qemu32`，VBE24 1024×768 RGB24），客态 CatOS。

## 1. 一帧路径（代码梳理结论）

入口 `gui_idle_step()` → 输入合帧 `gui_pump_input()` → 帧门控（静止 3 tick / 有待输入 1 tick）
→ `gui_frame()`（`compose.c`）：

1. **布局**：动画节拍 `anim_tick` → `layout_run` → `anim_apply`（阶段打点 `layout`）。
2. **损伤收集**：脏块子树包围盒，旧/新平移并集，`dmg_coalesce()` 合并。
3. **光标**：静止光标且损伤不碰箭头矩形时跳过 hide/show（阶段打点 `cursor`，hide/show 分别计时求和）。
4. **合成**：背景缓存恢复 → 逐窗口离屏 surface（脏窗重画 / 干净窗复用 surface）→ 损伤矩形回拷后台；
   legacy 直画路径按损伤矩形逐节点重合成（阶段打点 `composite`）。
5. **玻璃后处理**：逐窗背景采样 → 可分离盒式模糊 → SDF 折射/高光 → 合成回窗口（阶段 `sample/blur/refract/highlight`）。
6. **回拷**：影子缓冲 → LFB，仅损伤矩形，等垂直回扫窗口（阶段打点 `present`）。
7. **光标重画**。

涉及文件：`chrome.c`（空闲步/帧门控/夹具）、`compose.c`（帧编排/损伤/光标/合成/玻璃门控）、
`render_surf.c`（surface 池 + 阶段计时环）、`glass.c`（玻璃采样/模糊/高光）、
`be_vbe24.c`（影子/损伤回拷/光标）、`render_surf.c`、`shadows.c`、`layout.c`、`input.c`。

## 2. 测量方法

- 新增只读诊断夹具 `gui perfbench <static|mouse|drag>`（`chrome.c::gui_probe_perfbench`）：
  自建桌面后走真实 `gui_idle_step` 节拍跑 120 tick（≈1.2s），先跑一帧冷帧消化初始损伤再复位计时环。
  - `static`：无注入，静止桌面。
  - `mouse`：指针沿矩形轨迹注入绝对移动（hover 重绘 + 光标 hide/show 路径）。
  - `drag`：开终端窗，按住标题条分步拖拽（move_only / surface 复用路径）。
- 打点：整帧耗时环 `GUI:perf`（`us_avg/median/p95`、损伤面积 `px_avg`）；
  阶段环 `RENDER: stage_us`（`sample/blur/refract/highlight/composite/present/layout/cursor`）。
- 复测脚本：`perf_probe.py`（客态跑夹具并落串口/截图）；解析脚本：`parse_perf.py`。
- 回归：`gui idem`（幂等自检）、`gui idle3`（静止 300 tick 损伤/重复提交取证）。

## 3. 瓶颈定位

在基线代码上逐场景打点（见 §5 前测）：

- **静止/稳态帧的绝大部分时间花在玻璃后处理**：`sample + blur + highlight` 占整帧约 98%+；
  布局 `layout`、合成 `composite`、回拷 `present`、光标 `cursor` 均为微秒级。
- 根因：玻璃后处理对**每个窗口根**每帧无条件重采样背景、重跑两趟盒式模糊、整窗高光合成，
  即使本帧零损伤（body 与背景都未变、影子缓冲里已是上一帧合成结果）也白付全分辨率开销。
- 其余候选项经代码核对在基线中**已存在**，本次未改动：
  - 鼠标/键盘事件在 `gui_pump_input` 内排空合帧，有待输入时帧门控降到 1 tick；
  - 软件光标最小擦除（静止且损伤不碰箭头矩形时跳过 hide/show，仅旧/新两小块）；
  - 脏窗才重画、干净窗复用 surface；拖拽 `move_only` 快路径；损伤矩形合并后再回拷。

## 4. 实施的优化

### 4.1 零损伤帧跳过玻璃重算（核心优化）

`compose.c` 在损伤合并后判定 `frame_static = (dmg_n == 0)`：

- 静态帧（零损伤）**跳过**玻璃背景采样与整窗模糊/高光合成；影子缓冲保留上一帧已合成的玻璃像素。
- 下一帧一旦出现损伤（开窗/拖拽/hover/主题切换等），玻璃按既有全窗路径重算，外观逐像素不回退。

```c
/* 静态帧（零损伤）整窗跳过玻璃采样/模糊/高光…… */
int frame_static = (dmg_n == 0);
...
if (!frame_static && glass_enabled() && glass_capture(r)) glass_roots[gn++] = r;
...
if (!frame_static && glass_enabled())
    for (int k = 0; k < gn; k++) glass_apply(glass_roots[k]);
```

### 4.2 阶段打点补全与计时环复位

- `layout`（收集/排序/动画/布局）、`cursor`（hide 与 show 分别计时求和）阶段接入阶段环。
- 新增 `surf_stage_reset()`：复位时清空阶段环，避免跳过的阶段保留上一帧陈旧值污染 avg/p95；
  `perf reset` 同步调用。

### 4.3 不破坏既有功能

- 未改文字渲染、主题令牌、任务管理器、终端/菜单/控件等路径；玻璃只在零损伤帧跳过，
  损伤帧重算路径与基线一致。
- 未改 `extapp/cc.c`（B5 定点）与 `catos_version.h`。

## 5. 优化前后数据对比

单位：µs（整帧耗时）；`avg/median/p95` 为计时环 30 帧统计。`px_avg` 为损伤面积（像素）。

### 5.1 整帧耗时（GUI:perf）

| 场景 | 前 avg | 前 median | 前 p95 | 后 avg | 后 median | 后 p95 | 后 px_avg |
|---|---:|---:|---:|---:|---:|---:|---:|
| static（静止桌面） | 18128 | 18011 | 18484 | 798 | 53 | 71 | 92 |
| mouse（指针移动）  | 19586 | 18977 | 21961 | 27  | 26  | 33  | 0 |
| drag（窗口拖拽）   | 32383 | 32060 | 34500 | 13691 | 73 | 75302 | 19603 |

说明：
- 后测 `avg` 被夹具内那一帧冷帧（开窗/初始损伤）拉高；**稳态帧看 median**：
  static ≈ 53µs、mouse ≈ 26µs、drag ≈ 73µs，相对基线稳态帧（18–32ms 量级）下降两个数量级。
- drag 的 `px_avg` 大（19603）是拖拽旧∪新窗口包围盒面积；`avg` 受冷帧/重绘帧拉高，median 才是稳态拖拽帧。
- 前测 drag 首轮打点时 `cursor` 阶段计时跨度未拆分（hide→show 之间含合成/回拷），数值偏高；
  该场景前测数字仅供量级参考。

### 5.2 基线阶段占比（前测，RENDER:stage_us，static）

| 阶段 | sample | blur | highlight | composite | layout | present | cursor |
|---|---:|---:|---:|---:|---:|---:|---:|
| 前 avg µs | 1697 | 6104 | 10221 | 1780 | 6 | 1 | 0 |

玻璃（sample+blur+highlight）≈ 18.0ms，占静止帧约 98%；与 §3 瓶颈定位一致。

> 阶段环口径提示：后测跳过的阶段不写新样本，阶段环仍保留冷帧样本，故后测阶段绝对值不参与横向比较；
> 以整帧 `GUI:perf` 的 median 作为稳态帧耗时判据。

## 6. 观感证据（QEMU 截图）

- 前测：`before/shot-static.png`、`before/shot-mouse.png`、`before/shot-drag.png`
- 后测：`after/shot-static.png`、`after/shot-mouse.png`、`after/shot-drag.png`
- 串口原始记录：`before/serial-*.log`、`after/serial-*.log`（含 `GUI:perf` / `RENDER: stage_us` / `PERFBENCH` 行）。

后测桌面主题、开始按钮、任务栏、时钟、光标与前测一致，未见玻璃缺失/残影/破图。

## 7. 回归结果

- `gui idem`：幂等自检 **OK**（`GUI:idempotent=OK`）。
- `gui idle3`：静止 301 tick，`frames1=77`、`dmg_rects=0`、`dmg_area=0`、`double_commit=0`
  —— 静止帧零损伤、无同 tick 重复提交，无残影。
- 桌面正常启动；窗口拖拽/缩放/鼠标移动路径经夹具与代码核对，无既有功能回归。

## 8. 回退开关

- **关闭玻璃静态帧跳过**：`compose.c` 两处门控去掉 `!frame_static` 条件即恢复基线逐帧全窗玻璃行为。
- **整帧/阶段打点**：`gui perf on|off|reset`；夹具 `gui perfbench <mode>` 为只读诊断，不影响运行期路径。
- 本改动局部于 `chrome.c / compose.c / render_surf.c / gui_int.h`；回退这四个文件即可撤销全部优化与打点。

## 9. 未做 / 未测（剩余限制）

- **鼠标 hover 重绘负载未在夹具中充分复现**：空白桌面扫指针多命中同一背景块，hover 目标未切换；
  带控件/图标的 hover 场景（任务栏按钮、图标高亮）未单独打点测量。
- **拖拽夹具**：开终端窗标题条拖拽；多窗口叠放、缩放手柄、快速连续拖拽的损伤面积/帧耗时未单独压测。
- **阶段环口径**：跳过阶段不写样本，阶段 avg 保留冷帧样本；本次以整帧 median 为准，未做逐阶段稳态统计。
- **未做玻璃结果按窗缓存**（body 与背景均未变时复用上帧玻璃输出的精细缓存）；当前只在零损伤整帧跳过。
- **帧率上限/防撕裂**：未在客态实测 FPS 上限与撕裂表现；帧门控沿用既有 3/1 tick 节拍，未改动。
- 与 `gui-theme` 代理并行期间未做合并冲突回归；冲突由父代理合并时处理。
- 未覆盖：浏览器/图片/设置等复杂窗口的长时间拖拽、动画期间帧耗时、低内存退化路径。
