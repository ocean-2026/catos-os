# T-08 开始菜单/桌面图标损坏 — 取证与根因

## 结论（闭环）
坏的不是字体缺字，而是**内置图标表索引错位 + 索引掩码截断**：图片类条目被画成放大镜（错码点），
Start 按钮画错位图。修复后桌面 `shot.png`=画框山形（image 9）、`notes.txt`=文档轮廓（file 3）。

## 字体表覆盖核查（先排除“缺字方框”）
- ASCII 字模：`kernel_v25/src/font_ascii.inc`，95 字形覆盖 U+0020..U+007E（含 `&`、字母、数字、空格）。
- CJK 字模：`kernel_v25/src/font_hz.inc`（Unifont GB2312 派生，16×16），`render_font_hz(cp)` 二分查表；
  未覆盖码点回落 `render_font_glyph()` 的 `?` 字形（不是方框）。
- 开始菜单文案码点核查（脚本 `cov_check.py` 同目录）：

| 文案 | 码点 | 字模来源 | 覆盖 |
|---|---|---|---|
| 记事本 | U+8BB0 U+8BB0 U+672C | hz_font | 覆盖 |
| 画布演示 | U+753B U+5E03 U+6F14 U+793A | hz_font | 覆盖 |
| 文件 | U+6587 U+4EF6 | hz_font | 覆盖 |
| 图片 | U+56FE U+7247 | hz_font | 覆盖 |
| 浏览器 | U+6D4F U+89C8 U+5668 | hz_font | 覆盖 |
| 设置 | U+8BBE U+7F6E | hz_font | 覆盖 |
| 终端 | U+7EC8 U+7AEF | hz_font | 覆盖 |
| 启动示例 | U+542F U+52A8 U+793A U+4F8B | hz_font | 覆盖 |
| 关机 | U+5173 U+673A | hz_font | 覆盖 |
| （ ） | U+FF08 U+FF09 | hz_font | 覆盖 |
| & Notepad / Files … | 0x26, 0x41.. | font_ascii | 覆盖 |

菜单文案不存在未覆盖码点，因此“方框/错码点”不是缺字字形。

## 根因（三处，均在图标层）
1. **位图槽位与号契约互换**（`icons.c`）：表头契约 `8=catos 猫头 / 9=image 画框`，
   但数组槽 8 实际放的是画框山形、槽 9 放的是猫头，Start 按钮 `start.icon=8` 取到错位图。
2. **条目图标索引被 3 位掩码截断**（`desc.c` `b_icon`）：`ic & 7` 把 8/9 压成 0/1；
   图片条目映射到 9，被截成 1（search 放大镜）——即基线截图里 `shot.png` 上的放大镜。
3. **绘制钳制越界**（`icons.c` `icon_draw`）：`ic >= 9` 回退 0，把合法的 9 号 image 误判越界。

## 修复
- `icons.c`：槽 8 改猫头、槽 9 改画框山形，与表头契约一致；钳制改为 `ic >= 10`。
- `desc.c`：`b_icon` 由 `ic & 7` 改为 `ic < 10 ? ic : 0`，保留 8/9 合法号。
- 未改字体文件；菜单文案字模覆盖结论见上表。

## 截图对比
- 基线：`menu08-baseline2.png` — `shot.png` 为放大镜（错码点）。
- 修复：`menu08-fixed.png` — `shot.png` 为画框山形，`notes.txt` 为文档轮廓。
- 串口：`M08:start icon=8`；`DESK:item shot.png icon=9 dir=0` / `notes.txt icon=3 dir=0`。
