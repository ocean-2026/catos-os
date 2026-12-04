# T-06 并入：记事本关闭窗口三态弹窗 — 取证与结论

## 需求（22:2x 拍板，并入 T-06 范围）
- 保留 Ctrl+S 手动保存。
- 关闭窗口时：**dirty** 弹三态「保存 / 不保存 / 取消」；**非 dirty** 直接关。
  - 保存：落盘后关闭。
  - 不保存：丢弃脏位后关闭。
  - 取消：窗口保留，脏位不变。
- 不得破坏 R17 关机对 `np_dirty` 的拒绝守卫。

## 实现位置（仅本任务相关文件）
- `kernel_v25/src/gui/notepad.c`
  - 关闭流程拆分：`np_close_now()`（原有立即关闭语义）+ `np_request_close()`
    （dirty 开弹窗，非 dirty 直关）。标题栏关闭钮、Esc 改走 `np_request_close()`；
    新开窗口替换旧窗仍走立即关闭（不弹窗）。
  - 弹窗子树挂 `LAYER_OVERLAY`：标题「保存更改？」+ 一行三按钮
    （保存 / 不保存 / 取消）。
  - 键盘：弹窗打开期间优先接管——←/→/Tab 切换选中，Enter 激活当前项，
    Esc=取消；期间禁止向编辑器喂字。鼠标：按钮 `on_click` 直接触发对应动作。
  - 只读访问器 `gui_notepad_dialog_open()` 供探针核对弹窗开合。
- `kernel_v25/include/gui/gui.h`：补 `gui_notepad_request_close()` /
  `gui_notepad_dialog_open()` 声明。
- `kernel_v25/src/gui/chrome.c`：探针 `gui np07`（综合序列）与
  `gui np07s <dlg|cancel|nosave|save|clean>`（分态留屏截图）。

## 探针证据（`serial-np07-fixed.log`，`gui np07` 综合序列）

| 阶段 | active | dirty | dlg | text | 结论 |
|---|---|---|---|---|---|
| dirty-before-close | 1 | 1 | 0 | seedX | 改后脏 |
| dlg-open | 1 | 1 | 1 | seedX | **dirty 弹出三态** |
| after-cancel | 1 | 1 | 0 | seedX | **取消后窗口仍在，脏位保留** |
| dlg-again | 1 | 1 | 1 | seedX | 再次关闭仍弹窗 |
| after-nosave | 0 | 0 | 0 | — | **不保存：丢弃脏位后关闭** |
| dlg-save | 1 | 1 | 1 | seedY | 保存路径弹窗 |
| after-save-close | 0 | 0 | 0 | — | 保存落盘后关闭 |
| reopen-after-save | 1 | 0 | 0 | seedY | **保存后关闭再开，内容在** |
| non-dirty-close | 0 | 0 | 0 | — | **非 dirty 直接关，未弹窗** |

## 截图清单（`02-notepad-save2/`）
- `np07-dlg.png`：dirty 三态弹窗（保存 / 不保存 / 取消）。
- `np07-cancel.png`：取消后记事本仍开，正文 `seedX`，状态 `dirty`。
- `np07-nosave.png`：不保存关闭（串口 `active=0 dirty=0`；该帧桌面重绘时序残留
  弹窗外观，以串口为准）。
- `np07-save.png`：保存后重开，正文 `seedY`，状态 `saved`。
- `np07-clean.png`：非 dirty 直接关，桌面，`active=0 dlg=0`。

## R17 关机脏位守卫回归（未被弹窗破坏）
- 守卫源码未改动：`chrome.c` `ACT_SHUTDOWN` 分支与终端路径仍判
  `gui_notepad_active() && gui_notepad_dirty()`，命中即
  `SHUTDOWN: result=refused reason=notepad-dirty` 拒绝关机/重启。
- 既有探针 `tests/shutdown_probe.py` 在本构建复跑（强制 `-vga vmware`，见下条说明）：
  - S3 终端 `shutdown` 脏记事本 → `refused reason=notepad-dirty`，机器存活。**PASS**
  - S3b 菜单路径关机 → `refused reason=notepad-dirty`，机器存活。**PASS**
  - S6rb `reboot` 脏记事本 → `refused reason=notepad-dirty action=reboot`，存活。**PASS**
  - 合计 **6/6 PASS**。
- 语义对照：取消保持 `dirty=1`，守卫条件仍成立、继续拒绝；不保存/保存关闭后
  `active=0`（或 `dirty=0`），守卫才放行——弹窗任一动作都不绕过守卫。

## 遗留 / 受限
- 弹窗按钮文案走既有 `trs(EN, ZH)` 本地化口径；本批启动语种为英文，故截图显示
  `Save / Don't save / Cancel`，中文语种下显示「保存 / 不保存 / 取消」，与其余 GUI 一致。
- 头less 探针未做真实鼠标点按坐标命中校验；按钮 `on_click` 派发沿用任务栏/桌面
  同一套冒泡路径。
