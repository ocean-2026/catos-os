# 跨夜批次 C · WIP 交接说明（冻结时刻 2026-11-28 22:3x）

**状态：源码改动已落盘，但未编译验证、未起 QEMU、未 commit。**
01:00 资源释放后第一件事：`git log -1` + `git status` 看清前一批提交与别人残留，
再在本批自己的文件上迭代；编译不过按 `wip-batchC.patch` 修或重做。
严禁 `git add -A`，提交逐个明确路径。

## 本批实际改动的文件（仅这 5 个，不含他人文件）

| 文件 | 改动 |
| --- | --- |
| `kernel_v25/include/gui/gui.h` | 追加 filemgr/notepad/browser 池查询访问器声明（append-only，未动既有 CE ABI） |
| `kernel_v25/src/gui/browser.c` | 整体重构为 BR_MAX=2 多实例池；实例结构与各堆缓冲 kvmalloc；地址栏可编辑；back/fwd/reload；每实例独立历史栈；URL 规范化；错误页；串口打点 |
| `kernel_v25/src/gui/chrome.c` | 任务栏实例按钮注册表（tb_poll/tb_rebuild/tb_dump）；开始菜单移除运行实例列表，回归纯启动器；新增 `mw tb/tbactive/tbclose` 与 `brcase edit/hist/error/two` 探针 |
| `kernel_v25/src/gui/filemgr.c` | 追加 `gui_fm_in_use/gui_fm_root/gui_fm_active_slot` |
| `kernel_v25/src/gui/notepad.c` | 追加 `gui_notepad_focus()`（复用 np_root_click 聚焦路径） |

他人在改、**不要碰**：`kernel_v25/src/be_vbe24.c`、`kernel_v25/src/gui/compose.c`、
`kernel_v25/src/kvheap.c`，以及 artifacts 下前两批的截图/串口拷贝。

补丁：`artifacts/final5/taskbar/wip-batchC.patch`（相对 HEAD 4fa9fb7 的 diff）。

## C1 任务栏（已起草，待编译/运行验证）

- 注册表 `tb_ent[TB_MAX=12]`，容器行 `tb_slot` 建在 Start 与时钟之间
  （`gui_demo_build` 任务栏段）。
- `tb_collect` 汇总在跑实例：term 槽（`gui_term_root(i)`）、fm 槽
  （`gui_fm_in_use(i)`）、br 槽（`gui_br_root(i)`）、notepad 单实例；
  标题沿用池编号：`Terminal N` / `Files N` / `Browser N` / `Notepad`，不重排。
- `tb_poll()` 挂在 `gui_idle_step`（`gui_pump_input` 之后）：签名变了才重建按钮，
  否则只刷新 `focused` 高亮（复用按钮聚焦反色口径）。
- 按钮点击 `tb_btn_click` 按 kind 分派 `gui_term_focus / gui_fm_focus /
  gui_br_focus / gui_notepad_focus` = 聚焦 + raise + 键盘路由回实例 hook。
- 实例关闭：下一轮 poll 签名变化 → 重建移除按钮；重建只清 `tb_slot` 子树，
  容器行常驻。
- 开始菜单：`gui_menu_open` 里 `menu_collect` 列运行实例的整段循环已删；
  `menu_collect` 函数保留（探针 `gui_probe_menu` 仍调用）。
- **排布策略（待报告写明）**：按钮按内容自然宽，容器行 gap=4；实例多到放不下
  时当前实现不做滚动/收缩（池上限 term4+fm3+br2+np1=10），若超宽由布局钳制；
  属可砍项，未做等分收缩/滚动。

## C2 浏览器（已起草，待编译/运行验证）

- `BR_MAX=2`（理由：每实例 HTML 池上限 72×4KiB=288KiB、图片帧池按需 400 页；
  2 实例在 256MiB 映像内堆/帧压力可控，更多实例留后续）。
- 实例结构 `br_inst_t` 整段 kvmalloc；堆分配：`phys[72]`、`img_phys[400]`、
  `pool[4096]`、`hist[8][160]`；静态 .bss 只留指针池 + `br_active`。
- 地址栏：`br_addr_render` 自绘文本+光标；`br_addr_click` 聚焦本实例并让其余
  实例地址栏失焦；`br_key` 编辑态支持 printable / Backspace / Left/Right /
  Home/End / Enter 提交；Esc 关闭实例。
- 提交 `br_submit`：`br_normalize` 去首尾空白、无 scheme 补 `http://`；
  **空输入不导航**，回填当前 URL 回到当前页。
- 历史：每实例 `hist[8]`，push 截断前进分支；Back/Fwd/Refresh 按实例独立；
  Refresh 不压历史。
- 错误页：取页失败（无网/DNS/连接/状态码/截断等）→ `br_build_error_page`：
  标题 "Navigation failed" + 原因 + URL；有历史出 Back 按钮，否则 Reload 按钮；
  不黑屏不卡死。
- 离线样本：`sample://local`（A）、`sample://page2`（B），不起网络，供历史/
  双实例取证。
- 串口打点：`BROWSER:open idx=`、`BROWSER:nav idx=.. url=..`、
  `BROWSER:hist idx=.. len=..`、`BROWSER:focus idx=`；既有 `GUI:br ...` 探针行保留。
- 探针（`gui_shell_cmd`）：
  - `gui mw tb` / `gui mw tbactive` / `gui mw tbclose`
  - `gui brcase edit|hist|error|two`

## 22:3x 补丁修复记录（-fsyntax-only 已过，仍未完整 build/QEMU）

- `br_parse_html(b->html, b->bytes)` → `br_parse_html(b, b->html, b->bytes)`。
- 顶部补 `static void br_focus(int slot);` 前向声明（消除 follows non-static）。
- 两处 `br_navigate(b->url, 0)` → `br_navigate(b, b->url, 0)`（refresh / gui_br_reload）。
- `br_decode_ppm_path` 行缓冲 `row` 补 `(char *)` 强转，清掉 fs_read_at 符号性警告。
- `-fsyntax-only`（CFLAGS 抄 build.sh，-Iinclude -Isrc/gui）：browser.c / filemgr.c /
  notepad.c rc=0 无警告；chrome.c rc=0，仅剩一条 HEAD 既有的 volatile 丢弃警告
  （`probe_read_px`，非本批改动）。

## 01:00 后待办（按序）

1. `git log -1` / `git status` 核对；只在自己 5 文件上迭代。
2. 编译 strict RC=0；先修编译错误（重点：浏览器重构改名/漏声明、chrome 探针接线）。
3. 四门禁 + drag probe：strict RC=0 / e3 2/2 / 像素 6/6 / vprobe 10/10 /
   gui_drag_probe 2/2。
4. 截图落盘（串口行随图记录）：
   - `artifacts/final5/taskbar/taskbar-two-instances.png`（term+fm 各一）
   - `artifacts/final5/taskbar/taskbar-active-highlight.png`
   - `artifacts/final5/taskbar/taskbar-closed-removed.png`
   - `artifacts/final5/browser/browser-url-edit.png`（地址栏光标+编辑中文本）
   - `artifacts/final5/browser/browser-back-forward.png`
   - `artifacts/final5/browser/browser-error-page.png`
   - `artifacts/final5/browser/browser-two-instances.png`
5. commit `feat(gui): 任务栏承载运行实例 + 浏览器地址栏编辑与导航补全`，
   逐个 `git add <明确路径>`，`git push origin refs/heads/main:refs/heads/main`。

## 已知疑点（编译/运行时重点看）

- 浏览器重构把原静态全局全部收进实例结构；若有漏改的旧符号引用，编译期会报
  未定义。`gui_browser_active/ok/bytes/nodes/blocks` 仍指向 active 实例，兼容
  既有 `gui br` 探针。
- `br_navigate` 样本页 B 判定：`b->url[13]=='2'`（`sample://page2`）。
- 两阶段销毁：实例关闭即 kvmfree 池/文本，块文本引用悬留一帧由 sweep 回收，
  与 filemgr 既有同构做法一致；若留残影再查 dirty 收窄。
- 任务栏按钮 `focused` 手动置位触发按钮反色；若 paint 对 CHROME 层按钮有
  特殊口径，需对照 Start 按钮视觉复核。
- 像素门禁任务栏取点 (400,585)/(20,585)：单实例按钮贴左侧，不应覆盖 400 点；
  多实例取证截图与门禁是不同 boot，互不影响。

## 红线自查（起草阶段）

- CE ABI append-only：gui.h 只追加声明；版本号未动（2.82）；无 GPL；ISO/bin 未入库；
  无 `window/win_id/wm_` 命名；未整屏标脏；实例堆分配；未 build/QEMU。
