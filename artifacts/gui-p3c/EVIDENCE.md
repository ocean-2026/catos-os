# P3-c 取证：绘制序祖先先于后代修复（#228）

## 根因
`85e9aa3`（P2b）把排序键换成全局扁平 `layer↑z↑id`，丢了「祖先先于后代」。
`ui_z_front` 给窗口根 z≥1、`t_panel()` 子块 z=0，父块排在子块之后，父块不透明
body_fill 把标题条 / body / 状态行连同文字一起盖掉 → 整窗平底。任务栏字正常是
`4e9bd2c` 让父子同 z 走 id 升序碰巧对。

## 修复落点（`kernel_v25/src/gui/compose.c`）
- `:192` `block_is_ancestor(a,b)`：沿 `parent` 链上溯判祖先（树深 ≤6）。
- `:202` `paint_before(p,q)`：祖先先于后代；互不为祖先再 `layer↑ → z↑ → id↑`。
- `:210` `sort_paint()`：插入排序改用 `paint_before`（`:217`）。
- `:384` 排序；`:387-389` snap 快照；`:393` `dump_paint_order()` 挪到快照之后
  （仪表纠正：此前转储在快照前，帧末 `:442-443` 又清零，`snap=` 恒为 0，读数失真）。

## 修前 / 修后同角度对照（产品路径：`gui` → Alt+T → Enter → `echo hello`）

| 帧 | 文件 | 窗口 `(8,8,384,448)` ink | body `(12,40,376,392)` ink |
|---|---|---:|---:|
| 修前（坏渲染） | `window-before.png` / `.ppm` | 0 | 0 |
| 修后（本批构建） | `window-ink.png` / `.ppm` | 10015 | 1579 |

修后分带：title=6537，body=1579，status=391（阈值 win≥200 / title≥8 / body≥20 / status≥8，全过）。

## #228 三张帧
1. `window-before.png` — 修前产品路径平底（标题/正文/状态行全无字）。
2. `window-ink.png` — 修后同路径，标题 `Terminal 1` / `Close` / 欢迎行 / `> echo hello` /
   `hello` / 状态行 `Terminal 1/1 ↑1/3 /` 全部上屏。
3. `flip-after.png` — 跨子树 z 序未回潮：抬 A 后 A 排在 B 后（RAISE_FLIP GREEN）。

## 六门禁复验（构建后，产物 mtime 晚于首个源码改动 19:21:38）

| 门禁 | 结果 | 关键读数 | RC |
|---|---|---|---|
| link `--strict` | PASS | 仅 arena warn（基线既有） | 0 |
| pixel | 6/6 PASS | 既有期望值未改 | 0 |
| drag | 2/2 PASS | `damage_rects=1 damage_area=768 b_same=1 result=1` | 0 |
| e3 | 2/2 PASS | badptr / conc | 0 |
| vprobe | 10/10 PASS | hw/str/strcpy/wr/fw/pw … | 0 |
| stack_gate all | 5/5 GREEN | STACK_BUTTON / REGION_CLOSE / RAISE_FLIP / ZORDER_TERM / WINDOW_INK | 0 |

## 期望值变动判定
- `gui_pixel_assert.py` 等期望值文件 **零改动**（`git diff` 为空）。
- STACK_BUTTON 由修前 RED 转 GREEN：**真值转正**，不是拟合错了。该门禁文档本就写明
  「根因收口后应稳定 GREEN；补丁回潮时重新铺满 BAR 才翻 RED」。修前 RED 正是本次
  修复的 bug 症状（按钮被父 slot 底盖住），非可接受基线。
- REGION_CLOSE / RAISE_FLIP / ZORDER_TERM：断言口径未变，GREEN 与修复前语义一致；
  跨子树 z 裁决（layer↑z↑id）在新主键下仍然成立。

## 仪表更正
此前 P3-b2c「body snap=0 确证脏位没传到子块」**作废**：那是转储时机错误导致的假读数。
纠正后 `serial-flip.log` DRAW_ORDER 首帧 `snap=1`（root/面板/子块均为 1），快照口径恢复可信。

## 证据成对关系（同角度、同 boot 序列、同 `echo hello` 输入）
- `window-before.png` ↔ `window-ink.png`：唯一变量是排序键（`85e9aa3` 扁平键 vs `826f070` 结构序），boot/输入/截图时机相同；窗口 `(8,8,384,448)` 内 ink `0 → 10015`。
- `flip-after.png`：跨子树 z 序未回潮（抬块只改目标块）。
- 资格：以上均于 `826f070` 后生成；此前任何窗口类帧作废（见 `artifacts/gui-p2/INDEX.md` 顶部声明）。
