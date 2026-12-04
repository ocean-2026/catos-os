# T-2026-12-04-12 缩放残影 —— 取证记录

探针：`gui g1204ghost`（`kernel_v25/src/gui/chrome.c` `gui_probe_g1204_ghost`）。
runner：`_ghost_run.py`（QEMU 单实例，端口 4746，ISO `kernel_v25/catos.iso`）。
宿主侧统计：`_diff_stats.py` → `diff-stats.txt`。

## 口径

- 缩放损伤必须覆盖「旧 ∪ 新」；旧右/下缘被桌面底色补齐为通过。
- 干净阈值：像素与 desk `(30,30,38)` 三通道差均 ≤ 10（抗锯齿级）；超出记残留。
- 缩小：120×90 @(200,150) → 70×50；放大：复位 120×90 @(200,150) → 160×120。

## 探针内部读数（probe-ghost.log）

- 缩小：`old=1 new=1 clean=1 rects=1 bg=1973798 pxr=1973798 pxb=1973798 result=1`
  - 旧右缘采样 pxr、旧下缘采样 pxb 均等于底色 bg；探针内部旧边缘判定 clean=1。
- 放大：`old=1 new=1 rects=1 w=157 h=117 result=1`（157/117 = 160/120 减 3px 抓手偏移）。

## 宿主侧整帧扫描（after.png / after.ppm，post-grow 帧）

- 桌面底色 desk `(30,30,38)`；面板填充 `(42,42,52)`；边框 `(85,90,102)`。
- 检测到 2 个带框矩形：
  1. 主面板 bbox=(200,150) 157×117，border 544px —— 放大后当前面板，几何与串口读数一致。
  2. **残留矩形 bbox=(0,0) 67×47，border 224px + fill 2925px**，不在探针期望几何内。
     67×47 = 缩小目标 70×50 减 3px 抓手偏移，即缩小相位面板未被擦除的残影。
- 主面板包围盒外非 desk 像素：`bord=224, fill=2925, other=28`（other 为鼠标指针）。

## 闭环状态：**未闭环（卡在哪）**

- 探针内部 damage-coverage 与旧边缘采样两段均 result=1；但宿主 post-grow 整帧扫描发现
  左上角 (0,0) 残留一个 67×47 带框面板（缩小相位帧），非背景补齐，**判据不通过**。
- 限制（如实记录）：探针缩小/放大两段背靠背执行，宿主无法在 shrink 相位结束与 grow
  相位开始之间插帧截屏；缩小段旧边缘条带的宿主帧不可得，缩小残留当前仅由探针内部
  pxr/pxb 采样支撑。条带几何与参考计数见 `diff-stats.txt`，不作为 shrink 相位判据。
- 未改判据凑绿；残留矩形来源待后续定位（怀疑 resize 旧矩形回推/重绘路径在 BR 向内
  收缩后未把旧帧从屏幕清掉，或 `gui_set_geom/set_pos` 复位路径未清旧帧）。

## 文件清单

- `before.png`：探针触发前控制台参考帧。
- `after.png` / `after.ppm`：post-grow 帧（含上述残留矩形）。
- `probe-ghost.log`：串口日志（含 shrink/grow 读数）。
- `diff-stats.txt`：宿主侧像素 diff 统计（矩形定位、边框/填充残留计数、阈值口径）。
- `crop-tl.png` / `crop-main.png`：残留框与主面板裁剪放大。
