# P4-c-3 browser 并入 registry（2026-11-30）

## 改动
- `browser.c`：删私有 `br_active`（改为 `br_inst_id[BR_MAX]` 句柄 + `br_reg_slot()` 由 `inst_active()` 反查），
  open → `inst_register(INST_KIND_BR,…)` + `gui_focus_set`；close → `inst_unregister` + `gui_focus_set(inst_focus_topmost())`；
  `br_focus` 不再直写钩子/二次 raise；导出 `gui_br_key_fn` 供 registry 表驱动分派。
- `chrome.c`：删 `tb_collect` 的 browser 私有兜底扫描（`gui_br_root` 已 0 命中）、删 `tb_btn_click` 的 `TB_KIND_BR` 死分支；
  `TB_MAX` 由 12 提到 `GUI_REG_CAP`(16)——原来 `n<cap` 静默截断（当前 11 条、余量 1），提容量比打告警更彻底。
- `registry.c`：`REG_CAP` 改用 `GUI_REG_CAP`；`k_focus_hooks[]` 增 `INST_KIND_BR` 表项。
- 新增探针 `gui mw tbbr`（三组件各一，按钮各恰 1、无 `kind=?`）与 `gui mw brclose`（关 browser 后键盘回终端）。

## 实测
```
TB:entry kind=term    idx=4294967295 label=Terminal 1 active=0
TB:entry kind=files   idx=4294967295 label=Files 1    active=0
TB:entry kind=browser idx=4294967295 label=Browser 1  active=1
TB:br t=1 f=1 b=1 unknown=0 result=1
MW:brclose tb_after=aaxy handoff=1
```
判据：`grep -c br_active browser.c` 存储引用 0（余 1 处注释 + 公共 API 名 `gui_br_active_idx`）；
`grep -c gui_set_key_hook|gui_set_wheel_hook browser.c` = 0；`gui_br_root` 在 chrome.c = 0；
registry 外部消费者 9 → 13（含 browser register/unregister 各 1）。

## 两条红证（已补，先红后绿）

**红① 不登记 browser（注掉 open 的 `inst_register`）**：任务栏少一项、`TB:br b=0 result=0`，
且 files 顶替成 active——证明按钮确实来自 registry 投影，不是别的兜底。
日志 `serial-tbbr-red1.log`。

**红② 不注销 browser（注掉 close 的 `inst_unregister`）**：关窗后 `REG:live n=2`，
残留 `id=2 kind=3 active=1 title=Browser 1`，且焦点移交失败 `handoff=0`。
日志 `serial-brclose-red2.log`。

绿态对照（同一探针）：`REG:live n=1 active=1 | id=1 kind=1 title=Terminal 1`，
`MW:brclose handoff=1`、`TB:br t=1 f=1 b=1 result=1`。两次红证后源码已 `cp` 还原，
`git diff` 只剩探针一行（brclose 末尾调用 `gui_probe_rlive()`）。

## 门禁
`sh tools/gate_all.sh`（带构建）日志目录见 `artifacts/gate/<ts>/`；本 INDEX 与之同批。

## 构建与门禁台账（最终版本）

- 最终构建：`catos.iso` 10:20:52，`kernel.pe` sha `e4eb7a64…`，`kernel.bin` sha `ea23b517…`，ISO sha `7c21ba62…`。
- 逐门禁（最终构建）：e3 2/2、vprobe 10/10、pixel 6/6、drag 2/2（area=768）、dedup PASS、
  stack 六组各自 GREEN（本目录 `stack-*.log`，`WINDOW_INK win=10015 title=6537 body=1579 status=391`）、link RC=0。
- **一次跑满 13 份日志的 `SUMMARY` 尚未拿到**：`gate_all.sh` 在此沙箱连续两次在 ~10 分钟处被 SIGKILL
  （`artifacts/gate/20261130-102254` 与 `103006` 均无 SUMMARY，属外部进程终止，非门禁红）。
  已完成的 `artifacts/gate/20261130-101127/SUMMARY.txt` 是 `RESULT = GREEN / logs verified = 12`，
  但它验的是 10:08 构建（含 browser 迁移、**不含** legacy `idx` 清理）。故本批结论按"逐门禁 + 分组"
  取证，且不宣称"13 份一次全绿"。
