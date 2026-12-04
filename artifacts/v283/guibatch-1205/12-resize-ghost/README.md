# T-2026-12-04-12 窗口缩放残影 —— 取证记录（12-resize-ghost）

分支：`fix/t12-ghost-1205`，基线 `9f16fdb`。
本轮把上一轮背靠背的「缩 + 放」拆成两次独立 QEMU 运行，宿主在各自相位结束、
画面稳定后单独截屏；闭环判据为**宿主整帧像素扫描**，探针内部读数仅作辅助。

## 根因（一句话）

探针建块后直接写绝对 `x/y` 并置 `moved=1`，却没写 `pos_x/pos_y`；layout 对
`moved` 块按 `pos` 落位（0,0），首帧面板落在原点，随后程序化 `set_geom/set_pos`
把面板挪到 (200,150)，而通用几何 setter 不像拖拽路径那样快照旧矩形，合成损伤
只含新包围盒，原点旧帧未进损伤 → 左上角残留。产品侧缺口：`gui_set_pos` /
`gui_set_geom` 不快照旧提交矩形，非拖拽的程序化位移/缩放旧位置不进「旧 ∪ 新」损伤。

## 改动文件（与提交对应）

- 产品代码（commit 1）：`kernel_v25/src/gui/layout.c`
  - 新增 `snap_old_rect()`：几何/位置变更前，若块已有提交过的绝对矩形且本手势
    尚未快照，则把旧 `x/y/w/h` 记入 `old_*` 并置 `has_old=1`，口径与拖拽路径
    （`input.c`）一致；已被拖拽快照过的不覆盖，未落过几何的新块（w/h=0）不记。
  - `gui_set_pos` / `gui_set_geom` 入口调用该快照，程序化挪位/缩放的旧位置
    一并并入损伤。
- 探针脚手架（commit 2）：`kernel_v25/src/gui/chrome.c`
  - 拆为 `g1204ghost-shrink`（大→小）与 `g1204ghost-grow`（小→大）两个独立探针，
    旧 `g1204ghost` 别名指向 shrink；共享 `g1204ghost_build()` / `g1204ghost_covers()`。
  - 落位改走 `gui_set_pos(pr,200,150)`（写 `pos_x/pos_y + moved`），不再直接戳
    绝对 `x/y`，消除首帧落原点的脚手架误报。
  - 抓取点 -3、目标点补偿到整尺寸：缩小 70×50、放大 160×120（不再出现 67×47）。

## 复现与判据

- 环境：QEMU `/home/user/.local/bin/qemu-system-i386`，`-vga vmware`，
  monitor 独占 4747（shrink）/ 4748（grow），串口文件落在本目录；未分配 VNC。
- 脚本：
  - `_run_ghost.py`：两次独立 boot，各自截 `before-<phase>.png/.ppm`、触发探针、
    稳定后截 `after-<phase>.png/.ppm`，写 `runner-summary.txt`。
  - `_diff_stats.py`：宿主整帧扫描，输出 `diff-stats.txt`。
- 几何：起始 120×90 @(200,150)；shrink → 70×50 @(200,150)；grow → 160×120 @(200,150)。
- 干净阈值：像素与桌面底色（采样 desk=(30,30,38)）三通道差均 ≤10 记背景；
  预期面板包围盒之外的非背景像素记残留。鼠标指针（近白 28px）单列 `cursor`，
  不计入面板残影；残留 = bord + fill + other（不含 cursor）。
- 闭环：**残留必须为 0**。探针内部 `result/cover_old/cover_new/clean` 只作辅助，
  不用来代替宿主像素扫描。

## 宿主侧整帧扫描结果（after 帧）

分辨率 1280×1024（本机构建默认档；扫描与分辨率无关）。

| 相位 | 预期面板 | 包围盒外非背景 | 残留（不含 cursor） | 结论 |
|------|----------|----------------|---------------------|------|
| shrink | (200,150) 70×50 | cursor=28 | **0** | PASS |
| grow   | (200,150) 160×120 | cursor=28 | **0** | PASS |

- shrink：检测到带框矩形 1 个，bbox=(200,150) 70×50，border_px=236；面板外无残留矩形。
- grow：检测到带框矩形 1 个，bbox=(200,150) 160×120，border_px=556；面板外无残留矩形。

## 探针内部读数（辅助，非判据）

- shrink：`old=1 new=1 clean=1 rects=1 bg=1973798 pxr=1973798 pxb=1973798 nx=200 ny=150 nw=70 nh=50 result=1`
- grow：`old=1 new=1 rects=1 w=160 h=120 result=1`

## 文件清单

- `before-shrink.png` / `after-shrink.png`：缩小相位触发前 / 稳定后宿主帧。
- `before-grow.png` / `after-grow.png`：放大相位触发前 / 稳定后宿主帧。
- `after-shrink.ppm` / `after-grow.ppm`：扫描用原始 PPM（被 .gitignore 忽略，本地留存）。
- `probe-shrink.log` / `probe-grow.log`：串口日志（本地留存）。
- `runner-summary.txt`：两段探针结果行。
- `diff-stats.txt`：宿主侧像素 diff 统计。

## 限制与如实记录

- 本机构建为默认 1280×1024 档；未在 1024×768 档重build（每轮只构建一次），
  损伤合并与像素补齐路径与分辨率无关。
- 两段仍各自独立 boot，宿主只在相位结束后截一帧；未做相位中间帧插帧采样。
