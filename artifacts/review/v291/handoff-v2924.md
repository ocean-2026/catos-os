# v2.92.4 交接（handoff）—— CatOS 卡顿 / 内存实测迭代

> 状态：进行中（本文件随进度刷新；预算耗尽时按此接手）。
> 基线：HEAD fd4d9d90（v2.92.3），`artifacts/delivery/catos-v2.92.3.iso` sha256
> `e86ec6270141376304b0be215c69f483eb2b1c2a7a13f5767435b4173d641149`。

## 本轮已完成

- 内存矩阵实测（v2.92.3 ISO，QEMU `-net none`，桌面空闲 8s 窗口；探针
  `tests/v2924_mem_matrix.py`，原始串口 `artifacts/review/v2924/mem-m*.serial.log`，
  汇总 `mem_matrix.json`）：

  | 分配 RAM | 到桌面 s | 空闲 fps | 帧均 ms | alloc_fail | deg | 堆 inuse | 可用帧（识别内存） |
  |---|---|---|---|---|---|---|---|
  | 32 MB | 13.52 | 22.43 | 23.15 | 374 | 1 | 4.57 MB | 1355（5.3 MB） |
  | 64 MB | 15.22 | 26.22 | 19.81 | 0 | 0 | 20.44 MB | 5545（21.7 MB） |
  | 128 MB | 15.18 | 29.96 | 19.74 | 0 | 0 | 20.44 MB | 21929（85.7 MB） |
  | 256 MB | 14.99 | 29.96 | 20.02 | 0 | 0 | 20.44 MB | 54697（213.7 MB） |
  | 512 MB | 14.95 | 29.96 | 19.52 | 0 | 0 | 20.44 MB | 120235（469.7 MB） |
  | 1024 MB | 15.20 | 29.95 | 20.01 | 0 | 0 | 20.44 MB | 251307（981.7 MB） |
  | 2048 MB | 15.31 | 26.22 | 20.43 | 0 | 0 | 20.44 MB | 513451（2005.6 MB） |
  | 4096 MB | — | — | — | — | — | — | 宿主 cgroup/物理 4 GB，guest 无法分配（环境限制，非内核 bug） |

- 内存管理代码审查结论（`paging.c` / `kvheap.c` / `kernel.c` / `hw.c`）：
  - 不存在"只认前 256 MB"的硬上限：可用帧随 guest 内存线性增长（1 GB→约 1 GB，
    2 GB→约 2 GB）。
  - 32 位 PSE 内核、**未启用 PAE**，物理寻址上限 4 GiB；超过 4 GiB 的 RAM 不可达。
  - 内存映射只取 multiboot `mem_lower/mem_upper`（flags bit1），未遍历 mmap 表
    （flags bit6）；PCI hole 以上的高区内存不枚举（既有 deferred 项）。
  - 内核堆虚拟窗口固定 8192 页 ≈ 32 MiB；滚动回滚存档 `SB` 8 MB 是固定大头；
    GUI shadow 1280×1024×3 = 3.75 MB；surface 池预算 8 MB。
  - 32 MB 降级（surface 分配失败、deg=1、任务栏不画）；**64 MB 为最小可行**。

- 代码改动（已编译、已打包 ISO）：
  - `kernel_v25/include/catos_version.h`：`2.92.3` → `2.92.4`。
  - `kernel_v25/src/mouse.c` + `include/mouse.h`：新增 `mouse_queue_depth()`
    （待处理事件环深度，供 GUI 空闲循环做交互节拍判定）。
  - `kernel_v25/src/gui/chrome.c` `gui_idle_step()`：泵事件前采样 `mouse_queue_depth()`
    / `kb_key_pending()`；**键鼠排队期间帧门控缩到 1 tick（约 100 Hz），静止时仍按
    3 tick 节流（约 30 Hz）**。空闲 CPU 占用与旧版一致；未砍主题/功能；三主题与既有
    门禁不得回归。
  - 实测：新 ISO 256 MB 到桌面 15.28 s，空闲 26.22 fps / 19.79 ms，alloc_fail 0。

- 产物：
  - `artifacts/delivery/catos-v2.92.4.iso`（sha256 `e37ce2cd418f09872f6fe81e32b7d5d84b99a58ef68b82bd0a23da5620e91880`）
  - `kernel_v25/build/kernel.bin` sha256 `ef10ca57666da4321e4008b74c722de1bab6283c183f8ff9115504a8d7079b52`
  - `verify_iso_payload.py` RESULT=MATCH（offset 10,725,376）。

## 进行中 / 未完成

- 全量门禁 g21（`tools/run_g21.sh`，OUT `artifacts/gate/g21`）：
  已 .ok：ce / pixel-a / pixel-b / pixel-c / e3-vprobe / small1；
  进行中/未完成：stack1 / stack2 / audio-net / anim-login / install-boot。
  注意：环境曾在 14:20 左右被重置，杀掉 g21 根进程；脚本按 `.ok-*` 标记断点续跑，
  直接重跑 `sh tools/run_g21.sh` 即可跳过已完成分片。
- `#243` 压测：`tests/pf_repro_mouse.py`，至少 2–3 轮（`--runs 3`，terminal hscan
  30s，`-net none`），按 verdict 判 no-crash；明细落 `artifacts/review/v2924/pf/`。
- 交互延迟前后对比：探针 `tests/v2924_interact.py`（idle 段 vs 活动段帧率/帧均 us）；
  需分别对 v2.92.3 ISO 与 v2.92.4 ISO 各跑一轮（`--iso` / `V2924_INTERACT_ISO`）。
- 文档回填：两份 `CatOS-内核问题清单.md`、`history.md`、`experience.md`、
  `docs/developer/90-待办/全局待办总表.md`、`artifacts/delivery/INDEX.md`。
- 备份压缩归档；只 add 相关源文件/文档，**禁止** add：
  `artifacts/lock-1212/serial-locktest.txt`、`artifacts/net-proof-1214/GATES.md`、
  `artifacts/nightshift/r17/*.png`、`artifacts/play-wav/capture.wav`、
  untracked `artifacts/pf-repro-*/`。
- commit + push origin/main。

## 下一步第一条命令

```sh
cd /home/user/Doubao/chats/38453665424926722/CatOs
export PATH=/home/user/bin:$PATH
sh tools/run_g21.sh    # 断点续跑，跳过 .ok-* 分片；看 artifacts/gate/g21/SUMMARY.txt
```

## 环境约束

- QEMU：`/home/user/qemu-root/usr/bin/qemu-system-i386`（PATH 也可经
  `/home/user/bin` 解析）；租约 `tools/qemu_lease.sh status|acquire <owner> <mins>|release <owner>`，用完 release。
- CFLAGS 不得加 `-fstack-protector-all`。
- Windows 同步由 MainAgent 做，不要碰。
- 回复中不得出现内部 open_id / user_id / 消息 ID。
