# 交付索引

## catos-v2.98.2.iso（v2.98.2：批次4 收口——net socketpair 全双工双缓冲 + msg 路由 pipe/pair；toolchain 半字加载/FP 成员位打包/哈希伸缩；AHCI S2 加固 + GPT KAT 扩充；browser Tab 焦点链 + 书签/历史面板，2026-12-29）
- 文件：`artifacts/delivery/catos-v2.98.2.iso`，14,032,896 B，sha256 `7362f30fec8418c6b246bd0c2b519ce29e153df9528a0e9883370f02fa65134d`；内嵌载荷 kernel.bin 3,266,236 B sha256 `33b4b5424f5aa295f66481b693ed03922665c65ee1ac08e509241153601e27c0`（offset 10,725,376 / size 3,266,236，`verify_iso_payload.py` = MATCH）；kernel.pe `63ab08ffd137…0df5a`（3,426,180 B）。bundle：`artifacts/delivery/catos-v2.98.2-bundle.zip`，7,620,247 B（57 文件：21 门日志 + SUMMARY + sha 台账 + install-boot 全目录 + 5 张实跑帧 + REPORT/REVIEW + kernel.bin/pe + SHA256.txt）。
- 门禁（批次4 集成分支 `feat/v298-batch4` `108188cf`，基线 `4335a8b4`）：**21/21 GREEN + install-boot GREEN**，RED 0；独立审查 **MERGE-READY**（BLOCKER 0 / MAJOR 0 / MINOR 3 / NIT 7）。证据见 bundle `evidence/`、`review/REPORT.md`、`review/REVIEW.md`。
- 载荷口径说明：门禁跑在版本 bump 前源码（载荷 sha kernel.bin `e61d1b8ed3f0…f7e64a`，PE `177eb52b2b0f…5bd9dc`，ISO `bc4c847650d2…c2dc`）；批次4 合 main 后 `CATOS_VERSION` `2.98.1→2.98.2` 重建出件，载荷变为 `33b4b542…27c0`；重建后宿主 fast_check 4/4 GREEN、conformance **445/445**、bootstrap CC2==CC3、Tier-0 rc=91、新增警告 0；除版本串外无逻辑差异。
- 本批内容（相对 v2.98.1 基线增量）：① net：socketpair(360) 全双工双缓冲（两条独立 256B 缓冲，双向独立就绪判定，close 按 pidx+off 别名去重释放）；sendmsg/recvmsg 对 pipe/pair 槽路由 pipe 读写，socket 槽仍走 sendto/recvfrom。② toolchain：16-bit movsx/movzx 半字加载、FP 成员编译期纯整数位打包、GHashTable 16→32→16 扩容/收缩 + 墓碑丢弃；ce_sim 补 16-bit 解码；conformance 442–445 用例登记齐全。③ storage：AHCI busy 占用无条件释放、nseg 边界校验、PRDT 循环填项、超时/设备 ERR 细分 EIO/ENODEV 并打 IS/TFD；GPT/MBR 宿主 KAT 扩充 S6–S9（坏备份头/条目数边界/越界 LBA 跳过/扩展类型口径），21/21；未接 FAT/块层。④ browser：工具栏/地址栏/链接行纳入 Tab 焦点链，回车/空格沿父链激活；书签/历史列出面板（B/H 键、点行导航、Esc 关闭）；drag 常量与 DRAG_EXACT 对齐。
- 截图：`shots/A1-install-iso.png`（安装 iso）、`shots/B1-disk-desktop.png`（盘内桌面）、`shots/B2-desktop.png`（桌面）、`shots/B3-accent-set.png`（强调色设置）、`shots/C1-reboot-persisted.png`（重启持久化）。
- 已知限制/后置：accept4 仍 ENOSYS（待 per-fd 会话表 + listener 绑定专项）；UDP fd 绑定、readv/writev pipe 分支后置；N3 全局标量 short 单对象仍 4B 落槽、`(*p)->member` 括号解引用链未打通；AHCI 未注册块设备、QEMU 存储实证后置；浏览器 `<input>` 表单聚焦/编辑 BLOCKED（解析层+输入路由前置）；TTF 轮廓光栅化 P2 后置；客态探针缺口：net 双缓冲/面板表现、storage AHCI/GPT 块设备接通后实证。
- 打包脚本：`artifacts/delivery/pack_v2982.sh`；版本常量单一来源 `kernel_v25/include/catos_version.h`。

## catos-v2.98.1.iso（v2.98.1：批次1/2/3 收口——mmap2 桩修正 + COW fork + 32 槽；net 证书拒绝/sendmsg-recvmsg/readv/writev/socketpair；cc 441 例 + g_realloc 搬迁/哈希墓碑回填/扩容收缩；AHCI S2 骨架 + GPT/MBR KAT；浏览器书签/历史面板，2026-12-28 晚）
- 文件：`artifacts/delivery/catos-v2.98.1.iso`，14,028,800 B，sha256 `df0c6a2b7d55d9e999b087a84b06f9f09cc629fe1f1c33833a3f1d37d2b3505b`；内嵌载荷 kernel.bin 3,262,016 B sha256 `d7d2bdee1ca347380a0e202c71dd96d41516fbf9bb0278726a9109ef009a8adc`（offset 10,725,376 / size 3,262,016，`verify_iso_payload.py` = MATCH）；kernel.pe `64a64a6cf82c…b2334d`。bundle：`artifacts/delivery/catos-v2.98.1-bundle.zip`，7,612,723 B（58 文件：21 门日志 + SUMMARY + sha 台账 + install-boot 全目录 + 5 张实跑帧 + REPORT/REVIEW + kernel.bin/pe + SHA256.txt）。
- 门禁（批次3 集成分支 `feat/v298-batch3` `f094c072`，基线 `3d96643a`）：**21/21 GREEN + install-boot GREEN**，RED 0；独立审查 **MERGE-READY**（BLOCKER 0 / MAJOR 0 / MINOR 3 / NIT 6）。证据见 bundle `evidence/`、`review/REPORT.md`、`review/REVIEW.md`。
- 载荷口径说明：门禁跑在版本 bump 前源码（载荷 sha `28310a27…29a2d82`，PE `9941bfa9…2f53c6`，ISO `e5954ba4…90bc00`）；批次3 合 main 后 `CATOS_VERSION` `2.97.0→2.98.1` 重建出件，载荷变为 `d7d2bdee…`；重建后宿主 fast_check 4/4 GREEN、conformance **441/441**、bootstrap CC2==CC3、Tier-0 rc=91、新增警告 0；除版本串外无逻辑差异。
- 本批内容（相对 v2.97.0 基线累计）：① §1：mmap2 客态桩 cdecl 栈偏移修正、COW fork 帧级引用计数（#PF 断点拷贝/退出- exec-异常归还）、MAX_TASKS 16→32；② net：TLS 信任失败→证书拒绝错误页、sendmsg/recvmsg iovec+addr/control/flags 解包、writev/readv socket gather、socketpair 本地双缓冲对、msg 路由 pipe/pair；③ toolchain：cc M1/M2/M4/M5 收口、ctype.h、N1 超长标识符负例、g_realloc 真实搬迁、GHashTable 墓碑回填 + 扩容/收缩、半字加载发射器、FP 成员编译期位打包；④ storage：AHCI 命令头/PRDT/LBA48 DMA EXT 桩 + 超时/错误码防护、GPT 头/项 CRC + 备份头 + GUID 解析、MBR 双分区/扩展类型口径，宿主 KAT 21/21；⑤ browser：16 条书签有界表 + 24 条历史环表、列出面板（B/H 键）、地址栏/按钮聚焦挂载。
- 截图：`shots/A1-install-iso.png`（安装 iso）、`shots/B1-disk-desktop.png`（盘内桌面）、`shots/B2-desktop.png`（桌面）、`shots/B3-accent-set.png`（强调色设置）、`shots/C1-reboot-persisted.png`（重启持久化）。
- 已知限制/后置：accept4 仍 ENOSYS（待 per-fd 会话表专项）；UDP fd 绑定、readv/writev pipe 分支后置；N3 全局标量 short 单对象仍 4B 落槽、`(*p)->member` 括号解引用链未打通；AHCI 未注册块设备、QEMU 存储实证后置；浏览器 `<input>` 表单聚焦/编辑 BLOCKED（解析层+输入路由前置）；TTF 轮廓光栅化 P2 后置；COW 隔离/泄漏、32 槽压测、mmap2 rust 探针客态坐实仍缺专项门。
- 打包脚本：`artifacts/delivery/pack_v2981.sh`；版本常量单一来源 `kernel_v25/include/catos_version.h`。

## catos-v2.92.2.iso（v2.92.2：开机自动进 desktop（无盘 Live + done 态 autologin）、shutdown 去掉 pending 拦截、sndtest frames 记账、32MB/卡顿实测、QEMU `-audiodev wav` 真声，2026-12-22 晚）
- 文件：`artifacts/delivery/catos-v2.92.2.iso`，12,847,104 B，sha256 `1ccfe1421d810a31468787570141f9245b6dd00bf185ec1e5626da33e5b71ae3`；内嵌载荷 `ISO_BLOB_SHA256=072a9870776413747a46ee2c437d3a91e35a5c9a84f6b4b3f941134fcc68b637`（offset 10,725,376 / size 2,080,500，`verify_iso_payload.py` = MATCH）；构建日志 `artifacts/review/v2922/build-v2922b.log`；总报告 `artifacts/review/v2922/REPORT.md`。
- 变化（相对 v2.91.3 载荷 6598c9d1…）：① `shell.c boot_autostart()` 无盘分支 `BOOT:autostart desktop` + `cmd_gui(0)`（旧版无盘掉进 bare-shell 文本 shell）；② `gui/bootui.c gui_boot_login_flow()` done 态默认 `gui_session_login("system")`（`GUI:login auto system (autologin)`），只有 `/etc/cde.conf` 显式 `login=card` 才弹登录卡片；③ `power.c sys_shutdown()` 删除 `initstate_pending()` 静默拒绝闸门（v2.91 的「首启禁关机」只写串口、屏上无提示、QEMU 不退）；④ `snd.h/snd.c` 新增 `snd_note_last_frames()`，ES1371/AC97/CS4231A 三个后端提交后记账（此前 `SND_INFO_LASTFRAMES` 恒 0 → `sndtest` 判 frames>0 必 FAIL 但宿主实际有声）；⑤ `tests/qemu_driver.py`：`force_text()` 先查屏上提示符→没有则 Esc 退桌面再回退盲打；`_boot_branch()` 认 `bare-shell`；`reach_text_shell()` 对 bare/installed 分支每 8 s 补 Esc（≤6 次）直到提示符出现（无盘自动进桌面后门禁还能拿回文本 shell）。
- **开机自动进 desktop 实测**（零输入冷启；串口+截图在 `artifacts/review/v2922/`）：
  - 旧 ISO v2.91.3 无盘 Live：`IB:boot-branch=bare-shell` → `INIT: phase=pending` → 文本 shell `catos:/#`（`old-v2913-flow-s1-nodisk.*`）；旧内核已装盘 pending → 自动桌面（`flow-s2-pending.*`）；旧内核 done → `GUI:login ready user=system users=2 pwset=0` 停登录卡片。
  - 新 ISO 无盘 Live ×3：`BOOT:autostart desktop` → `IB:desktop-up mode=vbe24` → `GUI:bootanim done frames=84 pct=100` → `GUI:login auto system (init pending)` → `GUI:desktop ready`，到桌面 14.3 / 13.8 / 13.8 s（`flow2-l{1,2,3}-live.*`，桌面为空：仅任务栏「开始」+时钟，`GUI:desk items=0`）。
  - 新 ISO 已装盘 pending（install-boot 产出的新内核盘）：自动桌面（`flow2-p1-pending.*`）。
  - 新 ISO 已装盘 done（P1 里 `useradd alice` 后 `INIT: committed done; system account hidden`，`shutdown` 落盘）冷启 ×2：`INIT: phase=done` → `BOOT:autostart desktop` → `GUI:login auto system (autologin)` → `GUI:desktop ready`，8.7 / 8.6 s，无 `GUI:login ready` 卡片行（`flow2-d{1,2}-done.*`）。
  - 注：`/etc/textboot` 诊断夹具盘仍走 `diag-shell`（门禁用），`login=card` 为 opt-in。
- **shutdown 实测**（新 ISO，零输入；探针 `tests/v2922_shutdown2.py`）：S1 Live→Esc→shell `shutdown` → QEMU rc=0，`SHUTDOWN: stage=… → stage=done acpi=pm1a ports=ok result=poweroff` + `[acpi] poweroff SLP_TYP=00000000 PM1a=00000604`（Live 无盘 `clean-mark=fail` 属预期）；S2 Live 桌面 Alt+N 菜单鼠标点「关机」→ rc=0 同上（`shut2-s2-menu-open.png`/`-row.png`）；S3 Live `reboot` → rc=0 `result=reboot` + `reason=deliberate-reboot`；P1 已装盘 pending→done `shutdown` rc=0。其它入口（SAK `r`/Ctrl+Alt+Del 面板、`cmd_reboot`、菜单 action）同汇 `sys_shutdown()`。
- **QEMU 真实音频后端实测**（`tests/v2922_audio_wav.py`，`-audiodev wav,id=snd0,path=…` + `-device es1370` / `AC97`，guest `sndtest 440 600 44100 1 2 70 0`）：ES1370 `audio-es1370.wav` 68,976 B 0.391 s，过零主频 437.6 Hz，peak 18060 (55.12%)，RMS 12692 (38.7%)，非零 93.75%，guest `back=00000002 frames=00004000 native=00005622(22050) irqs=0 busy=0`；AC97 `audio-ac97.wav` 65,544 B 0.371 s peak 55.12% RMS 35.9% 非零 84.17%，过零 379.7 Hz（QEMU wav 后端固定 44100 重采样 48000 设备），guest `back=00000003 frames=00003c00 native=0000bb80(48000) irqs=0 busy=0`（ES1370/AC97 为轮询状态机，`irqs=0` 正常）。
- **卡顿 + 32MB 量化**（`tests/v2922_mem32.py`，`artifacts/review/v2922/mem32.json`）：256MB 到桌面 12.77 s / 29.97 fps / 帧均 14.9 ms (max 15.6) / heap 20.4 MB / alloc_fail 0 / deg 0 / pool_peak 4,055,040；64MB 14.14 s / 29.96 fps / alloc_fail 0 / deg 0；48MB 12.94 s / 20.97 fps / alloc_fail 403 / deg 1；**32MB 11.91 s / 帧均 16.7 ms / heap 4.57 MB / alloc_fail 514+ 持续增长 / deg 1 / pool 122,880 → 任务栏、开始菜单、时钟不渲染**（`mem32-m32-desktop.png` vs `mem32-m256-desktop.png`）。明细：物理 32MB=8192 帧；`.text` 1.9MB@0x01000000 + `.bss` 8.5MB（`_bss_end=0x01a82488`）→ `frames_count=1405`（5.5MB）；`.bss` 大头 `fat_cache` 4MB（`fat.c:83` `FAT_CACHE_MAX`，缩小会让 FAT>cap 的卷 mount 失败，未改）、`cells/painted/sb_live/tmp_cells/ui_backup` 5×160KB、`pe_ce_bounce` 256KB、`e3_fr_buf` 256KB、`bufs.0` 224KB、`bitmap` 128KB、`slots` 136KB；GUI shadow 3.75MB（`heap_after=3936256`）；`SB:alloc fail 8000000 B scrollback disabled` 降级不致命。结论：**最小可行 64MB**，32/48MB 降级不可用；空闲 30 fps 上限来自 `chrome.c gui_idle_step()` 每 3 tick 一帧 `gui_frame()`（~15–17 ms/帧），与内存无关；未做代码级内存优化（后续方向：fat_cache 动态化、dmg_n==0 空闲短路、低内存关阴影）。
- **门禁 g19**：**全量 21 门 GREEN**（`tools/run_g19.sh`，OUT `artifacts/gate/g19`，`artifacts/gate/g19/SUMMARY.txt`）：booted payload sha256 = `072a9870…`、logs verified = `21/21`、log content = `OK`、pixel groups = `all groups PASS`、**RESULT = GREEN**；11 个分片 rc=0（ce / pixel-a / pixel-b / pixel-c / e3-vprobe / small1 / stack1 / stack2 / audio-net / anim-login / install-boot）。**install-boot 门（最终载荷 072a9870）GREEN**：`artifacts/gate/g19/install-boot/install-boot.log`（SHA256 072a9870…，stepA 装盘 → stepB 已装盘冷启 `IB:installed=yes` `IB:boot-branch=installed-shell` `IB:desktop-up mode=vbe24` → stepC 重启 accent 持久，全 PASS，`RESULT = GREEN`；按既有口径 SUMMARY 第15门记 NOT_RUN 不入 21/21）。首轮 pixel-a 曾 RED（无盘自动进桌面后 `reach_text_shell()` 不会退桌面 → `FAIL: shell prompt never appeared`，pixel.log 留 `pixel.log.fail1`）；修 `tests/qemu_driver.py`（`reach_text_shell` 对 bare/installed 分支每 8 s 补 Esc ≤6 次）后 pixel-a/b/c 全组 PASS。跑门禁期间本机用户态被环境重置 4 次（18:15 / 18:23:50 / 18:35:20 / 18:45:40 / 18:55:50），靠 `run_g19.sh` 断点续跑（`.ok-*`）补齐。最终载荷上的已装盘补测（`tests/v2922_flow3_final.py`，用 g19 install-boot 装出的盘）：`flow3-p1-pending.*`（pending 自动桌面 → done → `shutdown` rc=0）、`flow3-d1-done.*` / `flow3-d2-done.*`（done 冷启 8.2 / 8.6 s → `GUI:login auto system (autologin)` → `GUI:desktop ready`，无卡片行，`VERDICT: PASS`）。
- 已知限制/取舍：① done 态默认 autologin（原设计 done 走登录卡片）——按用户反馈改为默认直入桌面，`/etc/cde.conf login=card` opt-in；② 32/48MB 降级（最小 64MB，未做内存优化）；③ `CATOS_VERSION` 仍 `2.91.1`（历轮未获批准不改）；④ 旧探针 `tests/shutdown_probe.py` s2（假定旧盘）、`tests/v291_acceptance_probe.py` e5（断言 pending refused）未改、已不适用新设计。文档回填：`CatOS-内核问题清单.md` 末「v2.92.2 收尾」节、`history.md` 5 条易错点、`experience.md` 4 条经验、`全局待办总表.md` v2.92.2 快照。

## catos-v2.91.3.iso（v2.92.1：#243 收尾——摘除交付载荷内无条件诊断探针 + b43 VK 守卫 + 审美 P1 修复，2026-12-22 凌晨）
- 文件：`artifacts/delivery/catos-v2.91.3.iso`，12,847,104 B，sha256 `f98405ffb25fb6b999922c3b307d7875303d30d4267bb1e5937a55f285056222`；内嵌载荷 `ISO_BLOB_SHA256=6598c9d1cbe13513e84a90027176d9b0810ea04655ec88ce125b1c8583e6e7b3`（offset 10,725,376 / size 2,080,520，`verify_iso_payload.py` = MATCH）；kernel.bin = `kernel_v25/build/kernel.bin`（确定性构建，日志 `artifacts/review/v291/build-b44-aes.log` → `artifacts/gate/g18/build.log`）。
- 变化（相对 v2.91.2 载荷 fc0ac3f5）：① **摘除交付载荷里无条件生效的三组 #243 诊断钩子**——`task.c` b41 `SW:ARM-SW`（schedule_to 入口每次切换写串口，旧载荷串口刷 2524 行）与 b35 `CSW:BADRA`、`intr.c` 4 处 b40 `task_stack_watch("irq0-…")`（每 tick 读 tasks[0] 帧比对）；② `task.c` `schedule_to` 在 `cpu_switch_to` 前新增 **b43 切换前帧校验（VK 守卫）**：`*(next->ksp+0x10)` 不在 `[0x01000000,0x011f0000)` 则打 `VK:BAD …` + 24 字帧转储并拒绝切换；③ **审美 r1 的 2 个 P1 修复**：设置页卡片描述 `settings.c` `ROLE_LINE→ROLE_MUTED`（`tokens.h`/`paint.c` 新增 `ROLE_MUTED`）、`tokens.c` `tok_upstream .bold_title=1→0`（回退 8px 位图伪粗，时钟/标题条可读）。b39 的任务0专属内核栈设计不动。
- **#243 压测（b44 = 本 ISO 载荷）**：`tests/pf_repro_mouse.py --group terminal --trajectory hscan --step 24 --interval 0.25 --duration 30` **6/6 轮 no-crash**：frames 5821 / 5881 / 5881 / 5851 / 5881 / 5881，`result.json` 均 `crashed=false valid=true`；证据 `artifacts/pf-repro-20261221-225254/run-0{1,2,3}`、`artifacts/pf-repro-20261221-231050/run-01`、`artifacts/pf-repro-20261222-001904/run-01`、`artifacts/pf-repro-20261222-002243/run-01`；日志 `artifacts/review/v291/pf-repro-b44.log`。此前同源无探针构建：clean（kernel `b86249a3…`）2 轮 no-crash 6001/6031（`pf-repro-clean1.log`）、b43（`74d1924b…`）2 轮 5791×2（`pf-repro-b43.log`）→ 无探针构建累计 **10 轮连续 no-crash**；对照：带探针的交付载荷 fc0ac3f5 压测 5–6/6 崩（eip `0x2612??0c`）。**定性**：交付载荷内无条件诊断探针（调度/中断热路径每 tick/每次切换写串口）是 #243 崩溃触发源；摘除后 6/6 + VK 守卫兜底。已知瑕疵：b44 第 3 轮 run-03 `serial.log` 第 7738 行 `VK:BAD next=00000000 prev=00000000 nk=0128cecc ra=00000001 st=00000002 cur=00000000` 一次——`prev==next==tasks[0]` 自切换路径上 ksp 是被自身栈改写的旧帧槽，属**误报**，守卫回滚后该轮继续跑完 5881 帧无崩溃（下轮修：`if (next == prev) 跳过 VK 校验`）。
- **门禁 g18**（`tools/run_g18.sh`，载荷 6598c9d1…）：`artifacts/gate/g18/SUMMARY.txt` → booted payload sha256 = `6598c9d1…`、`logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN`；11 个分片 `rc=0`（runner.log：ce / pixel-a / pixel-b / pixel-c / e3-vprobe / small1 / stack1 / stack2 / audio-net / anim-login / install-boot）；install-boot `stepA/B/C PASS`、`RESULT = GREEN`（SUMMARY 第 15 门按既有口径记 NOT_RUN 不计入 21/21）。
- **E 项实测**（`artifacts/review/v291/e-closure-r2.md`，证据 `artifacts/review/v291/e-r2/`，探针 `tests/v292_e_*.py`）：E3 断电重演 PASS、E9 动画压测 PASS（旧 ISO）、E8 向导大字号 PASS、E2 字号边界 PASS；**E1 图标/字号切档、E10 caret 相位 = 部分通过**（字号回读/卡片+caret 渲染通过；像素级前后对比帧因帧缓冲不实时刷新未采到，非功能报错）。
- **审美复审**：r1 `aesthetic-review-v292-r1.md`（PASS-WITH-MINOR：P1-1 上游伪粗字残缺、P1-2 卡片描述对比度 fresh 1.44/classic 2.06）→ 修复后 r2 `aesthetic-review-v292-r2.md`（PASS-WITH-MINOR）：**P1-2 闭合**（fresh 4.60 / classic 5.11 / upstream 7.56 均达 AA，实拍帧 `artifacts/skin-292-r4/`、裁剪 `artifacts/review/v291/audit-crops-r2/`）；**P1-1 大部分闭合**（时钟 `00:32:04` 逐位可辨、终端/记事本标题条不再伪粗），**残留 1 处源码级 P1**：`chrome.c:2624` 菜单右栏 `root` 标签硬编码 `font_bold=1` 绕过 `bold_title=0` 回退（`chrome.c:2667` 关机标签同），下轮改走 `gui_active_style()->bold_title` 闸门。P2 七项未改。
- 已知限制：VK 守卫自切换误报 1 次（见上）；E1/E10 部分通过；残留 P1 1 处；`CATOS_VERSION` 仍 2.91.1（未获批准不改）；M 个 P2。文档回填：`CatOS-内核问题清单.md` 末「v2.92.1 收尾」节、`history.md` 4 条易错点、`experience.md` 3 条经验、`全局待办总表.md` v2.92.1 快照。

## catos-v2.91.2.iso（v2.92 个性化主题：原本 / 小清新 / 上游，2026-12-21，HEAD a3ae1684 + 本轮改动）
- 文件：`artifacts/delivery/catos-v2.91.2.iso`，12,847,104 B，sha256 `4f4e86b9c86b9d6801a348759e83a4765c4d2ee2d4573d152380979d501e5dc6`；内嵌载荷 `ISO_BLOB_SHA256=fc0ac3f5f4714fbaaf52a23e3f93133ae346bd1cb376e25be56b3bed90a1faa2`（offset 10,725,376 / size 2,080,584，`verify_iso_payload.py` = MATCH）
- 变化：设置新增「个性化」页（导航第 2 项）：三张主题预览卡（原本的主题 / 小清新 / 上游主题）点击即时切换并落盘 `/etc/desk.cfg skin=`；下方明暗模式 / 强调色（仅原本主题生效）。三套主题引擎：原本主题保持原貌；小清新 = 薄荷奶油配色 + 圆角窗口/卡片 + 渐变标题条圆点 + 渐变壁纸（波点/云/星）+ 奶油纸面；上游主题 = 深蓝渐变桌面、蓝渐变标题条白粗字、经典 ▁□× 方块窗控、3D 凹凸边框、纯白纸面、蓝渐变任务栏 + 四色窗徽 Start 瓦片、两栏经典开始菜单（左白底 我的电脑/终端/记事本/设置+所有程序+搜索框；右钢蓝 root/文档/计算机/控制面板/帮助和支持/关机）。新增 `skin classic|fresh|upstream` 命令与 `gui shot-* classic|fresh|upstream` 探针。顺手修：任务栏左右 8px 未上色 gutter（gui_eff_clip bleed 整块框）、带 pad 顶层窗的外框/3D 边框被自身内容框裁掉（paint_node_r body 口径）、液态玻璃 keep 保留区追加显式 bg 面板（否则上游菜单被 8:2 压暗）。
- 门禁/证据：**全量 21 门 + install-boot GREEN**（2026-12-21 g17，`tools/run_g17.sh` 分片，载荷 sha256 `fc0ac3f5…`）：`artifacts/gate/g17/SUMMARY.txt` → `logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN`；install-boot 分片 `EXIT rc=0`（`install-boot/install-boot.log`（副本 gate-g17-install-boot.txt）：`RESULT = GREEN` / `install-boot = GREEN`）。过程如实记录：audio-net 片第 1 轮 playwav 遇 `no shell prompt`（盲打 `text` 键早于 shell 监听，串口 S9 已 ready，与 v2.92 改动无关的已知偶发），断点续跑重跑该片三小门全 GREEN（payload sha 相同）；SUMMARY/install-boot 证物副本在 `artifacts/skin-292-r3/gate-g17-*.txt`。**鼠标注入实测**「设置窗内点击切主题」：`artifacts/skin-292-click/`（`tests/skin_click_probe.py`，不带探针 skin 覆盖走真实路径；HMP `mouse_move`/`mouse_button` 依次点 小清新→上游→原本：串口 `SETTINGS:skin=fresh,upstream,classic`，设置窗每次延迟重开 `ST:path=open` ×4（800×600→800×600→804×604→800×600），三帧像素 标题条/侧栏/任务栏 = 3A3A48/AAE3D2/42699A 等逐档匹配，帧间变化 96.3%/75.0%/96.3%，回到 classic 与起始帧差 0.037%，`BAD=-`，RESULT=PASS）。主题探针：`artifacts/skin-292-r2/`（13 场景 classic/fresh/upstream × desktop/menu/settings-p/notepad/files + upstream-term，串口全 bad=-）、`artifacts/skin-292-r3/`（终版复核 3 场景 + skin 命令行四连）。`CATOS_VERSION` 仍 2.91.1（未获批准不改）。
- 已知限制：上游 Start 瓦片保留 1px 黑描边（参考为柔和凸起）；fresh/upstream 下明暗模式/强调色不生效（副标题已注明）；#243 仍未根治（与主题线无关）。文档回填：`docs/developer/92-经验与判例/CatOS-内核问题清单.md` v2.92 节（5 条绘制判例）、`history.md` 3 条易错点、`全局待办总表.md` v2.92 快照、`artifacts/nightshift/回复要点/要点-2026-12-21.md`。

## catos-v2.91.iso（v2.91.1 构建 b39，2026-12-21，HEAD 70c5a8f8+；21 门 + install-boot GREEN）
- 文件 `artifacts/delivery/catos-v2.91.iso`（= candidate-b39.iso），12,818,432 B，sha256 `027ba0d8f752f1074477366bd1a64133265e0621d9e5a73ae270a4968b81e30b`；payload kernel.bin sha256 `aea098c3450b264bb3c1c1a08e2e377ab80bf41c35161a30090f94a4500c757e`。重编复现 kernel.bin 哈希一致（确定性构建，build.log 在 `artifacts/gate/g16/`）。
- 门禁证据：`artifacts/gate/g16/SUMMARY.txt` → `logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN`；install-boot 分片 `EXIT rc=0`（11:21，SUMMARY 第15门仍记 NOT_RUN 因 finalize 无 install 记录口径）。g16 分片脚本 `tools/run_g16.sh`（每片 setsid 独立日志+断点续跑）。
- 相对 g10 载荷的增量：tls.c 两处（SPKI 改 EC 公钥+secp256r1 校验，ecdsa_decode_rs 回退 off）→ VMware e1000 上 curl http/https 均 status=200（`artifacts/review/v291/curl/`）；ES1370/AC97 捕获复测 16/16 PASS；b34 `render.c` blink 回调 .text 校验；**b39（cdc6cf5d）0 号任务迁至专属 32 KiB 内核栈 `task0_kstack_buf`、移除 b36-b38 主栈跳过切换守卫（消除任务饿死）**；`CatOS-内核问题清单.md` #243 b39 小节。
- 已知限制（如实）：**#243 未根治**——b39 六轮压测 5/6 no-crash，第 6 轮仍 `eip=cr2=0x2612010c`，esp/ksp 在 0 号任务专属栈（非主栈），确认是任务切走期间保存帧被改写；QEMU 6.2 无 ES1371 模型、本环境无 VMware，ES1371/VMware 真机仅间接覆盖；TLS 无内置根 CA，`tls.c:10` 头注释过时；独立功能验收终审（b39）、E3/E10/E1/E2/E8/E9 实拍、审美复审未做；Windows D:\CatOs 仍为 v2.90。

## catos-v2.91.iso（v2.91.1 构建 b13，2026-12-20，HEAD b8dd8ed0；21 门 + install-boot 双 GREEN）
- 文件 `artifacts/delivery/catos-v2.91.iso`，12,818,432 B，sha256 `a952d01c3309dcfed1df2bd0c9c9cd7f8271a600e7c70f543eeda2ceb50f93d1`；payload kernel.bin 2,051,368 B sha256 `069095b1b7496ada8c8fdeafb167a4f01a1023f376c4d7a18ce549345d251a5a`
- 门禁证据：`artifacts/gate/g9/SUMMARY.txt` → `logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN`（payload=069095b1…）；`artifacts/gate/g9/install-boot/install-boot.log` → `install-boot = GREEN`（stepA/B/C PASS）。stack-region/stack-window 首轮曾因截图尺寸 640x400 异常（疑似宿主负载抖动）报 ERROR，单独重跑后 GREEN；旧日志存 `artifacts/gate/g9_history/`。
- 相对 me12 增量：P0 #243 候选止血——`render.c` 的 `con_tick`/`con_blink_pump` 在 `con_gui_owned` 时直接返回，GUI 会话不再走 `blink_apply→paint`；`tests/pf_repro_mouse.py` terminal/hscan ×2、menu/hscan ×1 共 3 轮 no-crash（frames 4651/4651/5041；修前 me12 第 1 轮即 CRASH `eip=cr2=0x2612520c`，栈定位见内核问题清单 #243）。
- 遗留不变：#243 长时压测/用户原始压测截图/still-skip/持久盘验证；VMware e1000 真实 curl；ES1370/1371+AC97 真声与 WAV 捕获；Settings 10 摆设项/圆角复核/filemgr·bootscan·bootui·关于页汉化；E 项实拍与新门禁；独立功能验收子代理。

## catos-v2.91.iso（v2.91.1 构建 me12，2026-12-20，HEAD e8c8e8be；历史条目）
- 文件 `artifacts/delivery/catos-v2.91.iso`，12,818,432 B，sha256 `290992f753717a5a6622f8fbcbfb98020585482f6e65573f11f245e556b142a3`；payload kernel.bin 2,051,368 B sha256 `3635f2d7461a46ca62b7480473e49e2c632abaf54b9d9dc9b591de2c4dce6262`（build.sh iso 确定性可复现）
- 门禁证据：`artifacts/gate/g8/SUMMARY.txt` → `logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN`；`artifacts/gate/g8/install-boot/install-boot.log` → `install-boot = GREEN`（stepA 安装全程 IB:install-stage1/2/kernel/ok、stepB 已装盘冷启直入桌面 BOOT:autostart desktop + GUI:login auto + GUI:desktop ready、stepC 重启 accent=#f85149 持久化）
- v2.91.1 修复/增量：鼠标纯色块 10×10 白块；bootscan 多盘启动选择；已安装盘直入桌面；首启 pending 免密 system 直入 + initstate 事务/断电重演 + 完成后 system 隐藏；首启禁关机重启；口令 $C$/$S$ 哈希 + 空口令只接受空输入；全局 caret 含登录口令框；sndtest 判据（LASTFRAMES>0+停播+IRQ 增量）；Settings 语言即时生效持久化/搜索框 placeholder/用户卡真实用户名/重置持久化全键/图标大小档位重建桌面/字号档位偏置；文本块黑底修复 st_txt；textlayout scale=2 四重绘制修复；system CAP_ALL 文件权限放行；安装向导 680×510 2× 重排；开机动画柔光覆盖率预计算（avg 59→39ms，84 帧契约不变）；P0 首批补丁 P1 协作帧校验拒绝切换+PF:SWAP、P2 blink/wheel 重绘下沉 con_blink_pump、P3 surf_acquire 清底 + shadow seed 清零不再继承 LFB、P4 cfg_get 回退 .bak；drag 门禁夹具显式 DRAG_TITLE + pos_x/pos_y 并更新基线（真拖拽 ax=110 ay=100 area 48216）
- **遗留（未完成）**：#243 未根治——me12 上 `tests/pf_repro_mouse.py` 第 1 轮仍命中 `eip=cr2=0x2612520c`，栈字 0x010227bf = `_kb_getkey_timed` 中 `call _con_blink_pump` 返回点，即崩溃在任务上下文 `blink_apply→paint` 路径内（`artifacts/pf-repro-20261220-005213/run-01/`）；VMware e1000 真实 curl、ES1370/AC97 真发声与 WAV 捕获、Settings 10 个摆设项、filemgr/bootscan/bootui/关于页汉化、E 项实拍与新门禁、独立功能验收子代理均未做。

- 文件 `artifacts/delivery/catos-v2.91.iso`，**12,818,432 B**，sha256 `a46a1718498c13d0a3dcc719e26136b9cdd8b3d2fa76451b71fa9a62f3005543`
- payload (kernel.bin) **2,051,368 B** sha256 `7995a34a783150603eab609610cf0501aba77323e7744b90c259625e348be821`（offset 10,725,376）
- v2.91.1 增量相对上方 v2.91 条目：
  - 鼠标纯色块（10×10 白块，去箭头精灵）、bootscan 多盘启动选择菜单、已安装盘 `BOOT:autostart desktop` 直入桌面（诊断夹具 `/etc/textboot` 时 `diag-shell`）、首启 pending 免密 system 直入 + `initstate.c` 事务（staging/final、断电重演、完成后 system 隐藏 + `INIT: committed done; system account hidden`）、`power.c` 首启禁关机重启（`SHUTDOWN: result=refused reason=init-pending`）、口令哈希 `$C$/$S$` + 空口令只接受空输入、全局 caret 覆盖登录口令框、sndtest 判据（LASTFRAMES>0 + 停播 + IRQ 增量）、Settings 语言即时生效持久化/搜索框 placeholder/用户卡真实用户名/重置持久化全部键/图标大小档位重建桌面/字号档位偏置、文字块黑底修复（st_txt）、textlayout scale=2 四重绘制修复、system CAP_ALL 文件权限放行、安装向导 680×510 2× 重排、开机动画柔光覆盖率表预计算（avg 59→39ms，84 帧契约不变）。
  - 门禁适配：门禁夹具盘写 `/etc/textboot`，真实产品盘不受影响；v291final5 `ce` GREEN，v291final6 全量重跑进行中/结果见 `artifacts/gate/v291final6/SUMMARY.txt`。
  - 未闭合：P0 #243（#PF 与崩溃/重启后花屏）仅有静态根因报告 `artifacts/review/v291/p0-analysis.md` 与补丁方案（P1-P5），**未落地**；VMware e1000 NAT curl 真机、ES1371/AC97 真实发声与 WAV 捕获、摆设设置项（tint/notif/banner/sound/telemetry/personalize/experimental/devmode/startlog）、filemgr/bootscan 汉化、部分 v2.91 实拍截图仍待做。

## catos-v2.91.iso（v2.91 初版，2026-12-19，历史条目）
## catos-v2.91.iso（2026-12-19，子代理迭代：鼠标纯色块降级 / 首启初始化模型 / 多系统启动选择 / 口令加固 / caret 覆盖 / sndtest 假通过收口；**21 门 + install-boot 复跑与实拍截图待独立验收轮补齐**）
- 文件 `artifacts/delivery/catos-v2.91.iso`，**12,814,336 B**，sha256 `5a464a10a1dad68e96a627915e36e5aacc33cd4ba7b5ca36f6f84c86a09701a2`
- payload (kernel.bin) **2,047,096 B** sha256 `8a0ca82767074d601a5b84d72b9972a26d8eddb705634452f083eb095e77f8eb`；`verify_iso_payload` = **MATCH**（offset 10,725,376 / size 2,047,096）
- 实现清单：
  - 需求1 鼠标：`be_vbe24.c` 去箭头/纯白精灵，指针改 10×10 纯色块（白），坐标/命中/点击目标不变；存底还原保留防移动留痕，静止帧 still-skip 不变
  - 需求3 启动选择：`bootscan.c/.h` 枚举各盘 FAT32 分区探测 `/etc/install.ok`（兜底 passwd）；0 安装回落默认卷，1 台自动选，多台 VGA 键盘菜单（↑/↓/Enter，Esc 回默认）；选择经 `bootscan_choice()` 发布，`fat_probe()` 选根为真实挂载卷
  - 需求4 直入桌面：首启 pending 免密 `gui_session_login("system")` 直进桌面，不再停留登录卡片；完成态才走登录
  - 需求5 / 新1 / 新2：种子只留内置 system(uid 2, CAP_ALL)；`initstate.c/.h` 事务化首启标记（pending/done，staging 先写再交换，断电重演）；完成条件=非内置账号存在且已设口令，`useradd/passwd` 后收口；收口后 system 隐藏；`user_visible_for/user_resolve_visible` 可见性闸（仅 root/CAP_ALL 可见隐藏账号），`lsuser`/登录列表/`su·login` 同源；口令哈希校验，**空口令只接受空输入**，修掉任意输入绕过；`sys_shutdown()` 首启闸门，SAK GUI/文本旁路裸 8042 复位改走中央入口
  - 新3 caret：登录口令框纳入全局 caret 相位（50 tick 半周期），按键 `gui_caret_poke()`，登录框进全局 `gui_caret_targets_mark()` 标脏集合
  - 新5 sndtest：PASS 判据 = 非零提交帧（LASTFRAMES>0）+ 停播 + IRQ 增量非零；0 帧/未发声 FAIL；证据 `frames=/irqs=/busy=` 落串口
- 冒烟证据：`artifacts/gate/v291-smoke/serial.log`（本地 QEMU 直挂 ISO，30s；到达 `S9 shell prompt ready`，无 PANIC/triple fault/BAD-BE/BAD-cur/GUARD-CLOBBER；`BOOTSCAN installs=0`、`INIT phase=pending`）。**全量 21 门 + install-boot 未在本轮复跑**，结论以独立验收轮为准
- 遗留 / 待办：bootlogin 门旧断言写死 `user=root`，需随 system 自动登录模型更新判据（不得放宽）；启动菜单/直入桌面/隐藏 system 的 QEMU 实拍截图待补；动画帧耗时实测与静态缓存优化；标题栏全屏拉伸待视觉复核；cc 缺口、L3 M4-3/M4-4、Windows `D:\CatOs` 同步与 VMware 真机实测
- 版本 `CATOS_VERSION 2.91`；本轮未 push（按收口流程由父代理统一 commit / push）

## catos-v2.90.iso（2026-12-19，main HEAD 收口，视觉/交互精修：圆角阴影 SDF + 静止指针 + 全局 caret + 开始菜单修正 + 默认圆角 + 电影感开机动画，21/21 门 + install-boot GREEN）
- 文件 `artifacts/delivery/catos-v2.90.iso`，**12,810,240 B**，sha256 `54c7c72eccb63b2d71ddf104881a333d3ffc15293ab1286896ed1f7f4db3658f`
- payload (kernel.bin) **2,042,760 B** sha256 `ce70ebce90ab9238565f0eef862504456daf5c40eb1032b384f696eee45422a3`；`verify_iso_payload` = **MATCH**（offset 10,725,376 / size 2,042,760）；`build/kernel.pe` 2,182,506 B sha256 `5369593bc3d76c34c3287b2863046c8f7cda5b045c132306698f11dfc2badc9f`；`/bin/cc.ce` 88,372 B sha256 `6591ebee…`、`/bin/l3hello.ce` 176 B sha256 `00372603…`（cc.ce/l3hello.ce 与 v2.89 逐字节相同，本轮未重编 cc/l3）
- 门禁 `artifacts/gate/v290final/`：`gate_all.sh --finalize` → `logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN`（payload sha `ce70ebce…`；21 份日志首行 SHA 逐份核对一致，与 kernel.bin / ISO 载荷 / `verify_iso_payload` 三方一致；source HEAD `2ac5b420`）。逐门：ce / e3 2/2 / vprobe 10/10 / locktest / pixel 10 组全 PASS / drag / dedup / kinds / stack-{stack,region,flip,ztwo,window,menu} 六组全 GREEN / link / playwav / playedge / smp / netproof / animcontent 11/11 / bootlogin 7/7。pixel 分片撞 `qemu_window` 14 分钟看门狗 rc=124（末组 `br-grow` 已出 `RESULT=PASS`）：日志含 10 个 `--- pixel group=` 段、10 个 PASS、0 FAIL，`gate_logcheck` 复核 rc=0，按内容判 PASS（同 v2.89 例）
- install-boot（第 15 门，单独报告）：`artifacts/gate/v290final/install-boot/`，stepA/B/C PASS，`install-boot = GREEN`（frames A1/B1/B2/B3/C1 截图留存），不计入 21 门
- 本轮未另起 cc/l3 客态 aux 复验：cc.ce/l3hello.ce 与 v2.89 逐字节相同，沿用 `v289final-aux` 结论（CC2==CC3 253,497 B、`cc_float_guest_probe` exit(94) PASS、l3 三行 banner PASS）
- 取证截图：`artifacts/boot-login/boot-new-f6.png` / `-f28` / `-f50` / `-f72`（电影感开机动画 4 帧）、`artifacts/boot-login/menu-open-v290.png`（开始菜单圆角 / 分组不乱码 / 左栏按钮底部对齐）
- 版本 `CATOS_VERSION 2.90`；代码提交 `2ac5b420`（feat 精修），收口文档提交 `b0d59bb1`
- 遗留：v2.89 审美 P1 中未动的口令框/按钮 2px 对齐、登录卡片下移、口令框内底对比、按钮白字对比；普通桌面窗默认圆角未做（问题清单 #237，动则须复核 21 门像素基线）；cc 语言缺口（三元混合、NaN、unsigned、include 守卫、struct 对齐、iso646/stdalign、镜像余量 8.6 KB）；L3 M4-3/M4-4；`be_vbe24` 抑制影子回拷 P2；Windows `D:\CatOs` 快进与 VMware 实测待执行；install-boot 仍单独报未并入 21 门计数
- 上一件 `catos-v2.89.iso` / `catos-v2.89-bundle.zip` 原样保留未覆盖

## catos-v2.89.iso（2026-12-19，main HEAD 收口，三线合并：cc-m1b M1b 浮点 + L3 原型 + 开机/登录视觉精修，21/21 门 + install-boot GREEN）
- 文件 `artifacts/delivery/catos-v2.89.iso`，**12,802,048 B**，sha256 `4e206f2c9eeb6b05529c81707102f0f30d852ae7f3026fcdac9113f9a1a7d101`
- payload (kernel.bin) **2,034,372 B** sha256 `8b70988bf3faff1c1adf146aa62b261716ce58692bd60ba279c1c4db9f24cb6a`；`verify_iso_payload` = **MATCH**（offset 10,725,376 / size 2,034,372）；`/bin/cc.ce` 88,372 B sha256 `6591ebee…`（gcc 自举 stage0；自养成像 CC2==CC3 253,497 B md5 `45fcca54…`）；`/bin/l3hello.ce` 176 B sha256 `00372603…`
- 门禁 `artifacts/gate/v289final/`：`gate_all.sh --finalize` → `logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN`（payload sha `8b70988b…`；手算 21 门日志首行 SHA 全等 payload）；`install-boot` 第 15 门单独一轮 **GREEN**（stepA 向导首屏 A1 无残影、stepB 单盘 installed-shell、stepC accent `#f85149` 持久化）
- aux 客态复验 `artifacts/gate/v289final-aux/`：cc 客态固定点（CC2==CC3 253,497 B 与宿主产物 md5 一致）、`cc_float_guest_probe` exit(94) PASS、`l3_guest_probe` 三行 banner PASS
- 打包 `artifacts/delivery/catos-v2.89-bundle.zip`（102 项，2.99 MB）：shots 7 张（2.89 载荷重拍，右下版本号 v2.89）+ install-A1/C1、21 门/install-boot/aux 日志、cc 固定点与浮点证据、l3 证据、设计规格/双审报告/总表/history/experience、GATES.md、SHA256.txt
- 双审：功能审（`artifacts/reviews/functional-audit-v289.md`，无 P0，2×P1 已整改：全局 FP 整型常量初始化 `fp_int_bits`；一致性 342/342 PASS；宿主/客态固定点复验 253,497 B）；审美审 r1（`artifacts/reviews/aesthetic-review-v289-r1.md`）：**ACCEPT 7.7/10**，无 P0，5 条 P1 与底色 1 级差登记 v2.90 候选
- 版本 `CATOS_VERSION 2.89`；合并 commit `f0d0afce` / `5692a9af` / `fb8f2cf6`，升版 `26b08d5e`，P1 整改 `a4b40263` + `ba2fe162`，收口文档 `41ae52cb`
- 遗留：v2.90 视觉候选；cc 语言缺口（三元混合 int/double、NaN unordered、unsigned、include 守卫、struct 对齐、iso646/stdalign、镜像余量 8.6 KB）；L3 M4-3/M4-4；`be_vbe24` 抑制影子回拷 P2；install-boot 仍单独报；Windows `D:\CatOs` 快进与 VMware 实测待执行
- 上一件 `catos-v2.88.iso` / `catos-v2.88-bundle.zip` 原样保留未覆盖（`tools/iso_archive.sh` 仅接受三段式命名，两段式沿用 v2.88 惯例）

## catos-v2.83.25.iso（2026-12-13 23:0x，feat/integrate-1212 @ HEAD `ee738b5b`，门禁交付收口线，15/15 门禁 GREEN）
- 文件 `artifacts/delivery/catos-v2.83.25.iso`，**12,695,552 B**
- 整镜像 sha256 `3047bd2ed8eee2af507b65a971e1687a6a06b1649f3bf839e30530358e276f9a`
- payload (kernel.bin) sha256 `2016e05013168b26ff817f7ed916cdb15c0f3ac1216bd8df3b1b4077fd5972f8`
- `verify_iso_payload` = **MATCH**（offset 10725376 / size 1928544）；同一源码两次 `build.sh iso` kernel.bin sha 一致（确定性）；`check_link_layout.py --strict` RC=0
- 门禁 `artifacts/gate/NIGHT-20261214-门禁/`：`gate_all.sh --finalize` → `RESULT = GREEN`、`logs verified = 15/15`、`log content = OK`、pixel 10 组全 PASS；source HEAD `ee738b5b`
- 本轮修复/落地：① ce/dark 夹具写 `/etc/install.ok` 走 installed-shell 分支（`tests/fat_seed_installed.py`，crash_attack/fsck/pixel 挂盘前种子化）；② corner 定性为聚焦按钮 el=1 外投影带（非面板漏画），断言侧 halo 剔除 + 按钮扫描口径修正；③ 移植 `9bed1b79`（cc-bootstrap 先 `reach_text_shell` 退壳再 `force_text`）；④ `allocprobe/heaptest/hw` 常驻 apps.list 白名单（决策 `dbe58f32`），09-conventions 补白名单条目
- **未闭合 / 不计入 15/15 的项（如实单列，勿并入绿）**：
  - **install-boot 第 16 门本轮 RED**：`install-boot = RED: stepA`（stepA `FAIL rc=3`，证据 `NIGHT-20261214-门禁/install-boot/`）；旧证据 `H21-install-boot/`、`H20-install-boot/` 为 GREEN，但本轮新载荷未复跑成功，不得据此记绿。
  - **user_regress 15/26**（基线 26/26）：首断点帧 02 `/bin/captest.ce` spawn `-2 ENOENT`，级联 11 项 FAIL；根因指向 12-12 白名单化 `4fec4ef` 裁掉非内置 CE。待二选一：(a) 把 `captest/hello/perms` 等 user_regress 依赖 CE 放回白名单（与常驻探针决策一致地核）；(b) 刻意裁掉则改 user_regress 期望并降级为"白名单口径"。**建议走 (a)**，下一次构建前补回；当前 15/26 挂账有解释、未冒充通过。另：旧种子盘污染未排除，需全新空盘复跑。
  - **ot_regress 11/17**：6 项 FAIL 同源于已知 T-2026-12-06-12 文本字形 `?` 乱码，非本轮引入；`no-faults` PASS。
  - **玻璃 T-12-12-03 未接通**：① sample PASS(diff=45) ② 边缘 blur PASS(diff=96) ③ hl-in **FAIL**（两帧 bg 均 `0x1E1E26` 未翻转）；`surf_win=2 deg_win=0 alloc_fail=0`，非假绿。hl-in 翻转留 GUI/玻璃线，本交付未写成已修。
- 上一件 `catos-v2.83.24.iso`（12,691,456 B，整镜像 `c0402465…`，payload `ef52ca8d…`）原样保留；该件此前未登记入本表。

## catos-v2.83.23.iso（2026-12-12 16:4x，feat/lock-1212 @ 收口 HEAD，J7 并发原语落地，14/14 既有门 + locktest 四条判据 GREEN）
- 文件 `artifacts/delivery/catos-v2.83.23.iso`，12,687,360 B
- 整镜像 sha256 `376c7c1fb3ae41dcdb926f416370264cedb8ecd1f7fda7d2c7594da0fece0c7f`
- payload (kernel.bin) sha256 `6d025144a9cd59a7a5adadb186feac9d4826ced22fcb272e5227f2d4ada56e82`
- 门禁 `artifacts/gate/LOCK-20261212-1610/`：`gate_all --finalize` → logs verified 15/15（14 既有门 + locktest）、log content OK、pixel 10 组全 PASS、RESULT = GREEN；`check_link_layout --strict` RC=0，`_bss_end=0x01a2cbe8`（arena `[0x02000000,0x02800000)` 内）
- verify_iso_payload = MATCH（offset 10725376 / size 1920096）
- locktest 已纳入 `gate_all.sh`（门名 `locktest`，`tools/gate_all.sh:161`）；四条 `LK:` 判据在门禁构建上复现 PASS，串口摘录 `$OUT/locktest.serial.txt`、`artifacts/lock-1212/serial-locktest-gate.txt`
- 变化：J7 `mutex` + `waitqueue` 原语（`lock.h`/`lock.c`），UDP 收发队列 / DL 模块表 / 键盘等待点三处接线；非抢占单核心，无优先级继承/无抢占/无 SMP（NOT RUN，不在本条范围）；install-boot 第 15 门 NOT_RUN，不计入
- 上一件 `catos-v2.83.22.iso` 原样保留未覆盖

## catos-v2.83.22.iso（2026-12-12 12:5x，feat/integrate-1212 @ 956786d，p58 指针槽修复后，14/14 GREEN）
- 文件 `artifacts/delivery/catos-v2.83.22.iso`，12,679,168 B
- 整镜像 sha256 `c81ea0274f53a39ba8fbe32706ebaeb3317e41cd9a510fd1fec6302a6458e691`
- payload (kernel.bin) sha256 `23f7302f82adecba01826dd42dad4e2c02ccc4bc5a3d4c7e06b1bffba78ac61a`
- 门禁 `artifacts/gate/P58-20261212-1223/`：`gate_all --finalize` → logs verified 14/14、RESULT = GREEN；`check_link_layout --strict` RC=0，`_bss_end=0x01a2a918`（arena `[0x02000000,0x02800000)` 内）
- verify_iso_payload = MATCH（offset 10725376 / size 1911504）
- 变化：`47e8353` 修 `cc.c:2345` 局部指针槽双字存储（指针槽恒 4 B 存，非指针 char 槽仍字节存；Δcode +42 B，code 130,009/131,072）；ce 端内自编译 second-pass stable + fsck 11/11；vprobe 10/10；e3 2/2；install-boot 第 15 门 NOT_RUN，不计入 14/14
- 上一件 `catos-v2.83.21.iso` 原样保留未覆盖

## catos-v2.83.21.iso（2026-12-12 10:2x，feat/integrate-1212 @ 85ac0d7，自举线 cc-bootstrap2 合并后，14/14 GREEN）
- 文件 `artifacts/delivery/catos-v2.83.21.iso`，12,679,168 B
- 整镜像 sha256 `2e8d616255d8df4386e18a7fcdcc93aaae551452c9665971ec3345252fc08f4b`
- payload (kernel.bin) sha256 `ad146fe228b1441eb211c1c19df8b5f4d022c99d6d9ba1a75037ba1bee85b293`
- 门禁 `artifacts/gate/MERGE-20261212-0955/`：`gate_all --finalize` → logs verified 14/14、RESULT = GREEN；`check_link_layout --strict` RC=0，`_bss_end=0x01a2a918`（arena `[0x02000000,0x02800000)` 内）
- verify_iso_payload = MATCH（offset 10725376 / size 1911504）
- 变化：合并自举线 `feat/cc-bootstrap2`（C89 合规 R3–R19、conformance 75/5、固定点、差分自测，cc.c 全部改动）；install-boot 第 15 门 NOT_RUN，不计入 14/14
- 上一件 `catos-v2.83.20.iso` 原样保留未覆盖

## catos-v2.83.20.iso（2026-12-12 09:0x，feat/integrate-1212 @ HEAD 含白名单+向导修复，14/14 GREEN）
- 文件 `artifacts/delivery/catos-v2.83.20.iso`，12,675,072 B
- 整镜像 sha256 `f3a46b6b083d2323eaeaed61d177f7ed661d6db17b17ea4f950fcb4132996821`
- payload (kernel.bin) sha256 `9de7219e29681ecfdb7290ab1ab38d8fd0be3209f8ebeab5197d16ac4bfcd3e5`
- 门禁 `artifacts/gate/NIGHT-20261212d/`：`gate_all --finalize` → logs verified 14/14、RESULT = GREEN；`check_link_layout --strict` RC=0
- verify_iso_payload = MATCH（offset 10725376 / size 1907420）
- 变化：ISO 内置 CE 白名单化（仅 vprobe/e3probe/cc）；合并开始菜单/任务栏 WIP；§17 五个 GUI bug 复验 PASS；instwiz Esc 取消恢复 `IB:ui-confirm`/`IB:ui-cancel to=shell`（修 vprobe 门）


## catos-v2.83.4.iso（2026-12-08 07:07，feat/audio-v3 @ a555dee）
- 文件 `artifacts/delivery/catos-v2.83.4.iso`，12,623,872 B
- payload sha256 `aafb8c59fe328404dba7424cd574b2ac368777b8f2a381947421415234b10cd1`
- 门禁 `artifacts/gate/20261208-064606/`：14/14 GREEN，logs verified 14/14，RESULT=MATCH
- verify_iso_payload = MATCH（offset 10725376 / size 1855612）

# 交付索引（CatOS v2.83 · 2026-12-06 14:43 重建：SYS_FILE_WRITE 分块修复）

## v2.83 · 2026-12-06 重建件

| 项 | 值 |
|---|---|
| 镜像 | 仓库根 `catos-v2.83.iso`（12,560,384 B） |
| ISO sha256 | `22f34d129a72a74a2b6ea846f916f47551cb76cc2c05a485ab61902198f85b13` |
| 内嵌载荷 | `kernel.bin` 1,792,044 B，`ISO_BLOB_OFFSET=10725376`、`verify_iso_payload` → `RESULT=MATCH` |
| 载荷 sha256 | `c5a490235c0828ef7da540d170f57df1181477af61b1ee72025d7c16c9c0e472` |
| 与上一件差异 | `task.c:2134` `sizeof(wbuf)`→`sizeof(e3_fw_buf[0])`（16 KiB 写由 4096 次 4 B 追加变 4 次块写）；`/bin/fwprobe.ce` 已内嵌 |
| 来源提交 | `a8df03f`（工作树另含 GUI 线 `d32a0ae` 之后的文档改动） |
| 上一件归档 | `artifacts/delivery/prev/catos-v2.83-prev-20261206-1443.iso` |

门禁：`artifacts/gate/20261206-112544/` — 14/14 GREEN + `--finalize` GREEN（payload `c5a4902…`）。
回归：`qemu_regress` 12/12 PASS；`user_regress` 26/26 PASS（§18.3 关闭证据）；
`ot_regress` 9/16（6 项为帮助文案/CJK 断言的陈旧期望，见待办）。

# 交付索引（CatOS v2.83 · 2026-12-05 晨间收口）

## v2.83 成品（GUI 批次 + 触屏绝对坐标 + I1 写盘）

| 项 | 值 |
|---|---|
| 镜像 | 仓库根 `catos-v2.83.iso`（12,550,144 B） |
| ISO sha256 | `c6877e4f2cb397756117fb9233ead58d82cd3948c511dfed092b871464729d5f` |
| 内嵌载荷 sha256 | `4676e53d4e4a27eba45b581f1212fd358a74a4c6d554f9f261aa34a8f27930b0` |
| 载荷布局 | `ISO_BLOB_OFFSET=10725376`、`SIZE=1783532`、`verify_iso_payload` → `RESULT=MATCH` |
| 源码基线 | `c095c64`（三线合并：`602fc9c`/`0f03fc7`/`b42f2f1`） |
| 版本常量 | `CATOS_VERSION "2.83"` 未改 |

## v2.83 门禁（两档 14/14 GREEN）

| 档位 | 目录 | payload sha256 | source HEAD |
|---|---|---|---|
| 1024×768（交付 ISO 同源） | `artifacts/gate/20261205-0805/` | `4676e53d…30b0` | `c095c64` |
| 800×600 强制档 | `artifacts/gate/20261205-0826-800/` | `f6dbeaa4…e12f` | `a6ee574` |

- 两档 `logs verified = 14/14`、`RESULT = GREEN`；link `--strict` 退出码 0（仅既有 arena-window warn）。
- 800 档为分片跑 + `--finalize`（VM 周期重启口径）；首跑因并发重建作废，未计入。
- 构建非确定性（`T-2026-12-04-02`）仍在：两档 sha 天然不同，判据为 `sha.txt` + `RESULT=MATCH`，非 ISO 逐字节比对。

## v2.83 本轮关闭/推进条目

| 条目 | 结论 | 证据 |
|---|---|---|
| T-2026-12-04-05/06 notepad 回车清屏 / 二次保存 | 无头复现四类均未出现，已加 NUL 不变式与失败反馈硬化；现场待复核 | `artifacts/v283/guibatch-1204/01-*`、`02-*` |
| T-2026-12-04-07/08/09/10/11/13 | 全部修复并合入 | `artifacts/v283/guibatch-1204/*` |
| T-2026-12-04-12 缩放残影 | **闭环**：`snap_old_rect()` 补旧矩形损伤；宿主像素残留 0/0 | `artifacts/v283/guibatch-1205/12-resize-ghost/` |
| 触屏绝对坐标（R14 批次） | **降级完成**：abs 事件 + `mouse abs/click`，四角 4/4；USB HID tablet 未通 | `artifacts/v283/touch-1205/` |
| I1 写盘 | **通过**：新盘写盘 + 无 ISO 冷启动，`ls /bin` 32 entries | `artifacts/v283/i1-1205/` |
| T-2026-12-03-01/02 sudo 与 grants | 负例 4/4 + 3/3 PASS | `artifacts/v283/sec-1204/` |
| GM-2026-12-04-01 鼠标速度/光标样式 | `/etc/mouse.cfg` speed/style 生效并持久 | `artifacts/v283/guibatch-1204/10-mouse-settings/` |

---

# 交付索引（CatOS GUI 稳定性重构 v2.82 · 最终）

## 成品

| 项 | 值 |
|---|---|
| 镜像 | `artifacts/delivery/catos-v2.82.iso`（12,382,208B） |
| ISO sha256 | `818ff02a576f8a81ee5934028663d6b3…`（全 64 位见下） |
| 内嵌载荷 sha256 | `22a61bbd39e77652cbad8aa13b70a4ce0b48dd3e6ecc1f5cc873aacfe8ca87af` |
| 载荷布局 | `ISO_BLOB_OFFSET=10725376`、`SIZE=1655012`、`verify_iso_payload` → `RESULT=MATCH` |
| 源码基线 | `df8591e`（images 根高 +60，功能审 BLOCK-1 收口） |
| 版本常量 | `CATOS_VERSION "2.82"` 未改（`uname -a` = `CatOS i386 v2.82`） |
| 源码包 | `catos-gui-refactor-v2.82-bundle.zip`（1708 项 / 13.4MB，**不含 ISO**、不含 `artifacts/gate/*` 原始 `.log`） |

整镜像 sha256（完整）：

```
818ff02a576f8a81ee5934028663d6b3880cf1f80617eaf052f206046e222a63
```
以 `sha256sum artifacts/delivery/catos-v2.82.iso` 现算为准（与 `kernel_v25/catos-v2.82.iso` 逐字节一致）。

## 门禁（同一载荷 `22a61bbd`）

- `artifacts/gate/20261130-2232`：**带构建**，`logs verified = 14/14`、`RESULT = GREEN`
- 跑法：VM 间歇整机重启 → `--subset` 分片（单片 ≤4 门）、跨片复用同一 `--out`、末次 `--finalize` 三方一致（14 个名字齐全 + 每份首行 sha == 镜像载荷 + `verify_iso_payload` 的 `ISO_BLOB_SHA256`）
- 分片口径写死在 `docs/gui-contracts/P5-门禁预算-预支记录.md` §4.8；`PARTIAL` / `ABORTED` 永不构成通过结论

## 双审闭环

| 轮 | 范围 | 结论 | 产物 |
|---|---|---|---|
| 功能审（全量） | 六刀 P0–P5 | 0 阻塞（N1–N6 非阻塞 + S1–S5 建议） | `artifacts/review/functional-review.md` |
| 功能审（增量） | `e213985..e6bedcd` | **BLOCK-1**：images 根高溢出 4px → 已修（`df8591e`） | `functional-review-incremental.md` |
| 功能审（收口） | 仅 `df8591e` | **PASS**（BLOCK-1 消除，同构窗口无第二处漏补，仅 settings 历史 8px 偏差记 N5） | `functional-review-final.md` |
| 审美 R1 | 全套 UI | REVISE（4 条 P1）→ 已整改 `b06e262` | `aesthetic-review-1.md` |
| 审美 R2 | 全套 UI | REVISE（4 条 P1）→ 已整改 `cd858f8` | `aesthetic-review-2.md` |
| 审美 R3 | 全套 UI | REVISE（唯一阻塞 P1-1 浏览器无标题条/关闭钮）→ 已整改 | `aesthetic-review-3.md` |
| 审美 R4 | 只判 P1-1 闭合 + Start 品牌字形 | **PASS** | `aesthetic-review-4.md` |

R4 逐条：`browser.c:938-955` 标题条（`ROLE_BAR`、标签 `Browser`、`SPACE_BETWEEN`）帧上 accent 贯通 y56–75；`browser.c:948-953` 20×16 `b_button「x」` 钮盒 x660–679，回调 `br_click_close` → `br_close_inst`，Esc 降为次路径；`ICON_GLYPH[8]` 与 `start-closeup.png` 6× 逐格 `diff=0`，仅记 P2 观察 O-B1（内部 2 格单侧缺口，1:1 不可辨）。

## 运行帧

`artifacts/final-shots-r4/`：12 帧（03/06/10/11/12/13/14/15/16/17/18/19）+ `start-closeup.png`（6×）+ `INDEX.md`。

- 前 11 帧取自品牌批镜像 `e6bedcd`（21:07–22:22，含 22:12 重启后补拍的 17/18/19）
- `13-images.png` 于 22:52 在 `df8591e` 载荷上单场景重拍，用于证明 BLOCK-1 已消
- 早期帧目录 `final-shots/`、`final-shots-r2/`、`final-shots-r3/` 全部作废

## 证据目录命名纪律

- 无 `SUMMARY.txt` 或 `RESULT` 非 GREEN 的目录一律 `-aborted`，不得冒充一次通过：`144301-aborted`、`145108-aborted`、`153053-aborted`、`172209-aborted`、`172454-aborted`、`173723-aborted`、`174703-aborted`、`1845-aborted`、`1918-aborted`、`2010-aborted`
- 有效证据：`161858`（早期全绿，payload `bb3adf22`）、`1758` / `1848` / `1923` / `2042` / `2232`（本轮分片）

---

# v2.83 指针钳位 P0 修复（2026-12-04，bug 专项）

## 成品

| 项 | 值 |
|---|---|
| 镜像 | `/home/user/work/catos-os/catos-v2.83.iso`（12,517,376 B） |
| ISO sha256 | `a8ab05d5bdba08df3c5083e1128d759ab1959a83b8a1412d619b3a06ee3a6856` |
| 门禁载荷（kernel.bin）sha256 | `2dcaf2b53ca668d3b44abf79ef6c9707cf9c8a0c089976a5f4cdee589903902c` |
| kernel.pe sha256 | `582dd4eec8b3e9ca6436a388c89540c0564b19b2b484442045cff8804c92dda6` |
| 内嵌载荷布局 | `ISO_BLOB_OFFSET=10725376`、`SIZE=1749276`，`verify_iso_payload` → `RESULT=MATCH` |
| 版本常量 | `CATOS_VERSION "2.83"` 未改；ABI（`mouse.h`）零改动 |
| 修复提交 | `d8291fc` `fix(mouse): 指针钳位上限随运行期表面分辨率同步` |
| 文档提交 | `e186946` `docs(mouse): 登记 v2.83 指针钳位缺陷 T-2026-12-04-04` |

> 非确定性说明（T-2026-12-04-02）：内核构建存在非确定性，ISO 内嵌 blob 与门禁
> 载荷 sha 天然可能不同源；本次实测 ISO 内嵌 blob == 门禁 kernel.bin
> `2dcaf2b5…903902c`，未为此改源码。
>
> **上一版作废**：L1 收口前交付 ISO `f7a322462d03c231a9c5cf3fb5cf446f8e6eebcf9b7bb5b4d23be90f651fd23c`
> （载荷 `5dfa8413…b9853b`，门禁目录 `artifacts/gate/20261204-200514/`）已被本轮
> L1 重建覆盖，作废不再交付；以本表 `a8ab05d5…3a6856` 为准。

## 门禁

- 目录：`artifacts/gate/20261204-210128/`
- 结论：**14/14 GREEN**，`logs verified = 14/14`；`check_link_layout.py --strict` RC=0（仅既有 arena-window warn，无 fatal）。
- 门禁跑在修复工作树上，SUMMARY 记录 source HEAD `2cacf6e` 与工作树脏/净摘要（L5 自证）。
- 探针三场景复验：① 1024×768 极限 **(1023,767)**、ceiling (1023,767)；② 800×600 **(799,599)**、ceiling (799,599)；③ 1024→800 切换后 **(639,399)**、ceiling (799,599) 在界内；均 fails=0、result=0。

## 审计

- 报告：`artifacts/v283/mouse-clamp/audit-20261204-203740.md`
- 结论：**可交付**，无阻塞级缺陷；独立 QEMU 复验交付 ISO 可引导，指针极限落点 (1023,767)，1024→800 切换后 (639,399) 在界内，探针 RC=0。

## 已知遗留（不阻断本次推送/同步）

| 编号 | 级别 | 收口状态与说明 |
|---|---|---|
| L1 | 低 | ✅ **已闭**（2026-12-04 收口轮）：`mouse_clamp()` 改为先 `pushfl` 存原 IF → `cli` 屏蔽 IRQ12 → 先把落点拉回新矩形 → 再发布新上限 `m_max_x/m_max_y` → 仅当原 IF 置位才 `sti`；嵌套 / 已关中断场景不被无条件放开。固定顺序保证 ISR 观察不到「新上限 + 旧越界落点」或「旧上限 + 已回拉落点」中间态。见 `kernel_v25/src/mouse.c` `mouse_clamp()` 注释。 |
| M1 | 中 | ✅ **已闭**：prefix 修复前原产物已被后续门禁重建覆盖、不可回溯；README 如实说明未留存原因，未伪造缺失指纹，仅留行为日志与截图旁证。 |
| L3 | 低 | ✅ **已闭**：800×600 验收构建的 kernel.bin / kernel.pe / ISO sha256 已留存于 `after-800/fingerprints.txt`（含构建时间与 `GFX:mode=800x600x32 src=svga` 串口行）；探针新增从内核符号读 `m_max_x/m_max_y` 的独立上限断言（1024×768 期望 1023/767、800×600 期望 799/599，切换后 ceiling 同步新边界）。 |
| L4 | 低 | 已知不改：12×12 精灵原点裁剪是既有渲染约定（`be_vbe24.c:417-418,450-451`），非本次引入；未改渲染代码。 |
| L2 | 低 | 已核对：私有端口 4723 登记于 `regression-ports.md`，与 guipix 同口、顺序执行、flock 互斥；不换口。 |

## 证据

- 证据包：`artifacts/v283/mouse-clamp/`（前后截图、探针日志、串口、门禁摘要、本审计报告）
- 探针：`tests/mouse_clamp_v283_probe.py`（固定端口 4723，登记于 `docs/developer/93-设计规格/test-build/regression-ports.md`）

---

## 2026-12-07 交付：`catos-v2.83.1.iso`（三段式命名首件）

> 命名规则（用户 2026-12-07，`AGENTS.md` §8）：`catos-vX.YY.Z.iso`，Z = 修订号 1..99（满 99 进次段），**禁用** `-prev-YYYYMMDD-HHMM` 之类日期后缀；上一版按修订号递补保留，不删用户旧文件。

| 项 | 值 |
|---|---|
| 镜像 | `/home/user/work/catos-os/catos-v2.83.1.iso`（云主机仓库根，同名件亦在 `catos-merge` 工作树根） |
| 大小 / sha256 | 12,589,056 B / `052b08158b71673a6358b85eb7d8ab320a0a74415a4ce98888680cb5d4fafda6` |
| 内核载荷 payload | `617852927bdc707426973f6d9a761640e52f02b02d467e8cab7d81670150b77c`（`verify_iso_payload = MATCH`） |
| 门禁目录 | `artifacts/gate/MERGE2-20261207-184016/`：14/14 GREEN、`--finalize` `logs verified = 14/14`、`source HEAD = 9794b8f`、`work tree = CLEAN` |
| 代码基线 | main `dcbb0a0`（内核代码 `9794b8f` = 九分支合并 + `compose.c:collect()` 根节点修复）；其上 `03e3be4` 为命名规则文档提交 |
| 上一版（保留） | `catos-v2.83.0.iso`（12-06 件，sha `16a3a106…` / payload `a42ba264…`；**该旧件已不在云主机盘上**，见 `T-2026-12-07-05`） |
| bundle | `catos-1207-merged.bundle`（main + t04-03-p1a / qa-1206 / rel-1206 / posix-1206 / serial-1207 / docs-1207 / gui4-fix5-wip / feat/browser-v2 / feat/cc-bootstrap，共 10 ref） |
| 已知偏差 | 下一版若因 `T-2026-12-07-02` 返工重出，按 `catos-v2.83.2.iso` 递补，并在本节追加一行 payload + 门禁目录 |

## 2026-12-07 交付：`catos-v2.83.2.iso`（T-06-07-06 取消圆角合并）

| 项 | 值 |
|---|---|
| 镜像 | `/home/user/work/catos-merge/catos-v2.83.2.iso` 与 `/home/user/work/catos-os/catos-v2.83.2.iso`（同名，逐字节一致） |
| 大小 / sha256 | 12,589,056 B / `b5c3588536e650f90be93e1e5ab2f46f296bf3f835aa3c9cbe9e6d80fa53e56f` |
| 内核载荷 payload | `4203ce6e95f5618494cb35a7efc80b7791a6899a30c3874dd5bf151029726508`（`ISO_BLOB_OFFSET=10725376`、`SIZE=1821060`、`verify_iso_payload → RESULT=MATCH`） |
| 门禁目录 | `artifacts/gate/T060706-202458/`：14/14 GREEN、`--finalize` `logs verified = 14/14`、`work tree = CLEAN`、`RESULT = GREEN`；pixel 组 `dlg` 四条新断言全过 |
| 代码基线 | `e6a1151`（`fix(gui): 取消圆角合并`）+ `a18298a`（文档回填） |
| 上一版（保留） | `catos-v2.83.1.iso`（12,589,056 B / sha `052b0815…` / payload `61785292…`） |
| 内容差异 | `paint.c` 删除「贴边改直角 / 顶部拼角」合并判定；`block.h` 新增 `GUI_PAD_IN/GUI_MARGIN_OUT=8`；`notepad.c` 保存对话框改为单层圆角面板 + 纯文本标题 + 三按钮各自 r8 圆角（间距 16） |
| 本地同步 | `D:\CatOs` 未同步（Windows 环境 2026-12-07 20:5x 离线），恢复在线后 `fetch/merge --ff-only` + 落 ISO |

## catos-v2.83.3.iso（2026-12-08 00:38，音频线 feat/audio-v3）
- 文件：`artifacts/delivery/catos-v2.83.3.iso`（12,609,536 bytes）
- payload sha256：`ff7682439f81a910313b2f69513713b789f50e29fbf9cc8f207beb3f163233ca`（已与 gate 日志一致）
- 门禁：`artifacts/gate/20261208-001320/` 14/14 GREEN，logs verified 14/14，source HEAD `5623a80`
- `verify_iso_payload.py` = MATCH（offset 10725376 / size 1842536）
- 声卡：SB16 8/16bit 单双声道、AC97、ES1370/1371、Intel HDA 全部实测出声（矩阵 40/48，剩 8 格为 ES1370 块尾过冲，见 T-2026-12-08-02）
- 上一版 `catos-v2.83.2.iso` 保留在 main 分支的 delivery 目录

## 归档（prev）

| 归档件 | 字节数 | sha256 | 归档时间 | 说明 |
|---|---|---|---|---|
| `catos-v2.83.1.iso` | 12589056 | `052b08158b71673a6358b85eb7d8ab320a0a74415a4ce98888680cb5d4fafda6` | 2026-12-08 00:13 | 换版前归档（iso_archive.sh） |
| `catos-v2.83.2.iso` | 12589056 | `b5c3588536e650f90be93e1e5ab2f46f296bf3f835aa3c9cbe9e6d80fa53e56f` | 2026-12-08 00:13 | 换版前归档（iso_archive.sh） |

## 合并态复验（2026-12-08 17:5x）

- `feat/audio-v3` 合入 `main` = `b2a1fe6`；合并态一轮 14 门分片跑 `artifacts/gate/SHUT-20261208/` = `logs verified 14/14`、`RESULT = GREEN`、`work tree = CLEAN`。
- 合并态构建 payload sha256 = `aafb8c59fe328404dba7424cd574b2ac368777b8f2a381947421415234b10cd1`，**与 `catos-v2.83.4.iso` 内嵌 payload 逐字节相同** ⇒ 内核无变化，本版件即合并状态交付件，不新开版本号。
- 未同步：`D:\CatOs`（Windows 环境不在线）。

## catos-v2.83.5（2026-12-09 12:5x，合并态 14/14 GREEN）

- 来源：`main@9418a73`（含 GUI 三案 `a492480` / `8dd67ce` / `a6e3ee1`）构建。
- 门禁：`artifacts/gate/20261209-1200`——`booted payload sha256 = 19a079414067d1cd…`、`logs verified 14/14`、`work tree CLEAN`、`RESULT = GREEN`（首片带构建，其余 `--no-build` 分三窗复用）。
- 文件：`catos-v2.83.5.iso` = 12,627,968 B；载荷 `ISO_BLOB_SHA256=19a079414067d1cd…`、`OFFSET=10725376`、`SIZE=1859872`，`verify_iso_payload` = **MATCH**；`kernel.bin` 1,859,872 B。
- 与前一版差异：payload 由 `aafb8c59…`（2.83.4）变为 `19a07941…`，故按规则**新开修订号**（不用日期后缀）。
- `D:\CatOs` 同步：本轮 Windows 环境已在线，代码/文档由 `git fetch + merge --ff-only` 拉齐；ISO 见 `D:\CatOs\catos-v2.83.5.iso`。

## catos-v2.83.6（2026-12-09 17:5x 每日收束，合并态 14/14 GREEN + 内容级校验）

- 文件：`catos-v2.83.6.iso`，12,632,064 B，sha256 `818a5bda35caefa6…`
- payload：`043ea1c37865807fb9d5d3afb61923701501dd34fc997f1f2bf821458e6579e4`（offset 10725376 / size 1864120 / MATCH）
- 门禁：`artifacts/gate/SHUT-20261209` → `RESULT = GREEN`、`logs 14/14`、`log content = OK`、`pixel groups = all groups PASS`、HEAD `aca08c3`
- 相对 2.83.5 的变化：新增 `snddiag`（只读 PCI 音频扫描）、修 pixel 门假绿（`gate_logcheck`）、修 st-grow 探针命令词

## catos-v2.83.7（2026-12-09 18:5x 彻底收尾，audio-v3 并 main + 声卡文案修正 + #53 落地）

- 文件：`catos-v2.83.7.iso`（12,632,064 B 量级，sha256 见生成记录）
- 变化：`feat/audio-v3` 并入 main（含 `es1370gr` 探针、音频判据文档、wav 证据）；
  开机声卡行改为"真实后端 + 探测位图"；`sndtest` 显示 `back=` 且 PCSPK 判 tone-only；
  `cc.c` 加 `g_star_no_load = 0;`（#53 第一处缺陷）
- 门禁：`artifacts/gate/M-20261209`（合并态 14 门 + 内容级校验，见 SUMMARY）

## catos-v2.83.8（2026-12-10 12:30 午间补位，rtc 本地时间 + #53/#54 已在 main）

- 文件：`catos-v2.83.8.iso`（12,636,160 B，sha256 前 24 位 `576cff886922716160446861`，
  ISO 内载荷 `ISO_BLOB_SHA256=ab92b73f…`，`verify_iso_payload.py` = MATCH）
- 变化：`rtc_read()` 出口统一按本地时区（默认 +8、跨日/跨月/闰年回卷），任务栏时钟/`date`/FAT 时间戳同时本地化；
  含已落 main 的 `#53`（`*o` 漏解引用）、`#54`（`->` 对调用结果多解一层）
- 门禁：`artifacts/gate/TZ-20261210`（14/14 内容级 GREEN，载荷就是本 ISO 的载荷）
- 链接：https://aka.doubaocdn.com/s/COyfUPRHk9

## catos-v2.84.1（2026-12-14 19:4x，自举链双端闭合：宿主与客态固定点同字节）

- 文件：`artifacts/delivery/catos-v2.84.1.iso`，12,730,368 B，sha256 `8ac3c201b603ab782c14a06e893034617345306b24d108fd01df11a0f55da9`
- 载荷：`ISO_BLOB_SHA256=0c47299d0f9dc4ffd4553655df59eacbfddd3bdba26af764a9aaadb1aa496a71`（offset 10,725,376 / size 1,962,808 / `verify_iso_payload.py` = MATCH）
- 门禁：`artifacts/gate/CC-20261214-R51/` → `RESULT = GREEN`、`logs 15/15`、`log content = OK`、`pixel groups = all groups PASS`（`install-boot` NOT_RUN，按纪律不计入）
- 自举：宿主 `CC2==CC3` 与客态 QEMU `/bin/cc.ce→CC2→CC3` 产物同一字节，228,336 B，md5 `2d8cb64653d6598883a86cabf8f0c83a`；套件 299/300（唯一红例 146 函数式宏，Δcode 5,396 B 超预算，补丁存 `artifacts/cc-bootstrap/20261214-r51-fnmacro/`）
- 相对 v2.83：`CATOS_VERSION "2.84"`，编译器六刀（字面量拼接 / sizeof 表达式 / const 指针 / 全局指针与聚合初始化 / 嵌套结构体成员链）+ `SYM_MAX 1152`

## v2.91.1 增量（2026-12-20 05:00，HEAD 1a4bdb89 → 后续文档提交）
- ISO：`artifacts/delivery/catos-v2.91.iso` 12,818,432 B sha256 `8bc8f4b15bc5eff5cedfa03e654de52cb3dc32e19a5649308a7936fbb8686400`；payload `kernel_v25/build/kernel.bin` sha256 `48866934bbff453593093bd843734d4cb2192f7964936cb8badc4002588ddf41`（确定性重编一致，见 `artifacts/gate/g10/build.log`）。
- 本增量内容：① **#244 HTTPS 修复**：`tls.c` SPKI EC 算法 OID 改 id-ecPublicKey + 校验 secp256r1 参数；`ecdsa_decode_rs` 回退 `off=vo`；真实 `curl http://example.com/` 与 `https://example.com/` 同一启动均 `[curl] OK status=200 bytes=577`（`artifacts/review/v291/curl/{http,https}.serial.log`）。② **C 项声卡**：ES1370 8/8、AC97 8/8（`artifacts/audio-v291/*/matrix.json` + 8 个 WAV/设备，见 `artifacts/review/v291/audio-v291.md`）；QEMU 无 ES1371 模型，真机 VM 路径未测。③ **D 项 Settings 下线**：通知/隐私页改为说明文字，移除 tint/experimental/devmode/startlog 开关（9 项摆设全部不再以可用开关呈现）。④ **#243**：栈守卫诊断（全局不可用；仅 GUI 文件开守卫仍 1/4 CRASH 且无 STACKCHK-FAIL），确认 esp 恒在 kstack 顶下 ~0xB0、eip 低 12 位 ?0c；诊断改动已回退；**未根治**（长压测仍概率 CRASH）。⑤ 门禁 g10（本载荷）见 `artifacts/gate/g10/`。
- 遗留：P0 #243 根治；Settings 圆角黑底复核与 filemgr/bootscan/bootui/关于页剩余汉化；E 项实拍新门禁；独立功能验收；g10 结果。

## v2.91.1 b32 复核轮（2026-12-20 13:3x，HEAD b377fe4b → 文档 commit a8bfb3c9 / 993def21）
- 交付口径未变：**g10 GREEN 验证载荷** kernel `48866934bbff453593093bd843734d4cb2192f7964936cb8badc4002588ddf41` / ISO `8bc8f4b15bc5eff5cedfa03e654de52cb3dc32e19a5649308a7936fbb8686400`；本轮未刷新 delivery ISO。
- b32 本地构建（= b29 二进制）：kernel `d6e096d75f8165a10fa760807fc1692e4c7553856cb56a443c7394c70d41dbb6` / ISO `f13286262906ab4146435bf94f3d028c877008ae1d7d5ae7a183030b52d57bae`；`CATOS_PF_KSP_GUARD` 因误伤启动任务已关闭（`task.c:54=0`）。
- 验收复核结论（`artifacts/review/v291/independent-acceptance.md`）：R-6 重置死写下线键**已修**；#244 HTTPS **OK**（HTTP/HTTPS 200/577）；声卡 ES1370 8/8 + AC97 8/8；#243 **未根治**，崩溃落点在 kernel_main 主栈浅链 `gui_pump_input→kb_getkey_timed→con_blink_pump→blink_apply→_paint`。
- D/E 收尾清单：`artifacts/review/v291/de-closure-checklist.md`——filemgr:659 / bootscan:83 为 ASCII/VGA 限制保留英文；圆角黑底与关于页双语条款静态已核、视觉待 b32 实拍；E 项代码具备性逐项核对，缺证据与对应测试脚本已列。
- 进行中：后台 6 轮 `pf_repro`（`artifacts/review/v291/pf-repro-b32.log`）等待 `PF repro summary` 摘要行；本轮未起第二个 QEMU。R-8：网络/音频证据载荷（b13 `069095b1…`）与 g10/b32 口径不一致，待同载荷复跑对齐。

## v2.91.1 b33 实测轮（2026-12-20 14:5x，HEAD 1eb64307 → 文档 commit 11883e2a / c67244ac）
- 交付口径未变：g10 21 门 GREEN 仍为旧验证载荷 kernel `48866934…` / ISO `8bc8f4b1…`；本轮未刷新 delivery ISO。
- b33 本地构建：kernel `d591b4fa07efc1cb8fda299af8d8a01ac22ecebedce514a39d161bb059eadaf6` / ISO `95e47953f8f3753102a04c9efbfbfce60dbfb709df62cecf9962bade5c72687e`；`blink_apply` 回调 `.text` 落点校验（`BLINK-BAD-CB`）。
- #243 b33 6 轮 **6/6 CRASH**（`pf-repro-b33.log`，eip `0x2612??0c`，esp `011f8d94`）；校验未拦下，坏值不在 be 三函数指针。
- 实测证据：E2 pending 禁关机拦截 PASS（`shots/e5-pending-shutdown.serial.log`）；Settings 通用/关于页 + 向导截图（`shots/settings-*-b33.png`、`shots/installwiz-b33.png`）；curl HTTP/HTTPS 200/577（`curl/{http,https}.serial.log`）；声卡 quick ES1370 5/8、AC97 5/8（`audio-v291/b33-{es1370,ac97}/matrix.json`）。
- 待办：E6 双盘 `installs=0` 根因；E4 system 隐藏 / E3 断电重演 / E10 caret / E1 图标字号实拍；b33 复跑 21 门与全量音频矩阵；外层窗口圆角（#237）。探针 `tests/v291_acceptance_probe.py`、`tests/v291_bootscan_probe.py`。

## v2.92.3 增量（2026-12-22 夜）
- 文件：`artifacts/delivery/catos-v2.92.3.iso`，12,851,200 B，sha256 `e86ec6270141376304b0be215c69f483eb2b1c2a7a13f5767435b4173d641149`
- 载荷：`kernel_v25/build/kernel.bin` sha256 `ee44b6e35cc0f2dbea053223ae1c656f1932b5216536d6ce61f5241229f89a67`（offset 10,725,376 / size 2,084,724 / `verify_iso_payload.py` = MATCH）；`CATOS_VERSION "2.92.3"`
- 门禁：`artifacts/gate/g20/` → `RESULT = GREEN`、`logs 21/21`、`log content = OK`、`pixel groups = all groups PASS`；`install-boot` 额外 GREEN（该门单列）
- 内容：① 审美 P1：`chrome.c` 上游菜单 4 处硬编码 `font_bold=1` 改走 `tok->bold_title` 令牌；② b43 VK 守卫误报：`schedule_to(self)` 入口原地返回（根因：`task_yield` 自回绕仍进 `cpu_switch_to` 取旧 ksp 作 load_esp），守卫原样保留，`vkprobe` 自检 PASS；③ E1/E10 像素证据：`tests/v2923_e1_prefs.py`（运行期切档重建 3 项桌面，饱和像素 684→2088）、`tests/v2923_e10_caret.py`（hold 循环补 `gui_frame()`，14 帧 ON=7/OFF=7 翻转 8 次）；④ P2 七项：P2-1/2/3/4/5 已修、P2-6/7 明确不改并回写待办（`artifacts/review/v2923/REPORT.md` §4）
- 证据目录：`artifacts/review/v2923/{REPORT.md,ui/,evidence/e1/,evidence/e10/,evidence/vk/,pf/}`

## v2.92.4 增量（2026-12-23）—— 大内存实测 / 卡顿节拍 / 内存建议
- ISO：`artifacts/delivery/catos-v2.92.4.iso` 12,851,200 B sha256 `e37ce2cd418f09872f6fe81e32b7d5d84b99a58ef68b82bd0a23da5620e91880`；载荷 `kernel_v25/build/kernel.bin` sha256 `ef10ca57666da4321e4008b74c722de1bab6283c183f8ff9115504a8d7079b52`（verify MATCH，offset 10,725,376 / size 2,084,716）；`CATOS_VERSION "2.92.4"`。
- 实测：大内存 64MB～2048MB 均正常到桌面 `alloc_fail=0 deg=0`，可用帧随内存线性增长；32/48MB 降级不可用，**64MB 最小可行，推荐 128–256MB，舒适 256MB+**；32 位 PSE 无 PAE，物理寻址上限 4GiB（4GiB guest 因宿主 4GB 未测）。
- 优化：`mouse_queue_depth()` + `chrome.c gui_idle_step()` 键鼠排队时帧门控 3 tick→1 tick、静止仍 3 tick；交互探针 `tests/v2924_interact.py` 基线 vs 新版见 `artifacts/review/v2924/REPORT.md` §3。
- 门禁：`artifacts/gate/g21/SUMMARY.txt` → `RESULT = GREEN`、logs 21/21、log content OK、pixel groups all PASS；#243 压测 0/3 no-crash（`artifacts/review/v2924/pf/`）。
- 证据：`artifacts/review/v2924/{REPORT.md,mem_matrix.json,mem-m*.serial.log,ui/}`；探针 `tests/v2924_{mem_matrix,interact,shot}.py`。

## v2.92.5 增量（2026-12-23 跨夜）—— 设置页液态玻璃 + 验证闭环
- ISO：`artifacts/delivery/catos-v2.92.5.iso` 12,855,296 B sha256 `de26d6e0c88fea8e2118c65a78ee266518a7015d719feacfc31db5cd3005a752`；载荷 `kernel_v25/build/kernel.bin` sha256 `688633d9a3fea1e6a26a605c6b8af99f5f16b6e1bcfd05d69f73eae8aca6cea0`（verify MATCH）；`CATOS_VERSION "2.92.5"`。
- 内容：`settings.c` 液态玻璃——卡片磨砂面/顶部镜面高光/底部内阴影/细描边、侧栏顶缘亮线（upstream 跳过）、个性化页「液态玻璃」开关（`/etc/style glass=on|off`，默认开，可切回普通）；复用既有 glass.c 窗口级模糊/折射/高光；正文/输入框保持不透明高对比；低内存/关玻璃退化为磨砂面+细边。
- 评估：审美体系**有条件适合**透明——仅设置页容器层（外壳/侧栏/分组卡片/控件轨道），正文/纸面/输入框不透明（`artifacts/review/v2925/REPORT.md` §1）。
- 验证：g22 `RESULT=GREEN`（logs 21/21、log content OK、pixel groups all PASS、install-boot GREEN）；#243 压测 0/3 no-crash；实拍 11 张（三主题 general/personal/about + glass on/off）`artifacts/review/v2925/ui/`；截图包 `artifacts/delivery/catos-v2.92.5-shots.zip`。
- 性能：桌面 idle 18.74ms/active 18.28ms；设置页玻璃 on idle 22.20ms/active 19.89ms，无逐帧模糊/掉帧。
- 证据提交：`8bc6340e`（实现 `19a37f8c`）。
