# GUI 全面汉化待办（M5 第二刀）

> 状态：静态文案覆盖完成（2026-12-01，commit `37f23d6`）；运行时 `lang` 切换同步仍未接。
> 基线：`fb7959f` GUI 汉化第一刀；取证 `357a00e`；问题清单 #225；规划时 HEAD `e0ceaca`。
> 机制：沿用 `trs(en, zh)` 内联对，不引入 gettext / 外置 catalog / 新 i18n 框架。
> 原则：所有 `b_text` / `b_button` 只接收静态字面量或实例内持久缓冲；禁止栈上 `trs` 结果。

## 1. 目标与非目标

**目标**

- `lang zh`：GUI 所有用户可见文案为中文，包括窗口标题、任务栏、开始菜单、状态栏、空态、错误态、设置项、SAK 安全面板、内置示例页。
- `lang en`：同一批位置恢复英文；不再出现“英文模式夹中文”或“中文模式夹英文”。
- 中文布局不溢出、不截断半个 UTF-8 字符；任务栏多实例仍可读。
- `lang zh/en` 切换后，已打开的 GUI 能同步，不要求重进桌面。

**非目标**

- 远程网页正文、用户文件内容、CE 应用内部文案。
- shell 命令的 641 处输出（B3 线）、启动期硬件播报（B4）、崩溃屏（B8）。
- 命令名、URL、路径、版本号、`CatOS`、`IA32`、`FAT32`、`HTTP/TLS`、`KB/ms/px`、快捷键名。
- 新增语言（只做 en/zh 双向一致）。

## 2. 现状与缺口

第一刀已接入 `trs()` 55 处（文档口径：chrome 8 / 终端 5 / 记事本 6 / 文件管理器 7 / 图片查看器 4 / 浏览器 23 / 设置 2 / 画布 1），菜单保留 `中文(&X)` 加速键。剩余缺口分三类：

| 区域 | 已有 | 缺口 | 处理 |
|---|---|---|---|
| 桌面/任务栏/开始菜单 | Start、Empty、8 个菜单项、任务栏标题 | `CatOS Sample` 示例窗标题与正文 | chrome 补 `trs`；示例窗只保留一个默认实例 |
| 终端 | 标题、状态栏、启动 banner | 检查行数上限/只读等提示是否仍有英文 | 逐条补 `trs`；提示符 `>` 不翻译 |
| 记事本 | 标题、`C/列`、`dirty/saved/full` | `np_status` 里 `"  行"` 是硬编码中文，英文模式会夹中文 | 改 `trs(" L", "  行")`；顺带核对 120B 缓冲 |
| 文件管理器 | 标题、Refresh、`ready/empty/read failed/unsupported type` | 核对工具行、路径行、空态是否还有英文 | 逐条补；路径不翻译 |
| 图片查看器 | 标题、`unsupported format` | 核对缩放/文件信息状态 | 逐条补 |
| 浏览器 | 标题、Back/Fwd/Refresh/Stop、状态行、错误页 | 内置 `sample_a/sample_b` HTML 正文全英文 | 本地化内置示例页；远程网页不动 |
| 设置 | 标题、少量状态 | `Appearance`、`App custom`、`Calm & soft` | 译“外观 / 应用自定义 / 舒缓轻柔” |
| 画布 | 标题 | 核对演示页内文案 | 逐条补 |
| SAK 安全面板 | 无 | 标题、4 个动作行、解锁提示、denied 全是硬编码中文，英文模式必夹中文 | 全部改 `trs(en, zh)`；VGA 解锁提示也同步 |
| `blkgen.c` 探针页 | 无 | Back/Fwd/Refresh/Stop/addr/Menu | 探针页，低优先级；如纳入验收则补 `trs`，否则在清单中标注排除 |
| popover/inputbox | 无用户文案 | 无 | 不处理 |

**关键结构问题**

1. `lang` 命令目前只改全局语言，不通知 GUI；`trs` 在 build 时已定值，已建块不会自动换语言。需要新增 `gui_lang_sync()`。
2. 中文是 2 个 ASCII 宽、UTF-8 3 字节；现有 80/120/160B 状态缓冲和 24B 任务栏标签需要在字符边界截断。
3. 8px 字体的 CJK 是 16×16 压缩，观感差；8px 标签不排中文，中文最低用 16px。
4. 任务栏中文标题变宽，多实例（终端 4 + 文件 3 + 浏览器 2 + 其他）可能溢出，需要最小宽度/省略/`+N` 策略。

## 3. 分阶段执行

### Phase 0 — 盘点与基线（0.5 天）

- 新增 `tools/gui_i18n_audit.py`：扫描 `kernel_v25/src/gui/*.c`，输出 `file:line / 原文 / 是否 trs / 建议中文 / 分类`。
- 自动排除串口日志（`GUI:`、`POS:`、`TR:`、`FOCUS:`、`SCROLL:`）、格式串、URL/路径、命令名、探针场景字符串。
- 冻结白名单：`CatOS`、版本号、`IA32`、`FAT32`、`HTTP(S)`、`TLS`、`KB/ms/px`、`x`、`..`、快捷键名、URL、路径、命令名。
- 生成 `lang zh` / `lang en` 两套基线截图：桌面、菜单、Files、Terminal、Notepad、Settings、Images、Browser、Canvas、SAK。
- 产物：`artifacts/gui-i18n/baseline-zh/`、`baseline-en/`、`audit.csv`。

### Phase 1 — 产品文案全覆盖（M5-2a，1–2 天）

按“先静态、后动态”的顺序逐组件接入，建议每组件一个 commit：

1. `settings.c`：3 个设置项；保持右栏 160×24 单选行宽度。
2. `notepad.c`：修 `"  行"` 反向硬编码；核对 120B 状态缓冲和长路径。
3. `filemgr.c` / `images.c` / `canvas.c`：补齐剩余状态、空态、错误态。
4. `term.c`：banner/状态/上限提示；`>` 与 `↑` 保留符号。
5. `chrome.c`：`CatOS Sample` 标题/正文；确认 Start/Empty/菜单 8 项仍走 `trs`。
6. `browser.c`：内置示例页 HTML 正文、错误页按钮；地址栏 URL 保留英文。
7. `sak.c`：标题、4 个动作行、`SAK unlock: password:`、`denied` 全部 `trs`；英文模式不再夹中文。
8. `blkgen.c`：探针页可最后处理；若不纳入产品验收，在审计清单中标记 `probe-only`。

动态文案统一规则：先在实例持久缓冲里拼 `trs` 前缀 + 数字/路径，再赋给 `b_text`；不得把栈缓冲指针交给块表。

### Phase 2 — 布局与字模（M5-2b，1 天）

- 加 UTF-8 安全截断函数（按码点边界，不切半个汉字），用于任务栏标签和 80/120/160B 状态缓冲。
- 任务栏压力测试：4 终端 + 3 文件 + 2 浏览器 + 1 记事本 + 1 设置，检查按钮最小宽度、省略号、是否溢出到时钟。
- 固定宽度预算：菜单行 172、设置选项 160、浏览器工具按钮 56、标题栏 320/384、状态行 16px；逐项量文本 bbox，超出即改文案或加省略。
- 字模覆盖：提取所有中文译文，校验 `font_hz.inc` 的 GB2312 子集；缺字立即换常用字，不把 `?` 留给用户。
- 8px 标签只放 ASCII/数字；中文标题、菜单、状态统一 16px 或以上。
- 产物：`tests/gui_i18n_layout_probe.py`（或扩展现有 `final5_i18n_probe.py`），输出双语言截图 + 文本 bbox/溢出打点。

### Phase 3 — 运行时切换与回归（M5-2c，1 天）

- 新增 `gui_lang_sync()`：
  - GUI 未激活：no-op。
  - 开始菜单：下次打开时重建；已打开则重建行文本。
  - 桌面：重建 Empty/Sample 文案。
  - 各组件：刷新标题、状态行、静态选项；保留实例号和业务状态，不重建整个窗口。
  - SAK：若面板打开，重建标题和动作行。
  - 统一 `gui_mark_dirty_union()`，不整屏重绘。
- 若首版不打算支持运行时切换，则必须在 UI/文档明确“切语言需重开窗口”，不能静默留旧语言；但“全面支持”目标建议做同步。
- 回归：`lang zh` → 打开全部组件 → `lang en` → 再切回 `zh`；两次截图对比，确认无 stale 文案。

## 4. 验收清单

- [ ] `lang zh`：菜单 8 项、任务栏、10 类窗口标题/状态/按钮/空态/错误态、SAK 全中文；白名单外英文为 0。
- [ ] `lang en`：上述位置全英文；硬编码中文为 0（用户文件名/内容除外）。
- [ ] `tools/gui_i18n_audit.py`：产品 GUI 未分类用户文案为 0。
- [ ] 字模覆盖：所有中文译文在 `font_hz.inc` 有非空字形，缺字为 0。
- [ ] 布局：菜单/设置/任务栏/状态行无截断、无溢出；任务栏 11 实例压力场景可读。
- [ ] 运行时 `lang zh/en` 切换后，已开窗口在 1 帧内同步，无旧语言残留。
- [ ] 回归门禁：`sh build.sh kernel`、QEMU 启动、`gui_pixel_assert`、`gui_pixel_regress`、`gui_drag_probe`、`gui_stack_gate`、扩展后的 `final5_i18n_probe` 全 PASS。
- [ ] 性能：文案切换只标脏，不在 paint 路径分配堆内存；稳态帧耗时无可见回退。

## 5. 建议排期与提交

| 批次 | 内容 | 预计 | 提交建议 |
|---|---|---|---|
| M5-2a | 产品组件文案 + SAK + 示例窗 | 1–2 天 | 每组件一 commit，最后 `docs(gui): 回填汉化覆盖` |
| M5-2b | UTF-8 截断、任务栏压力、字模校验、截图探针 | 1 天 | `fix(gui): 中文布局与字模覆盖` + `test(gui): 双语言截图门禁` |
| M5-2c | `gui_lang_sync()` + 双语言回归 | 1 天 | `feat(gui): 运行时语言切换同步` |

总计约 3–4 个工作日；若只做“中文文案全覆盖、不做运行时切换”，可压缩到 2 天。

## 6. 风险

- **缓冲区截断**：中文 3B/字，80B 终端状态、120B 记事本状态、160B 浏览器状态最容易在长路径下切半个字；必须先做 UTF-8 安全截断。
- **任务栏溢出**：中文标题约为英文 2 倍宽，多实例场景比英文更早溢出；不要只靠 `req_w` 自然撑开。
- **指针生命周期**：`b_text` 只存指针；`trs` 返回静态字面量安全，拼接缓冲必须是实例字段或静态数组。
- **双向漏翻**：当前不是只有“英文没翻”，还有 `notepad "  行"`、SAK 全中文这类“英文模式夹中文”；验收必须双语言跑。
- **字模子集**：`font_hz.inc` 是 GB2312 子集；译文避免生僻字，缺字不能靠 `?` 兜底。
- **探针噪声**：`cap2p_*`、`decl.c`、`blkgen.c` 有大量测试字符串；先分类，不要让探针文案污染产品覆盖率。

## 7. 相关文件

- 产品：`kernel_v25/src/gui/chrome.c`、`settings.c`、`notepad.c`、`filemgr.c`、`term.c`、`images.c`、`browser.c`、`canvas.c`、`sak.c`
- 机制：`kernel_v25/include/lang.h`、`kernel_v25/src/lang.c`、`kernel_v25/src/shell.c`（`cmd_lang`）
- 测试：`tests/final5_i18n_probe.py`、`tests/gui_pixel_assert.py`、`tests/gui_pixel_regress.py`、`tests/gui_drag_probe.py`、`tests/gui_stack_gate.py`
- 记录：`docs/临时废弃/块化GUI-进度.md`、`docs/developer/92-经验与判例/CatOS-内核问题清单.md` #225
