# 2026-12-06 17:00 收束轮 · 三个可见改动的截图证据

只出图，未改一行功能代码（本目录为 `git status` 里唯一未跟踪项）。

## 构建基线（取证树）
| 项 | 值 |
|---|---|
| 仓库 | `/home/user/work/catos-os`，分支 `gui4-lights` |
| 代码基线 | **`7191a67`**（`docs(todo): 登记 T-2026-12-06-06 三色圆点已交付`） |
| 拍图时 HEAD | `5dbfed3` — 仅 `docs/ledger` 6 个文件（`git diff --stat 7191a67 5dbfed3` 零内核/GUI 代码），**代码树 == 7191a67** |
| 运行镜像 | `kernel_v25/catos.iso`（12,560,384 B），内 `kernel.bin` |
| payload sha256 | `a42ba2649cef46d7a5528095a6ec17441c5a138e458f09132701f599302c3ac1` |
| 交付 ISO | `catos-v2.83.iso`，sha256 `16a3a106646fdee8c5e3ef54d07076165d83f2dcd131a258ab413e000f80df32`（`verify_iso_payload = MATCH`，与 payload 同源） |

帧：1280×1024，notepad 窗固定落位 (140,64)，窗根 pad 4 → 标题条 `(144,68,512,24)`。

## 复现命令（一条持有 14 分钟，脚本内部三次开机，端口 4701-4703）
```sh
cd /home/user/work/catos-os
sh tools/qemu_window.sh run shots 14 -- \
  python3 artifacts/nightshift/20261206-screens/shoot_all.py
```
三次开机（`boot()` + `force_text` + `wait_for_prompt`，串口 GUI 后静音，取证全走 `screendump`）：
1. `gui shot-notepad` → 正常主题三色圆点；
2. `gui shot-notepad x hc` → HC 主题三色圆点；
3. `gui notepad`（真应用）→ 拍 before → `sendkey f11` 全屏拉高 → 拍 after → 输入 `abc` + `ESC` 触发关闭对话框 → 拍圆角。

实际耗时：`17:03 ACQUIRED → 17:05 RELEASED`（约 2 分钟，`QUEUE.md` 已记两行）。

## 图与结论
### 1) 三色圆点
- `lights-normal.png` 整窗全景；`lights-crop2x.png` 标题条 2× 裁剪（`(588,60)-(664,96)`）。
- `lights-hc.png` 整窗全景；`lights-hc-crop2x.png` 同框 2×（HC 为空心：圆/方/菱）。
- 像素实测（`lights-normal.ppm`，按色 blob 抠）：红 `x596..611`、黄 `x616..631`、绿 `x636..651`，**均 16×16**，`y72..87` 齐平，**圆心距 20 / 20**，最右圆右缘距窗口右缘（x660）**8 px**，每圆 **208 px**（≈π·8²=201，实心圆）。
- HC 实测：白墨 268 px，bbox `x596..651 y72..87`，与正常主题同框同尺寸（差值是空心描边 vs 实心填充）。

### 2) A v2 底部贴底
- `bottom-stick-before.png`（640 高窗口，状态行 `/notes.txt L1/1 C1 saved` 贴窗底）＋ `-crop.png`。
- `bottom-stick-after.png`（F11 全屏拉高到工作区，正文区贯穿到底，状态行压在窗口最底部 y≈970，**内容区跟随窗口高度到底部贴合**）＋ `-crop.png`。
- 对照：修复前 drag=0/0（A v2），现 drag=1/768，此图即 768 高那一档的直观看点。

### 3) 07 圆角保持（凹口未回归）
- `radius-check.png` 对话框 2× 裁剪；`radius-corner-4x.png` 左上角 4×。
- 数量断言：对话框 `(30,52)-(330,172)` 四边逐像素扫描，**缺墨 0 px**（07 的"左右边中部凹矩形缺口"判据就是边缘列有断点，0 即无回归）。
- 三按钮 `Save / Don't save / Cancel` 均在框内、无贴边/被切。

## 文件清单
```
lights-normal.png / lights-crop2x.png     正常主题 整窗 + 标题条 2×
lights-hc.png / lights-hc-crop2x.png      HC 主题 整窗 + 标题条 2×
bottom-stick-before.png / -crop.png       拉高前（640 高）
bottom-stick-after.png  / -crop.png       拉高后（F11 全屏）
radius-check.png / radius-corner-4x.png   07 圆角（2× / 4×）
*.ppm                                     原始 screendump（未删，供复算）
shoot_all.py / shoot.log                  取证脚本与运行日志
```
