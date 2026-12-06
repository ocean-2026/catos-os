# T-06-15 修前/修后对比证据（闭环）

对象：`7a6575e` fix(gui/notepad): 父窗关闭级联销毁模态弹窗 + 弹窗拆除补脏。
判据：`gui np-save-loop2`（连续 30 轮「改→关(双关闭请求)→Save」），每轮回读
`GUI:np-save i=… dlg_open= attached= np_open= np_orphan=`，收尾 `GUI:np-save result`。

## 结果

| 侧 | 载荷 | 命令 | 轮次 | np_orphan | result | 日志 sha256(前16) |
|---|---|---|---|---|---|---|
| 修前（夹具 `7810726`） | `gui4-npbefore` 树自建 ISO（12564480 B） | `gui np-save-loop2` | 30 | **1→30 单调累积** | — | `cc70863fb5ccf23b` |
| 修后（`7a6575e`） | catos-os 树 `kernel_v25/catos.iso` | `gui np-save-loop2` | 30 | 全部 0 | `30/30 fail=0 dlg_last=0,0,0,0` | `d3d8adb8623d0875` |

修前日志：`np-save2-BEFORE-fixture-serial.log`（30 行 `np_orphan=1..30` 各 1 次，即每轮新增 1 个
300x120 桌面根孤儿弹窗）；修后日志：`np-save2-AFTER-serial.log`（30 行全 `np_orphan=0`
且 result 30/30）。两点闭合：**弹窗残留被复现，且修复后清零**。

## 关于同目录里的旧 BEFORE 文件

`np-save-BEFORE-serial.log`、`np-save2-BEFORE-serial.log` 是 00:43 前后抓的，读出来也是
`dlg_open=0 attached=0 np_open=0 np_orphan=0`、result 30/30——**它们不是真·修前**：当时
boot 的是已含修复的载荷（或未触发双关闭请求的 `np-save-loop`），因此不能作为对比证据。
真·修前必须跑夹具分支 `7810726`（本文件表格第一行）。

## 复现方法（可重跑）

```
git worktree add /home/user/work/gui4-npbefore tmp-np-before
cd /home/user/work/gui4-npbefore/kernel_v25 && sh build.sh iso
cd /home/user/work/gui4-npbefore && \
  G4_REPO=/home/user/work/gui4-npbefore G4_CMD="gui np-save-loop2" \
  G4_TAG=np-save2-BEFORE G4_PORT=4723 \
  sh tools/qemu_window.sh run gui-t15-before 6 -- \
  python3 -u /home/user/work/catos-os/artifacts/gui4-20261207/evidence/np_save_loop.py
```

夹具分支 `tmp-np-before` 仅作取证，主树保持在 `gui4-fix5-wip`；工作树用完可用
`git worktree remove /home/user/work/gui4-npbefore` 回收。
