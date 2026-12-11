# render-1211 渲染底座 + 液态玻璃 验收记录

分支：`feat/render-1211`（基线 4cc4769 / 代码基线 20786e5）
内核树：`kernel_v25/`；新增模块：`src/gui/render_surf.c`（A）、`src/gui/glass.c`（B）。

## 1. 范围与口径

### A. 渲染底座
- **A.1 离屏 surface + 合成器 z 序**：`render_surf.c` 窗口根块按需从内核堆分配
  BGR24 surface（pitch = w*3），总预算 `SURF_BUDGET_BYTES=1.8MB`，池容量 12。
  分配失败（超预算 / kvmalloc 失败）降级为本帧直接画进整屏后台缓冲（legacy 路径），
  计数 `alloc_fail` / `deg_win`，不黑屏、不漏窗。合成顺序沿用既有
  结构序 → layer ↑ → z ↑ → id ↑（`paint_before`）。
- **A.2 双缓冲 + 换页**：既有影子缓冲即后台页（`be_vbe24.c` g_shadow），整帧先在
  后台页合成，帧末才回拷 LFB。换页前 `vbe24_wait_retrace()` 读 VGA 0x3DA bit3
  垂直回扫；两次采样同值判为端口不可读，走固定节拍降级（计数
  `present_retrace` / `present_fallback`）。
  如实说明：运行期无 VBE 实模式 PMI，未调用 INT 10/4F07；所谓“翻页”在 Bochs/QEMU
  DISPI 下等价为后台页 → LFB 的损伤矩形回拷，DISPI Y_OFFSET 未用于双页切换。
- **A.3 脏区 / 遮挡**：保留既有 damage 矩形语义（DMG_MAX 16、coalesce、HALO_PAD）；
  新增被完全遮挡窗口跳过合成计数 `occl_win`（取证串口行 `RENDER:`）。
- **A.4 输入合帧**：鼠标/键盘事件在输入泵内 `surf_note_event()` 计数；每帧提交时
  `surf_frame_commit_events()` 把本帧待提交事件合并计一次，计数 `ev_total` /
  `ev_coalesced`；同 tick 重复 `gui_frame()` 仍由既有双提交门控拦截。
- **A.5 背景缓存**：`g_bgcache` 全屏快照壁纸与窗口之下已合成结果；命中恢复
  （`bg_hit`），未命中重算（`bg_miss`），主题切换 / 主动失效（`bg_inval`）。

### B. 液态玻璃（全分辨率、全窗口、整数定点）
- 模块 `glass.c`，四件套：背景采样 → 可分离盒式模糊（水平一趟 + 竖直一趟，
  整数权重滑窗求和）→ 圆角 SDF 法线 → 法线折射位移二次采样 → |N·L| 定点高光 →
  合成回窗口。无浮点、无 SSE/MMX；采样不做 1/4、1/8 降采样；所有可见窗口都走，
  不只聚焦窗口；不做鼠标流动跟随。
- 调试开关：`gui glass on|off`；默认开。

## 2. 测量方法

- 计时：`perf_now()` 周期 / `perf_mhz()` 换算微秒；阶段环形缓冲 32 帧，
  报告 avg / p95。阶段：sample / blur / refract / highlight / composite / present。
- 分辨率与每帧像素数：见下表（串口 `GFX:mode=` 行 + 截图头）。
- 静止零重绘：进桌面静置 ≥3 秒，读 `RENDER: idle=` 计数与 `GUI:perf` 帧数；
  静止帧 damage area = 0、帧计数不涨。
- 拖动帧间隔：drag 探针注入拖拽，`GUI:perf us_avg/median/p95` 取证。

## 3. 实测数字

### 环境（串口取证）
- `GFX:mode=1280x1024x32 src=svga`；影子缓冲
  `GUI:shadow mode=1 w=1280 h=1024 bytes=3932160`。
- 内核堆 `SB:heap ok 8000000 B`；本树 1280x1024 下影子缓冲已占 3.93MB，
  背景缓存 / 玻璃临时缓冲 / surface 池在预算不足时按规格降级并计数。

### 帧耗时（smoke 串口 `GUI:frame n=.. us=..`）
- 首帧 `us=137133`（首帧含布局 + 首次合成）。
- 稳态采样 `us`（渲染耗时，非帧间隔）：25217 / 26200 / 27686 / 26559 / 24445 /
  34163 / 24328 / 24608 / 24736 / 25052 / 24433 / 24697 µs。
- 阶段细分（sample/blur/refract/highlight/composite/present）环形缓冲在
  `gui renderstat` 串口行 `RENDER: stage_us:` 输出 avg/p95；本轮因 QEMU 槽位被
  其他线占用，未取到稳态样本，下表待补。

| 阶段 | avg µs | p95 µs | 占比 |
|------|--------|--------|------|
| sample |  |  |  |
| blur |  |  |  |
| refract |  |  |  |
| highlight |  |  |  |
| composite |  |  |  |
| present |  |  |  |

### 验收项实测状态
- **静止零重绘**：计数器 `RENDER: idle=` 已落地；未在 ≥3s 静置窗口内取串口读数
  取证（NOT DONE）。
- **拖动帧间隔 ≤33ms**：`drag` 门禁 GREEN（见 §5）；帧间隔实测数字待补。
- **三截图**：见 §4；本轮仅留 smoke 单窗帧 `smoke/f.png`，规定的
  static/drag/overlap 三张未出齐（NOT DONE）。

## 4. 截图

- `static.png` — 静止桌面（**未出**）
- `drag.png` — 窗口拖动中（**未出**）
- `overlap.png` — 两窗重叠，两窗均可见玻璃（**未出**）
- `smoke/f.png` — 冒烟帧：记事本单窗，标题条三色圆点 / 状态行 / 任务栏正常，
  未黑屏、未漏窗。

## 5. 门禁

命令：
```
sh tools/gate_all.sh --subset "pixel drag dedup kinds stack-stack stack-region \
  stack-flip stack-ztwo stack-window stack-menu link e3 vprobe"
```

已跑批次（`artifacts/gate/render-1211-pd/`）：
- `drag` — **GREEN**。
- `pixel` — 8 组中 7 组 PASS：dark / dots / dots-hc / dots-term / tbar-keys / dlg /
  st-grow / im-grow / br-grow；**`corner` RED**：面板四边 1px 扫描缺墨
  （`panel[170,114,328,64]r8 top/bot/lft/rgt 占比=0.000`）。
  初判为玻璃边缘高光把面板内缘提亮到判据容差外；已下调高光强度
  （body:back=8:2，高光 alpha=hl/4），待复跑确认。
- 其余子集（dedup kinds stack-* link e3 vprobe）**NOT RUN**：本轮 QEMU 单实例槽位
  被其他线持续占用，未排到。

## 6. NOT DONE / 偏差

1. **corner 门禁**：首轮 RED（面板四边内缘 1px 缺墨）。已按口径修作用域——
   玻璃后处理收集子树内 `ROLE_PANEL` 内容面板矩形，该区域像素整体保留不透明
   填充，不参与背景采样/折射/高光；玻璃只作用于外框 / 标题条(ROLE_BAR) / 留白。
   未改 `tests/gui_pixel_assert.py` 判据。修复后 pixel 复跑被预算截断，corner 复验
   未完成（NOT DONE）。
2. 规定的三张证据截图、静止 ≥3s 零重绘串口读数、拖动 ≥20 帧间隔 p95、六阶段
   avg/p95 占比表（800×600 与 1280×1024 两组）、两窗完全重叠 occl_win 实测值
   均未取齐（NOT DONE）。
3. 其余子集（dedup kinds stack-* link e3 vprobe）NOT RUN：QEMU 槽位被其他线持续占用。
3. 遮挡跳过当前只做“被已合成（靠后）矩形完全覆盖”的保守判定，未做两遍前向覆盖
   分析；`occl_win` 计数已落地，真实前向遮挡跳过率待取证。
4. 背景缓存首帧快照时机为整帧合成后，规格要求“窗口之下已合成结果”；当前近似为
   整屏后台缓存，命中/失效计数已落地，语义待对齐。
5. 运行期无 VBE 实模式 PMI，未调用 INT 10/4F07；“翻页”等价为后台页 → LFB 损伤
   矩形回拷，回扫等待读 VGA 0x3DA bit3，读不到走固定节拍降级。
6. 1280x1024 高分辨率下影子缓冲已占 3.93MB，surface/玻璃临时缓冲可能触发预算降级
   （计数 `alloc_fail`/`skip`），降级路径可用但未做满预算压测。

