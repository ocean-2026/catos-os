# 微批次 M4 报告：任务栏实例按钮上屏（根因修复）+ 滚动探针补 follow 打点

- 基线 HEAD：`42a4b0d`（M3 修复提交，源树干净，五门禁绿）
- 交付 commit：`4e9bd2c` `fix(gui): 任务栏实例按钮上屏（根因）+ 滚动探针补 follow 打点`
- 交付 ISO：`kernel_v25/catos-v2.82.iso`，12,355,584 B，sha256 `0fc15773564e958727bc668f1862d4256fd279db80afb478d8935e23d1dfe2e5`（与 `catos.iso` 一致），源 commit `4e9bd2c`
- 驱动脚本：`artifacts/final5/m4_probe.py`；口径同 M2：每例独立起 QEMU（`-m 256 -smp 1 -cpu qemu32 -vga std -net none -display none`），`force_text(settle=10)` → `wait_for_prompt` → `gfx gfx24` → `gui <探针>` → 轮询串口摘要行 → `screendump` 转 PNG。杀进程仅 `pkill -9 -x qemu-system-i386`。
- 约束遵守：版本号 2.82 未动；CE ABI append-only（仅新增 `gui_term_follow` 访问器，未改既有签名）；无 GPL；ISO/bin 未入库；无 `window/win_id/wm_`；未整屏标脏；大数组未进 `.bss`；未碰 `/home/user/work/catos-iso-build`；clean 构建仅 `rm -f build/*.o`（未 `rm -rf build`）。

## 一、PAINT_MAX 假设：排除

按路径先快验 `GUI_PAINT_MAX`。临时把 `compose.c` 上限 256→512 并加 drop 计数/收集打点，重编起一次：

```
GUI:collect n=41 drop=0 tree=42
```

绘制列表仅 41 项、零丢弃，远低于 256 上限；抬到 512 后任务栏按钮**仍不可见**。
→ **已排除 PAINT_MAX**：动态 CHROME 子树没有把 92px 按钮行挤出 `paint_list`。临时改动已全部回退，`compose.c` 现无 diff，`GUI_PAINT_MAX` 恢复 256。

## 二、根因

同层绘制序 = `layer` 升序 → `z` 升序 → 树先序（平局稳定保留）。

- `compose.c:159` `collect()` 按树先序收集；`compose.c:167` `sort_paint()` 按 layer→z→先序稳定排序；`compose.c:491` `reorder_z()` 在 `gui_raise_to_front`（`compose.c:520`）中按根树先序给同层块赋递增 z。
- 桌面静态子树在首次 raise 后，容器槽 `tb_slot` 被抬到 z=3（Start 行 z=1、Start 文本 z=2、槽 z=3、时钟行 z=4…）。
- `tb_rebuild()` 动态挂入的按钮仍带规格默认 **z=0**，排序落在父容器（z=3）**之前**；父容器不透明底色后画，把按钮底色/描边/标签整段盖掉。
- 串口注册表正确（`TB:entry kind=term idx=0 label=Terminal 1 active=..`）、块树几何/文本/`vis=1`/`dp=1` 均正确（M3 dump 证据），问题纯在绘制序，与 M3 已排除的零宽塌陷、损伤矩形漏标、文本规格继承均不冲突。

## 三、修法（chrome.c `tb_rebuild()`，1261–1285）

1. 把 M3 的 `b_row` 容器 + 独立 `b_text` 子块，改回 `b_button(tb_slot, &b, label)`：`BLK_BUTTON` 单块承载底色/描边/聚焦反色/居中文本（同浏览器 Back/Reload 按钮）。
2. 按钮规格 `role_bg = ROLE_PANEL`（面板底 0x2A2A34，与任务栏 bar 底 0x3A3A48 拉开层次；`spec_panel` 默认 CHROME 层给 ROLE_BAR）。
3. 新建按钮 z 跟随父容器槽：`bb->z = slot->z`，与桌面条目「同 z 走树先序、父先于子」惯用法一致，按钮不再被父底色覆盖。

未改滚动逻辑。

## 四、滚动探针补 follow 打点（小活）

- 新增 append-only 访问器 `gui_term_follow(int i)`（`term.c`，读 `terms[i].follow`；未用/in_use 假返回 0），声明入 `gui.h:178` 后。
- `gui_probe_term_scroll()` 三条 `SCROLL:term` 摘要行（seed / up / bottom）末尾拼上 ` follow=`。

串口原文（`artifacts/final5/taskbar/serial-follow-up.log`）：

```
SCROLL:term seed total=61 follow=1
SCROLL:term top=36 total=61 follow=0
SCROLL:term top=33 total=61 follow=0
SCROLL:term up top=32 total=61 follow=0
```

串口原文（`artifacts/final5/taskbar/serial-follow-bottom.log`）：

```
SCROLL:term seed total=61 follow=1
SCROLL:term bottom top=38 total=61 follow=1
```

口径：seed/bottom 贴底跟随 `follow=1`；向上回看后轮询 `follow=0`。

## 五、逐图复核（最终 ISO）

### 1. `taskbar/taskbar-two-instances.png`
串口 `serial-two-instances.log`：

```
TB:entry kind=term idx=0 label=Terminal 1 active=0
TB:entry kind=files idx=0 label=Files 1 active=1
```

复核：任务栏 Start 与时钟之间两个按钮均上屏——`Terminal 1` 面板底 + 浅字（active=0），`Files 1` 反色浅底深字（active=1），有描边、有标签。

### 2. `taskbar/taskbar-active-highlight.png`
串口 `serial-active-highlight.log`：

```
FOCUS:kind=term idx=1
TB:entry kind=term idx=0 label=Terminal 1 active=0
TB:entry kind=term idx=1 label=Terminal 2 active=1
```

复核：`Terminal 1` 不高亮（面板底浅字），`Terminal 2` 反色高亮（浅底深字），一明一暗成立。

### 3. `taskbar/taskbar-closed-removed.png`
串口 `serial-closed-removed.log`：

```
TB:entry kind=files idx=0 label=Files 1 active=0
```

复核：关闭终端实例后，任务栏仅剩 `Files 1` 按钮，被关实例的按钮已消失。

## 六、门禁结果（最终 clean ISO）

| 门禁 | 口径 | 结果 | RC |
| --- | --- | --- | --- |
| strict | `tools/check_link_layout.py build/kernel.pe --strict` | 通过（仅既存 arena window warn，非本批引入） | 0 |
| e3 | `tests/e3_regress.py` | steps=2 ok=2 fail=0 | 0 |
| vprobe | `tests/vprobe_regress.py` | steps=10 ok=10 fail=0 | 0 |
| 像素 | `tests/gui_pixel_regress.py`（dark） | 6/6 checks passed，RESULT=PASS | 0 |
| drag | `tests/gui_drag_probe.py` | SUMMARY 2/2 PASS | 0 |

## 七、已排除清单（勿重做）

- 抬 `GUI_PAINT_MAX` 到 512：n=41 / drop=0 / tree=42，按钮仍不出现 → 非绘制列表被挤掉。
- M3 已排除：零宽塌陷（自然宽测量正常，按钮行 w=92/68）；损伤矩形漏标（`mark_subtree_paint` 后 `dp=1` 仍不上屏）；文本规格继承（换非空 `spec_panel` 无变化）；块树几何/文本/`vis=1`/`dp=1` 有误。
- 本批确认：问题为同层绘制序中动态子块 z=0 先于已抬 z 的父容器，被父不透明底色覆盖。

## 八、改动文件（3 个，逐个路径 add）

- `kernel_v25/include/gui/gui.h`：+`int gui_term_follow(int i);`
- `kernel_v25/src/gui/term.c`：+`gui_term_follow` 访问器
- `kernel_v25/src/gui/chrome.c`：`tb_rebuild()` 改 `b_button` + ROLE_PANEL + z 跟随父槽；三条 `SCROLL:term` 摘要行补 ` follow=`
