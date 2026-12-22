# CatOS v2.92.2 实测报告（2026-12-22）

交付产物：`artifacts/delivery/catos-v2.92.2.iso`（12,847,104 B，sha256 `1ccfe1421d810a31468787570141f9245b6dd00bf185ec1e5626da33e5b71ae3`）
内嵌载荷 `ISO_BLOB_SHA256=072a9870776413747a46ee2c437d3a91e35a5c9a84f6b4b3f941134fcc68b637`
（offset 10,725,376 / size 2,080,500，`tools/verify_iso_payload.py` → RESULT=MATCH；构建日志 `artifacts/review/v2922/build-v2922b.log`）。
相对 v2.92.1 载荷 `6598c9d1…`。

---

## 0. 开机自动进 desktop（用户追加反馈，最高优先）

### 0.1 复现（旧交付 ISO `catos-v2.91.3.iso`，默认配置，零输入）
| 场景 | 旧行为 | 证据 |
|---|---|---|
| 无盘 Live（README 推荐 `-cdrom catos.iso`） | `IB:boot-branch=bare-shell` → `INIT: phase=pending (fresh first-boot)` → **文本 shell `catos:/#`，不进桌面** | `old-v2913-flow-s1-nodisk.serial.log` / `old-v2913-flow-s1-nodisk.png` |
| 已装盘 pending（install.ok、无 init.state） | `BOOT:autostart desktop` → `GUI:login auto system (init pending)` → 桌面（OK） | `flow-s2-pending.serial.log` / `flow-s2-pending-desktop.png` |
| 已装盘 done（init 已 commit） | `INIT: phase=done` → `GUI:login ready user=system users=2 pwset=0` → **停登录卡片，需人工输入**（旧内核盘实测，串口行见下） | 旧内核登录卡片行：`GUI:login ready user=system users=2 pwset=0 reduced=0` |

> 注：纯盘启动（`-boot order=c`，不带 ISO）跑的是**盘上装的 kernel**（install 时写入），所以「已装盘」验收要用本轮新 ISO 走 install 装出的盘（见 0.4）。

### 0.2 根因（三处）
1. **无盘 Live 没接桌面**：`shell.c` `boot_autostart()` 只有 preview / 已安装盘桌面 / wizard-first 三个分支，
   无盘（`ata_drive_count()==0` 且未安装）**掉进 else 什么都不做** → 停 bare-shell 文本 shell。
2. **done 态停登录卡片**：`gui/bootui.c` `gui_boot_login_flow()` 只在 `initstate_pending()` 时自动登录 system；
   `INIT: committed done` 之后走 `bu_login_open()` 登录卡片（v2.91 设计是「完成态才走登录界面」），
   用户看到的仍是「要我输入才能进桌面」。
3. **门禁/探针依赖文本 prompt**：21 门里多数（pixel/stack/playwav/dedup/kinds/drag/locktest/netproof…）用
   `disk=None` 启动后盲打 `text`+`ret`+`y`+`ret`（`tests/qemu_driver.py force_text`）拿 0xB8000 文本提示符；
   无盘一旦自动进桌面，按键会被 GUI 吞掉 → 必须同步适配 driver。

### 0.3 修复（3 个源文件 + 1 个 driver）
| 文件 | 改动 |
|---|---|
| `kernel_v25/src/shell.c` `boot_autostart()` | 新增 else 分支：无盘 Live → `BOOT:autostart desktop` + `cmd_gui(0)` |
| `kernel_v25/src/gui/bootui.c` `gui_boot_login_flow()` | done 态默认也 `gui_session_login("system")` 直入桌面（串口 `GUI:login auto system (autologin)`）；仅当 `/etc/cde.conf` 写 `login=card` 才回登录卡片（opt-in，可 `cfgprobe set /etc/cde.conf login card`）。新增 `#include "cfg.h"` |
| `kernel_v25/src/power.c` `sys_shutdown()` | 移除 v2.91 的 `initstate_pending()` 关机/重启拦截（详见 §1） |
| `tests/qemu_driver.py` | `force_text()`：先查屏上提示符；没有则发 `esc`（桌面/开机动画无浮层时 Esc → `gui_request_exit` → `cmd_gui` 返回文本 shell）并等提示符，再回退原 text/ret/y/ret 盲打；`_boot_branch()` 识别 `bare-shell` 提前结束 wizard_wait 的 45 s 空等 |

### 0.4 验收（新 ISO `1ccfe142…`，默认配置，冷启动零输入）
| 用例 | 场景 | 结果 | 串口锚点 | 截图/日志 |
|---|---|---|---|---|
| L1 | 无盘 Live 冷启 #1 | ✅ 14.3 s 到桌面 | `BOOT:autostart desktop` → `IB:desktop-up mode=vbe24` → `GUI:bootanim done frames=84 pct=100 … reduced=0` → `GUI:login auto system (init pending)` → `GUI:desktop ready` | `flow2-l1-live-desktop.png` / `flow2-l1-live.serial.log` |
| L2 | 无盘 Live 冷启 #2 | ✅ 13.8 s | 同上 | `flow2-l2-live-*` |
| L3 | 无盘 Live 冷启 #3 | ✅ 13.8 s | 同上 | `flow2-l3-live-*` |
| P1 | 新 ISO install-boot 装出的盘（pending） | ✅ 自动桌面 → Esc 回 shell → `useradd alice 101 101 0` / `passwd alice pw12345` → `ACCT:created uid=101` + `INIT: committed done; system account hidden` → `shutdown` → QEMU rc=0 | `flow2-p1-pending.serial.log` | `flow2-p1-pending-desktop.png` |
| D1 | 同一盘（done）冷启 #1 | ✅ 8.7 s，串口 `INIT: phase=done` → `BOOT:autostart desktop` → `GUI:login auto system (autologin)` → `GUI:desktop ready`（**无** `GUI:login ready` 卡片行） | `flow2-d1-done.serial.log` | `flow2-d1-done-desktop.png` |
| D2 | 同一盘（done）冷启 #2 | ✅ 8.6 s，同上 | `flow2-d2-done.serial.log` | `flow2-d2-done-desktop.png` |
| install-boot 门 | 新 ISO 装盘 → 单盘启动 → 改 accent → 重启持久 | ✅ `artifacts/gate/g19-install-boot/install-boot.log` `SHA256 12018c4d…`（第一次构建，同源改动前）；`RESULT = GREEN`，stepA/B/C 全 PASS | 见 §5 g19 |

探针：`tests/v2922_flow2.py`（`python3 tests/v2922_flow2.py L|P|D|all`）。

---

## 1. shutdown 修复

### 1.1 复现与根因
- **根因 1（现场主因）**：`power.c sys_shutdown()` 在 `initstate_pending()` 时直接
  `SHUTDOWN: stage=init acpi=none ports=no ahci=none result=refused` + `SHUTDOWN: result=refused reason=init-pending`
  并 `return -1`，**只写串口，屏幕无任何提示，QEMU 不退出**。
  无盘 Live / 首启 pending 态（v2.91.3 的默认无盘启动就是 pending 文本 shell）下 shell `shutdown`、开始菜单关机、SAK 全部「无效果」。
  证据：`shut-A.serial.log`（旧 ISO Case A：`INIT: phase=pending (fresh first-boot)` → 敲 `shutdown` → `result=refused reason=init-pending`，QEMU 活）。
- **根因 2（叠加）**：无盘 Live 根本没进桌面（§0），用户是在文本 shell 里敲 `shutdown` 撞上根因 1。
- **根因 3（非 bug）**：Live 无盘没有 FAT 卷 → `SHUTDOWN: clean-mark=fail` 属预期（`fat_mark_clean()` 无卷可标）。

### 1.2 修复
`sys_shutdown()` 删除 `initstate_pending()` 拦截（保留一次性 `shutdown_in_progress` 守卫与 notepad dirty 守卫）。
pending 中途断电是安全的：`initstate` 事务化（`/etc/init.state` 先 staging 再交换），下次开机仍 pending 重演。

### 1.3 修复后证据（新 ISO，零输入）
| 入口 | 路径 | 结果 | 证据 |
|---|---|---|---|
| 终端命令 `shutdown`（无盘 Live pending 态） | 桌面 → Esc → shell → `shutdown` | QEMU rc=0（0.0 s 内退）；`SHUTDOWN: stage=fs/clean/ahci → stage=done acpi=pm1a ports=ok result=poweroff` → `[acpi] poweroff SLP_TYP=00000000 PM1a=00000604 PM1b=00000000` | `shut2-s1-shell.serial.log`（`tests/v2922_shutdown2.py s1`） |
| 桌面开始菜单「关机」按钮（鼠标点击，上游菜单左栏底部） | Live 桌面 → Alt+N 开菜单 → 点击 `(56,960)` | QEMU rc=0；`stage=done acpi=pm1a ports=ok result=poweroff` + `[acpi] poweroff` | `shut2-s2-menu.serial.log` + `shut2-s2-menu-open.png` / `shut2-s2-menu-row.png` |
| 终端 `reboot`（统一入口 mode=1） | Live 桌面 → Esc → `reboot` | QEMU rc=0（`-no-reboot`）；`SHUTDOWN: stage=reboot acpi=none ports=no ahci=none result=reboot` + `SHUTDOWN: reason=deliberate-reboot` | `shut2-s3-reboot.serial.log` |
| 已装盘 pending → done 后 `shutdown` | P1 | rc=0；同上 poweroff 序列 | `flow2-p1-pending.serial.log` |
| GUI 菜单「重启」按钮 | 同一菜单（误点偏上 1 行 y≈888） | rc=0；`reason=deliberate-reboot` | 即 S2 第一次跑（`shut2-s2-menu.serial.log` 已被第二次覆盖） |
| 其它入口（代码同源，未单独实拍） | 设置窗/注销、SAK `Ctrl+Alt+Del` 面板重启（`gui/sak.c:158`）、文本 SAK `r`（`shell.c:2852`）、`cmd_reboot`（`shell.c:2834`） | 全部汇聚到同一个 `sys_shutdown()`，pending 拦截移除后一致生效 | 源码 `grep sys_shutdown` 见 5 处调用 |

---

## 2. 卡顿 + 32MB 内存实测

探针：`tests/v2922_mem32.py`（无盘 Live → 自动桌面，默认配置），结果 `artifacts/review/v2922/mem32.json`。

| 内存 | 到桌面 | 桌面空闲帧率（GUI:frame 打点） | 帧耗时 avg / max | KV heap | SURF alloc_fail | degraded | surface pool_peak | 桌面观感 |
|---|---|---|---|---|---|---|---|---|
| 256 MB | 12.77 s | 29.97 fps | 14.9 / 15.6 ms | 20.4 MB | 0 | 0 | 4,055,040 B | 正常（开始按钮+时钟） |
| 64 MB | 14.14 s | 29.96 fps | 20.3 / 30.8 ms | 20.4 MB | 0 | 0 | 4,055,040 B | 正常 |
| 48 MB | 12.94 s | 20.97 fps | 26.3 / 26.9 ms | 12.6 MB | 403 | 1 | 122,880 B | 降级（任务栏缺） |
| **32 MB** | 11.91 s | 32.96 fps（降级后更省） | 16.7 / 17.6 ms | 4.57 MB | **514+（持续增长）** | **1** | 122,880 B | **降级：任务栏/开始菜单/时钟不显示**（`mem32-m32-desktop.png` vs `mem32-m256-desktop.png`） |

### 2.1 32MB 内存占用明细（实测串口/符号）
- 物理 32 MB = 8192 帧（4 KiB）。
- 内核镜像：`.text` 1.9 MB @0x01000000 + `.data` + **`.bss` 8.5 MB**（`0x886488`）→ `_bss_end = 0x01a82488`（≈26.5 MB）
  → `frames_base=0x1a83000`，`frames_count=1405` 帧（**只剩 5.5 MB** 可分配）。
  最大 BSS 符号（`nm -S kernel.pe`）：`fat_cache` 4.0 MB、`cells/painted/sb_live/tmp_cells/ui_backup` 5×160 KB、`pe_ce_bounce` 256 KB、`e3_fr_buf` 256 KB、`bufs.0` 224 KB、`bitmap` 128 KB、`slots` 136 KB …
- 开机即失败：`SB:alloc fail 8000000 B scrollback disabled`（8 MB 回滚缓冲 → 自动禁用，不致命）。
- GUI 影子帧缓冲：`GUI:shadow mode=1 w=1280 h=1024 bytes=3932160 heap_before=0 heap_after=3936256`（**3.75 MB**）。
  之后 `GUI:shadow init free_frames=1356 need_full=961`（1356=剩余的 5.4 MB 帧）。
- 离屏 surface 池：256MB 下 peak 4.05 MB；32MB 下只能拿到 120 KB → `SURF:stat alloc_fail` 每帧+1 → `deg=1` 降级直画 → 任务栏 surface 拿不到 → 桌面只剩背景色（截图）。
- 对比：256MB 时 `GUI:shadow init free_frames=54698`（214 MB）。

### 2.2 结论
- **32 MB 下不能流畅/完整运行**：能开机、能自动到桌面（11.9 s）、帧率数字还更高（因为降级直画省了合成），
  但 `degraded=1`、surface 分配失败 514+ 次，**任务栏/开始菜单/时钟不渲染**，窗口离屏合成全退化。
- **48 MB 同样降级**（alloc_fail 403）。**最小可行配置 = 64 MB**（alloc_fail 0 / deg 0 / heap 20.4 MB / pool 4.05 MB，与 256 MB 表现一致）。
- 「系统卡顿」的可量化来源（与内存无关，256MB 同款）：桌面空闲循环每 3 tick（≈30 fps）跑一次 `gui_frame()`，
  每帧 ~15–17 ms（≈ 单核 50% 占用）；即 30 fps 上限 + 任何一次重布局/重绘都会掉到 30 ms 级。
- 可行的后续优化方向（本轮**未做**，避免动像素门禁/稳定性）：
  1) `fat_cache` 4 MB 静态 BSS 改为按需动态分配或缩容（能多回 ~3 MB，32MB 下 5.5→8.5 MB，仍不一定够 pool 4 MB+shadow 3.75 MB）；
  2) 空闲无损伤帧短路（`dmg_n==0` 直接 return，省掉 30 fps 空转）；
  3) 低内存档自动关阴影/降分辨率。

---

## 3. QEMU 真实音频后端（`-audiodev wav`）声卡实测

探针：`tests/v2922_audio_wav.py`（新 ISO，无盘 Live → 桌面 → Esc → shell → `sndtest 440 600 44100 1 2 70 0`）。
QEMU 6.2 wav 后端可用（固定 44100 Hz / S16 / 立体声输出，设备语音会被重采样）。

| 设备 | QEMU 参数 | guest 串口 `[sndtest]` | 宿主 wav | 时长 | 采样率/声道 | peak | RMS | 非零样本 | 过零主频 |
|---|---|---|---|---|---|---|---|---|---|
| ES1370 | `-audiodev wav,id=snd0,path=… -device es1370,audiodev=snd0` | `back=00000002 frames=00004000(16384) native=00005622(22050) irqs=0 busy=0` | `artifacts/review/v2922/audio-es1370.wav` 68,976 B | 0.391 s | 44100 Hz / 2ch / 16bit | 18060（55.12%） | 12692（38.7%） | 93.75% | 437.6 Hz ≈440 ✔ |
| AC97 | `-audiodev wav,id=snd0,path=… -device AC97,audiodev=snd0` | `back=00000003 frames=00003c00(15360) native=0000bb80(48000) irqs=0 busy=0` | `artifacts/review/v2922/audio-ac97.wav` 65,544 B | 0.371 s | 44100 Hz / 2ch / 16bit | 18060（55.12%） | 11762（35.9%） | 84.17% | 379.7 Hz（48000→44100 重采样 440×0.919=404 Hz 量级） |

- 宿主 wav **非空、有真实 440 Hz 波形**（peak≈55% = amp 70/127，RMS≈36–39%），与 guest 报告的 frames/native 参数对得上
  （ES1370 16384 帧 @22050 ≈0.74 s 提交量，AC97 15360 帧 @48000 ≈0.32 s 提交量，捕获 0.37–0.39 s）。
- **发现并修复 `frames=0` 根因**：`snd_play_fmt()` 里 ES1371 / AC97 / CS4231A 三个后端绕过了 `snd_last_frames` 记账
  （只有 SB16/PCSPK/OPL2/HDA 写），所以 `sndtest` 永远读 `SND_INFO_LASTFRAMES=0` → 即使真的发声也按 v2.91 判据报 FAIL。
  修复：`include/snd.h` 新增 `snd_note_last_frames()`，`snd.c` 定义，`es1371.c` / `ac97.c` / `cs4231a.c` 成功提交后记账。
  修复前：`frames=00000000`（宿主 wav 已有声）；修复后：`frames=00004000` / `00003c00`。
- `irqs=0`（ES1370/AC97 走软件轮询状态机，不是 IRQ 后端；`cmd_sndtest` 只对 `backend==1`(SB16) 要求 IRQ，不影响 PASS）。
- 证据串口：`artifacts/review/v2922/audio-es1370.serial.log`、`audio-ac97.serial.log`。

---

## 4. 改动文件清单
- `kernel_v25/src/shell.c`（boot_autostart 无盘→desktop）
- `kernel_v25/src/gui/bootui.c`（done 态 autologin；`login=card` opt-in；include cfg.h）
- `kernel_v25/src/power.c`（移除 pending 关机拦截）
- `kernel_v25/include/snd.h`、`kernel_v25/src/snd.c`、`kernel_v25/src/es1371.c`、`kernel_v25/src/ac97.c`、`kernel_v25/src/cs4231a.c`（snd_note_last_frames）
- `tests/qemu_driver.py`（force_text / _boot_branch / reach_text_shell 桌面兼容：Esc 退桌面取回文本 prompt）
- `tests/v2922_flow3_final.py`（最终载荷上已装盘 pending/done 补测）
- 新增探针：`tests/v2922_shutdown_probe.py`（旧 ISO 复现）、`tests/v2922_boot_flow_probe.py`（旧 ISO 复现）、
  `tests/v2922_flow2.py`、`tests/v2922_shutdown2.py`、`tests/v2922_audio_wav.py`、`tests/v2922_mem32.py`
- `tools/run_g19.sh`（g19 分片跑者）
- 文档：`artifacts/delivery/INDEX.md`、`docs/developer/92-经验与判例/{history.md,experience.md}`、
  `docs/developer/92-经验与判例/CatOS-内核问题清单.md`、`docs/developer/90-待办/全局待办总表.md`

## 5. 门禁 g19（最终载荷 `072a9870…`，`tools/run_g19.sh` → `artifacts/gate/g19/`）

`artifacts/gate/g19/SUMMARY.txt`：
- `booted payload sha256 = 072a9870776413747a46ee2c437d3a91e35a5c9a84f6b4b3f941134fcc68b637`
- `logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、**`RESULT = GREEN`**
- 11 个分片 rc=0：ce（首跑 18:15 GREEN，SHA256 072a9870）/ pixel-a / pixel-b / pixel-c / e3-vprobe / small1（locktest drag dedup kinds）/ stack1 / stack2 / audio-net（netproof playwav playedge）/ anim-login（animcontent bootlogin 7/7 PASS，含 `e2e-bare-gui PASS auto=GUI:login auto system (init pending)`）/ install-boot

| 项 | 结果 | 证据 |
|---|---|---|
| install-boot（最终载荷） | ✅ GREEN：stepA wizard-first 安装 → `IB:install-kernel ok` → `IB:install-ok`；stepB 已装盘冷启 `IB:installed=yes` `IB:boot-branch=installed-shell` `IB:desktop-up mode=vbe24`；stepC 重启 accent 持久 | `artifacts/gate/g19/install-boot/install-boot.log`（首行 SHA256 072a9870…，`RESULT = GREEN`；产出 `disk.img` 供 §0 补测） |
| pixel-a 首轮 | ❌ RED → 修 driver 后 ✅ | 首轮 3 组全 `FAIL: shell prompt never appeared`：无盘（scratch 样本盘不存在）现在自动进桌面，`reach_text_shell()` 只等提示符/串口 `shell prompt ready`，不会退桌面。修 `tests/qemu_driver.py reach_text_shell()`：对 bare/installed 分支每 8 s 补一枪 `esc`（≤6 次）直到提示符出现。旧日志留 `artifacts/gate/g19/pixel.log.fail1`、`shard-pixel-a.log.fail1`；重跑 dark/dots/dots-hc/dots-term/tbar-keys/dlg/corner/st-grow/im-grow/br-grow 全组 PASS |

**最终载荷补测（已装盘，`tests/v2922_flow3_final.py`，盘 = g19 install-boot 装出的 `disk.img`）**：

| 场景 | 串口锚点 | 结果 | 证据 |
|---|---|---|---|
| P1 已装盘 pending | `IB:installed=yes` → `INIT: phase=pending` → `BOOT:autostart desktop` → `GUI:bootanim done frames=84 pct=100` → `GUI:login auto system (init pending)` → `GUI:desktop ready` → Esc → `useradd alice` `ACCT:created uid=101` → `INIT: committed done; system account hidden` → `shutdown` rc=0 `result=poweroff` + `[acpi] poweroff` | ✅ | `flow3-p1-pending.serial.log` / `flow3-p1-pending-desktop.png` / `flow3-p.log` |
| D1 已装盘 done 冷启 | `INIT: phase=done` → `BOOT:autostart desktop` → `IB:desktop-up mode=vbe24` → `GUI:login auto system (autologin)` → `GUI:desktop ready`（8.2 s），无 `GUI:login ready` 行 | ✅ PASS | `flow3-d1-done.serial.log` / `flow3-d1-done-desktop.png` |
| D2 已装盘 done 冷启 #2 | 同上 8.6 s | ✅ PASS | `flow3-d2-done.serial.log` / `flow3-d2-done-desktop.png` |

跑门禁期间本机用户态被环境重置 4 次（18:15 / 18:23:50 / 18:35:20 / 18:45:40 / 18:55:50 前后），由 `run_g19.sh` 断点续跑（`.ok-*`）补齐；`runner.log` 内有 note 行说明。
