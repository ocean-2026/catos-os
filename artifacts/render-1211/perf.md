# render-1211 渲染底座 + 液态玻璃 验收记录

分支：`feat/render-1211`（基线 4cc4769 / 代码基线 20786e5）
内核树：`kernel_v25/`；模块：`src/gui/render_surf.c`（surface 池 + 预算降级 / 遮挡跳过 /
输入合帧 / 背景缓存 / 0x3DA 回扫 present）、`src/gui/glass.c`（采样 → 两趟整数盒式模糊 →
圆角 SDF 法线 → 折射二次采样 → |N·L| 定点高光）。

本轮（render-1211 取证补齐）只做取证与报告；**未改玻璃 / 合成算法**。为取到原本探针覆盖不到
的夹具场景，在 `chrome.c` 新增了 4 个**只读诊断探针**（不进运行期路径，见 §7），与算法改动
分开单列 commit。

## 1. 范围与口径

### A. 渲染底座
- **A.1 离屏 surface + 合成器 z 序**：`render_surf.c` 窗口根块按需从内核堆分配 BGR24
  surface（pitch = w*3），总预算 `SURF_BUDGET_BYTES=1.8MB`，池容量 12。分配失败降级为本帧
  直接画进整屏后台缓冲（legacy 路径），计数 `alloc_fail` / `deg_win`，不黑屏、不漏窗。合成
  顺序沿用既有结构序 → layer ↑ → z ↑ → id ↑（`paint_before`）。
- **A.2 双缓冲 + 换页**：既有影子缓冲即后台页（`be_vbe24.c` g_shadow），整帧先在后台页
  合成，帧末回拷 LFB。换页前 `vbe24_wait_retrace()` 读 VGA 0x3DA bit3 垂直回扫；两次采样同值
  判端口不可读，走固定节拍降级（计数 `present_retrace` / `present_fallback`）。运行期无 VBE
  实模式 PMI，未调用 INT 10/4F07；DISPI 下等价为后台页 → LFB 损伤矩形回拷。
- **A.3 脏区 / 遮挡**：保留既有 damage 矩形语义（DMG_MAX 16、coalesce、HALO_PAD）；被完全
  遮挡窗口跳过合成，计数 `occl_win`（串口行 `RENDER:`）。
- **A.4 输入合帧**：鼠标/键盘事件在输入泵内 `surf_note_event()` 计数；帧提交时
  `surf_frame_commit_events()` 合并计一次，计数 `ev_total` / `ev_coalesced`；同 tick 重复
  `gui_frame()` 由既有双提交门控拦截。
- **A.5 背景缓存**：`g_bgcache` 全屏快照壁纸与窗口之下已合成结果；命中 `bg_hit`，未命中
  `bg_miss`，主题切换 / 主动失效 `bg_inval`。

### B. 液态玻璃（全分辨率、全窗口、整数定点）
- 模块 `glass.c`：背景采样 → 可分离盒式模糊（水平一趟 + 竖直一趟，整数权重滑窗求和）→
  圆角 SDF 法线 → 法线折射位移二次采样 → |N·L| 定点高光 → 合成回窗口。无浮点、无 SSE/MMX；
  采样不做 1/4、1/8 降采样；所有可见窗口都走，不只聚焦窗口；不做鼠标流动跟随。
- 调试开关：`gui glass on|off`；默认开。

## 2. 测量方法

- **计时**：`perf_now()` 周期 / `perf_mhz()` 换算微秒；阶段环形缓冲 32 帧，报告 avg / p95。
  阶段：sample / blur / refract / highlight / composite / present。
- **取证链路**：QEMU 一律经 `sh tools/qemu_window.sh run glass <分钟> -- <cmd>` 单实例闸门，
  单次 ≤10 分钟；串口走 TCP 宿主机侧收行并打到达时间戳；截图 `-monitor` `screendump` 出 PPM
  再 PIL 转 PNG。采集脚本：`collect.py`；原始串口日志见 §3 / §4 对应 `.txt`。
- **分辨率与每帧像素数**：以串口首行 `GFX:mode=` 为准。
  - 1280×1024×32：1,310,720 px/帧。
  - 800×600×32：480,000 px/帧。
- **静止零重绘**：`gui idle3` 探针进桌面后空转 300 tick（≈3.0 s），前后各打一次
  `RENDER:` 快照，并输出 `frames0 / frames1 / dmg_rects / dmg_area / double_commit`。
  判据：静置窗口内损伤面积 = 0、所有落定帧均为 idle 帧、`ev_total` 不涨。
- **拖动帧间隔**：开 framelog 后开窗 + drag 探针，宿主机按相邻 `FRAME` 串口行到达时间戳差分
  得到帧间隔序列（CSV：`frame-intervals-1280.csv`），报告 min / median / p95 / max。
  注意口径：该间隔是**宿主机串口行到达差分**，是客人帧节拍的代理测量，不等于客人帧内渲染
  耗时；客人帧内渲染耗时另见 `GUI:perf us_avg/median/p95`。
- **六阶段耗时**：`gui renderstat` 串口行 `RENDER: stage_us:`（32 帧环形缓冲 avg/p95）。
  活动帧环 = 开窗 + 拖动后读到的环；稳态空闲环 = idle3 第二次快照。

## 3. 实测数字

### 3.1 环境（串口取证）

| 模式 | 串口首行 | 影子缓冲 | 内核堆 |
|------|----------|----------|--------|
| 1280×1024 | `GFX:mode=1280x1024x32 src=svga` | `w=1280 h=1024 bytes=3932160` | `SB:heap ok 8000000 B` |
| 800×600 | `GFX:mode=800x600x32 src=svga` | `w=800 h=600 bytes=1440000` | `SB:heap ok 8000000 B` |

日志：`serial-1280-static.txt` / `serial-1280-idle3.txt` / `serial-1280-busy.txt` /
`serial-1280-shots.txt` / `serial-800-idle3.txt` / `serial-800-busy.txt`。

### 3.2 六阶段耗时（µs，活动帧环 avg / p95）

**1280×1024×32 — 1,310,720 px/帧**（`serial-1280-busy.txt`，`GLASS: on=1 windows=4 applied=4`）

| 阶段 | avg µs | p95 µs | avg 占比 |
|------|--------|--------|----------|
| sample | 8411 | 27194 | 21.8% |
| blur | 7000 | 7027 | 18.1% |
| refract | 5 | 21 | 0.0% |
| highlight | 792 | 1060 | 2.0% |
| composite | 7008 | 17052 | 18.1% |
| present | 15420 | 31493 | 39.9% |

稳态空闲环（`serial-1280-idle3.txt` 第二次快照）：sample 1830/2831、blur 7002/7671、
refract 0/0、highlight 657/861、composite 30/399、present 4/20。

**800×600×32 — 480,000 px/帧**（`serial-800-busy.txt`，`GLASS: on=1 windows=4 applied=4`）

| 阶段 | avg µs | p95 µs | avg 占比 |
|------|--------|--------|----------|
| sample | 6826 | 26336 | 26.9% |
| blur | 4229 | 4402 | 16.7% |
| refract | 6 | 20 | 0.0% |
| highlight | 452 | 596 | 1.8% |
| composite | 8458 | 18386 | 33.3% |
| present | 5410 | 11011 | 21.3% |

稳态空闲环（`serial-800-idle3.txt` 第二次快照）：sample 1026/1057、blur 4153/4535、
refract 1/2、highlight 413/482、composite 26/362、present 3/5。

口径备注：`present` 阶段含垂直回扫等待，占比偏高主要是 retrace 节拍等待而非拷贝本身；
1280 下 `alloc_fail=4 / deg_win=1`，surface 池在高分辨率触发预算降级（800 下
`alloc_ok=1 alloc_fail=0 surf_win=1`，未降级）。

### 3.3 静止零重绘（≥3 s 静置窗口）

| 模式 | frames0 | frames1 | ticks | dmg_rects | dmg_area | double_commit | ev_total 前→后 | idle 前→后 |
|------|---------|---------|-------|-----------|----------|---------------|----------------|------------|
| 1280×1024 | 1 | 77 | 300 | 0 | 0 | 0 | 0 → 0 | 0 → 72 |
| 800×600 | 1 | 76 | 300 | 0 | 0 | 0 | 0 → 0 | 0 → 71 |

- 静置窗口内损伤矩形 = 0、损伤面积 = 0、无双提交、无输入事件；落定后的帧全部计为 idle 帧。
- **偏差（见 §6.1）**：`frames1` 不等于 `frames0`——3-tick 门控在 idle 时仍提交空帧（空帧
  跳过 LFB 回拷），客人侧目前没有“仅重绘帧”的帧号计数器；“帧号前后相等”这条严格判据
  **未满足**，损伤侧零重绘证据成立。

### 3.4 拖动帧间隔（1280×1024，宿主机串口行到达差分）

序列文件：`frame-intervals-1280.csv`（`t,frame,n,px`，相邻行差分得间隔 ms）。

| 样本数（剔除 >1 s 会话切换空挡） | min | median | p95 | max |
|----------------------------------|-----|--------|-----|-----|
| 271 | 20.0 ms | 21.0 ms | 41.0 ms | 102.0 ms |

- 判据 ≤33 ms：**未满足**——p95 41.0 ms、132/271 帧间隔 >33 ms；序列呈 20/40 ms 交替，
  对应客人 3-tick（≈30 ms）门控节拍。
- 客人帧内渲染耗时（`GUI:perf` 环，开窗 + 拖动后读数，环内仅 4 个样本，首帧偏重）：
  1280 `us_avg=61218 us_median=83918 us_p95=103369`；800 `us_avg=39476
  us_median=48997 us_p95=69505`。

### 3.5 两窗完全重叠遮挡（occl_win）

场景：`gui mw occl`，两终端同矩形摆放——
`MW:occl A x=8 y=8 w=384 h=448` / `MW:occl B x=8 y=8 w=384 h=448`。
串口行（`serial-1280-shots.txt`）：

```
RENDER: alloc_ok=0 alloc_fail=2 surf_win=0 deg_win=1 occl_win=4 bg_hit=1 bg_miss=1 \
  bg_inval=1 ev_total=0 ev_coalesced=0 present_retrace=2 present_fallback=0 drop=0 idle=0
```

`occl_win=4 ≥ 1`，被完全遮挡窗口跳过合成，串口行已留存。

## 4. 截图（1280×1024×32，PNG）

| 文件 | 场景 | 取证要点 |
|------|------|----------|
| `static.png` | 静止桌面：两个块终端并排放置 + 任务栏 | 稳态帧，标题条三色圆点 / 状态行 / 任务栏正常，未黑屏、未漏窗。 |
| `drag.png` | 窗口拖动途中：`gui mw draghold` 按住标题栏拖动一步后保持按下 | 窗口已位移（`MW:draghold x=68 y=48`），指针在窗内，未 release。 |
| `overlap.png` | 两窗部分重叠：A(8,8,384×448)、B(128,88,384×448) | 两窗均可见：后窗标题条 / 边框与前窗体部同时入镜，非只有聚焦窗。 |

口径备注：桌面背景为纯色暗底，玻璃背景折射在纯背景下视觉对比弱；边缘高光 / 边框在截图中
可见，折射强度需带纹理背景的场景才能目检复核。

## 5. 门禁

命令：

```
sh tools/gate_all.sh --subset "pixel drag dedup kinds stack-stack stack-region \
  stack-flip stack-ztwo stack-window stack-menu link e3 vprobe"
```

本轮未重跑门禁（QEMU 槽位优先用于取证）。上一批次（`artifacts/gate/render-1211-pd/`）结论保留：
- `drag` — **GREEN**。
- `pixel` — 8 组中 7 组 PASS；**`corner` RED**：面板四边 1px 扫描缺墨。
- 其余子集（dedup kinds stack-* link e3 vprobe）上一轮 **NOT RUN**，本轮亦未排到。

## 6. NOT DONE / 偏差

1. **静止“帧号前后相等”严格判据未满足**：客人 3-tick 门控在 idle 时仍提交空帧，`s_frames`
   随每次 `gui_frame()` 递增；目前没有“仅重绘帧”的帧号计数器。损伤侧零重绘已证实
   （`dmg_area=0`、落定帧全 idle、`ev_total` 不涨、`double_commit=0`）。若验收要求帧号相等，
   需在 `render_surf.c` / `compose.c` 增加一个仅在 `dmg_n>0` 时递增的重绘帧计数器——属算法/
   计数改动，本轮未做。
2. **拖动帧间隔 ≤33 ms 未达标**：1280 稳态 p95 41.0 ms、median 21.0 ms、max 102.0 ms，
   132/271 >33 ms。当前测量为宿主机串口到达差分代理；客人门控节拍 ≈30 ms 且 20/40 ms 交替，
   要压进 33 ms 需调门控节拍 / 批帧策略，属运行期改动，本轮未做。
3. **800×600 拖动帧间隔序列未取**：800 活动帧会话在采集到 CSV 前被闸门收束；800 六阶段表
   与空闲环已取（§3.2）。800 间隔序列待补。
4. **corner 门禁复验未完成**：上一轮面板四边内缘 1px 缺墨；作用域修复（内容面板矩形整体保留
   不透明填充）后未复跑确认。
5. **其余门禁子集 NOT RUN**：dedup kinds stack-* link e3 vprobe 本轮未排到 QEMU 槽位。
6. **遮挡判定为保守单遍**：当前只做“被已合成（靠后）矩形完全覆盖”的判定，未做两遍前向覆盖
   分析；`occl_win` 计数已落地，真实前向遮挡跳过率待取证。
7. **背景缓存语义待对齐**：首帧快照时机为整帧合成后，规格要求“窗口之下已合成结果”；当前近似
   为整屏后台缓存，命中 / 失效计数已落地。
8. **运行期无 VBE 实模式 PMI**：未调用 INT 10/4F07；“翻页”等价为后台页 → LFB 损伤矩形回拷，
   回扫等待读 VGA 0x3DA bit3，读不到走固定节拍降级。
9. **高分辨率预算降级**：1280×1024 下影子缓冲占 3.93MB，surface / 玻璃临时缓冲触发预算降级
   （`alloc_fail`/`deg_win`/`skip`）；降级路径可用，未做满预算压测。

## 7. 本轮取证夹具（`chrome.c`，只读诊断探针，非运行期路径）

未改 `glass.c` / `render_surf.c` / `compose.c` 任何算法。新增探针：

- `gui idle3`：进桌面空转 300 tick，前后各打一次 `surf_report()`，输出 `frames0/frames1/
  ticks/dmg_rects/dmg_area/double_commit`。
- `gui mw ovlterm`：两终端部分重叠（第二窗 +120,+80），供重叠截图复核。
- `gui mw occl`：两终端同矩形完全重叠，帧末 `surf_report()` 打 `occl_win` 串口行。
- `gui mw draghold`：按住标题栏拖动一步后保持按下，供截“位移途中”帧。
- `gui glab` / `gui glscope`：第二轮 A/B 取证只读探针，见 §8。

构建记录：`work/build-1280.log` / `work/build-800.log` / `work/build-restore.log`；
取证用临时 ISO（`work/catos-1280.iso`、`work/catos-800.iso`）不入库。取证结束后
`kernel_v25/catos.iso` 已用默认配置重建（无 `GFX_MODE`），串口首行回到 `1280x1024x32`。

## 8. A/B 玻璃四件套取证（第二轮，判据 1/2/3/4）

上一轮三张截图背景为均匀深色、终端主体落在保留区，目检判不出采样 / 模糊 / 折射 /
高光是否在跑。本轮加只读探针与采集脚本，**不改玻璃算法**。已在默认配置
`GFX:mode=1280x1024x32 src=svga` 下取帧，实测值与逐条判定见 §8.2。

### 8.1 探针与脚本

- `gui glab`（`chrome.c` `gui_probe_glab`）：受控双层场景——A 整屏黑白竖条背景，
  B 180×140 中灰玻璃窗 @(260,120)。F1 条纹在下面；F2 条纹统一改中灰。同一局部坐标
  读 `g_a` 原始采样 / `g_c` 两趟模糊后背景 / 最终帧缓冲 / 左右边缘带像素。
- `gui glscope`：开一个终端窗，逐块打 `role` / `keep` 命中，供作用域口径核对。
- `glass.c` 只读访问器：`glass_probe_capture / glass_probe_blur / glass_probe_keep /
  glass_probe_size`，只读取内部缓冲与保留区判定，不写缓冲、不改合成顺序。
- 采集脚本：`collect_ab.py`（两个独立 guest：`gui glab` → `ab-frame1.png`；
  `gui glscope` → 作用域树；解析结果 `ab-summary.txt`；原始串口
  `work/serial-ab-glab.txt`、`work/serial-ab-scope.txt`）。

### 8.2 实测回填（1280×1024×32，判据 1/2a/2b/3/4）

| 判据 | 实测串口行 | 判定 | 证据路径 |
|------|-----------|------|----------|
| 1 背景采样随动 | `GL:sample x=90 y=70 c0=0x1E1E26 c1=0x1E1E26 lum0=30 lum1=30 diff=0` | **不通过**：同一坐标两帧采样值完全相同（diff=0），下层内容变化未进入 `g_a`。注：本夹具下层条纹未成功落帧，此结论受夹具局限，不等同真实桌面下采样必然失效（见 §8.5）。 | `ab-summary.txt` [判据1]、`work/serial-ab-glab.txt` `GL:sample` 行 |
| 2a 可分离模糊 | `GL:blur x=90 y=70 raw0=0x1E1E26 blur0=0x1E1E26 raw1=0x1E1E26 blur1=0x1E1E26` | **不通过（证据不足）**：采样输入为均匀底色，模糊前后邻域对比度一致，无法印证盒式模糊把条纹边界摊平；需高对比输入才能判定。 | `ab-summary.txt` [判据2a]、`work/serial-ab-glab.txt` `GL:blur` 行 |
| 2b 边缘高光 | `GL:hl side=l bg=striped c=0x6C6C6E bg=flat c=0x6C6C6E`；`GL:hl side=r bg=striped c=0x838385 bg=flat c=0x838385` | **部分通过（有向性成立）**：右边缘（朝光边）0x838385 亮于左边缘（背光边）0x6C6C6E，方向不对称与 `|N·L|` 有向点积一致；但亮/暗背景下两侧读数相同，未观测到“亮背景侧更亮、背光侧不变”随背景明暗翻转的对照。 | `ab-summary.txt` [判据2b]、`work/serial-ab-glab.txt` `GL:hl` 行 |
| 3 高对比背景下取帧 | （无 GL 行；帧图 `ab-frame1.png`） | **不通过**：帧内背景为均匀深色，黑白竖条未落入帧内（夹具自由子块未按预期落位），玻璃区看不到下层条纹透出或模糊摊平。需在真实高对比壁纸 / 白底窗下复测。 | `ab-frame1.png` |
| 4 玻璃作用域 | `GL:scope root=10 w=180 h=140 keep_center=0 cap=180x140`；终端树见下 | **通过（口径明确）**：受控空白玻璃窗 `keep_center=0`（整身进玻璃，非保留区）；终端根与内容面板全部 `keep=1` 保留区。 | `ab-summary.txt` [判据4]、`work/serial-ab-scope.txt` `GL:scope` 行 |

终端作用域树（`work/serial-ab-scope.txt`）：

```
GL:scope term_root=1
GL:scope id=1  kind=1 role=PANEL x=8   y=8  w=384 h=448 keep=1 depth=0
GL:scope id=2  kind=2 role=NONE  x=12  y=12 w=376 h=24  keep=1 depth=1
GL:scope id=3  kind=4 role=NONE  x=12  y=12 w=48  h=20  keep=1 depth=2
GL:scope id=4  kind=2 role=NONE  x=328 y=12 w=56  h=24  keep=1 depth=2
GL:scope id=5  kind=12 role=NONE x=328 y=16 w=16  h=16  keep=1 depth=3
GL:scope id=6  kind=12 role=NONE x=348 y=16 w=16  h=16  keep=1 depth=3
GL:scope id=7  kind=12 role=NONE x=368 y=16 w=16  h=16  keep=1 depth=3
GL:scope id=8  kind=5 role=PANEL x=12  y=40 w=376 h=392 keep=1 depth=1
GL:scope id=9  kind=4 role=PANEL x=12  y=436 w=376 h=16 keep=1 depth=1
```

### 8.3 作用域口径（对照实现）

`glass.c` 保留区收集子树内 `ROLE_PANEL / ROLE_BG / ROLE_BAR` 块（外扩 1px），这些区域
底色不参与背景采样 / 折射 / 高光；玻璃只作用于窗体外框、标题条与留白。终端窗主体多为
`ROLE_PANEL` 保留区，因此在终端截图上玻璃主要落在标题条 / 边框 / 留白，窗体内容不透明。
对外“全窗口液态玻璃”的口径需按此实现表述：**玻璃覆盖所有可见窗的非保留区，内容面板
保留不透明**，不是整块窗体都做折射。

### 8.4 夹具局限与复测路径

- 本轮 `glab` 夹具的黑白竖条子块未在自由布局下落位（帧内只剩均匀深色底），导致
  判据 1 / 2a / 3 缺少可对比的高对比输入。串口读数 `0x1E1E26` 为主题面板底色，
  采样到的是背景底色而非下层窗口；结合合成顺序（`compose.c` 先 `glass_capture` 快照、
  后把下层窗口合成进后台缓冲），背景采样是否能取到下层窗口内容，仍属待对齐项。
- 复测建议：在真实 dots / 高对比壁纸桌面上，或设置窗 / 专门白底窗口下重跑
  `collect_ab.py`，再判 1 / 2a / 3；判据 2b 的有向高光与判据 4 的作用域已在本轮取到。
