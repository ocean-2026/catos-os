# P4-C0b: menu_row_act 三义联合体拆解 + 桌面图标冗余 z 收口 — 证据索引

构建：`kernel_v25/catos.iso`（mtime 02:59:03，晚于首个源码改动）；`build/kernel.pe` 02:59:03。
改动面（仅本批）：`kernel_v25/src/gui/chrome.c`、`tests/gui_menu_tall_probe.py`、`artifacts/gui-p4c0b/`。
未碰光标/clip/几何 setter/版本号/CE ABI/pixel 期望值；未做 git。

## 1. 三处改动前后表

### 1.1 拆 `menu_row_act` 三义联合体 → 显式 tag

| 项 | 改前 | 改后 |
|---|---|---|
| 存储 | `static int32_t menu_row_act[32]`：负值=动作码、0=demo、正值=raise 块 id，符号解码 | `menu_row_kind[32]`（uint8 tag）+ `menu_row_arg[32]`（int32，语义随 kind）+ 保留 `menu_row_ids[32]` |
| 动作枚举 | `switch (-act)` 裸数字 1..7 | `ACT_NONE/ACT_NOTEPAD/ACT_CANVAS_DEMO/ACT_FILES/ACT_IMAGES/ACT_BROWSER/ACT_SETTINGS/ACT_TERM` 1..7 |
| kind tag | — | `MENU_ROW_NONE=0 / MENU_ROW_ACTION=1 / MENU_ROW_DEMO=2 / MENU_ROW_RAISE=3` |
| 分派 | `on_menu_row` 内 `act>0` / `act==0` / `else switch(-act)` 三分支符号判别 | `switch(kind)` 三分支：RAISE→`focus_raise(arg)`；DEMO→`demo_add_sample()`；ACTION→`switch(arg)` 动作码 |
| raise 行查找 | `menu_row_act[i] > 0`，样本取 `(block_id)menu_row_act[i]` | `menu_row_kind[i] == MENU_ROW_RAISE`，样本取 `(block_id)menu_row_arg[i]` |
| 身份查找 | 无；探针靠 `menu_row_ids[0]` 位置猜 Notepad | 新增 `menu_row_find(kind, arg)`，Notepad 行 = `ACTION + ACT_NOTEPAD` |

动作码枚举（`chrome.c`）：

```
ACT_NOTEPAD=1  ACT_CANVAS_DEMO=2  ACT_FILES=3  ACT_IMAGES=4
ACT_BROWSER=5  ACT_SETTINGS=6     ACT_TERM=7
```

### 1.2 清"`menu_row_ids[0]` = Notepad 行"位置依赖

| 位置 | 改前 | 改后 |
|---|---|---|
| `gui_probe_menuclick` | `btable_get(menu_row_ids[0])` 当 Notepad | `menu_row_find(MENU_ROW_ACTION, ACT_NOTEPAD)` |
| `gui_probe_clickup` 正常点按 | `menu_row_ids[0]` | `menu_row_find(..., ACT_NOTEPAD)` |
| `gui_probe_clickup` 移出松手 | `menu_row_ids[0]` | `menu_row_find(..., ACT_NOTEPAD)` |
| `menu_report_rects` 首行几何 | `menu_row_ids[0]` | **保留**：纯几何语境（滚顶/首行 bbox 串口上报），非身份语义 |

### 1.3 桌面图标三条"行序进 z"删除

| 行 | 改前 | 改后 | 依据 |
|---|---|---|---|
| `item.z = i` | 拿 z 表达图标纵向排列 | 删除 | `paint_before()` 已保证祖先先于后代、同 z 按 id 升序 = 声明序 |
| `ic.z = i`（含过时注释"与容器同 z…父先序在前"） | 同上 | 删除，注释一并改掉 | 同上 |
| `lb.z = i` | 同上 | 删除 | 同上 |

完整差分：`chrome.diff`。

## 2. 判据实测数字与 grep 原文

### z 赋值计数（口径 `grep -rE "(\.z|->z) *=" kernel_v25/src/gui | grep -v "==" | wc -l`）

| 范围 | 改前 | 改后 |
|---|---|---|
| 全树 | 32 | **29** |
| chrome.c | 7 | **4** |

改后 chrome.c 剩余 4 处均为真实叠压语义，非行序冗余：
- `97 s.z = 0`：spec 默认 z；
- `240 s.z = i`：三张重叠演示卡片的真实层叠次序（卡片故意重叠）；
- `290 ob.z = 1`：bar 浮层真实层级；
- `1994 hi.z = 1`：lo/hi 堆叠探针，hi 压 lo 的真实叠压。

### `menu_row_act` 残留

```
grep -nE "\-act|act > 0|act == 0|\-a - 1|menu_row_act\[i\] > 0" chrome.c
→ 0 命中
```

### `menu_row_ids[0]` 唯一出现处

```
1757: block *f = btable_get(menu_row_ids[0]);
```
语境：`menu_report_rects()` 上报首行/末行矩形（纯几何：滚顶、首行高亮对照），非身份查找，保留合法。

原始 grep 见 `criteria-grep.txt`。

## 3. 三态帧路径（身份改后重拍，旧帧未当证据）

| 状态 | 帧 / 串口 | 来源 |
|---|---|---|
| 菜单打开（sel=0 首行选中） | `menu-open.ppm` / `serial-menu.log` | stack gate `run_menu` 本构建重拍 |
| 键盘下移一选 | `menu-down.ppm` | stack gate `run_menu` 本构建重拍 |
| 超高例滚到底 | `menu-tall.ppm` / `serial-menu-tall.log` | `tests/gui_menu_tall_probe.py`（`gui shot-menu-geo tall`） |

第三态实测：`scroll=78 rows=24 result=1`（`tall-probe.log`）。
MENU_SEL_ROW：`sel=0 rows=8 first=(4,4,172,24) last=(4,186,172,24)`，GREEN。

## 4. 六门禁片段（本构建 02:59:03）

| 门禁 | 结果 |
|---|---|
| link --strict | RC=0；warn=454（基线 453：`menu_row_act` 静态告警拆成 `menu_row_arg`+`menu_row_kind` 两条，同类 arena 静态告警，非新违例） |
| pixel | 6/6 PASS，`RESULT=PASS`，期望值零改动 |
| drag | 2/2 PASS，`damage_rects=1 damage_area=768 b_same=1` |
| e3 | steps=2 ok=2 fail=0 |
| vprobe | steps=10 ok=10 fail=0 |
| stack all | 6 组全 GREEN |

```
== SUMMARY: STACK_BUTTON=GREEN REGION_CLOSE=GREEN RAISE_FLIP=GREEN
            ZORDER_TERM=GREEN WINDOW_INK=GREEN MENU_SEL_ROW=GREEN ==
```

WINDOW_INK 墨量基线逐项一致：`win=10015 title=6537 body=1579 status=391`。
违例计数：`dirty_paint=1` 非白名单写点 = 0。

### 面积三项（`area-baselines.txt`）

- 首帧：`rects=1 area=480000`；
- 拖拽：`damage_rects=1 damage_area=768 b_same=1`；
- 关窗：`rects=1 area=480000 [(0,0,800,600)]`；
- 静止帧：`rects=0 area=0`。

## 5. 图标 z 删除是否改变像素断言

删的三条 `item/ic/lb.z = i` 表达的是**图标纵向排列顺序**，而纵向位置由 `gui_set_pos(px,py)` 绝对几何 + STACK/列布局声明序决定，与 z 无关。`paint_before()` 合成序已保证：祖先先于后代、同层同 z 按 id 升序（= 声明序）。删除后：

- pixel 6/6 全绿（期望值未改，无拟合迁就）；
- WINDOW_INK 墨量逐项一致（`10015/6537/1579/391`）；
- 桌面图标墨迹由 pixel 桌面点位 + 既有桌面探针背书。

**结论**：没有任何像素断言发生变化；三条 z 是冗余编码，删除未改真值。未出现"期望拟合错了"的情形。

## 6. 文件清单

- `kernel_v25/src/gui/chrome.c` — tag 拆分、Notepad 身份查找、三条图标 z 删除
- `tests/gui_menu_tall_probe.py` — 第三态（滚到底）帧重拍探针
- `artifacts/gui-p4c0b/chrome.diff` — 完整差分
- `artifacts/gui-p4c0b/criteria-grep.txt` — z 计数 / act 残留 / ids[0] grep 原文
- `artifacts/gui-p4c0b/area-baselines.txt` — 面积三项 + 静止帧
- `artifacts/gui-p4c0b/{link,pixel,drag,e3,vprobe,stack}.log` — 六门禁原始片段
- `artifacts/gui-p4c0b/menu-open.ppm` / `menu-down.ppm` / `menu-tall.ppm` + 串口
