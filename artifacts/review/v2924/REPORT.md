# CatOS v2.92.4 迭代报告（2026-12-23）—— 大内存实测 / 卡顿节拍 / 内存建议

- 交付 ISO：`artifacts/delivery/catos-v2.92.4.iso`，12,851,200 B，sha256 `e37ce2cd418f09872f6fe81e32b7d5d84b99a58ef68b82bd0a23da5620e91880`
- 载荷 `kernel_v25/build/kernel.bin` sha256 `ef10ca57666da4321e4008b74c722de1bab6283c183f8ff9115504a8d7079b52`（`verify_iso_payload.py` RESULT=MATCH，offset 10,725,376 / size 2,084,716）
- 版本：`CATOS_VERSION "2.92.4"`；基线 HEAD fd4d9d90（v2.92.3）。

## 1. 大内存实测（v2.92.3 基线 ISO，QEMU `-net none`，桌面空闲 8s 窗口）

探针 `tests/v2924_mem_matrix.py`；原始串口 `artifacts/review/v2924/mem-m*.serial.log`；汇总 `mem_matrix.json`。

| 分配 RAM | 到桌面 s | 空闲 fps | 帧均 ms | alloc_fail | deg | 堆 inuse | 可用帧 / 识别内存 |
|---|---|---|---|---|---|---|---|
| 32 MB | 13.52 | 22.43 | 23.15 | 374 | 1 | 4.36 MB | 1355 帧 / 5.3 MB（**降级不可用**） |
| 64 MB | 15.22 | 26.22 | 19.81 | 0 | 0 | 19.5 MB | 5545 帧 / 21.7 MB（**最小可行**） |
| 128 MB | 15.18 | 29.96 | 19.74 | 0 | 0 | 19.5 MB | 21929 帧 / 85.7 MB |
| 256 MB | 15.28 | 26.22 | 19.79 | 0 | 0 | 19.5 MB | 54697 帧 / 213.7 MB |
| 512 MB | 14.95 | 29.96 | 19.52 | 0 | 0 | 19.5 MB | 120235 帧 / 469.7 MB |
| 1024 MB | 15.20 | 29.95 | 20.01 | 0 | 0 | 19.5 MB | 251307 帧 / 981.7 MB |
| 2048 MB | 15.31 | 26.22 | 20.43 | 0 | 0 | 19.5 MB | 513451 帧 / 2005.6 MB |
| 4096 MB | — | — | — | — | — | — | 宿主物理/cgroup 4 GB，guest 无法分配（环境限制，非内核 bug） |

说明：
- 空闲 fps 在 8s 短窗口内有抖动（26.22 / 29.96 同档波动），帧均 19.5–20.4 ms 与上轮口径一致；判断"够不够"以 `deg=0 && alloc_fail=0` 为准，不看帧率数字。
- 2048 MB 串口：`GUI:shadow init free_frames=513451`、`SURF:stat … alloc_fail=0 surf=2 deg=0 heap=20443136`。

## 2. 内存管理代码审查（pmm / 页表 / 堆 / 32 位寻址）

审查 `kernel_v25/src/paging.c`、`kvheap.c`、`kernel.c`、`hw.c`、`mouse.c` 相关路径：

- **不存在"只认前 256 MB"的硬上限**：可用帧随 guest 内存线性增长（1 GB→约 1 GB，2 GB→约 2 GB），与上表一致。
- **32 位 PSE、未启用 PAE**：`cpu_paging_enable()` 只开 PSE（4 MB 大页），物理寻址上限 4 GiB；超过 4 GiB 的 RAM 不可达。
- 内存映射只取 multiboot `mem_lower/mem_upper`（flags bit1），**未遍历 mmap 表**（flags bit6）；PCI hole（约 3.5–4 GiB）以上的高区内存不枚举（既有 deferred 项，见问题清单）。
- 内核堆虚拟窗口固定 8192 页 ≈ 32 MiB（`kvheap.c` 窗口上限）；滚动回滚存档 `SB` 固定 8 MB（`render.c` 10000 行 × 列）；GUI shadow 1280×1024×3 = 3.75 MB；surface 池预算 8 MB。
- 32 MB 降级：物理帧被 `.text`/`.bss` 挤压，surface 分配失败、`deg=1`，任务栏/开始菜单/时钟不渲染；32/48 MB 不可用，**64 MB 为最小可行**。

本轮未改写内存管理器（风险高、既有 deferred），仅核实并落档上述上限与实测口径。

## 3. 卡顿：交互节拍优化（v2.92.4 代码改动）

改动：
- `src/mouse.c` + `include/mouse.h`：新增 `mouse_queue_depth()`（待处理事件环深度，单生产者 IRQ12 / 单消费者任务，环深读取最多漏 1，节拍判定安全）。
- `src/gui/chrome.c gui_idle_step()`：泵事件前采样 `mouse_queue_depth() > 0 || kb_key_pending()`；**键鼠排队期间帧门控由 3 tick 缩到 1 tick**（指针/点击/拖拽/打字更快上屏），**静止时仍按 3 tick 节流**，空闲 CPU 占用与旧版一致；未砍主题/功能，三主题与既有门禁不回归。

交互实测（`tests/v2924_interact.py`，idle 5s / active 8s 连续相对移动）：

| 镜像 | 空闲 fps | 空闲帧均 ms | 活动段 fps | 活动段帧均 ms |
|---|---|---|---|---|
| v2.92.3 基线 | 23.95 | 21.07 | 29.75 | 19.29 |
| v2.92.4 | 29.95 | 18.29 | 29.74 | 18.80 |

实测口径说明：合成相对移动落在空桌面、脏区有限，活动段帧速率两版均受 ~19 ms/帧的渲染吞吐与 30fps 既有节流限制，短窗口内未见活动帧率抬升；改动的价值在输入待处理时缩短门控延迟（最坏 30 ms→10 ms 量级），空闲吞吐与基线持平、无回归。空闲段帧均 21.07→18.29 ms 为短窗口抖动，不作为性能结论。

## 4. 给用户的运行内存建议

- **最低可行 64 MB**：`alloc_fail=0 / deg=0`，可进桌面、三主题可切；32 MB / 48 MB 降级（surface 失败、任务栏不画），不推荐。
- **推荐 128–256 MB**：surface 池 4 MB 余量充足，帧率与帧耗时稳定。
- **舒适 256 MB 及以上**：多开窗口/资源管理器/终端余量更好。
- **大内存支持**：内核为 32 位 PSE、无 PAE，**物理寻址上限 4 GiB**；4 GiB 以上内存不可用。实测 64 MB～2 GB 均可正常识别并进桌面；本环境宿主仅 4 GB，未能分配 4 GB guest 实测（属环境限制）。

## 5. 门禁 / 压测

### 门禁 g21（`tools/run_g21.sh`，OUT `artifacts/gate/g21`，ISO e37ce2cd… / 载荷 ef10ca57… 对齐）
- `logs verified = 21/21`，`log content = OK`，`pixel groups = all groups PASS`，**RESULT = GREEN**；install-boot 额外 GREEN（stepA/B/C PASS，`install-boot = GREEN`）。
- 分片：ce / pixel-a / pixel-b / pixel-c / e3-vprobe / small1 / stack1 / stack2 / audio-net / anim-login / install-boot 全部 rc=0。
- 明细：`artifacts/gate/g21/SUMMARY.txt`、`artifacts/gate/g21/runner.log`。
- 过程：环境两次重置杀掉后台 runner，按 `.ok-*` 标记断点续跑补齐；`build.log` 为本轮确定性构建（kernel.bin 哈希与门禁 booted payload 一致）。

### #243 压测（`tests/pf_repro_mouse.py`，terminal hscan 30s，3 轮）
- **触发率 0/3 = 0.0%**，3 轮均 `verdict=no-crash`（511 有效帧/轮），串口无 `VK:BAD`/`PANIC`/`CRASH`/`PF:KS`。
- 明细：`artifacts/review/v2924/pf/summary.md`、`summary.json`、`run-01..03/`。

## 6. 交付证据

- 新 ISO 256 MB 桌面截图：`artifacts/review/v2924/ui/new-256-desktop.png`（classic 深色，开始钮 + 时钟在位）。
- 各档内存串口 / 截图：`artifacts/review/v2924/mem-m*.{serial.log,desktop.png}`。
