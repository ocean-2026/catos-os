# serial-1207 进度记录（T-2026-12-06-02）

- 00:54 开工，分支 `serial-1207`（基线 origin/main=1f86add）。
- 00:59 读码完成：COM1 写路径仅两条——`serial_log.c ser_putc`（轮询、guard 4000 丢字节）、`net.c com1_putc`（仅 boot net_init，忙等无 guard）。`con_set_gui_mode(1)` 只置标志，不清串口/不改 PIC/不写 0x3F8。全树 outb 端口枚举：0x3F8 仅上述两处，无第二条串口/调试con 别名。
- 01:00 加诊断计数器 `ser_dbg_calls/drop/txok/lsr`（BSS，nm 可解析，xp 直读），构建 kernel.pe + catos.iso 成功。
- 01:10 run1（带陈旧盘镜像）：盘内 `/etc/autostart` 自动进桌面；串口未静音，`GUI:frame` 持续到 n=3001、5926 字节；探针未读到计数器（未到交互阶段即超时退出）。证据 `run1.serial.log`。
- 01:21 run2（无盘，`gui notepad`，20 键 + Ctrl+S）：
  - 基线 calls=1274 drop=0 txok=1274 host=1501；
  - 后期 calls=2459 drop=0 txok=2459 host_prekill=2686 postkill=2753；
  - 增量 calls=1185 drop=0 txok=1185 host=+1252；`NP:save rc=0 dirty=1 len=20` 落盘；
  - 判据：B 被否（drop=0，无 THRE 超时）；C 被否（txok=1185 且宿主增长，kill flush 仅 67B）；A 被否（calls 增量>0，事件路径走到串口）。
  - 证据 `run2_summary.json` / `run2_transcript.txt` / `run2.serial.log`。
- 01:35 run3（`gui canvas` 150s 长稳压测，2s 一拍采样计数器+宿主大小）排队跑测中。

待办：run3 结果判读 → 根因/下一实验 → REPORT.md → commit（禁 push/merge）。
