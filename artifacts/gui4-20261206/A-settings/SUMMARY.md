# T-2026-12-06-05 settings 窗：两层同贴底（A 贴底 · 第 5/7 窗）

## 改了什么（kernel_v25/src/gui/settings.c）
第一层（root column 纵向）：
- `body`（左栏+右栏那一行）`grow = 1` + `align_cross = XALN_STRETCH`：窗口拉高/拉宽时主体跟着长，
  不再停在打开时的 320×400 内部尺寸。
第二层（body row 交叉轴 + opts column 主轴）：
- `cat`（左栏分类）与 `opts`（右栏选项）都 `align_cross = XALN_STRETCH`，与 body 同高；
  `opts.grow = 1` 吃掉 body 横向剩余宽度。
- `opts` 内最后一组（Mouse 组末项 "Pure white"）`anchor = ANC_B`：窗口拉高后该行压到主体底边。
两层的判据必须同时成立才叫"贴底"：只做第一层 → 主体长高但选项悬在上半；只做第二层 → 主体根本不长。

## 探针与判据（不手写几何）
`chrome.c` 新增后置词 `grow`：`gui shot-settings x grow` 打开后用真实鼠标手势
（`gui_inject_press` 右下角 → `gui_inject_move` → `gui_inject_release`）驱动 input 的 resize 路径
（`gui_set_geom` + `gui_set_pos`），再 layout_run + 一帧。
`settings.c` 新增只读导出 `st_probe_rects()`（0 = 选项区末行，1 = 首个选项行），串口打点。

实测（串口原文）：
```
GUI:settings-rows root 140,64,320,400 opt 252,104,160,24 opt 252,136,160,24
GUI:settings-grow root 140,64,500,700 last 252,736,160,20 optrow 252,104,160,24
```
末行底边 736+20 = 756 = 窗底 764 − 根 pad 8 → **贴底成立**；首行仍在上边（104），说明不是整列平移。

## 证据
- `evidence/A-settings/settings-default.png` / `settings-grow.png`（同目录 .ppm + serial.log 不入库）
- 采集脚本 `evidence/settings_grow.py`（端口 4712）
- 门禁：`gate-SUMMARY.txt` = **14/14 GREEN**，payload sha256
  `d461af355db8b3d0acb0c18760832e862fe4f178f46344f7d10adc366ec9f494`
