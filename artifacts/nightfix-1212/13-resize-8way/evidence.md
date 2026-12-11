# T-2026-12-04-13 复验结论：八向缩放 —— **PASS**

复验日期：2026-12-12 ｜ 分支：`feat/integrate-1212`
原修复：commit `5ef536f`（`layout_free_child` moved 分支补 `pos_x/pos_y`）。

## 复现步骤
- 探针 `gui g1204rs8`：对记事本分别从 L/R/T/B/TL/TR/BL/BR 八个句柄注入缩放，读几何变化；再测最小尺寸与边界 clamp。

## 合并后实测（串口 `rs8.serial.log`）
```
G1204:rs L  mode=2 rdir=1  x=173 y=150 w=127 h=80  ok=1
G1204:rs R  mode=2 rdir=2  x=200 y=150 w=137 h=80  ok=1
G1204:rs T  mode=2 rdir=4  x=200 y=133 w=100 h=97  ok=1
G1204:rs B  mode=2 rdir=8  x=200 y=150 w=100 h=107 ok=1
G1204:rs TL mode=2 rdir=5  x=173 y=133 w=127 h=97  ok=1
G1204:rs TR mode=2 rdir=6  x=200 y=133 w=137 h=97  ok=1
G1204:rs BL mode=2 rdir=9  x=173 y=150 w=127 h=107 ok=1
G1204:rs BR mode=2 rdir=10 x=200 y=150 w=137 h=107 ok=1
G1204:rs min=1 clamp=1 result=1
```
- 左右上下 + 四角共 **8 向全部 ok=1**；最小尺寸 `min=1`，边界 `clamp=1`；综合 **result=1**。

## 判据对照
| 判据 | 本轮实测 | 结论 |
| --- | --- | --- |
| 单边 4 向（L/R/T/B） | ok=1 | ✅ |
| 四角 4 向（TL/TR/BL/BR） | ok=1 | ✅ |
| 最小尺寸约束 | min=1 | ✅ |
| 边界 clamp | clamp=1 | ✅ |

## 代码路径复核
`layout.c` moved 分支 `pos_x/pos_y` 补齐、`compose.c` 旧矩形损伤并入（`old_x/old_y/old_w/old_h`）均留存，合并未回退。
