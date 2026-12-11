# T-2026-12-04-09 复验结论：标题栏拖动 —— **PASS**（探针下钻补一层，产品无回归）

复验日期：2026-12-12 ｜ 分支：`feat/integrate-1212`
原修复：commit `5ef536f`（`term.c:407` 补 `drag_mode=DRAG_TITLE`）。

## 复现步骤
- 探针 `gui g1204term`：终端标题栏注入按下 + 相对位移 (40,30) + 释放，读窗口 x/y 前后值；再点关闭钮，读命中模式与实例是否关闭。
- 探针 `gui g1204np`：记事本标题栏同路径交叉对照。

## 合并后实测（串口 `bootT09.serial.log`）
```
G1204:term W  id=1 k=1 x=8 y=8 w=384 h=448 foc=1 drag=1 rdir=0 click=1 mv=1
G1204:term BAR id=2 k=2 x=12 y=12 w=376 h=24
G1204:term hitmode=1 tid=1 rdir=0 dx=40 dy=30 moved=1
TERM:close idx=0
 btnmode=0 closed=1 result=1
G1204:np W id=10 k=1 x=140 y=64 w=520 h=328 foc=1 drag=1 ...
G1204:np hitmode=1 tid=10 rdir=0 dx=40 dy=30 moved=1 result=1
```
- 终端：标题栏命中 `MOVE`（hitmode=1），拖动 **dx=40 dy=30**、`moved=1`；关闭钮点击 `btnmode=0`（未被标题拖动吞成 MOVE）、`closed=1`（`TERM:close idx=0` 实例关闭），**result=1**。
- 记事本：`dx=40 dy=30 moved=1 result=1`。

## 判据对照
| 判据 | 终端 | 记事本 | 结论 |
| --- | --- | --- | --- |
| 标题栏命中拖动（MOVE） | hitmode=1 | hitmode=1 | ✅ |
| 位移 dx=40 dy=30 | ✅ | ✅ | ✅ |
| 关闭钮不被拖动吞掉、点后关闭 | btnmode=0 closed=1 | result=1 | ✅ |

## 本轮改动（探针层，非产品回归）
首次复跑时 `g1204term` 探针取关闭钮只遍历标题栏直接子块；三色圆点挂在 `gui_tbar_dots` 建的圆点组行（`b_row`）内，组行本身无 `on_click`，探针取不到关闭钮 → `btn=0`。
最小修正：`chrome.c` 探针遍历下钻一层（组行内子块取 `on_click`），仍按「最右可点击子块」选关闭钮。产品命中派发走递归 `hit_test`，未改；终端关闭钮功能实测生效。

## 备注
- 拖动根因 `term.c:409` `drag_mode=DRAG_TITLE` 在合并后留存。
