# T-2026-12-06-02 独立复核（2026-12-07，零 QEMU）

复核者只看代码与已落盘证据；未起 QEMU。结论三档：**证实 / 证伪 / 缺证据**。

## V1 QA 报告的 serial_probe 数字（1501 / +431 / +396 / +34）

- **部分证实，部分缺证据。**
- 证实：`artifacts/nightshift/ser/serial.log` 实际 2362 B，尾部顺序确为
  `GUI:frame n=121 us=64` → `[CE] spawn pid=1 /bin/ocntools.ce`（`grep -c` 得 `GUI:frame n=121`=1、`[CE] spawn`=2）。
  即 GUI 接管后 COM1 仍在出字节，这部分**证实**。
- 缺证据：`tests/serial_probe.py` 里没有 1501/431/396/34 这些数字，也没有把每阶段增量写成断言或 json；
  `artifacts/nightshift/ser/` 只有 `serial.log` 与 `serial-notepad.log` 两个文件。
  报告的四个增量目前只有正文叙述，**缺可复算的原始探针输出**（缺：每阶段 `wc -c` 前后值或结果 json）。

## V2 第二轮 notepad 日志（2226 B / NP:save / n=271）

- **证实。** `artifacts/nightshift/ser/serial-notepad.log` 实测 **2226 B**；
  `NP:save` 出现 1 次、`SCROLL:note` 8 次、`GUI:frame` 10 次、`GUI:frame n=` 最大 **271**。
  与报告一致。

## V3 `compose.c:559-573` 只在首帧与每 30 帧打点

- **证实（行号需微调）。** 本分支实际是
  `compose.c:558 if (seq == 0) { … }`、`compose.c:565 } else if (seq % 30 == 0) { … }`，
  两条 `ser_write("GUI:frame …")` 在 559-563 与 566-570 内。报告写的 559-573 是整块范围，结论成立。

## V4 “GUI 事件循环内 0 个 ser_write 调用点”

- **证伪。** `gui_pump_input()`（`kernel_v25/src/gui/input.c:494`）内部就有串口写：
  `input.c:504` 起 hover 目标切换时 `ser_putc('#')`、`input.c:507-513` 逐祖先打 id、`input.c:521 ser_write("\n")`。
  `grep -c ser_write input.c` = 7；`gui/*.c` 合计 ser_write/ser_putc 命中 >1400 处。
  正确表述应为“GUI 不会**逐帧**写串口，事件写点稀疏”，而不是“0 个写点”。

## V5 `render.c` 的 `if (con_gui_owned) return;` 只丢 console 文本

- **证实（行号按分支校正）。** 本分支 `con_write_n()` 在 `render.c:815`，门在 `render.c:816`；
  `con_write_n` 全文没有任何 `ser_write/ser_putc` 调用（`grep` 为空），因此 GUI 期丢弃的只是 console 文本通路，
  不可能影响显式 `ser_write`。报告里的 `858` 不是本分支行号（属另一版本/分支），结论本身成立。

## 附：本方 4 轮对照（昨晚，`-serial file:`）

- `run2`：GUI 期增量 `calls=1185 drop=0 txok=1185`，同窗口宿主文件 `host_bytes=+1252`；
  `run4`（unix socket，无读者）：日志 **0 B**。
- 结论：内核把字节全部 `outb` 出去且 THRE 从未超时；除“无人读的 socket”外，宿主侧都收到了。
  与 V1/V2 同一结论：**串口没静音**。

## 总判

T-02 可以按“非 bug（可观测性缺口）”关闭：UART 与串口通道无故障；"~2KB 后静音"= boot 1501 B + GUI 初始化 ~400 B 的自然体积，
叠加 GUI 期写点稀疏。唯一需要修正的是 V4 的表述（不是 0 个写点，而是非逐帧、分布于事件处理）。
