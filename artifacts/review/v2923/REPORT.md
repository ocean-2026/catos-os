# CatOS v2.92.3 跨夜迭代报告（2026-12-22）

- 交付 ISO：`artifacts/delivery/catos-v2.92.3.iso`，12,851,200 B，sha256 `e86ec6270141376304b0be215c69f483eb2b1c2a7a13f5767435b4173d641149`
- 载荷 `kernel_v25/build/kernel.bin` sha256 `ee44b6e35cc0f2dbea053223ae1c656f1932b5216536d6ce61f5241229f89a67`（`verify_iso_payload.py` RESULT=MATCH，offset 10,725,376 / size 2,084,724）
- 版本：`CATOS_VERSION "2.92.3"`

## 1. 审美 P1：chrome.c 硬编码 font_bold 改走令牌

- 位置：上游两栏菜单 `menu_up_feat_row()` / `menu_up_build()` 的 4 处 `font_bold=1`（原 2514/2584/2624/2667，含 root 与关机标签）。
- 修改：全部改为 `if (tok->bold_title) tb->font_bold = 1;`，`tok = gui_active_style()`；`bold_title=0` 的 classic/fresh/upstream 三主题不再伪粗，后续主题把令牌置 1 会自动恢复粗体。
- 证据：`artifacts/review/v2923/ui/upstream-menu.png`、`classic-settings-p.png` 等三主题实拍（无 PANIC/CRASH）。

## 2. b43 VK 守卫 prev==next 误报

- 根因：`task_yield()` 在只有当前任务可运行时，`pick_ready()` 回绕返回当前任务 → `schedule_to(self)` 仍走 `cpu_switch_to(&prev->ksp, next->ksp)`。C 实参在调用前求值，`load_esp` 取到的是上次切出时的旧 `ksp`；该帧槽已被后续正常栈使用复写（run-03 `nk=0128cecc ra=00000001`），b43 守卫按"即将恢复的帧"校验于是误报 `VK:BAD`；即便跳过守卫，旧 `load_esp` 也会跳回被复写的帧。
- 修复：`schedule_to()` 入口 `if (next == prev) { next->state = T_RUNNING; return; }`，自调度原地返回，不再进入 `cpu_switch_to`。b43 守卫代码保持原样，所有真正的任务间切换仍做 `+0x10` `.text` 落点校验。
- 回归：`tests/v2923_vk_selftest.py`（shell `vkprobe` / `task_vk_selftest`）：
  - 自调度 A：把当前任务 `ksp` 指向 `+0x10=1` 的伪帧后 `schedule_to(self)` → 原地返回、`ksp` 不变、无 `VK:BAD`（`VKPROBE self-ok`）。
  - 真坏切换 B：把 idle 任务 `ksp` 指向同款伪帧并调度 → 守卫打印 `VK:BAD next=ffffffff prev=00000000 nk=... ra=00000001` 并拒绝切换（`VKPROBE bad-refused`）。
  - `VKPROBE RESULT=PASS`；证据 `artifacts/review/v2923/evidence/vk/`。

## 3. E1/E10 像素证据

### E1 图标/字号运行时切档（`tests/v2923_e1_prefs.py`）
- 探针 `gui e1shot 2 2`：以默认档建桌面（磁盘 `/Desktop` 种子 3 项）→ 打印 `E1:phase=before` 停 8s → `gui_probe_pref_set(2,2)`（与设置页 combo 同状态+`gui_desktop_icons_rebuild()`+标脏）→ 打印 `E1:phase=after`。
- 串口：3 项 `DESK:item ... icon=3` 重建两次；`E1:phase=before font=0 icon=0 items=3` → `E1:set font=2 icon=2` → `E1:phase=after font=2 icon=2 items=3`。
- 像素：右侧图标列饱和像素 684 → 2088（32→40px 图标 + 字号档），采样帧差 4370 像素；`RESULT=PASS`。
- 证据：`artifacts/review/v2923/evidence/e1/{e1-before.png,e1-after.png,e1-serial.log,e1-report.txt}`。

### E10 caret 亮灭交替（`tests/v2923_e10_caret.py`）
- 根因：`gui login hold` 驻留循环只 `task_sleep_ticks(6)`，不再调用 `gui_frame()`，全局 caret 相位在走但帧缓冲永不刷新（上轮 6 帧全同）。
- 修复：hold 循环改为每 5 ticks 调一次 `gui_frame()`。
- 实测：14 帧中 caret 区域（x 488..660, y 360..470）检测到 2×18 强调色竖条 ON=7 / OFF=7、翻转 8 次；`RESULT=PASS`。
- 证据：`artifacts/review/v2923/evidence/e10/{e10-frame-00..13.png,e10-serial.log,e10-report.txt}`。

## 4. 审美 P2 七项处置

| 编号 | 事项 | v2.92.3 处置 |
|---|---|---|
| P2-1 | 非 classic 主题下明暗模式/强调色控件未置灰 | ✅ 修：`settings.c` 新增 `st_row_set_inert()`，非 classic 将 r1/r2 整行子树置 `inert`；`cb_render` 灰化边框/文字/箭头，`st_combo_click`/`st_acc_click` 入口拦截 inert。证据 `ui/upstream-settings-p.png` |
| P2-2 | 菜单首列 16×16 位图图标轮廓含糊 | ✅ 修：`icons.c` 重画 #9 图片 / #16 计算器 / #17 任务管理器为 2px 粗轮廓 16×16（16px 下可辨）。证据 `ui/fresh-menu.png` |
| P2-3 | 强调色板仍经典三蓝一红不协调 | ✅ 修：`sw_render` 对 inert 色板与面板做半混置灰 + 边框降为 `line`；非 classic 不可点击（同 P2-1）。证据 `ui/upstream-settings-p.png` |
| P2-4 | 状态栏中英混排 / 文件名与 intro 行裁切 | ✅ 修：`filemgr.c fm_status_render` 全部走 `trs()`、按实测宽度动态排布/超宽省略，不再固定 x=120/240 叠字；`term.c` intro 文案缩短至窗宽内；`notepad.c` 状态行 `ALN_START + ellipsis + 不折行`。证据 `ui/fresh-files.png`、`ui/upstream-term.png`、`ui/fresh-notepad.png` |
| P2-5 | upstream 向日葵头像像素粗糙 | ✅ 修：`chrome.c` 改 16×16 三通道位图掩码（花瓣/棕盘/茎叶）2× 整数放大，去几何圆叠加锯齿。证据 `ui/upstream-menu.png` |
| P2-6 | 标题 / 正文字号层级偏弱 | ⏸ 不改（明确理由）：卡片标题 16px 与正文同档是当前三主题统一 token；提升到 24px 或重新启用伪粗会回退 v2.92.1 已闭合的 8px 位图伪粗残缺 P1-1，并改变 `st-grow`/anim-content 像素基线。保留现状，列入"独立排版层（新字号档 + 基线重拍）"后期项 |
| P2-7 | 桌面空态与壁纸样例不足 | ⏸ 不改（明确理由）：v2.83 需求 7 明确"桌面为空时不画任何提示"；三主题壁纸已分别具备（fresh 图案、upstream 渐变、classic 素色零漂移基线）；图标显示能力由 E1 种子盘 3 项实测覆盖，ISO 默认不播种快捷方式属既有架构决定（根 FS 只读，见 `chrome.c` 注释） |

## 5. 门禁 / 压测

### 门禁 g20（`tools/run_g20.sh`，ISO sha256 `e86ec627…` / payload `ee44b6e3…` 对齐）
- `logs verified = 21/21`，`log content = OK`，`pixel groups = all groups PASS`，`RESULT = GREEN`。
- 分片：ce / pixel-a / pixel-b / pixel-c / e3-vprobe / small1 / stack1 / stack2 / audio-net / anim-login 全部 rc=0；install-boot 额外 GREEN（stepA/stepB/stepC PASS）。
- 明细：`artifacts/gate/g20/SUMMARY.txt`、`artifacts/gate/g20/runner.log`。

### 压测（`tests/pf_repro_mouse.py`）
- `tests/pf_repro_mouse.py --runs 2`（terminal hscan 30s，ISO `e86ec627…`）：**触发率 0/2 = 0.0%**，两轮 `verdict=no-crash`（511 有效帧/轮），串口 `VK:BAD`/`PANIC`/`CRASH`/`PF:KS` 命中 0 次；自调度不再落入 VK 守卫。
- 明细：`artifacts/review/v2923/pf/summary.md`、`artifacts/review/v2923/pf-runner.log`。
