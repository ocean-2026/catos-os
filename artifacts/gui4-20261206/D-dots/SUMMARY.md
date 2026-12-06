# T-2026-12-06-07 term / images 右上三键统一三色圆点

## 改了什么
- `titlebar.c`：把右侧圆点组抽成 **唯一入口 `gui_tbar_dots()`**（16x16、间隙 4、右缘 8、
  mac 序 红关/黄最小/绿全屏、HC 走空心描边+形状语义），`gui_tbar_build()` 保持原行为。
- `term.c`：标题条手搓的 `x` 方块钮 → `gui_tbar_dots(bar,&title,T_TITLE_H,t_close_click,t,1,0)`；
  `title.pad_r = 8 - T_PAD` 让最右圆右缘恒距窗口右缘 8。
- `images.c`：同理替换 `x` 钮（关闭回调 `im_root_click`），`pad_r = 0`（根 pad 已是 8）。
- 新增探针 `gui shot-term`（cascade 槽 0 → 窗口 (8,8,384,448)），给 pixel 门提供确定性几何。

## 断言（不是只改代码）
- `tests/gui_pixel_assert.py`：
  - 新增 `DOTS_TERM_CHECKS`（bar `12,12,376,24`、win_right 392、dia 16、gap 20、右距 8..10）；
  - `IMAGES_CHECKS` 追加圆点断言（bar `120,72,560,20`、win_right 688）。
  - **旧判据为什么错**：`IMAGES_CHECKS` 原先只有两点 `ne_bg`，只要求"不是桌面底"，
    面板底色(42,42,52)同样满足 —— 图片窗"整个视口一像素不画"也能 GREEN；且
    `(500,350)` 落在真实图内容里恰为深色桌面(30,30,38)，修好后反而假红。改成
    "视口内必须出现解码图自身的 accent 蓝(76,141,255) ≥500 px"（实测 8121），
    是"画没画"的直接判据，比原判据严格。
- `tests/gui_pixel_regress.py` 增 `dots-term` 组；`tools/gate_all.sh` pixel 门扩成
  **dark / dots / dots-hc / dots-term 四组**。

## 实测几何
| 窗 | 红 | 黄 | 绿 | 直径 | 圆心距 | 右缘距窗边 |
|---|---|---|---|---|---|---|
| term (win 8..392) | 328..343 | 348..363 | 368..383 | 16x16 (208 px) | 20 / 20 | 8 |
| images (win 112..688) | 624..639 | 644..659 | 664..679 | 16x16 (208 px) | 20 / 20 | 8 |

## 证据
- `artifacts/gui4-20261206/evidence/D-dots/{term,images}.png` + `-crop2x.png`（ppm 不入库）
- 采集脚本 `artifacts/gui4-20261206/evidence/dots_term_images.py`（端口 4713/4714）
- 门禁：本目录 `SUMMARY.txt` = **14/14 GREEN**（含 build.log，见 `sha.txt`）
