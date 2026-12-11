# T-2026-12-04-07 复验结论：标题栏与窗口顶部贴合 / 四角 —— **PASS**（新圆角口径）

复验日期：2026-12-12 ｜ 分支：`feat/integrate-1212`
原修复：commit `e94bc2d`（标题栏上两角走 `gui_corner_resolve` 与父窗同口径）。

## 口径说明（本轮生效）
合并后 `paint.c` 的「拼角一并取消」（commit `e6a1151`）已按用户口径改为：**组件各保四角 + 子元素留内/外边距，禁止圆角合并**。标题栏不再继承父窗圆角半径，而是保留自身角档位，并靠 4px 内边距避开父窗圆角切口；判据=角区不得出现窗口外框色 / 标题栏色侵入。

## 复现步骤
- 探针 `gui batch-corner`：开记事本，读 root/bar 几何、`root_ri/bar_ri`，采 TL/TR 各 6×6 角区像素矩阵。

## 合并后实测（串口 `bootB1.serial.log`）
```
BATCH:corner root 140,64,520,328 bar 144,68,512,24 root_ri tl=3 tr=3 bar_ri tl=0 tr=0
BATCH:corner TL r0..r5: 1E1E26 × 36（全部背景色）
BATCH:corner TR r0..r5: 1E1E26 × 36（全部背景色）
```
- 父窗 root 圆角 `ri=3`；标题栏 bar 较 root 内缩 4px（x 144 vs 140，y 68 vs 64），自身角档 `ri=0`（直角、各保四角）。
- TL/TR 角区 6×6 全部为背景色 `1E1E26`，无标题栏蓝 `4C8DFF`、无外框色侵入；原「顶部露尖锐直角捅进父窗圆角」现象未复现。

## 判据对照
| 判据 | 本轮实测 | 结论 |
| --- | --- | --- |
| 角区无外框/标题栏色侵入 | TL/TR 36 点全 `1E1E26` | ✅ |
| 子元素留内/外边距防穿模 | bar 内缩 4px > 父窗圆角 3px | ✅ |
| 未回到「圆角合并」写法 | `corner_ris()` 不再继承父窗角半径 | ✅ |

## 备注
- 探针帧 `after-calm.png` / `notepad-calm.png` 本批 screendump 未落上窗口（与历史 `guibatch-1204` 记录的 PPM 偶发不落盘同类），像素级结论以串口 hex 矩阵为准。
