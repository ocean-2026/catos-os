# nightfix-1212 任务记录

- 起止：2026-12-12 01:37 → 02:03（约 26 min）
- 范围：集成树 `feat/integrate-1212`，合入 `feat/ui-shell-1211` 后复验 §17 五条历史 GUI bug + shell 本体取证。
- 结果：五条全 PASS；shell 本体五项 PASS；仅 1 处探针层下钻修正（T-09），产品代码无回归改动。

## 逐条结论
| bug | 结论 | commit | 证据 |
| --- | --- | --- | --- |
| T-2026-12-04-04 指针钳位 | PASS（1023,767 / ceiling 1023,767 / 文本 639,399） | `b3a4f37` | `04-mouse-clamp/` |
| T-2026-12-04-07 标题栏四角 | PASS（新口径各保四角 + 4px 内缩，角区无侵入） | `cfe2fdd` | `07-corner/` |
| T-2026-12-04-09 标题栏拖动 | PASS（dx=40 dy=30，关闭钮 closed=1）；探针下钻圆点组行 | `7409341` | `09-titlebar-drag/` |
| T-2026-12-04-11 菜单外部关闭 | PASS（desktop/taskbar/window=1，inside_kept=1） | `aff9281` | `11-menu-dismiss/` |
| T-2026-12-04-13 八向缩放 | PASS（8 向 ok=1，min=1 clamp=1） | `6e14acf` | `13-resize-8way/` |
| shell 本体 | PASS（默认态/搜索/所有应用/任务栏固定+运行态/图标墙） | `3f6c435` | `shell-merge/` |
| 待办总表收口 | 五行结论入表 + 新增 T-2026-12-12-02（分组字母头裁切 WIP 观感项） | `0ac7d45` | — |

## 特殊说明
- 1024×768 验收用单独构建 `GFX_MODE=1024x768 sh build.sh iso`，验完已重建回默认 1280×1024；默认重建 `kernel.bin` sha256 回到基线 `f3ac6f80…`（确定性自检通过）。
- 工作树另有一条线未提交的 `chrome.c` render-1211 探针夹具（idle3 / ovlterm / occl / draghold 等 87 行），本轮未纳入任何 commit，保持原样未动。
- 未 push（22:00–06:00 本地 commit 窗口）；凭证未入日志/回复。
- 观察项：菜单 A-Z 分组字母头被 14px 块裁切（非阻断），已登记 T-2026-12-12-02。
- `batch-corner` / `shot-notepad` 帧 screendump 偶发未落上窗口，像素结论以串口 hex 矩阵/打点为准（与历史 guibatch-1204 同类）。
