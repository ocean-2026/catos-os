# 回复要点 2026-12-07 HDA 内核播放驱动（feat/audio-hda）

## 交付
- 新增 `kernel_v25/src/hda.c`、`kernel_v25/include/hda.h`：Intel HDA 播放驱动。
- `kernel_v25/build.sh` 两处清单各加一行（`src/hda.c` / `build/hda.o`），未改其它既有文件。
- `tests/hda_pack_selftest.c`：宿主 gcc 自测 verb 打包 / 格式字 / BDL 偏移 / DMA 几何 / tag / 音量步长，RC=0。
- `docs/audio/hda-notes.md`：verb 序列、寄存器偏移、codec/widget 静态枚举结果、QEMU 侧未验证项清单。

## 门禁证据
- `sh build.sh kernel` 通过，产物 `build/kernel.bin` / `kernel.pe`。
- `check_link_layout.py --strict` RC=0（syscall 路径表在 arena 窗口之下）。
- hda.c 按内核 CFLAGS 单编无警告；hda 符号已进 kernel.pe。

## 关键结论（源验证，QEMU v6.2.0 源码）
- 设备 8086:2668 / 8086:293E；BAR0 内存 16 KiB；OUT0=sd4，流基址 0x100。
- 格式字 48k/16b/2ch = `0x11`（简报写的 `0x02` 按 QEMU parse_fmt 会解成 S8/3ch，已在 notes §3.4 说明差异）。
- 完成判定：BDL IOC → INTSTS 流位 + SD_STS BCIS；兜底 LPIB/CBL、FIFO/DESC 错误位、100Hz tick 有界超时。
- DMA 窗口 0x580000，CORB/RIRB/BDL/双 16KiB 缓冲，不跨 64KiB 边界。

## 未验证（禁止假完成）
- 未起 QEMU（独占窗口归主代理 21:00–01:00）；寄存器实读、中断投递链路、真实 codec 路由、FFT 音质指标均待抓 `/tmp/cap.wav` 验收。
- 未实现：采集、pin 协商、8bit/单声道/44.1k/96k、position buffer。

## 特殊说明
- 时间：约 25 分钟；未 push（22:00–06:00 只 commit）。
- 待主代理：snd.c 门面接入 hda_probe/init/start；独占窗口抓 wav 做 FFT 验收。
