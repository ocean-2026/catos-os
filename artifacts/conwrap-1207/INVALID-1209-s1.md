# 作废：12-09 00:45–00:47 的 s1 切片（e3 / vprobe）

## 事实
- 00:45 我以 `sh tools/qemu_window.sh run gates 10 -- sh tools/gate_all.sh ... --out .../s1` 起跑，
  wrapper 已记 `--- 12-09 00:45 gates ACQUIRED (budget 10min)`（本树 `artifacts/gate/QUEUE.md`）。
- 00:46 `tests/vprobe_regress.py` 起了裸 `qemu-system-i386`（PID 37472，`-monitor 127.0.0.1:4461`，
  `cwd=/home/user/work/catos-cjkwrap-fix`）。
- 00:47 我的外层命令被中断 → wrapper 进程消失、flock 随之释放，**但 vprobe 的 qemu 子进程没被回收** ⇒
  00:47 起与声卡线（`catos-audio`，qemu PID 37561）**同时在跑**，直到 00:50 我 `kill 37472` 才收敛。
- 后果：这段时间的**时序类**门禁（vprobe 分辨率/帧节奏、e3 计时）与声卡时序互相污染。

## 处置
- `s1/{e3.log,vprobe.log}` **不构成任何结论**，不得写进证据、不得参与 `--finalize`。
- 本轮 T-03 的门禁必须在 02:40 窗口内从零重跑（同 `--out` 换新目录 `s2/`），首行 sha 重新断言。
- 教训（硬规则）：外层命令被中断时，`timeout/flock` 只保证"锁被释放"，**不保证 qemu 子进程被回收**；
  故每次起 QEMU 都必须 `qemu_window.sh run conwrap <分钟> -- <cmd>`，且中断后要 `pgrep -af qemu-system`
  确认自己的子进程已死、只剩别人那一个。
