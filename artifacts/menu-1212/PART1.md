# Part 1 应用清理 —— 判定与清单（feat/shell-1212b，基线 61f5410）

## shell_apps[] 现行数组（chrome.c:212–222，移除画布演示行后）

```c
static const shell_app_t shell_apps[] = {
    { ACT_NOTEPAD,    "&Notepad",        "记事本(&N)",   ICON_APP_NOTEPAD,  1 },
    { ACT_FILES,      "&Files",          "文件(&F)",     ICON_APP_FILES,    1 },
    { ACT_IMAGES,     "&Images",         "图片(&I)",     9,                  1 },
    { ACT_BROWSER,    "&Browser",        "浏览器(&B)",   ICON_APP_BROWSER, 1 },
    { ACT_SETTINGS,   "&Settings",       "设置(&S)",     2,                  1 },
    { ACT_TERM,       "&Terminal",       "终端(&T)",     ICON_APP_TERM,    1 },
    { ACT_CALC,       "Calculator (&K)", "计算器(&K)",  ICON_APP_CALC,   1 },
    { ACT_TASKMGR,    "&Task manager",   "任务管理器(&M)",ICON_APP_TASKMGR,1 },
    { ACT_INSTALLER,  "&Installer",      "安装器(&I)",   ICON_APP_INSTALLER, 0 },
};
```

## ACT_* 编号表（空号保留，未重排；编号被 pins/快捷方式引用）

| 编号 | 宏 | 状态 |
| --- | --- | --- |
| 0 | ACT_NONE | 保留 |
| 1 | ACT_NOTEPAD | 在 |
| **2** | **ACT_CANVAS_DEMO** | **空号（仅留 `#define`，未重排）** |
| 3 | ACT_FILES | 在 |
| 4 | ACT_IMAGES | 在 |
| 5 | ACT_BROWSER | 在 |
| 6 | ACT_SETTINGS | 在 |
| 7 | ACT_TERM | 在 |
| 8 | ACT_CALC | 在 |
| 9 | ACT_SHUTDOWN | 在（确认流） |
| 10 | ACT_TASKMGR | 在 |
| 11 | ACT_INSTALLER | 在（visible=0） |
| 12 | ACT_REBOOT | 在（确认流） |

## 删除清单（chrome.c，commit `9712c4b`）

1. `shell_apps[]` 中 `{ ACT_CANVAS_DEMO, "&Canvas demo", "画布演示(&C)", ICON_APP_CANVAS, 1 }` 行（原 220 行）。
2. `shell_app_launch()` switch 中 `case ACT_CANVAS_DEMO: gui_canvas_demo(); break;`（原 1952 行）。
3. 未删：`ACT_CANVAS_DEMO #define`（空号保留）、`ICON_APP_CANVAS` 令牌、`gui_canvas_demo()` 函数本体。

## 判定依据

### paint.c —— 保留（不是演示专用）
`paint.c` 文件名有误导性：它实际提供**全 GUI 通用渲染原语**——`gui_fill_rect` / `gui_blit24` / `gui_blit24_scaled` / `gui_draw_text` / `gui_draw_text_utf8` / `gui_draw_border` / `paint_clip_push/pop` 裁剪栈 / `gui_fit_inv_map`。这些被所有块类型复用，并非仅画布演示使用。删除会拆掉整个 GUI 渲染层。**结论：保留 paint.c。**

### canvas.c / gui_canvas_demo（Paint 绘图窗）—— 保留，仅供门禁探针
`gui_canvas_demo()` 构建的是绘图工具窗（笔/橡皮/直线/矩形/椭圆/取色），其调用点除已删的菜单入口外，均为探针/门禁路径：
- `chrome.c:3245` 探针 `comp=canvas`
- `chrome.c:4589` `gui_probe_cv()`（`cv` 探针）
- `chrome.c:7203` `app_open == APP_CANVAS`（`shot-canvas` / pixel 门禁）

门禁 `cv`/`br` 回归面仍依赖该窗，故函数与 cvchan 通道保留；仅移除用户可见菜单入口。

### cvchan —— 保留（真实 CE 应用画布通道，非演示）
`cvchan.c` 是 CE 应用唯一合法像素出口：`decl.c`（画布 owner 校验）、`task.c` 系统调用 `cvchan_create/present/destroy`、任务退出回收 `cvchan_task_cleanup` 都在用。**不是**画布演示专用，保留。

### sample:// 浏览器示例页 —— 保留为离线回归面，不入菜单/桌面
- `sample://anim`（rAF 演示页）、`sample://local`（离线示例页）、`sample://home/about/local/docs`：浏览器在本 OS 无真实网络页面，sample:// 是其唯一可用离线回归面（探针 `gui_browser_probe_anim` / 地址栏回归）。
- 保留代码路径；未把 sample:// 加入菜单/任务栏/桌面候选；默认离线落地页仍为 `sample://local`（唯一可用内容）。
- 待办（NOT DONE）：若后续浏览器接入真实网络后端，再下线 sample:// 演示页。

## 必留应用复核
记事本、文件、图片、浏览器、设置、终端、计算器、任务管理器、安装器（`visible=0` 保持 0）——均在 `shell_apps[]`；`vprobe`/`e3probe`/`cc` 在 apps.list 白名单，未出现在 `shell_apps[]`/桌面/任务栏候选。

## 构建
- `check_link_layout.py --strict` RC=0，`_bss_end=0x01a2cbe8`（arena `[0x02000000,0x02800000)` 内）。
