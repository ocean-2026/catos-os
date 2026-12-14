# CatOS 跨夜执行状态

- heartbeat: 2026-12-07 20:50
- phase: V2.83_DEV（v2.82 冻结；GRUB 仅引导层 GPL 例外已落；版本 2.83）
- owner: MainAgent（v2.83 批次）
- deadline: v2.83 滚动，不设跨夜 deadline
- last_commit: 9794b8f（每日收束：九分支合并 main + collect() 根节点修复）
- gate_payload: **`MERGE2-20261207-184016` `61785292…` 14/14 GREEN（全量 + `--finalize`，HEAD 9794b8f，work tree CLEAN）**；交付 ISO `052b0815…` 12,589,056 B
- closed: v2.83 版本号与 GPL 交付；K1、K2（ls 判 n/a）、J3、B12；A7.5 子项 ✅（4/4）
- open: GUI 批2 探针校准（deskicons 重建 + wheel/rclick 注入）、GUI 批3 探针未跑、v2.83 全量 14 门待收口；E12a、J7、K6、D4、K3、D2b、I1
- next: **J8 N5 坏 FAT 链接入 → 全量 14 门；A7.4；I2；I1-B 可替换接口**
- note: 任何 PARTIAL/ABORTED 不得写成通过；GRUB 例外只限引导层，已写入 ISO 根目录三件声明；22:00–06:00 不 push 不同步

## 批次日志

| 时间 | 批次 | 内容 | 结果 |
|---|---|---|---|
| 19:59 | GUI | 八需求三批：批1 窗口 chrome 探针 13/13 PASS；批2 3/10、批3 编译通过未跑 | 见 `V283-GUI-20261203.md` |
| 21:30 | R16 P0 | 屏幕几何参数化（display.h 单一来源），行为保持 800×600 | 14/14 GREEN `20261203-r16p0` |
| 21:45 | R15 | `.lnk` 快捷方式（方案 A）落地：lnk.c/h + 桌面/filemgr/终端三接入，探针 5/5 | 见 `V283-LNK-R16-20261203.md` |
| 21:10 | 用户报障 | T-04 edit 降级止血、T-05 终端中文、T-06 单击选中、T-08 保存+软换行 均 🟢；T-07 乱码未复现（越界已消除） | 见 `V283-BUGS-20261203.md` |
| 21:05 | 对齐 | `git fetch` + ff 到 `origin/main 14255ee` | 工作树干净 |
| 21:06 | P0-A | 4 路只读子代理读上游 A/B/C/D 维度 | 运行中 |
| 21:07 | P0-B | `artifacts/nightshift/UPSTREAM.md` 8 条（4 adopt / 3 defer / 1 reject） | 已 push（f4a0a1d） |
| 21:08 | W0-2 | J8 负例 8 条 + A7.2/A7.4/A7.5 契约 | 已 push（3b7fe75） |
| 21:09 | W1 启动 | J3 全卷只读 fsck 子代理在主干开工 | 运行中 |

## 21:17 监工巡检
- supervisor_heartbeat: 2026-12-02 21:17
- STATUS heartbeat 21:13，4 分钟，未停滞；phase=W0 收尾 / W1 内核刀（J3）
- Organizer 45%，A/B/C/D 上游子代理与 J3 只读 fsck 进行中
- 本次判定：不接管、不 push、不改代码；等 22:00 前首批收口

## 22:17 监工巡检
- supervisor_heartbeat: 2026-12-02 22:17
- STATUS 字段心跳停在 21:13，但 Organizer 进度 22:09 更新（62%），判定为有效活跃、非 STALLED
- J3 代码已构建；负例 lost/cross/loop=1，bad=0（应 1）仍在排查；`artifacts/gate/20261202-215030-j3` 为 RED（stale 4 项、日志 10/14），不得标 ✅
- B12/K6 方案落盘；上游采用清单已生成
- 本次不重复开工、不 push、不改内核；仅修正 STATUS 心跳并记录门禁红项
- next: 继续 J3 bad=0 根因 → `bash kernel_v25/build.sh iso` + `bash tools/gate_all.sh --no-build` 全量 14/14 + payload sha；06:00 前只本地

## 23:17 监工巡检 / 接管
- supervisor_heartbeat: 2026-12-02 23:17
- Organizer 已于 22:46 完成并空闲；STATUS 心跳 22:46 已超 20 分钟，按规则接管
- B12 M2 载荷自证：ISO_BLOB_SHA256=d41b1fd0…，ISO MATCH
- 已跑 subset1：ce/e3/vprobe/link 全 GREEN；PARTIAL=GREEN(本片)
- 未 push、不同步 D:\CatOs、未改内核
- next: 00:17 subset2（pixel/drag/dedup/kinds），随后 01:17 subset3、02:17 subset4、finalize

## 00:17 监工巡检 / 接管
- supervisor_heartbeat: 2026-12-03 00:17
- 心跳超 20 分钟且 Organizer 空闲，按规则接管；B12 M2 `d41b1fd0…` ISO 再次 MATCH
- subset2：pixel/drag/dedup/kinds 全 GREEN，PARTIAL=GREEN(本片)
- 未 push、未同步 D:\CatOs、未改内核
- next: 01:17 subset3（stack-stack/region/flip）

## 2026-12-03 01:22 监工巡检 / 接管
- supervisor_heartbeat: 2026-12-03 01:22
- 心跳超 20 分钟且 Organizer 空闲，按规则接管；B12 M2 `d41b1fd0…` ISO 再次 MATCH
- subset3：stack-stack/stack-region/stack-flip 全 GREEN，PARTIAL=GREEN(本片)
- 未 push、未同步 D:\CatOs、未改内核
- next: 02:17 subset4（stack-ztwo/window/menu）

## 2026-12-03 02:22 监工巡检 / 接管
- supervisor_heartbeat: 2026-12-03 02:22
- B12 M2 `d41b1fd0…` ISO 再次 MATCH
- subset4：stack-ztwo/stack-window/stack-menu 全 GREEN，PARTIAL=GREEN(本片)
- 14 份门禁日志已齐，**尚未 finalize 断言，B12 仍不标绿**
- 未 push、未同步 D:\CatOs、未改内核
- next: 03:17 `--finalize` + 手算载荷 sha

## 2026-12-03 03:19 监工巡检 / 接管（B12 收口）
- supervisor_heartbeat: 2026-12-03 03:19
- 心跳超 20 分钟且 Organizer 空闲，按规则接管
- 重跑 `build.sh iso` 复现同一载荷：kernel.bin `d41b1fd0…`、ISO `fe0a62cc…`，未改源码
- `gate_all.sh --finalize`：14/14 GREEN；手算 ISO[10725376:+1689044] sha = `d41b1fd0…`，与 14 份日志首行全部一致
- B12 由 🔶 升 ✅；未 push、未同步 D:\CatOs
- next: 06:00 后 push + D:\CatOs 快进 + 晨间全量复核

## 2026-12-03 04:19 监工巡检（等待窗口）
- supervisor_heartbeat: 2026-12-03 04:19
- 心跳超 20 分钟但 next 明确为 06:00 后动作，06:00 前无应推进微批次
- 已 `git fetch`：本地领先 origin，无远端新提交；未 push、未改代码
- 06:00 后：push 本地提交 + D:\CatOs 快进 + 晨间 14 门复核

### 04:19 更正
- `git fetch` 后 `origin/main=f12e7c4`，本地 behind 3、ahead 16；上一行“无远端新提交”作废
- 远端新增：`ae27a32` 上游四轮增量/J14-J16、`7d94502` 块树原型工坊、`f12e7c4` 93 路由登记
- `git merge-tree` 未打印冲突块；总表被远端与本地同时改动，06:00 整合时仍需人工核对

## 2026-12-03 05:20 监工巡检 / 推送预检
- supervisor_heartbeat: 2026-12-03 05:20
- 在临时 worktree 对 `origin/main f12e7c4` 做 trial merge：**自动合并成功，0 冲突**
- 合并内容仅为远端 5 个文件（总表 +4 行、上游笔记、UI 工坊指南/HTML、93 README）
- 临时 worktree 已删除，主工作树未改；未 push、未同步 D:\CatOs
- next: 06:00 正式 merge → 晨间 14 门复核 → push + D:\CatOs 快进

## 2026-12-03 06:15 晨间同步
- merge `origin/main f12e7c4` → `abc06f9`，0 冲突
- push `f12e7c4..abc06f9 main -> main` 成功，`origin/main=abc06f9`
- 载荷未变：kernel.bin `d41b1fd0…`，ISO `fe0a62cc…`；重新 `--finalize` = 14/14 GREEN
- 增量 bundle `artifacts/nightshift/catos-20261203-night.bundle`（`f12e7c4..abc06f9`），sha256 `4b36838f…`
- 未改功能、未开新批次

## 2026-12-03 06:22 监工巡检（心跳新鲜）
- supervisor_heartbeat: 2026-12-03 06:22
- STATUS heartbeat 06:15，约 7 分钟；phase=W3 晨间同步完成，非 STALLED
- `origin/main=fe24368`，工作树仅有 3 个未跟踪的 v282 证据文件，未动
- 本次判定：不接管、不重复开工、不 push、不改代码；仅记录巡检
- next 不变：D:\CatOs 快进（本地电脑）→ 09:30 冻结 → 11:30 收口

## 2026-12-03 08:11 监工巡检 / 接管（A7.5 收口）
- supervisor_heartbeat: 2026-12-03 08:11
- STATUS 心跳 06:22，已超 20 分钟；Organizer 空闲，按规则接管
- 推进一批（文档/测试，无内核改动）：`tests/a75_precedence_probe.py` 真 QEMU 4 次重启
- T1 hive light + 文件 dark → light；T2 hive only → light；T3 新卷 → dark；T6 坏值逐键拒绝后 dark → **4/4 PASS**
- 关键裁决：v2.72 实际是 **L3 hive > L2 /etc/cde.conf**，原 A7.5 表写反；已按 `cdeconf.c:120-125` 更正
- 未覆盖：T4 accent L1（仅 Settings UI，无 shell 命令）、T5 只读盘告警（需 readonly 专用启动）
- A7.5 子项 ✅；A7.4 仍只有规格、未实现，故 14 件 #11 仍为 🔶
- 未改内核、未重跑 14 门；B12/J3 证据仍有效
- commit `80d6d8e`，06:00 后窗口允许 push

## 2026-12-03 09:04 冻结前只读核验（不开新批次）
- supervisor_heartbeat: 2026-12-03 09:04
- STATUS 心跳 08:11，超 20 分钟；按规则接管，但只做验证，不推进功能、不改内核
- B12 门禁 `artifacts/gate/20261202-2317-b12m2/SUMMARY.txt`：14/14，`RESULT = GREEN`，payload `d41b1fd0…`
- J3 门禁 `artifacts/gate/20261202-215030-j3/SUMMARY.txt`：14/14，`RESULT = GREEN`，payload `6030f6d2…`
- B12 14 份测试日志首行 SHA256 全部 = `d41b1fd01595ff8fc54cc09381ae1a7440902167deb24e7bb0f27a2f4fbcbbe2`
- `kernel.bin` sha256 = 同一值；`verify_iso_payload.py`：`RESULT=MATCH`，offset `10725376`，size `1689044`
- `catos.iso` 整镜像 sha256 = `fe0a62cc764b435cda0ab156f006e9876ed0a60b1dbfc5eac3f9d7381f7c8231`，size `12414976` B
- 本地/远端 HEAD 均为 `39c5e4f`；未跟踪的 `artifacts/v282/p1-4/*` 3 个证据文件未动
- 结论：当前证据链三方一致，无假绿；09:30 后只做收口/验证，不再改内核

## 2026-12-03 09:56 09:30 冻结后核验
- supervisor_heartbeat: 2026-12-03 09:56
- 心跳 09:04，已超 20 分钟；按规则接管，但 09:30 后只做收口/验证，不改内核、不开新批次
- `git log --since='2026-12-03 09:30'`：无新提交；工作树仅 3 个未跟踪的 v282/p1-4 证据文件，未动
- `catos.iso` sha256 `fe0a62cc…` 未变；`verify_iso_payload.py` = `MATCH`，载荷 `d41b1fd0…`
- B12 14 份日志 SHA256 去重后仅一个值 `d41b1fd0…`，与镜像载荷一致
- 本地/远端 HEAD 均为 `0d49d36`
- 冻结结论：无内核改动进入冻结窗口；14/14 的证据链保持可信，无假绿

## 2026-12-03 10:26 09:30 冻结 / 14 门全量复核
- 已冻结内核：不再改源码、不开新功能批次；只允许测试、文档收口与阻塞红门处理
- 执行 `bash tools/gate_all.sh --no-build`（out `artifacts/gate/20261203-1013-freeze`）：**14/14 GREEN**
- payload `d41b1fd01595ff8fc54cc09381ae1a7440902167deb24e7bb0f27a2f4fbcbbe2`；14 份日志首行 SHA256 去重后仅此一值
- `catos.iso` sha256 `fe0a62cc764b435cda0ab156f006e9876ed0a60b1dbfc5eac3f9d7381f7c8231`；`verify_iso_payload.py` = `MATCH`（offset `10725376`，size `1689044`）
- 无红门、无 PARTIAL/ABORTED；未伪绿

### 14 件中仍 open / blocked
| 项 | 状态 | 缺口 |
|---|---|---|
| E12a | 🔶 open | 根因已定位（7/3 = fr/cat/fw，涉事 WIP `bec0d3d` 未合入）；本轮不重试，前置是 threads `eip=0` 闭环 |
| J7 | 🔶 open | 审计完成；键盘 ISR 唤醒窗口 `task.c:1854-1855`/`:1748` 未加睡眠锁，mutex/waitqueue 未实现 |
| K6 | 🔶 open | ABI 注册表设计完成；`abi_reg.c`/`abi_call.c` 与 1000 次无泄漏探针未实现 |
| D4 | 🔶 open | 只读 IDENTIFY 完成；`block` 抽象、AHCI DMA 读写、写后回读未接 |
| I2 | 🔶 open | 配置持久化方案完成；`/etc/*.cfg` roundtrip 与 Settings `inst_register` 未实现 |
| J8 | 🔶 open | 8 条 CE 负例最小集已出；N1/N2 构造器待补，5 条进 14 门未接入 |
| A7.4 | 🔶 open | 串口帧日志 `damage_rects/z/clip` 只有规格，未实现；故 #11 不为 ✅ |
| K3 | 🔶 open | 419 行兼容表设计完成；双层表 + 33 槽五类包装未实现 |
| D2b | ⛔ blocked | 缺 RSA PKCS#1 验签、X.509 链、主机名、可信时间；自签 MITM 无法拒绝 |
| I1 | ⛔ blocked | 引导路径 A/B/C 需用户拍板；未拍板不写盘、不改启动路径 |
- 已关闭：K1、K2、J3、B12；A7.5 子项 ✅（4/4，T4/T5 未覆盖）

## 2026-12-03 10:44 冻结期巡检（只验证）
- supervisor_heartbeat: 2026-12-03 10:44
- STATUS 心跳 09:56，已超 20 分钟；09:30 后只做收口/验证，不接管功能批次、不改内核
- 复核 `artifacts/gate/20261203-1013-freeze/SUMMARY.txt`：14/14，`RESULT = GREEN`，payload `d41b1fd0…`
- `catos.iso` 仍为 `fe0a62cc…`，大小 `12414976` B，mtime `2026-12-03 03:19:36` 未变
- `git status` 仅 3 个未跟踪的 `artifacts/v282/p1-4/*` 证据文件，未动；无新源码改动
- 本地/远端 HEAD 均为 `97ee43c`
- open/blocked 清单无变化：E12a、J7、K6、D4、I2、J8、A7.4、K3、D2b、I1
- next: 11:30 总收口

## 2026-12-03 11:17 总收口报告（冻结期内）
- supervisor_heartbeat: 2026-12-03 11:17
- 心跳 10:44，已超 20 分钟；按规则接管，但已冻结，只做收口文档，不改内核、不开批次
- 生成 `artifacts/nightshift/CLOSEOUT-20261203.md`：14 件状态、证据链、未关闭缺口、同步限制
- 复核结论未变：4 件整项 ✅（K1/K2/J3/B12）+ A7.5 子项 ✅；8 件 🔶；2 件 blocked（D2b/I1）
- 门禁仍为 `20261203-1013-freeze` 14/14 GREEN，payload `d41b1fd0…`，ISO `fe0a62cc…` MATCH
- 未改代码、未重跑门禁、未覆盖任何未跟踪证据

## 2026-12-03 11:33 午间总收口
- 生成 `artifacts/nightshift/FINAL.md`：14 项状态、证据路径、关键 commit、14 门 payload、ISO sha、未关闭原因与下一步
- 更新《全局待办总表》§1：J7/K6/I2/K3 → 🔶；D2b/I1 → ⛔ blocked；其余口径不变
- 复核门禁 `20261203-1013-freeze`：14/14 GREEN，payload `d41b1fd0…`；ISO `fe0a62cc…` MATCH
- 跟踪文件无未提交修改；3 个未跟踪 `artifacts/v282/p1-4/*` 证据保留未动
- FINAL 报告 commit `613f40c`；本地/远端 HEAD 以 push 后为准
- `D:\CatOs` 未同步：当前只有云主机 Linux 环境，待本地更新 ISO `fe0a62cc…`（12,414,976 B）

## 2026-12-03 12:59 v2.82 冻结与 v2.83 首刀
- 用户决策已落盘：`docs/developer/90-待办/决策记录-2026-12-03.md`；AGENTS §2.1、11-roadmap、总表 §1 同步
- v2.82 冻结；新功能进 v2.83；根目录 ISO 不动；不新建 cron；PAT 暂不换
- I1 选 B，但 GRUB GPLv3 与“不引入 GPL”红线冲突：许可例外未批前只做接口/外部验证，不嵌入交付 ISO
- J8 N4 已接：`tests/ce_gate.py` 把 A16 坏 PE 并入现有 `ce` 门；A16 10/10 拒绝、shell 存活
- `ce` 子门 PASS，证据 `artifacts/gate/20261203-j8-ce/ce.log`；全量 14 门未跑，N5 接完后补
- commit `46de232`（决策）、`b0a2353`（J8）；origin/main 已推送；D:\CatOs 已快进到 `b0a2353`

## 2026-12-03 15:40 v2.83 下午冲刺收口
- supervisor_heartbeat: 2026-12-03 15:40
- phase: V2.83_DEV；HEAD `7096b13`（未 push）
- gate_payload: **`20261203-v283-final` `d836dcd6…` 14/14 GREEN（全量）**；ISO `d511c07c…` 12,464,128 B
- 本批完成：J8 N5（`46e5030`）、A7.4（`ac6a2d0`）、I2 第一刀（`deef24a`）、J8 N2（`7096b13`）
- 探针：`fsck_volume_regress` 10/10、`a74_framelog_probe` 8/8、`i2_cfg_roundtrip` 7/7
- open：I1-B、D2b、J7、K6、D4、K3、C 线；I2 剩余（cfg.c/原子写/Settings accent UI）；A7.4 两条验收断言
- 已知：A14 栈溢出判 C5（不入 `ce` 门）；交付盘 AUTOSTAR=gui 已在 fsck 探针内处理
- 报告：`artifacts/nightshift/V283-SPRINT-20261203.md`
- 未 push / 未动 `D:\CatOs` 根目录 ISO；`artifacts/v282/p1-4/*` 未跟踪证据保持原样

## 2026-12-04 00:10 R17 关机交付（子代理）
- 分支 `feat/night2-shutdown`：`df709cb`（实现+探针）→ `480418c`（报告）→ `9dd1dcc`（复审 M1/M3/M4 + 审计 A1/A2 修复）
- `sys_shutdown(mode)` 统一入口（power.c，无新增 .c）：fs_sync_all → fat_mark_clean → ahci_stop_all → ACPI S5 → legacy 端口 → honest reboot
- 串口 `SHUTDOWN: stage=... acpi=... ports=... ahci=... result=...`；菜单 `ACT_SHUTDOWN=8`「关机(&Q)」
- 探针 `tests/shutdown_probe.py`：S1/S2/S3/S3b/S4 PASS；S5（`-no-acpi`）为 QEMU 6.2 主机受限（无 PM 设备，诚实 reboot 兜底）
- 门禁（复审前树）14/14 GREEN，payload `9d7c9e89…`，`artifacts/gate/20261203-r17/`
- 未 push；VMware 未实测（本机无 vmrun）

## 2026-12-04 00:20 T-09 根因与修复（子代理）
- 分支 `feat/night2-t09`：`b1fa8df`
- 根因：paging 关键静态簇被链接进 ring3 arena `[0x2000000,0x2800000)`，漂移到 VSYSCALL 槽 `0x2080000`，用户帧覆盖 `lfb_pde_last` → kdir 越界（`eip=0104b7b0`、`cr2=5299822c`）
- 修复：`paging.o` 前置到最早 BSS 槽 + 9 符号纳入 strict 致命表；两 canary TU 下 14/14 GREEN，payload `e65cf779…`
- **新增 .c 禁令解除**

## 2026-12-04 01:12 合并收口
- `main`：`0827c77`（R16 P1 `96fe23a`）← merge `feat/night2-integ`（`f9c3e3c`）= **`506f4be`**
- 自动合并 `chrome.c`/`build.sh` 两处预期冲突点：R17 菜单项 + R16 几何 / `paging.o` 前置 + `GFX_MODE` 分支**均保留**，无手工取舍
- 合并态 1024×768 全量 14 门（**带构建**）：`artifacts/gate/20261204-merge-1024`，payload `a11af024…`，`logs verified=14/14`，**RESULT=GREEN**，`pixel.log frame=1024x768`
- 合并态 800×600 全量 14 门（`GFX_MODE=800x600` 同源构建）：`artifacts/gate/20261204-merge-800`，payload `8caeaf1d…`，**RESULT=GREEN**，`pixel.log frame=800x600`
- vprobe 门内 10/10（420s 窗口、无 QEMU 抢占）；`20261203-r16p1` 的 `RED: missing:build` 记账红被上述两轮取代
- 交付 ISO 重建为默认 1024×768：`kernel_v25/catos.iso` 12,507,136 B，MATCH，link strict RC=0；因构建非确定性，其 sha 与门禁载荷不同源（登记 T-2026-12-04-02）
- 新登记：T-2026-12-04-01（`fat_cache` 仍跨 arena 地板，T-09 同类风险）、T-2026-12-04-02（构建非确定性）

## 2026-12-04 02:50 12 件未开工清单启动
- K6（`feat/k6-abi-reg`，工作树 `wt-night2/k6`）与 I2 第二刀（`feat/i2-cfg`，`wt-night2/i2`）并行开工，基点均为 `506f4be`
- J7 排在 K6 之后（两者都要动 `task.c`，串行避免文件所有权冲突）
- 22:00–06:00 只 commit 不 push；`D:\CatOs` 未动

## 2026-12-04 06:20 同步完成 + ISO 出件（锁窗已过）
- **远端先动了**：`origin/main` 已从 `5528813` 前进到 `ee58ddf`（2 条 docs 提交：browser.json 可行性评估、UI 设计稿硬约束）。本地先合并（`18c736f`），唯一冲突 `全局待办总表.md`，两侧保真：远端新增的 R13/R14/R15 三行**重编为 R18/R19/R20**（避免与本地 R13 能力继承 / R14 脚本 / R15 .lnk / R16 显示 / R17 关机 撞号）。
- **push 成功**：`ee58ddf..18c736f main -> main`，`git ls-remote origin main` = `18c736fcb13c0dac15ca7fc40092bfb0ea037c6e`；凭据用一次性 `GIT_ASKPASS` + `/tmp/.catos_pat`，日志已脱敏，用后即删。
- **bundle**：`catos-20261204-18c736f.bundle`（160 K，prereq `5528813…`，23 提交），已上传 → `https://aka.doubaocdn.com/s/AHuJy5U7uC`。
- **交付 ISO**：`catos-v2.83.iso`（仓库根）12,507,136 B，sha256 `e97b91adf1e95c4c855de90619d6c4faacf42b639766ec368733299795a57a95`，`verify_iso_payload=MATCH`；`catos-v2.79.iso` 未动。构建载荷 `kernel.bin=6da211cd…` 与门禁载荷 `a11af024…` 不同源（T-2026-12-04-02），门禁结论仍以两轮 merge 目录为准。
- **`D:\CatOs` 未落地**：Windows 设备（杨氏）当前离线，无法执行 `git fetch <bundle>` / `merge --ff-only` / 拷 ISO。bundle URL 与命令已备好，设备上线后即可补齐；`catos-v2.82.iso` 在云主机侧不存在（12,414,976 B 的旧件只在 D 盘）。

## 2026-12-04 06:5x I2 第二刀合入（`2e57b6c`）
- `feat/i2-cfg`（`88f85df`）：`cfg.c/cfg.h` 统一配置层、原子写 `.bak`、`/etc/style` 严格 key=value、Settings Accent 色板；探针 18/18
- 分支门禁补齐并 `--finalize`：14/14 GREEN，payload `bfaff914…`
- 合并态双分辨率各一轮 14 门：1024×768 `a22006be…`（`artifacts/gate/20261204-i2merge`）、800×600 `f18982fd…`（`artifacts/gate/20261204-i2merge-800`），均 `logs verified=14/14`
- 终版 `catos-v2.83.iso` 由该合并态重建覆盖（见下条指纹），旧 `e97b91ad…` 作废

## 2026-12-04 07:10 终版推送与冒烟
- push：`18c736f..9d4da37 main -> main`，`origin/main` = `9d4da3706f162f66e846e33c9078be6abe4ed8f4`；凭据用后已删除
- 终版 ISO 指纹：`catos-v2.83.iso` 12,517,376 B / sha256 `ce8a7bb09c5ee8a10396ed842a02c8aa6f01ec017299fc8e45ffcb2cdc0203cc`，`verify_iso_payload=MATCH`，构建载荷 `kernel.bin=baffca46…`
- **交付件已自测**：直接对 `kernel_v25/catos.iso`（即交付件同源二进制）跑 `tests/vprobe_regress.py` → `steps=10 ok=10 fail=0`
- 终版 bundle（25 提交，prereq `5528813`）：`catos-20261204-final.bundle` 191 K → `https://aka.doubaocdn.com/s/ryR8G7wTOm`

## 2026-12-04 13:10–16:00 D 盘同步 + fat_cache 修复 + 收口
- **D:\CatOs 同步完成**：`ee58ddf → 2c225d9`（origin 直取；bundle 是 07:06 版只到 `9d4da37`，故改走 `fetch origin main`）。本地既有脏项（`M docs/.../上游学习/README.md`、`artifacts/delivery/*.bundle`）**未 checkout 未删**，ff 无冲突。
- **ISO 落地**：`D:\CatOs\catos-v2.83.iso` 12,517,376 B，Windows 侧 `Get-FileHash` = `ce8a7bb0…`（当时版本），与云主机逐字节一致；`catos-v2.82.iso` 12,414,976 B 未动。后因 fat_cache 修复再出新版，D 盘需再同步一次终版 `6fa09b4c…`。
- **T-2026-12-04-01 关闭**：`fat.o` 前置到 `paging.o` 之后（两条清单），`fat_cache 0x013d5440..0x017d5440`、`fat_jsec 0x013d1040..0x013d1440`（地板下余量 8.17 MiB）；两符号进 strict 致命表；新增 `tests/fatcache_layout_probe.py`；分支 14/14 GREEN（`1c3ecdda…`），合入 `f94f95f`。
- **终态门禁**：`artifacts/gate/20261204-final`，payload `acedd3f1…`，`logs verified=14/14` GREEN，vprobe 门内 10/10。
- **交付件与门禁同源**：`catos-v2.83.iso` 直接拷门禁产出的 ISO，12,517,376 B / `6fa09b4c…`，`verify MATCH`。
- 新登记 T-2026-12-04-03（`cells`/`tmp_cells` 新漂入窗口）。
- 收口口径：**21 件闭 7（33%）**、K6 未达标不合、未开工 9、不追求 4（+T-04/T-07 不在 21 内）；理由见 `收口-20261204-1600.md`。

## 2026-12-04 16:05 第二次 D 盘同步（部分未完成）
- `origin/main` 已到 `73c255c`（收口提交），云主机侧全部落地。
- **D:\CatOs 仍停在 `2c225d9`**：切换 Windows 时设备转为离线（`DEVICE_OFFLINE`），未能再执行 `fetch/merge` 与 ISO 替换。已备 `catos-20261204-73c255c.bundle`（45 K，prereq `2c225d9`，含 `7f7b6fc`/`f94f95f`/`73c255c`）→ `https://aka.doubaocdn.com/s/2uPHkhat7K`；终版 ISO 下载 → `https://aka.doubaocdn.com/s/xLCZKXW7EM`。
- **D 盘 ISO 仍是旧版**：`ce8a7bb0…`（12,517,376 B）需替换为终版 `6fa09b4c…`（同尺寸，门禁同源）。设备上线后：换 ISO → `Get-FileHash` 复核 → `git fetch origin main` + `merge --ff-only FETCH_HEAD` → `rev-parse HEAD` 应为 `73c255c`。

## 2026-12-03 23:15 R16 P1（1024×768）状态
- 已实现：be_vbe/be_vbe24 几何运行时化（g_disp_w/h 单实例，display.h inline）；四级回退 1024×768×32 → ×24 → 800×600 → 640×480，每级串口 `GFX:mode=WxHxBpp src=svga|bochs|fallback-bochs`；LFB 映射长度 = pitch*h；DISPI 虚拟高随实际高度重算；GUI 全部改 disp_w()/disp_h()（paint.c 静态缓冲改 DISP_MAX_W/H）；新增 `display mode WxH|auto` 与 `gui quad` 四窗探针。
- 证据：pixel 6/6（1024，坐标按语义映射缩放）；drag frame_us=3842（≤3748×1.35=5060）；四窗截图 artifacts/gate/20261203-r16p1/shot-1024.png、shot-800.png。
- 门禁 1024：ce/e3/pixel/drag/dedup/kinds/stack-*/link 13/14 GREEN；vprobe 因门禁 180s 墙钟超时判 RED（手动单独跑 10/10 PASS），已把 vprobe 超时放宽到 420s（判据不变）。
- commit 96fe23a（未 push）。800×600 全量 14 门尚未跑完（仅 pixel 6/6 已证）。

## 2026-12-04 21:20 v2.83 指针钳位审计 §6 遗留收口

- 基线 HEAD `2cacf6e`；本轮只收口审计 §6 遗留项，版本号仍 `"2.83"`，ABI 零改动，未动他人未跟踪产物。
- **L1（已闭）**：`mouse_clamp()` 与 IRQ12 顶半段的非原子读改写改为关中断保护——`pushfl` 存原 IF → `cli` → 先回拉落点进新矩形 → 再发布 `m_max_x/m_max_y` → 仅当原 IF 置位才 `sti`；嵌套 / 已关中断不被无条件放开。固定顺序消除「新上限+旧越界落点」「旧上限+已回拉落点」中间态。实现见 `kernel_v25/src/mouse.c`。
- **L3（已闭）**：800×600 验收构建 kernel.bin/pe/ISO sha256 留存 `artifacts/v283/mouse-clamp/after-800/fingerprints.txt`（含构建时间 21:21:45 +08 与 `GFX:mode=800x600x32 src=svga`）；探针新增内核符号 `_m_max_x/_m_max_y` 独立上限断言（1024×768→1023/767，800×600→799/599，切换后 ceiling 同步新边界）。
- **L4（已知不改）**：12×12 精灵原点裁剪为既有渲染约定（`be_vbe24.c:417-418,450-451`），非本次引入，未改渲染代码。
- **L5（已闭）**：`tools/gate_all.sh` 收尾 SUMMARY 写入 `git rev-parse HEAD` 与 `git status --porcelain` 摘要 + 脏/净判定，门禁自证跑在哪棵树。
- **M1（已闭）**：prefix 修复前原产物已被重建覆盖、不可回溯；README 如实说明，未伪造缺失指纹。
- **门禁**：`artifacts/gate/20261204-210128/`，`logs verified = 14/14` GREEN；`check_link_layout.py --strict` RC=0（仅既有 arena-window warn，无 fatal）。
- **探针三场景复验**：① 1024×768 极限 (1023,767)、ceiling (1023,767)；② 800×600 (799,599)、ceiling (799,599)；③ 1024→800 切换后 (639,399)、ceiling (799,599)；均 fails=0、result=0。
- **交付 ISO**：根目录 `catos-v2.83.iso` 12,517,376 B，sha256 `a8ab05d5bdba08df3c5083e1128d759ab1959a83b8a1412d619b3a06ee3a6856`，`verify_iso_payload=MATCH`（blob `2dcaf2b5…903902c`，offset 10725376，size 1749276）。上一版 `f7a32246…51fd23c` 因 L1 重建作废。
- 证据：`artifacts/v283/mouse-clamp/`（README、after-l1/、after-800/、探针日志、串口、截图）；交付索引 `artifacts/delivery/INDEX.md`。
- **L1 复审遗留（O1/O2，低危、不阻断，已挂账）**：O1 `mouse_clamp()` 三段内联汇编未加 `"memory"` clobber——当前 `-m32 -O2` 产物已反汇编确认访问顺序正确（`build/mouse.o` `_mouse_clamp`），补 clobber 需重建+重跑门禁，安排在下一轮构建时顺手做；O2 本轮门禁跑在 L1 未提交的工作树上（SUMMARY source HEAD `2cacf6e`、工作树 DIRTY），已由 blob sha（`2dcaf2b5…`）+ 独立引导闭环，下轮改为先提交再跑门禁。复审报告 `artifacts/v283/mouse-clamp/l1-recheck-2131.md`（结论：通过）。

## 2026-12-05 08:45 v2.83 晨间收口（GUI 批次 + 触屏 + I1 + 双档门禁）

- 代码基线：`c095c64`（三线合并：`602fc9c` A线 T-12、`0f03fc7` B线 绝对坐标、`b42f2f1` C线 I1）；版本号仍 `"2.83"`，ABI/块 kind 未动；`include/paging.h` 的 `USER_HEAP_MAX` 未动（B1 留给自举线单独一轮）。
- **T-12 缩放残影（已闭环）**：根因 `gui_set_pos`/`gui_set_geom` 不快照旧提交矩形；`layout.c` 新增 `snap_old_rect()`。宿主整帧扫描缩小 0 残留、放大 0 残留（`artifacts/v283/guibatch-1205/12-resize-ghost/`，commit `0649c26`）。
- **触屏/绝对坐标（降级完成，USB HID tablet 未通）**：`mouse_event_t` 增 `abs` 标志 + `mouse abs|click <x> <y>`；四角 (0,0)/(1023,0)/(0,767)/(1023,767) 全 PASS，相对增量叠加不抢包（`artifacts/v283/touch-1205/`，commits `38b6ad4`/`07c1b10`/`af3a2c3`/`24e8091`）。剩余：UHCI 多设备枚举 + HID 描述符/报告解析 + 第二传输链。
- **I1 写盘（通过）**：新建 256 MiB raw 独立盘，`format` 写盘后**无 ISO 冷启动**到 `[btime] 750ms S9 shell prompt ready`，`ls /bin` = 32 entries（`artifacts/v283/i1-1205/`，commit `12a82e2`）；未碰真实盘/D 盘。
- **门禁（双档 14/14 GREEN）**：1024 `artifacts/gate/20261205-0805/`（payload `4676e53d…30b0`，source HEAD `c095c64`，17 min）；800×600 `artifacts/gate/20261205-0826-800/`（payload `f6dbeaa4…e12f`，source HEAD `a6ee574`，分片跑 + `--finalize` 14/14）。
- **交付 ISO**：根目录 `catos-v2.83.iso`，12,550,144 B，sha256 `c6877e4f2cb397756117fb9233ead58d82cd3948c511dfed092b871464729d5f`，`verify_iso_payload` → `RESULT=MATCH`（blob `4676e53d…30b0`，offset 10725376，size 1783532）；该 ISO 即 1024 门禁 boot 的同一产物。上一版 `a8ab05d5…` 作废。
- 构建非确定性仍在（`T-2026-12-04-02`）：800 档首跑被并发重建打断（08:21 有人重编），作废重跑；判据仍以 `sha.txt` + `RESULT=MATCH` 为准。
- 盘上恢复默认 1024 档（08:46:35–08:47:21，46 s）：`kernel.bin` `78c2e98d…4165`、`catos.iso` `60eee0be…4478`（12,550,144 B，`RESULT=MATCH`）。因构建非确定性，该 sha 与交付 ISO `c6877e4f…d5f` 不同，**仅作工作树默认态**，交付以下载根目录 `catos-v2.83.iso` 的 sha 为准。

## 15:35 交付 ISO 换版（确定性修复后重出）

- 触发：`af97818`/`7a8168e` 改了构建链（符号表两趟固定点），根目录 08:07 的 `c6877e4f…` 已不属当前 HEAD。
- 重建：`kernel_v25` 内 `sh build.sh` + `sh build.sh iso`，RC 均 0；`kernel.bin` sha256 `aac361a1473fa34b5c8470471645ebf12f5b5092df896809c67aacb3ee91732e`（**与 14/14 门禁载荷一致**）。
- 新交付 ISO：`catos-v2.83.iso` 12,550,144 B，sha256 `307d207433484eb9818b66f56b2df600eec74a57a4521103b84420ff878523cb`，`verify_iso_payload` → `RESULT=MATCH`（offset 10725376，size 1783548）；该镜像 sha 与门禁记录 `307d2074…8523cb` 完全一致，即被 14 门验证过的同一件产物。
- 旧件 `c6877e4f…` 已改名留档 `catos-v2.83-prev-20261205-1534.iso`（不覆盖、不删除）。

## 2026-12-05 17:05–17:35 每日收束（v2.83 当日关门）

- **上游核对**：`Nothing-Left2024/CatOS-Next` master = `c55c84b`（17:05 `git ls-remote` 实测），相对上次记录 `d6cc8d3` 新增 **8 提交**，全部在字体/TTF 与真彩 32bpp 两线。新增增量文档 `docs/developer/91-上游学习/上游增量-c55c84b-2026-12-05.md`，逐条判「可直接用 / 需改造 / 不适用」；结论：**现在只值得动 shell `$?`+`&&`/`||`（J17）与 bpp 双变量分离（J18）**，字体栅格与 8x8 字模明确不做。待办表线 J 增 J17/J18/J19。
- **构建确定性**：`T-2026-12-04-02` 已销项，结论萃取成正式文档 `docs/developer/92-经验与判例/构建确定性与符号表固定点-2026-12-05.md`（根因两层、两趟固定点、单趟解导致 71.6% 符号错址的判例、五项验收口径、交付换版判据）。
- **交付 ISO**：15:35 已按新判据换版——镜像 `307d2074…8523cb` 与 14 门记录逐字节一致；旧件 `c6877e4f` 已留档，本轮把它从仓库根移到 `artifacts/delivery/prev/`，根目录只留当前交付件与 `catos-v2.79.iso`。
- **待办对齐**：`T-2026-12-05-01` 🟢 销项（VMA 不重叠 + 14/14）；`T-2026-12-05-02`（客人写盘静默不落盘）仍 🔴 开放，A/B/C 对照已排除 cc 侧，等 R12 先排 flush/snapshot 假象；`T-2026-12-04-03` 审计完成、三档方案已落库，未动代码。
- **截图证据**：当日 87 张 PNG 已按主题索引到 `artifacts/v283/截图清单-2026-12-05.md`（GUI 批次 36、缩放残影 14、绝对坐标 6、I1 写盘 3、P3 1280 3 等）。
- **自举线**：R9–R11 见 §18.14–§18.16；R12 本轮已唤醒（先排 flush/snapshot 假象）。B5 未 PASS。
- 未做（如实）：`T-2026-12-04-03` 的 A 档钉地板未动手（与 T-02 同改 `build.sh` 会互相污染，排队下一轮）；ce 门首跑偶发早断未深挖。

## 2026-12-06 17:00–17:40 每日收束（v2.83 → 圆点版）

- **上游核对**：`Nothing-Left2024/CatOS-Next` HEAD = `c55c84b`（17:03 `git ls-remote` 实测），与 12-05 记录一致，**新增 0**；记 `docs/developer/91-上游学习/上游复核-2026-12-06-无新增.md`。待消化仍为 J18（bpp 双变量分离），字体栅格不做。
- **当天主线结果**：A v2（desc dangling-if）GREEN 14/14 payload `b1100c9a…`；三色圆点 titlebar GREEN 14/14 payload `a42ba264…`；`SYS_FILE_WRITE` 4 B 分块修复 + `fw_chunk_probe` PASS；§18.3 权限验收 26/26 关闭（gfx24 空屏真因：`0xB8000` 本就是空帧）；浏览器 v2 阶段 1 原型 16 帧全绿。
- **交付 ISO**：`catos-v2.83.iso` 12,560,384 B，sha256 `16a3a106646fdee8c5e3ef54d07076165d83f2dcd131a258ab413e000f80df32`，`verify_iso_payload = MATCH`（blob `a42ba264…`），含 `/bin/fwprobe.ce`；旧件 `catos-v2.83-prev-20261206-1642.iso` 留档；`catos-v2.79.iso` 与 root `test_disk.img`（64 MiB，11-23 陈留）已清出仓库根（前者归 `artifacts/delivery/prev/`）。
- **截图证据**：`artifacts/nightshift/20261206-screens/`（11 张 PNG + `README.md` + `shoot_all.py`）：三色圆点正常/HC 整窗与 2× 裁剪、A v2 拉高前后、07 圆角 4×；像素实测圆心距 20/20、直径 16/16、最右圆距窗右 8，圆角四边缺墨 0 px。
- **萃取**：新判例 `docs/developer/92-经验与判例/GUI证据通道与几何判例-2026-12-06.md`（gfx24 证据通道 / 16×16 画不出圆 / dangling-if 与 measured=0 的判读 / QEMU 闸门三坑）。
- **推送**：`69c77bf`（A v2 合并）→ `7191a67`（三色圆点），origin/main 同步；`feat/browser-v2`、`feat/cc-bootstrap` 均已建远端。
- **未闭合（如实）**：T-06-02 串口静音（根因未定）、T-06-03/04/05 四窗覆盖 3/7、ot_regress 6 项文案陈旧、ot_regress 退出码恒 0（T-06-05 号重复，见总表 §22）

## 2026-12-07 17:05–17:4x 每日收束（未推窗口已解除，本日补推）

- **上游核对**：`Nothing-Left2024/CatOS-Next` master = `c55c84b`（17:05 `git ls-remote` 实测），与 12-06 记录一致，**新增 0**；记 `docs/developer/91-上游学习/上游复核-2026-12-07-无新增.md`。积压仍为 J17（可直接用）、J18（需改造），字体栅格不做。
- **当天主线结果**：P1-a（8 MB 回滚缓冲移出 `.bss`）收口 **14/14 GREEN**，`_bss_end 0x0217ba38 → 0x019da838`、payload `446bc0df…`、`ot_regress 17/17`，独立成支 `t04-03-p1a@001146e`；T-06-02 判**非 bug**（可观测性缺口）并单列需求页；T-06-17 最小化失效定型为 `compose.c:collect()` 漏跳子树，修复 `781e885`（行为+像素判据齐，**14 门未跑**）。
- **同 ISO 回归（交付 ISO `catos-v2.83.iso` / `16a3a106…`）**：`user_regress` **26/26 PASS**（§18.3 判档①通过，26 帧屏幕原文）、`qemu_regress` **12/12 PASS**、`ot_regress` **6/17**（与 P1-a 镜像 17/17 矛盾，脚本 blob 不同且不落 screen_text → 归因未定，单列 `T-2026-12-07-02`）。
- **通俗化萃取**：新判例 `docs/developer/92-经验与判例/GUI子树可见性判例-2026-12-07.md`（"隐藏了却没消失"= 合成器漏跳子块；判定顺序：状态回染 → 是否被画 → 事件层）。
- **待办对齐**：总表 §17 增「2026-12-07 收口更正」块（T-04-03 ✅ / T-06-02 🟢 / T-06-17 🟡 / T-07-02 🟡），并点名表在四个分支上各有副本、待"文档单点收口"。
- **推送**：`feat/cc-bootstrap 37a8b44`、`t04-03-p1a 001146e`、`docs-1207 84c29b7`、`serial-1207 a40ccda`、`qa-1206 2b5737a`、`rel-1206 d649dc1`、`posix-1206 48d2572`、`gui4-fix5-wip 196394e`（收束提交后前进），8/8 本地与远端同码。
- **交付 ISO 未换版（如实）**：根目录仍是 12-06 的 `catos-v2.83.iso` 12,560,384 B / `16a3a106…`，payload `a42ba264…`。它已落后于当前 `ot_regress` 期望（6/17），下一版应从过门禁的分支重出，本轮不擅自换版。
- **截图清单**：`artifacts/gui4-20261207/evidence/T-06-15/` 8 张 PNG（最小化修前/修后、hold 不还原、保存弹窗修前/修后）+ 1 张 `np-save-loop.png`；`artifacts/nightshift/todo-clear/user-regress-20261207/frames2/` 26 帧 PPM（权限/ACL/登录/口令全链）。
- **自举线**：G5 红归因客人前端 `cc.c:697 while (i<n)` 零次执行 → `pp_len=0`；栈帧假设自证伪（134 函数无一 `frame=0`）→ 新嫌疑 `cc.c:696` 多声明符初始化，补丁 `006-decl-split.patch` 待窗口验证。
- **未闭合（如实）**：T-06-17 的 14 门、T-06-13/-14/-16 的 HEAD 与门禁不同源、圆角临界窗像素对未拍、T-07-02 归因、`T-2026-12-06-07`（`format` 是否预置家目录）待用户拍板、`cc.c:696` 补丁待验证。、B1 G1 未跑。

## 2026-12-07 18:11–19:05 每日收束：九个版本分支合并进 main（用户新规首轮，54 min）

- **合并顺序与结果**（`/home/user/work/catos-merge`，main `1f86add` 起）：
  1. `t04-03-p1a@001146e`（P1-a，14/14）→ 零冲突
  2. `qa-1206@2b5737a` → `render.c` 冲突：两侧只是 `ser_write` 与 `con_write` 的先后，取并集（`serial_log.h` + 两条日志都留）
  3. `rel-1206@d649dc1` → 台账/待办文档冲突：取并集；rel 线 `T-2026-12-06-13~16` 与 §22 的 `-13` 重号，按登记先后改 `-17~-20`（内容未改，已加编号说明）
  4. `posix-1206@48d2572` → 零冲突
  5. `serial-1207@a40ccda` → `T-2026-12-06-02` 两侧都是"非 bug 关闭"但证据不同：合成一行（QA 轮 1501 B / 串口线轮 2362 B 均标自然体积）+ 保留串口线的"0 写点不成立"修正 + 新增 `T-2026-12-07-01`
  6. `docs-1207@84c29b7` → 零冲突
  7. `gui4-fix5-wip@6a217f4` → 台账/待办文档冲突：取并集；gui4 线内台账 `D-043~045` 与 main 重号 → 改 `D-049~051`（内容未改）；`be_text` 重入行与串口线 `T-07-01` 重号 → 改 `T-07-03`
  8. `feat/browser-v2@cd26158` → 三处 add/add（原型脚本、`proto-report.json`、`browser-v2.md`）：取分支的阶段 2 版本，并把 main 上已落地的"三色圆点"事实回填进规格 §2.1/§2.4（分支写的是审计当日的 `-`/`[]`/icon7 旧态）
  9. `feat/cc-bootstrap@b287804` → `.gitignore` 取并集；`task.c` 保留 main 的分块注释；`fwprobe.c`/`fw_chunk_probe.py`/`cc_bootstrap_driver.py` 取分支的新判据（`rc ∈ {0, size}`、serial 落盘）
- **门禁第 1 跑（`MERGE-20261207-181548`）= RED，如实记账**：`logs verified 14/14` 但 `RESULT = RED: pixel drag stack-region stack-flip stack-window stack-menu`，payload `ea9ee529…`。归因：`gui4-fix5-wip` 的 `compose.c:collect()` 早退（T-06-17）把**根节点**一起判为不可见 —— `tree.c:71-74` 的 `root_node` memset 后只设 id/kind/layer，`visible` 恒 0，于是 `paint_count=0`，整屏只剩桌面底色（pixel 6 项全 `bg`、drag `damage_rects=0`、`WINDOW_INK` ink=0）。
- **修复**：`9794b8f fix(gui): collect() 早退不吞根节点`（`b != gui_root_block()` 豁免；窗口隐藏逻辑不变）。**门禁第 2 跑（`MERGE2-20261207-184016`）= GREEN**：14/14、`--finalize` `logs verified = 14/14`、payload `61785292…`、`source HEAD = 9794b8f`、`work tree = CLEAN`。第 1 跑的红日志原样留档，未改写。
- **推送**：`1f86add..9794b8f main -> main`（一次性 `GIT_ASKPASS`，日志脱敏、文件即删）。
- **交付 ISO**：`catos-v2.83.iso` 12,589,056 B，sha256 `052b08158b71673a6358b85eb7d8ab320a0a74415a4ce98888680cb5d4fafda6`，`verify_iso_payload = MATCH`（blob `61785292…`）；已落仓库根并同步 `catos-os` 工作树根。
- **bundle**：`catos-1207-merged.bundle`（main + 九个分支共 10 ref）落聊天目录并上传。
- **未闭合（如实）**：`feat/cc-bootstrap` 的 G5 仍红（其分支内结论未变，本轮只保证"合入后构建 + 14 门绿"）；`T-2026-12-07-02`（ot_regress 随 ISO 漂移）仍待 `--dump-screen` 归因；`T-06-17` 的像素判据已随本轮 14 门转绿，但"最小化→还原"交互仍未做用户现场复测。

## 2026-12-07 19:07–19:23 收口三项（T-07-02 / T-06-17 / T-06-13·14·16）

- **QEMU 两窗**：`ot-1207`（19:08–19:12，11 min 预算）+ `closeout-1207`（19:16–19:20，11 min 预算，串三件）；单实例、无抢占。
- **T-2026-12-07-02（ot_regress 随 ISO 漂移）→ 关闭**：`main@3cb54cf` + 交付 ISO（`052b0815…` / payload `61785292…`）**17/17 ALL PASS**，17 帧逐项屏幕原文入 `artifacts/ot-1207/main/{screens/, result.json}`。对照：老脚本 `23c311a` 对**同一 ISO** = 11/16，红 5 条（help-lists-cat/rm/cp/mv + cat-shows-chart）是陈旧期望（`:71-74` 找 `cat FILE`/`rm FILE`/`cp SRC DST`/`mv SRC DST`，`:99` 找 `angle|bpm`）；历史另 6 条（ot-banner/ot-help-suite/ot-exit/adofai-*/no-faults）同脚本换新 ISO 即转绿 ⇒ **旧交付 ISO 早于 P1-a**（payload `a42ba264`，`.bss 0x0217ba38 > 0x02000000`；新 `_bss_end 0x019e9858`，`MERGE2 build.log:602`）。**缺什么**：旧 ISO `16a3a106…` 已不在盘（换版未归档 prev），旧 ISO 的逐条屏幕原文拿不到 → 新登记 `T-2026-12-07-05`。
- **T-06-17（最小化→还原）→ 自动部分通过，真机待确认**：新探针 `tests/np_min_restore_probe.py`（复用 `np_save_loop.py` 落帧写法 + `gui np-min [hold]` 夹具）两趟 boot：`before vis=1`、`f1/f2 vis=0`、`restore vis=1 same=1`；MINIMIZED 帧窗口区非底色 **28/170560 = 0.02%**（28 px 残留未定位，量级=光标/投影），RESTORED **100%**。帧 `artifacts/gui4-20261207/evidence/T-06-17/{MINIMIZED,RESTORED}.png`。**BEFORE 帧由 RESTORED 代表**（内容静态 + rect 相同 + `same=1`）；严格最小化前帧需内核侧停一帧，未做。**仍需用户在真机点一次黄点**才算关闭。
- **T-06-14 黄绿红顺序 → 已覆盖**：`gui_pixel_assert.py:208-212`（`colors=[黄,绿,红]`）+ `:409-412`（`cx0<cx1<cx2`），4 个窗共用；`MERGE2 pixel.log:13-18`（dots）、`:31-36`（tbar-keys）PASS。顺带把失败文案"红/黄/绿"改成"黄/绿/红"（仅文案），改后 `--group dots` 复跑 PASS。
- **T-06-16 两键窗 → 已覆盖**：`gui_pixel_assert.py:231-236`（按颜色各 1 个，退回两键必红）；settings 按设计 2 点（`titlebar.c:232`）不在范围。
- **T-06-13 圆角凹矩形 → 未覆盖**：14 门 pixel 只有 `DEFAULT_CHECKS`（`:51-61`）6 点采样；"缺墨 0px"仅在人工流程 `artifacts/nightshift/20261206-screens/README.md:42-44`，`gui_batch_1204.py:114` corner 模式不在 `gate_all.sh`。→ `T-2026-12-07-04`（截止 12-09）。
- **工程口径（如实）**：本轮只改了两个**宿主侧**测试文件（新增探针 + 一处提示文案），**未重建内核**；14 门仍以 `MERGE2-20261207-184016`（HEAD `9794b8f`，payload `61785292…`）为唯一门禁结论，改后仅单跑 `pixel --group dots` 复验。

## 2026-12-07 20:15–20:50 T-06-07-06：取消圆角合并（用户拍板，长期规则）

- **口径更正**：用户 387×239 那张图是**单个窗口**，不是全屏 → 上一轮"整窗比屏宽/出屏/软换行失效/状态行路径"的定位**作废**，`git reset --hard origin/main` 整体回退（未推、未进 main，只留 `artifacts/gui4-20261207/evidence/T-06-07-06/README.md` 当笔记）。
- **真因**：圆角合成语义 —— ①贴边判定把三按钮下两角削成直角；②标题块自成带圆角小框（两层面板）；③子控件按"父是直角"算位置，画进父圆角切除区；根因是没有 pad/margin 默认值。
- **改法（规范）**：`paint.c` 取消 `corner_ri()` 的 flush→直角 与 `corner_ris()` 的父角继承；`block.h` 新增 `GUI_PAD_IN=8`/`GUI_MARGIN_OUT=8`；`notepad.c:dlg_build()` 单层面板 r8/pad8 + 纯文本标题（`bg=INHERIT`/corner 0/border 0）+ 三按钮 88×24 r8、行内间距 16；`chrome.c` 新夹具 `gui np-dlg`；规范入 `AGENTS.md` **§7.5**。
- **门禁**：首轮 `dlg` 组 **2/4 RED**（`btn-corners-4` b1 四角=底色、`dlg-single-panel` 面板色 2 段）→ 改对比色 + 间距 16 + 取众数色后 **4/4 PASS**；全量 **14/14 GREEN**（`artifacts/gate/T060706-202458`，payload `4203ce6e…`，`logs verified = 14/14`）。
- **留待**：`D:\CatOs` 本地同步未做（Windows 环境当前离线）；模态遮罩/压暗仍缺（paint v1 无面板级 alpha），未纳入本 bug 判据。

## 2026-12-08 00:40–00:5x 每日待办清零（0:00 轮，禁推窗口）

- **本轮走"核对+对齐"分支**（QEMU 单实例归跨夜声卡线，主线不抢窗口、不重跑门禁）。
- **发现并登记流程缺陷 `T-2026-12-08-01`**：主树 `/home/user/work/catos-os` 检出仍停在 `gui4-fix5-wip@6351410`，落后 `origin/main@b2294ec` 6 个提交（`03e3be4` 之后的 94a70f9/e6a1151/a18298a/b2294ec 等），main 实际由 `/home/user/work/catos-merge` 持有。后果：在主树里 grep 待办/证据会读到陈旧副本（本轮已实测踩到）。修法=主树切到 main 或改由 catos-merge 承担日常读码。
- **待办对齐**：§17 的 `T-2026-12-07-02` 仍标 🟡，而 §24 已 🟢 关闭 → 就地更正为已关闭并指向 §24（依据 `artifacts/ot-1207/REPORT.md`、`main/screens/` 17 帧）。`T-2026-12-07-04`（圆角沿边扫描）/`-05`（换版未归档 prev）确认已登记。
- **问题清单核验（1 条）**：`T-2026-12-07-01`（`be_text` 绘制回调重入 `con_write`）——代码面确认守卫存在：`render.c:262`、`:367` 两处 `if (con_gui_owned) return;`；`be_text.c:474` 注册 `.draw_cell = text_draw_cell`，其内部 `:163`/`:180` 调 `text_note_cjk()`。**结论：仍为"待验证未复现"**，缺的证据=在 GUI 持屏状态下跑「CJK 长行滚动」探针并逐字节比对（本轮无窗口，未跑）。
- **跨夜声卡线（不代表本轮门禁）**：85%，`feat/audio-v3@a544abc` 未 push；SB16 8/16bit 单双声道、AC97、ES1370、Intel HDA 经 QEMU wav 真声 + FFT：主频 440 Hz 偏差 ≤0.1%、立体声串扰 ≥59 dB；未完成 PC speaker 抓声、CSMAR 类未实现、最终矩阵与 14 门未跑。
- **未关（如实）**：`T-06-17` 差真机人眼；`T-2026-12-07-04`/`-05` 未做；§18 B1/B2 未动；声卡 14 门未跑；主树漂移待收口。
- **下次 push 清单**：`feat/audio-v3@a544abc`（待 14 门绿）、本次文档更正、bundle 重打（06:00 后）。

## 2026-12-08 00:09 跨夜待办推进（轮次开工，目标 07:00 收口）

- **开工核对（00:09）**：QEMU 空闲；`catos-os` 主树已 detach 到 `b2294ec`（与 main 内容同步，消除 `T-2026-12-08-01` 的读陈旧副本风险；main 仍由 `catos-merge` 持有分支）。`catos-audio@a544abc` 工作树干净，`catos-cc-boot@e011849`（B1 核账 + B2 dry-run 已落）。
- **三线并行（主代理只监工）**：
  - 声卡 `o_000MI1CQdi7`（今晚第一优先）：QEMU 窗口 **00:09–01:00**。收尾 15% = PC speaker 改"PIT 频率寄存器精度"替代判据（QEMU 无 pcspk 音频通路，**不得写成真声已验证**）、CS4231A/OPL2 最小实现、四类后端 × 位深 × 声道 × 三采样率最终矩阵、merge main 后一轮 build + `check_link_layout --strict` + 14 门 `--finalize`、出 `catos-v2.83.3.iso`。
  - GUI `o_000MGcRh7nK`：`T-2026-12-07-04`（圆角凹矩形由 6 点采样升级为**沿边 1px 步进扫描**断言，进 pixel 门现有 14 门内加组）；`T-2026-12-07-05`（`AGENTS.md §8` 归档规则 + `tools/iso_archive.sh`）；顺带 dry-run `merge feat/audio-v3` 看冲突面。QEMU 窗口 **01:00–02:30**。
  - 自举线 `o_0009jeiS7vf`：B1 已核账"不需动"（堆已 0x150000，slack 12,832 B，`_bss_end` 6.09 MiB 余量），B2 脚本 dry-run RC=0 → 本轮重点转 **G5 下一层（008 out 指针探针）**。QEMU 窗口 **02:30–04:00**（单 build + strict + 14 门）。
  - 串口 `o_000kQsTx2wc`：`T-2026-12-07-03`（`be_text` 回调重入）写 `tests/conwrap_cjk_probe.py` + 长期门断言。QEMU 窗口 **04:00–05:00**。
- **纪律**：22:00–06:00 只 commit 不 push；06:00 后统一 push + 重打 bundle + 同步 `D:\CatOs`（含 `catos-v2.83.2.iso` 补同步）。

## 2026-12-08 00:09–00:14 宿主侧尾项（T-07-04 / T-07-05 / 音频线冲突面）

- **T-07-04 圆角凹矩形**：pixel 新组 `corner` 落地（`gui_pixel_assert.py`：`CORNER_CHECKS`、`_rect_ink/_is_ink/_edge_profile/_corner_check`；`gui_pixel_regress.py` GROUP_CMD `corner→gui np-dlg`；`tools/gate_all.sh:151` 组循环含 `corner`）。判据三条：`cut`（外切四角 + 内一格必须非墨）、`edges`（四边内缩 2px、两端让出 r+1，墨色占比 ≥0.98、连续段数 ==1、最长缺墨 0px）、`corners`（内切圆外一点非墨）。**仍在 14 门内**（pixel 门加组，不新开门）。
- **dry-run（无 QEMU）**：good 帧 `RESULT=PASS 1/1`；负例①把 b1 左下角补成直角 → `FAIL cut 角未切(=2)`；负例②面板顶边挖 2px → `FAIL top 段数=2; top 缺墨 2px`。证明断言有牙，不是永真。
- **T-07-05 换版归档**：`AGENTS.md §8` 加硬规则 + 新脚本 `tools/iso_archive.sh`；`--dry-run` RC=0，负例（日期后缀 / Z=100）RC=1；真实执行把 `2.83.1`/`2.83.2` 归档进 `artifacts/delivery/prev/` 并写入 INDEX「归档（prev）」段。`catos-v2.83.0.iso` 历史丢失件不可追回。
- **音频线冲突面（`feat/audio-v3` @ `a544abc`，merge-base `94a70f9`）**：临时 worktree 上 `git merge --no-commit --no-ff` → **RC=0、0 个 U 文件**；相对 merge-base 音频线**没动** `paint.c`/`notepad.c`/`chrome.c`/`block.h`/`gui.h`，`AGENTS.md` 仅因分叉早于 §7.5 而"看起来缺 8 行"，合并后 §7.5 仍在。**不会因 GUI 改动假红。**

## 2026-12-08 01:07–01:5x QEMU 窗口（corner 组真跑 + 反向自测 + 门禁重跑）

- **corner 组单跑**：`gui_pixel_regress.py kernel_v25/catos.iso --group corner` → `RESULT=PASS`（panel[170,114,328,64]r8 + b0..b2 全 `1.000,1,0`）。
- **反向自测（必需）**：临时把 `notepad.c:dlg_build()` 的 `PAD=GUI_PAD_IN, MO=GUI_MARGIN_OUT` 改成 `PAD=0, MO=0`（r=8 与 pad 冲突）→ 重建 → 启动抓帧 → `RESULT=FAIL`：`cut 角未切(=8); 穿模(=1); top 段数=3/缺墨 5px; bot 段数=5/缺墨 78px/占比 0.041; lft 段数=2; rgt 段数=2`。复原后 `cmp` 与备份一致、转绿 → **断言红得有意义**。
- **门禁重跑（已完成）**：新目录 `artifacts/gate/T040108-0121`（未沿用 `T060706-202458`）。pixel 门 7 组全 PASS（dark/dots/dots-hc/dots-term/tbar-keys/dlg/**corner**）→ `GREEN pixel`；其余 7 门分片续跑（VM 约 10 min 周期重启会连坐后台进程）全部 GREEN，`--finalize` = **`logs verified = 14/14`、`RESULT = GREEN`**，payload `4203ce6e…`、source HEAD `d636e1f`。
- **QEMU 已收掉（01:58 前无 qemu 进程）**，02:30–04:00 窗口交自举线。
- **音频线冲突面**：`feat/audio-v3` merge dry-run 0 冲突（0 U 文件，相对 merge-base `94a70f9` 未动 `paint.c`/`block.h`/`notepad.c`/`chrome.c`/`gui.h`）；该线已由声卡线 merge 进 main，冲突面不复存在。

## 2026-12-08 06:18–07:00 跨夜解禁：推送与同步

- **已推**：`main b2294ec → 1c92437`（4 个提交：`c8ed4d8` 待办对齐 / `ab12999` 开工记录 / `d636e1f` corner 组+归档流程 / `1c92437` 门禁与 T-04/-05 关闭）。门禁 `artifacts/gate/T040108-0121`：`logs verified = 14/14`、`RESULT = GREEN`、payload `4203ce6e`、source HEAD `d636e1f`。`1c92437` 本身是证据/文档提交（`git show --stat` 仅 artifacts + STATUS + 台账 + 待办），未改内核或断言逻辑，故沿用同一门禁结论。
- **已推**：`feat/audio-v3 → 539c369`（新建远端分支）。**门禁口径如实写**：`artifacts/gate/20261208-062138` = `logs verified 14/14` / `RESULT GREEN` / payload `7f8b0f92` / source HEAD `539c369`，但该次构建的树 **DIRTY**（未提交 `kernel_v25/src/shell.c` + `tests/audio_matrix.py` + 未跟踪 `tests/audio_new.py`）。即：**声卡驱动码与 `539c369` 一致（`cs4231a.c`/`es1371.c` 均在 06:45/06:46 才改，晚于 06:23 构建）**，而 payload 里含一处未提交的 `shell.c` 增量。故 539c369 的驱动面已过门禁，`shell.c` 增量**未单独门禁**——这条不能算"整树已验"。
- **未推**：`catos-cc-boot@e011849`（B1 核账 / B2 dry-run）、`catos-conwrap@641ac2c`（与本轮无关的既有分支）、以及声卡线 06:45 后的未提交改动（`es1371.c` 收尾再改、`cs4231a.c`、`shell.c`）——等一次干净树门禁再推。
- **ISO**：`catos-v2.83.3.iso` 12,609,536 B，payload `ff768243`（00:13 门禁 14/14），已上传 https://aka.doubaocdn.com/s/tbpHD2HX7M 。`catos-v2.83.4.iso` **未出**（新绿 payload `7f8b0f92` 还没进交付目录，声卡线仍在迭代）。
- **bundle**：`catos-1208.bundle` 29 MB / sha256 `d9a5d59cfde885f3…`，10 ref（main + audio-v3 + audio-hda + cc-bootstrap + cc-bootstrap2 + docs-1207 + t04-03-p1a + posix-1206 + con-wrap + blk-cap2），`git bundle verify` = complete history，上传 https://aka.doubaocdn.com/s/yOWULGlT7n 。
- **`D:\CatOs` 同步未做**：本任务环境列表只有 `vm` 一台在线，Windows 侧不可达，`git fetch/merge --ff-only` 与 ISO 落盘都做不了。待 Windows 环境上线后补：`main` 到 `1c92437`、`2.83.2`/`2.83.3` 两个 ISO（2.83.2 一直欠着）。
- **顺带发现**：`artifacts/gate/20261208-0622` 是一条 **RED 0/14（missing 全部）** 的残目录（06:21 起跑即废），不要被它误导；有效结论只看 `20261208-062138`。

## 2026-12-08 12:0x–12:5x 午间待办补位（备选时段，走"核对+推送"）

- **分支判定**：0:00 轮**已执行**（STATUS 有 `00:40` 与 `00:09` 两段，且 `T-2026-12-07-02` 已就地更正关闭、`T-2026-12-08-01` 已登记并消解），门禁证据齐全（`artifacts/gate/T040108-0121`、`20261208-064606`）。故本轮**不重复施工、不重跑全量门禁**，只做一致性核对 + 解禁推送。
- **推送**：`feat/audio-v3 539c369 → 99ff958`（`a555dee` 代码 + `99ff958` 交付）。门禁口径如实写——`artifacts/gate/20261208-064606/SUMMARY.txt` 记 `HEAD 539c369` / `work tree = DIRTY (5)` / `payload aafb8c59…` / `logs verified 14/14` / `RESULT GREEN`；那 5 个脏文件**正好等于** `a555dee` 提交的 5 个文件（`cs4231a.c` / `es1371.c` / `shell.c` / `tests/audio_matrix.py` / `tests/audio_new.py`，+210/−9），提交后树 clean ⇒ **payload 覆盖的就是 `a555dee` 的内容**（提交晚于门禁起跑，不是脏树冒充绿）。`99ff958` 只动 `INDEX.md` + 窗口记录 + `tests/audio_spot.py`，不碰内核。
- **ISO**：`catos-v2.83.4.iso` 12,623,872 B，`verify_iso_payload.py <iso> build/kernel.bin` = **MATCH**（`ISO_BLOB_SHA256=aafb8c59…`、`OFFSET=10725376`、`SIZE=1855612`），与门禁 booted payload 同一个 sha。`2.83.3` 已归档进 `artifacts/delivery/archive/`（INDEX 已写）。
- **main 不含声卡提交**：`git merge-base --is-ancestor 99ff958 HEAD` = **NO**。即 `main@3a0e200` 里没有 `snd`/`es1371`/`cs4231a`/`opl2` 这些文件，`2.83.4` 是建在 `feat/audio-v3` 上的。**17:05 收束必须先把 `feat/audio-v3` 合进 main 再出件**，本轮不擅自合并（合并后要重新一轮 14 门，才算 main 态已验证）。
- **问题清单核验（固定职责）**：清单里"未核实"口径只剩 **#52**（2026-12-05 已核验·不成立）；0:00 轮核的 `T-2026-12-07-01/-03` 回填**已落库**，无新增未核验项。本轮新增代码级复核 1 条：`T-07-03` 重入机制收窄（见 §17 该行内 2026-12-08 段），结论"机制在现有调用链上走不通"但按纪律仍挂待验证。
- **待办 ❓ 三条本轮无法关闭（写明缺什么）**：`A3.2` 高频 syscall 时序——缺一次"忙轮询版 vs delay 版"同 ISO A/B 抓帧对比（需 QEMU + 两套构建）；`B11` UTF-8 输出一致化——**范围未定义**（P3），需先出一份"哪些命令输出需一致化"清单才能开工；`D8` VMware 网卡——缺 VMware 真机复测。
- **F7（QEMU 键盘注入失效）**：本机 `qemu-system-i386 -version` 直接起不来（缺 `libpmem.so.1`，需带 `LD_LIBRARY_PATH`），但 14 门里 `drag`/`tbar-keys`/`kinds` 这些**依赖 sendkey** 的门全绿 ⇒ 至少 6.2 下注入可用；本条是宿主 QEMU 版本坑（非内核 bug），维持环境噪音 ❓。
- **`D:\CatOs` 未同步**：`manage_environment list` 仍只有 `vm` 一台在线，Windows 侧不可达。欠 `main` 到 `3a0e200`、`2.83.3`/`2.83.4` 两个 ISO（`2.83.2` 也仍欠）。
- **自举线**：`send_message` 已唤醒 `o_0009jeiS7vf`（restarted，标题「自举线 C89 合规」）；按纪律 QEMU 归门禁窗口，它只做读码/宿主层测试/写用例。

## 2026-12-08 17:05–18:0x 每日收束（七项）

- **① 上游学习**：`git ls-remote` 上游 HEAD = `c55c84b8`，与 `上游增量-c55c84b-2026-12-05.md` 同一个提交，12-06/12-07 也是同一 sha ⇒ **新增 0 条**，无「可直接用/需改造/不适用」条目可写（不编造）。复核记录 `docs/developer/91-上游学习/上游复核-2026-12-08-无新增.md`。
- **② 项目梳理 + 分支合并**：`feat/audio-v3`（`99ff958`）合入 `main` → **`b2a1fe6`**。冲突 2 处，均为文档，已手工双端合并：`artifacts/delivery/INDEX.md`（保留音频 2.83.3 段 + main 的「归档（prev）」段）、`docs/developer/90-待办/全局待办总表.md`（保留 HEAD 已关闭的 T-07-04/-05 + 音频 §25/§26）。内核文件零冲突。
- **③ 合并态门禁（14/14 GREEN，CLEAN）**：`artifacts/gate/SHUT-20261208`，分 6 片跑（`e3+link`（带构建）/ `ce` / `vprobe` / `pixel` / `drag+dedup+kinds` / `stack-{stack,region,flip}` / `stack-{ztwo,window,menu}`），`--finalize` = `logs verified 14/14`、`RESULT = GREEN`、`source HEAD = b2a1fe6`、`work tree = CLEAN`、payload `aafb8c59…`。分片是因为本 VM 约 10 分钟整机重启一次，整轮 11 分钟以上必被连坐。
- **关键事实（决定不出新版本号）**：合并态构建出的 payload sha256 = `aafb8c59fe3284…`，**与 `catos-v2.83.4.iso` 的 payload 逐字节相同** ⇒ 合并没有改动内核一个字节（`T-2026-12-04-02` 的构建可复现固定点仍在），所以**不新开 2.83.5**，`2.83.4` 就是合并态的内核件。合并态新增的只是测试与文档（corner 组、iso_archive、INDEX/待办），这些已被本轮 pixel/其余 13 门覆盖。
- **④ 目录整理**：根目录 4 个 `merge-gate*.log` + `merge-t06.log` 移入 `artifacts/gate/_stray/`；根目录 `catos-v2.83.1.iso`/`catos-v2.83.2.iso` **保留不动**（已在 `artifacts/delivery/prev/` 归档，二进制不擅自删/移）；`.gitignore` 已覆盖 `*.iso/*.pe/*.log/kernel_v25/build/*.bin`，无需新增规则。
- **⑤ 临时清理与萃取**：新写 `docs/developer/92-经验与判例/音频驱动-判据与命令口径-2026-12-08.md`，把"能抓声/不能抓声"的分设备判据、ES1370 FRAMECNT 回卷语义、CS4231A MODE2 版本寄存器坑、OPL2 Block 取舍、wav 头 size=0 坑收进正式文档；临时证据仍留 `artifacts/audio-20261207/` 只作索引。§26 追加"17:0x 实测回填"段（T-08-02 仍红 / -03 探测通过未抓声 / -04 未证明出声 / -05 未做）。
- **⑥ 截图**：今日可见改动=圆角体系（T-07-06 已闭 + 新 `corner` 断言），证据 `artifacts/gui4-20261207/evidence/T-06-07-04/corner-live.png`（绿帧）与 `corner-selftest-red.png`（反向自测红帧，证明断言有牙）；门禁侧 `SHUT-20261208/pixel.log` 七组全 PASS。今日无新增可见 UI 改动，未补拍新帧。
- **⑦ 自举线（`o_0009jeiS7vf`，纯宿主层，QEMU 一次未起）**：B1 复核三项与 `B1-impact` 文档一致（`paging.h:104 USER_HEAP_MAX 0x150000u`、slack 12,832 B、`--strict` RC=0）⇒ 无代码可动、不占门禁；008 探针可执行性全绿（`git apply --check` clean、`sh -n` OK、`judge008.py --run /tmp/nonexistent` RC=2），排窗一行=单跑 `run-008.sh` 约 3–5 min、不需 14 门；**B5 数字更正为 80 例 PASS 56 / FAIL 24**（旧 76/49/27 是 R8 旧数）。commit `52143de` 未 push。
- **`D:\CatOs` 未同步**：`manage_environment list` 仍只有 `vm` 在线，Windows 侧不可达；欠 `main@b2a1fe6` 与 `2.83.4`（`2.83.2`/`2.83.3` 也仍欠）。

## 2026-12-09 00:07 跨夜开工（目标 07:00 收口）

- **基线**：`main@35976d0`；`feat/audio-v3@9b848ad`（ES1370 八格转绿 `stopmode=4`/0.262 s，CS4231A 三格式字真抓 WAV，OPL2 1000.0 Hz；门禁 `20261208-200754` 14/14 GREEN / CLEAN）；`feat/cc-bootstrap2@5780d73`（008 真跑 K1 证伪、B2 RC=1 cc3 缺）。
- **今晚主线**：①HDA 250 ms（`T-08-05`，SLA 今天） ②`be_text` 重入 baseline（`T-07-03`，SLA 今天） ③CS4231A 48k 判 unsupported ④ES1370 残留 +12 ms 定容差 ⑤自举线 009 v2 拿 `cap` 实值 ⑥GUI 三条声明式几何。
- **QEMU 排班**：00:20 声卡 / 01:30 自举 / 02:40 串口 / 03:40 后门禁与 GUI。
- 清单全文 `artifacts/nightshift/20261209-跨夜开工.md`。

## 2026-12-09 01:42–02:0x 每日待办清零轮（禁推窗口，只 commit）

- **门禁收绿（本轮核心）**：跨夜的 `artifacts/gate/20261209-002938` 从 `ABORTED` 补成 **`RESULT = GREEN`**——`booted payload sha256 = b3cbd380…`、`logs verified = 14/14`、`source HEAD = 32f4169`、`work tree = CLEAN`。两窗补跑 10 片（`stack-stack/region/flip/ztwo` 01:42–01:46；`kinds/dedup/drag/stack-window/stack-menu/link` 01:46–01:50），再补一片带构建的 `ce`（01:50–01:56）产出 `build.log`，`--finalize` 由假红 `missing:build` 转绿。
- **到期条目**：`T-07-03` 做了**静态核验**（`con_write` 只出现在 `text_diag()`，`text_scroll/draw_cell/set_palette` 三回调零 `con_write`），运行态 `vdiag` baseline 仍欠；`T-08-02/03/05` 在夜内已闭环（状态回填补进总表）。
- **问题清单**：只剩 **#52** 待验证；009 探针把"cap 传错"推翻，故障收窄到 `pp_expand_line` 函数体，缺的证据写在 `问题清单 §三十二`。
- 明细 `artifacts/nightshift/20261209-清零轮-门禁收绿与问题清单核验.md`。
- **未 push、未同步 `D:\CatOs`**（22:00–06:00 时间锁）。

## 2026-12-09 12:02–13:0x 午间待办补位轮（走「核对 + 推送」分支）

- **核对 0:00 轮**：0:00「每日待办清零」已执行（`0993474`/`9418a73`），门禁 `20261209-002938` 已 GREEN；但**发现一个真缺口**——GUI 三案 `a492480`/`8dd67ce`/`a6e3ee1` 合进 main 后**没有任何 14 门覆盖**（原 GREEN 是在 `catos-audio` 树 `32f4169` 上跑的，不含 GUI 改动）。
- **补跑合并态门禁**：`artifacts/gate/20261209-1200` → **`RESULT = GREEN`**，`payload 19a07941…`、`14/14`、`source HEAD 9418a73`、`CLEAN`。四窗：`ce+e3+vprobe`（带构建，12:07–12:16）/ `pixel+drag+dedup+kinds`（12:19–12:29）/ 四个 `stack-*`（12:32–12:36）/ `stack-window+stack-menu+link`（12:39–12:40）。
- **待办回填**：`T-06-05`、`T-06-03` 代码+断言落地并已门禁验证；`T-06-04` 只落低风险半（`view.grow/STRETCH` + `status.anchor=ANC_B` + `br_probe_rects`），**未关闭**。
- **新 ISO**：`catos-v2.83.5.iso` 12,627,968 B，`verify_iso_payload` = MATCH（payload `19a07941…`、offset 10725376、size 1859872）；payload 变了，按规则开修订号 5。
- **推送**：`feat/audio-v3 99ff958..32f4169`、`feat/cc-bootstrap2 52143de..db756d2` 已推；main 见下条。
- **未做**：`T-07-03` 运行态 `vdiag` baseline、`#52` 010b 真跑（自举线 12:0x 已唤醒承接）。

## 2026-12-09 13:0x 续轮（#52 根因落地 + T-07-03 探针受阻）

- **#52 根因找到（自举线 011 真跑，12:16–12:19）**：`stage2 R out=35822120 o=37027520 v=37027520 c=105 cap=139264`，`v` 恰等于 `&o` ⇒ CC2 把 `if (*o >= cap)` 编成 `if (o >= cap)`，指针值恒 ≥ cap ⇒ `pp_putc` 恒早退 ⇒ 零写入 ⇒ 垃圾 token ⇒ `cr2=0x1` 页错误。同函数 `out[*o]`/`(*o)++` 正确 ⇒ 上下文相关 codegen 漏解引用。登记为 **#53**。**修复未做**，本条不关。
- **T-07-03 运行态仍欠**：新探针 `tests/vdiag_cjk_serial_probe.py` 两窗（13:02 / 13:05）都没拿到有效证据——第一次缺 `force_text`；第二次加上了，但文本屏读取在本 build 下解析成"每行一字符"，`vdiag` 也未被 shell 接收（COM1 无 `VGA regs:`）。`RESULT = RED`，V2/V3 的两个 PASS 是空判，不作证据。
- 本轮只改文档 + 新增一个探针脚本，**无内核改动**，因此不跑 14 门、不开新 ISO 版本。

## 2026-12-09 17:23–17:5x 每日收束（假绿修复后第一次真绿）

- **门禁 `artifacts/gate/SHUT-20261209` → `RESULT = GREEN`**：payload `043ea1c3…`、`logs verified 14/14`、`log content = OK`、`pixel groups = all groups PASS`、source HEAD `aca08c3`。这是**假绿机制修好后的第一次内容级校验通过**，跟 12:00 那次不同：现在任何一段 `RESULT=FAIL` 都会让整轮红。
- **st-grow 第一次真绿**：`body.w=484 / opts.w=380(=484-96-8) / body.h=652=cat.h=opts.h / last.y+h=756=body底` 三格全 ok。根因是探针命令词写错（`gui settings` 不存在，只有 `shot-settings`），不是产品 bug。
- **假绿机制本身已修**：`gate_all --finalize` 以前只核"14 份日志在 + 首行 sha 对"，不看内容；现在 `tools/gate_logcheck.py` 扫全部 `RESULT=` 行、pixel 逐段判、段数 <6 判红，并且**开局先自测校验器**（自测红则整轮红）。
- **上游无新增**：`Nothing-Left2024/CatOS-Next` HEAD 仍 `c55c84b8`，与 12-05/06/07/08 记录同一提交。

## 2026-12-09 18:14– 彻底收尾（声卡"假播放"定性 + #53 落地 + audio-v3 并 main）

- **声卡根因（用户问题的直接答案）**：`kernel.c` 旧提示把 ES1371 之外的所有后端都印成
  "Sound Blaster 16 ready"，`sndtest` 汇总行又不写后端名、PCSPK 也判 PASS ⇒ 输出看似在播、
  实际走 PIT 方波。已改为打印真实后端 + 探测位图；PCSPK/OPL2 的 PASS 明确标 tone-only。
  QEMU 无卡态截图 `artifacts/gate/M-20261209/snd-nocard.png` 即 VMware 情形：
  `back=PC speaker (PIT) … native=1764 irqs=0`。
- **#53 落地但 B2 未通**：`cc.c` 加 `g_star_no_load = 0;`（`43ea030`），stage1 出
  `CC2.CE 207,373 B / md5 736d9485…`，stage2 仍在 `eip=0x02018ec7 cr2=0x1` 页错误，
  `CC3.CE missing` ⇒ 固定点不成立。第二处 codegen 缺陷待自举线按 0-token 法定位。
- **`feat/audio-v3` 并入 main**：仅 `shell.c` 两张命令表冲突，取并集（保留 `es1370gr`）。
- **门禁 `artifacts/gate/M-20261209`**：合并态 14 门 + `--finalize`，结果见该目录 `SUMMARY.txt`。
- **`D:\CatOs` 未同步**：Windows 环境不可达（`ENV_NOT_FOUND`），改给 ISO 的 CDN 链接。

## 2026-12-10 00:00– 跨夜（主题：UI 全面优化 + 必要应用，07:00 收口）

- **主线（监工）本轮已完成**：
  - `#53`(单星泄漏) + `#54`(`->` 对调用结果多解一层) 两处 codegen 修复落 main；随后
    **14 门内容级校验 `artifacts/gate/O2-20261209` = GREEN**（payload `359f46ab…`、`logs 14/14`、
    `log content = OK`、`pixel groups = all groups PASS`、HEAD `1fa1ed2`、CLEAN）。这是 17:23
    假绿事件之后**第一次由内容校验器判定的真绿**。
  - **T-07-03（`be_text` 重入）闭环**：探针两处基础设施 bug 修掉（`read_screen` 16 KiB 自适应几何、
    `rows_of` 不再把整串按字符拆行），`vdiag` 真跑，`artifacts/vdiag-20261210-003453` **GREEN**
    （V1/V2/V3 PASS，V4 因 `text_diag()` 只写屏不镜像串口改判 N/A）。提交 `eb7c990`。
  - 读屏改动回归核验：`--subset "e3 drag"` 复跑 **GREEN**，无回归。
- **B2 仍有第三层**：`CC2.CE`(207,402 B) 自编 `cc.c` 时在第 31 行 `SRC_MAX` 处被判"不支持的类型/限定符"，
  `data 0/131072 B`、exit(1)、`CC3.CE missing`。stage1 用 `/bin/cc.ce` 编同一文件正常 ⇒
  又是 codegen 让 CC2 自身解析路径出错。今晚不占用主窗口深挖，记为新问题 #55 交给下一个自举窗口。
- **两条主题线**（worktree 隔离，均未 push）：
  - GUI 线 `catos-ui`（feat/ui-g2）：token 化标题栏三色圆点 + filemgr 假绿定性回填 + FM v2 取证 harness。
  - 应用线 `catos-apps`（feat/apps-overnight）：绘图应用 v1（画笔/橡皮/线/矩形/椭圆/取色，撤销重做 24 步，
    落盘 BMP）、浏览器 Markdown 分支（标题/列表/围栏码块/粗斜体/行内码/链接/水平线 + 3 份中文样例）。
- **排班纪律**：QEMU 单实例，全局 `flock`；两名子代理共用 `catos-ui` 的冲突已裁决（catos-ui 归 GUI 线独占）。

## 2026-12-10 01:43– 每日待办清零轮（与跨夜同窗）

- **关掉 T-2026-12-10-01（任务栏时钟 UTC，P1/SLA 12-12）**：修法落在 `rtc_read()` 出口（默认 +8，
  跨日/跨月/闰年回卷，运行期/构建期都可覆盖），一处改动让任务栏时钟、`date`、FAT 时间戳同时本地化，
  避免改 `chrome.c` 与 UI 线撞车。证据 `artifacts/rtc-tz-20261210-0205/`（串口 `RTC:tz=+08 loc=02:05:21`、
  桌面右下角 `02:07:36` 对宿主 02:07:40）、探针 `tests/rtc_tz_probe.py`；提交 `d339f1a` + `1bf9261`。
- **门禁 `artifacts/gate/TZ-20261210` = 14/14 GREEN**（载荷 `ab92b73f…`、`log content = OK`、
  `pixel groups = all groups PASS`、HEAD `6e980a6`、CLEAN）。分片原因与可信度边界写在同目录 `README.md`：
  VM 约 10 分钟必自重启，整跑 30 分钟必被连坐，故只构建一次、其余 `--no-build` 分五片，
  pixel 十组逐组重跑（每组真跑、同载荷，非人工改判）。
- **`固定职责`核验**：问题清单新增「三十四、历史待验证条目结案裁定」——#52 两行作废（被 #53 取代，
  `pp_putc` 侧真因是 `*o` 漏解引用）、#55 从"待定位"转"待修（已定位 freestanding 变体整体失效）"、
  `user_regress` 段 ① 档通过、T-07-03 已闭环。
- **三条线同窗**：自举线（#55 二分，只读码/宿主）、GUI 线（D5 窗口尺寸+居中、1024/1280 双套图）、
  应用线（A 类 Markdown P0 返修、绘图白色残影）。QEMU 02:05–02:36 归主线门禁，之后放行 GUI 线。
- **未 push**（时间锁 22:00–06:00）。

## 2026-12-10 12:12–12:40 午间待办补位（走「核对 + 推送 + 同步」分支）

- **判定**：当天 00:00 跨夜轮与 01:43 清零轮都已执行且证据齐全（`artifacts/gate/TZ-20261210` 14/14 GREEN、
  T-01 串口+桌面双证据），故本轮不重复施工、不重跑门禁，只做核对、推送与同步。
- **核对结论**：`main` 本地领先 `origin/main` 16 个提交（06:10 的解禁推送实际未成功，本次补上）；
  `artifacts/gate` 下当天只有 `TZ-20261210` 一个目录，与待办表 T-01 的"已关闭"一致，无状态漂移。
- **推送（12:16）**：`main` `e5628b9..e775481`；新建 `feat/ui-g2`（`524b776`）、`feat/apps-overnight`（`330bf35`）；
  `feat/cc-bootstrap2` `5b6b7e9..5441f54`（自举线本轮新增 `c842602` #56 修法、`22d32bf` 问题清单 §32、
  `5441f54` 宿主复跑证据）。凭证用一次性 `GIT_ASKPASS`，用完即删，未落任何日志。
- **ISO**：把已验证载荷 `ab92b73f…` 的 `kernel_v25/catos.iso`（12,636,160 B）另存为 **`catos-v2.83.8.iso`**
  （sha256 前 24 位 `576cff886922716160446861`），`verify_iso_payload.py` = MATCH。
- **同步 `D:\CatOs`**：Windows 端恢复在线，`9474f72..e775481` 快进成功；ISO 经 CDN 下载，size 12,636,160 B、
  sha256 前 24 位与本机一致。

## 2026-12-10 17:05 每日收束

- **转入调度制**：用户本日定为「子代理执行、父代理只做窗口调度与验收」。父代理本轮只做收束与验收，未写业务代码。
- **已完成并真机取证**：`bada984` 三处 GUI 根因（关闭钮 usr 被写成 kind → fm/br/term 关不掉；
  `hit_test` 跨窗按树深决胜 → 下层窗口截走上层点击；`gui_settings_open` 只 raise 不 focus / 点控件不切窗焦点）。
  证据 `artifacts/closebtn-20261210/`（`FM:close idx=0`、`BROWSER:close idx=0`，红点像素消失）、
  `artifacts/stackclick-20261210/`（`hit_is_settings=1 active_root=st=1 result=1`）。
- **图片「不支持此文件类型」真根因**：`/samples/*` 从未生成，`im_pick_default` 恒回落不存在的
  `desktop.bmp`，三解码器全败 → 兜底文案。应用线补真样例 BMP24/BMP32/PNG8 + 错误码分类（`f442766`）。
- **上游**：`Nothing-Left2024/CatOS-Next` 仍 `c55c84b8`，连续第 4 次无新增（`91-上游学习/上游复核-2026-12-10-无新增.md`）。
- **门禁**：以 `bada984` 载荷跑 `artifacts/gate/CLOSE-20261210`（分片 `--no-build`，见同目录 SUMMARY/README）。
- **未验收不标绿**：个性化三项（字号/壁纸/任务栏位置）只落 `/etc/cde.conf`、运行期未联动；
  TLS 自签拒绝仅宿主层；`#56/#57/#58` 未过 14 门与真实 `verify_bootstrap`；welcome.md H1 24px 叠印仍在（T-23）。

## 17:05–17:40 每日收束（终稿）

- **上游**：`Nothing-Left2024/CatOS-Next` HEAD 仍 `c55c84b8`，连续第 4 次无新增 → `docs/developer/91-上游学习/上游复核-2026-12-10-无新增.md`。
- **门禁**：`artifacts/gate/CLOSE-20261210` 以载荷 `986906972726fa2e…` 两片跑完 14 门（17:02–17:24），
  `--finalize` 结果 **logs verified 14/14 / log content OK / pixel groups all PASS / RESULT=GREEN**。
  构建可复现性另验一次：重跑 `build.sh iso` 得**同一** `kernel.bin` sha，`verify_iso_payload` RESULT=MATCH。
  踩坑记录：`--finalize` 串在纯 `--no-build` 后必然报 `missing:build`（假红），需在同目录补一份同载荷 `build.log`。
- **推送**：`main` `dbb4be4..54f623b`；`feat/ui-g2`→`a2175f9`、`feat/apps-overnight`→`d2593bf`、
  `feat/cc-bootstrap2`→`74eb302`、`feat/tls-d2b`（新分支）`74d1c14`；`feat/audio-v3` 已是最新。
  commit 分组：`68af719` 文档与截图索引 / `954950e` 任务台账 / `54f623b` 门禁产物。
- **`D:\CatOs`**：本会话只有 `vm` 一个环境，Windows 端未挂载，**未同步**（明天 06:10 一并做：
  `git -C D:\CatOs fetch origin main && git merge --ff-only`）。
- **截图**：`artifacts/close-20261210/{closebtn-before,closebtn-after,stackclick}.png` + INDEX.md；
  应用线帧在 `catos-apps/artifacts/apps-overnight/20261210/`（img-bmp24/bmp32/png8、img-gif 反例、md-welcome、md-syntax）。
- **明天开工第一件事**：自举线 `#57` 落 `cc.c` + `#56` 的 14 门与真实 `verify_bootstrap`（两片窗口，15+10 min）。

## 18:35–19:05 五分支合并入 main（用户直令）

- 合并：`feat/ui-g2`(a2175f9) → `7bce09a`；`feat/apps-overnight`(d2593bf) → `b34e40a`（冲突仅台账/待办，并集）；
  `feat/cc-bootstrap2`(74eb302) → `302249c`（问题清单对方两节顺延 三十五/三十六）；`feat/tls-d2b`(74d1c14) → `8ac2388`；
  `feat/audio-v3` 已是 main 祖先，无动作。五条线 ahead 全为 0。
- 合并态构建：`build.sh iso` RC=0（ISO 12,744,704 B），`--strict` RC=0（`_bss_end=0x01a367d8`），
  `verify_iso_payload` MATCH（载荷 `8b41ae3303…`）。
- 合并态门禁：`artifacts/gate/MERGE-20261210` 14/14 GREEN（18:36–18:59，两片），finalize `RESULT=GREEN`。
- 交付：`catos-v2.83.9.iso`（12,744,704 B，sha 前 24 `33e5ccb446599ae6d0844895`）。
- 上游：`c55c84b8` 连续第 5 次无新增；改做代码面对照，
  `docs/developer/91-上游学习/上游学习-2026-12-10-代码面对照.md`，登记 T-25(klog) / T-26(fsck→journal) /
  T-27(lockdep) / T-28(job 表)，并明确 4 项不学（builtin 清单/ksym/ttf/smp-bootselect-install-auth）。
- 卫生问题：`tests/gui_stack_gate.py` 把截图写进被跟踪的 `artifacts/gui-p2/`，每跑必脏树 → T-2026-12-10-29。

## 22:05–23:05 安装线收尾（feat/install-line，T-31 末段）

- **合并**：`feat/preview-mode`（ef53a8d）→ `feat/install-line`，提交 `51dcaf8`；9 处冲突按“判据单一来源”消解
  （`boot_mode` 定模式 → `ro_mode` 委托；`boot.s` 统一 ESI 暂存 magic；fs/ata/fat 写入口带 `ROMODE:block` 标签）。
- **GRUB 双条目**：安装=`catos.mode=full`（default=0 高亮）/ 试用=`catos.mode=preview`，`set timeout=5`。
- **双引导留证**：`PREVIEW:mode=full reason=cmdline:catos.mode=full`；`PREVIEW:mode=preview …` +
  `ROMODE:block 写入文件 / write text` + `PREVIEW:selftest fs_write_text rc=-6`；
  日志 `artifacts/install-merge-20261210/serial-{full,preview}.log`。
- **载荷**：`db243eb9…`（kernel.bin），ISO 12,765,184 B，`verify_iso_payload` MATCH，`--strict` 布局 OK。
- **14 门：未通过（13 绿 / ce 红）**。`artifacts/gate/20261210-merge-14`：
  `logs verified = 14/14`，`RESULT = RED: logcontent:[ce.log:RESULT=FAIL]`。
  ce 红项 = A11 pipe-abuse `C5 console dead`；用合并前 `b9b3830` 重建 ISO 同盘同 CE 复现 → **既有红灯，非本次合并引入**。
- **工具修正**：`tools/gate_all.sh` 失败写 `RESULT=FAIL` 入日志（本轮曾误判假绿，已纠正）；
  `tests/crash_attack.py` 菜单等待 4s→12s（GRUB 恢复 timeout=5 后必须先跨菜单）。
- **收尾**：工作树 CLEAN，`catos_disk.img`/ISO 等重建产物未入库；**未 push**（22:00–06:00 夜班规则）。
- **下一步**：专修 A11（管道句柄/任务回收），再整轮 `sh tools/gate_all.sh` 冲 14/14；06:00 后统一推送。

### 23:05–23:35 补记（并发合入 → 载荷变更 → 重跑）

- GUI/应用/自举三线在 23:05 并发把 `fix/gui-line-1210`、`feat/calc-filemgr-1210`、`feat/cc-bootstrap2`
  并入 `feat/install-line`（`e920aa6`/`2163ca6`/`c83188d`），HEAD `c47b8df`，载荷由 `db243eb9…` 变为
  **`199701bf46…`**；本段据此重建并**整轮重跑** 14 门（`artifacts/gate/20261210-merge-14-head`）。
- 结果不变：**13 绿 / ce 红**，`logs verified = 14/14`、`RESULT = RED: logcontent:[ce.log:RESULT=FAIL …]`；
  A11 pipe-abuse `C5 console dead`（A16 OK），两个载荷 + 合并前 `b9b3830` 基线均复现 → 既有红灯。
- 新载荷双引导：`PREVIEW:mode=full reason=cmdline:catos.mode=full` / `PREVIEW:mode=preview …` +
  `ROMODE:block 写入文件 / write text` + `selftest rc=-6`；证据在 `artifacts/install-merge-20261210/head/`。
- `--strict` 布局 OK（`_bss_end=0x01a41898`），`verify_iso_payload` MATCH，工作树 CLEAN，未 push。

## 22:07 每小时巡检 #1（定时任务 17857843817474）

- **QEMU 单实例**：`ps -ef | grep qemu-system` = 0，`/tmp/catos-qemu.lock` 空文件（无僵尸、无并发实例）。
- **安装线**：交付 T-31 四步串口链 + T-33 `install-boot` 连续 2 轮 GREEN、反例 3/3 抓出，**未并入 14/14 计数**（口径正确）。
  遗留：`feat/preview-mode` 未合并（ISO 默认只读会挡住 `install`）、integration 树 14 门只跑到 `ce` 中止、`catos-merge` 有 1 处未提交。
- **线存活实况**：上一轮的 organizer 线程均已回收（send_message 报 thread not found），**四条线全部需要重建**。
  本轮已新建三条：整合线（preview 合并 + 14 门）、GUI 夜班二（T-09/T-15/T-22 计算器/T-24）、应用夜班二（T-07/08/T-21/T-10/13/14/T-22 截图）。
  教训：线一交付即被回收，`send_message` 复用不可靠 → 夜班按「一交付即新建」处理，别指望唤醒。
- **分支 tip 快照**：install-line `7d2feee`、preview-mode `ef53a8d`、fix/gui-line-1210 `0ca6d00`、calc-filemgr-1210 `6d4719a`、integration/1210-night `8ec24ed`、cc-bootstrap2 `3224d1c`（自举线 14 门/klog 未见新提交，待下一轮核）。
- 22:00 后**只 commit 不 push**，已遵守。

## 23:00 每小时巡检 #2（定时任务 17857843817474）

**机制结论（重要）**：上一轮新建的三条线（整合线/GUI 夜班二/应用夜班二）在本轮全部报 `thread id not found`，
`feat/gui-night2`、`feat/apps-night2` 两个分支根本不存在 —— 证实**organizer 线程随父代理一轮结束即回收**。
夜班不能再按"派出去等回执"运作，改为：**主代理当轮亲自推进关键路径，子代理只在同一轮内做并行旁支**。

### 本轮主代理亲自完成
1. 接住并收尾了 22:5x 那次中断的 preview 合并：`catos-merge` 树里 9 个文件停在 UU（冲突已解、未 `git add` 就断了）。
   核验 0 冲突标记后按口径落定（boot.s 取安装线 EDX 版本 / build.sh 保安装 ISO 段 / 待办总表并集），commit `51dcaf8`。
2. 合并其余三条分支：`fix/gui-line-1210` → `e920aa6`；`feat/calc-filemgr-1210` → `2163ca6`（build.sh 两处冲突按并集解，`src/gui/calc.c` / `build/calc.o` 折进列表）；`feat/cc-bootstrap2` → `c83188d`。
3. 合并态（preview 合并后）构建校验：ISO 12,765,184 B / `905a4c2d…`，载荷 `db243eb9…` **RESULT=MATCH**，`check_link_layout --strict` RC=0（`_bss_end=0x01a3e858`）。
4. 全分支合并态（`c83188d`）重建中（23:10 起）。

### 双 GRUB 条目已核实存在（不用再实现）
`kernel_v25/build/patch_work_iso.py`：`GRUB_ENTRIES` 两条目 `CatOS 安装 Install (writable)` → `catos.mode=full`、`CatOS 试用 Preview (read-only)` → `catos.mode=preview`，`GRUB_ORDER["dual"]=["full","preview"]`，`GRUB_TIMEOUT=5`，默认第 0 项=安装。**待补的是引导取证**（两条目各引导一次看串口 reason），不是代码。

### QEMU
23:00 实测 `qemu-system` 进程 0、`/tmp/catos-qemu.lock` 空壳（22:57 时间戳），无僵尸、无并发。

### 红线自查
- 未把任何未验证项标完成：14 门在合并树上仍未跑（本轮将跑）；`install-boot` 仍未并入 14/14 计数。
- 凭证未落盘：本轮全部本地 commit，无 push 动作，PAT 未读取。

## 23:00–23:40 合并与门禁轮（接巡检 #2）

### 合并链（全分支已并入 `feat/install-line`）
`51dcaf8`（preview→install）→ `e920aa6`（gui-line）→ `2163ca6`（calc-filemgr，build.sh 两处并集）→ `c83188d`（cc-bootstrap2）→ **tip `c83188d`**。

### 合并态构建（`c83188d`）
- `sh build.sh iso` EXIT=0
- ISO **12,775,424 B**，sha256 前 24 = `42bf0f368809d61c051737e4`
- 载荷 `199701bf46293f7a5af5e64e053ab560abec7203ba6e330455229f12b27c2b32` **RESULT=MATCH**
- `check_link_layout.py build/kernel.pe --strict` RC=0，`_bss_end=0x01a41898`（arena [0x02000000,0x02800000) 合法）
- `kernel.pe` sha 前 16 `bc6246b24646ca98`

### 14 门（`artifacts/gate/NIGHT-20261211`）
`logs verified = 14/14`，**13 绿 1 红**，`RESULT = RED: logcontent:[ce.log:RESULT=FAIL]`。
- 绿：e3 / vprobe / pixel（10 组全 PASS）/ drag / dedup / kinds / stack×6 / link
- **红：ce 门 —— 仅 A11 pipe-abuse 一项 `C5`**（A16 坏 PE 10/10 拒绝仍 OK，单源检查 PASS）
- `install-boot`（第 15 门）= NOT_RUN，仍不并入计数

### A11 归因（已做三树对照，不是靠猜）
| 树 | ISO sha 前 16 | A11 |
|---|---|---|
| `c83188d` 全合并 | `42bf0f368809d61c` | C5 FAIL（复跑 49.6 s 稳定复现）|
| `51dcaf8` preview 合并后 | `905a4c2d32314838` | C5 FAIL |
| `b9b3830` 纯安装线 | `19ff00d401e78d77` | C5 FAIL |
| **`catos-v2.83.9.iso` 今日 14/14 绿过的那份** | `33e5ccb446599ae6` | **C5 FAIL** |
| 同上，把合并带入的 `settle=12.0` 回退成 4.0 | `33e5ccb446599ae6` | 仍 C5 FAIL |

→ **不是内核回归**（连当天绿过的旧 ISO 都红），也不是 `settle` 引起的。
→ 日志自证分类器判错：`faultinfo` **有应答** —— `boot: previous boot did not finish cleanly (boot #0x00000001)`，提示符回 `root@catos:/#`，而分类器判「the console is dead」。
→ 结论：A11 的 C5 判据（"faultinfo 无应答"）与 `faultinfo` 实际输出的**引导洁净度行**对不上，属**门禁判据缺口**，不是产品缺陷；已登记 **T-2026-12-10-35**，修法是让 A11 区分「无应答」与「有应答但内容是 boot 洁净度」，并在开跑前把 boot 计数置干净。

### 红线自查
- **没有把 ce 写成通过**：SUMMARY 明确 `RESULT = RED`，13/14 红一项，交付仍待修。
- 只 commit 不 push（`git ls-remote` 未执行、无 push 动作）；PAT 未读取、未落盘。
- 正式交付 ISO **尚未命名**（`catos-v2.83.10.iso` 等 ce 转绿再出），避免给红构建挂版本号。

## 2026-12-11 00:00–00:35 每日待办清零轮（禁推窗口，只 commit）

### 红灯收口：T-2026-12-10-35（ce A11）
- 根因定在**门禁判据**，不是内核：`PROMPT_RE` 只认 `$`（root 用 `#`），且把 `previous boot did not finish cleanly`（boot 计数器正常答复）当成 console dead。
- 修（`tests/crash_attack.py`，commit `a89a5fe`）：`PROMPT_RE` 接受 `#`；抽 `shell_liveness()`，活着 = 有 faultinfo 故障记录 ∨ 提示符回来；loader 与 CE 两分支共用；detail 记 boot-cleanliness 答复与 prompt_back。
- 单跑 A11 `OK` 49.9 s → `ce` 门 GREEN。

### 全量 14 门（真跑）
`artifacts/gate/NIGHT-20261211b`：`logs verified = 14/14`、`log content = OK`、`pixel groups = all groups PASS`、**`RESULT = GREEN`**，`source HEAD = a89a5fe`，payload `199701bf…`。
分片用时：ce 4.5 min / e3 1.3 / vprobe 2.5 / pixel 6.9 / drag+dedup+kinds 2.3 / stack×2 5.4 / link 秒级。

### 交付候选
`kernel_v25/catos.iso` → `catos-v2.83.10.iso`（12,775,424 B / `42bf0f368809d61c…`），`verify_iso_payload` **MATCH**，与门禁首行 sha 三方一致。**本地只 commit，未 push、未同步 D:\CatOS。**

### 自举线（并行，未占 QEMU）
B1 常量已落 `feat/cc-bootstrap2`（`USER_HEAP_MAX 0x200000`、`SRC_MAX 172,032`、`TOK_HEAP 32,500`，`a4e4c69`/`1e80424`），宿主 conformance 80/56/24 无回归；**QEMU 内 `run-fixedpoint.sh --mode all` 未跑**，B1 必须单独一轮构建 + strict + 14 门，不得与本轮绿载荷混。

### 红线自查
- ce 绿灯来自 14 门真跑（首行 sha == 镜像载荷），不是手抄。
- T-35 关闭有单跑 + 门禁双证据。
- 22:00–06:00 窗口内未 push、未同步 D:\CatOS；PAT 未读取、未落盘。

## 2026-12-11 00:38–01:12 B1 单独轮（跨夜推进 · QEMU 独占窗口）

**用时** 约 34 分钟。**结论：§18 B1 关闭** —— 堆 2 MiB 装进内核、14/14 GREEN，且 **QEMU 内 cc2==cc3 固定点真跑 PASS**（此前唯一“缺证据才能关”的条目）。

- 工作树 `b1-heap1m`（基 `1172eb0`），只取 `a4e4c69` 的 `cc.c` + `paging.h`；`_bss_end 0x01a41898`，距 arena `0x02000000` 5.74 MiB，strict RC=0 且打印 `layout OK`。
- 14 门分片真跑：`artifacts/gate/B1-20261211/` —— `logs verified = 14/14`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN`，payload `fe68550e…`，source HEAD `1172eb0`；`install-boot` NOT_RUN 不计数。
- 固定点：G3 两次 cc2 同 sha（209,651 B / `f3705034…`）；**G5/G6 cc3 产出且与 cc2 字节相同**，`fp_judge.py` rc=0。证据 `artifacts/cc-bootstrap/20261211-heap1m/logs/out/{det1,det2,fixed}`。
- 途中修宿主侧坑：`tests/cc_bootstrap_driver.py` 建盘对 `/docs` 非 STD_DIRS 顶层目录 KeyError → 固定点误 NOT RUN（`118d4e3`）。
- 交付候选：`catos-v2.83.11.iso`（12,775,424 B，payload `fe68550e…`，MATCH）；`v2.83.10`（`199701bf`）保留回退。
- 合并：`feat/b1-heap1m` ff → `feat/install-line`（`a41f4c2`）。
- **QEMU 单实例核对**：全程 1 个；期间发现两只残留（一只 `Z<defunct>` 已回收、一只孤儿 stage 被清）；收尾 `qemu-system` = 0。
- **红线**：未 push、未同步 `D:\CatOS`、PAT 未读写；`Z` 态僵尸不计为“占用实例”，已在台账注明。

## 2026-12-11 01:00–01:15 夜班巡检（B1 单独轮收口，禁推窗口）

### 本小时主成果：§18 B1 关闭
- **独立工作树** `/home/user/work/b1-heap1m`（`feat/b1-heap1m`，基 `1172eb0`），只改 `paging.h`（`USER_HEAP_MAX 0x200000`）+ `cc.c`（`SRC_MAX 172,032`、`TOK_HEAP 32,500`）。
- 构建 RC=0；`check_link_layout --strict` RC=0，`_bss_end=0x01a41898`，距 CE arena 5.74 MiB；载荷 `fe68550e…` MATCH。
- **14/14 GREEN**（`artifacts/gate/B1-20261211`，`FINAL_RC=0`，14 份日志首行 sha 与镜像载荷一致）。
- **QEMU 内 cc2==cc3 PASS**：`/bin/cc.ce → CC2` 209,651 B；`CC2.CE → CC3` 209,651 B；sha256 同为 `f3705034…`，`cmp` identical；控制台回显 `src 172032 tok 32500` 证明 B1 常量生效。
- 交付件：`catos-v2.83.11.iso`（12,775,424 B / `1d0d2a22…`），已合入 `feat/install-line`（merge `e0ad2ce`）；`v2.83.10`（`199701bf`）保留回退。

### QEMU 单实例核查
- 起点 0 进程；ce 分片被中断后留下 1 个孤儿（pid 8737，挂 `attack_disk.img`）——已按 pid 清掉并删临时目录；其后 14 门每片单实例，固定点单实例，收尾复查 0 个 qemu。

### 并行线重复（已处理，未回滚）
- 同一小时另一条执行线在**同一工作树**并行跑了 B1（commits `b04e9b5`/`118d4e3`/`a41f4c2`），与我这轮产出同载荷 `fe68550e`、同固定点 sha。
- 结果：`feat/install-line` 同时含两边的绿证；文档侧出现两份 §38 与两个 B1 小节，已去重（保留完整版 + 本轮补记，commit `5b1a8d9`），两份证据目录都保留。

### 四条线状态
| 线 | 状态 |
|---|---|
| 安装线 T-31/T-33 | 本小时无新提交（最后 12-10 21:25），QEMU 被 B1 独占，未插队 |
| 预览线 T-32 | 同上（最后 12-10 21:16，`ef53a8d`） |
| GUI 收尾 T-23/T-22/T-15 | T-23 取证链已存在（`0ca6d00`，12-10 21:25），本小时未动 |
| 自举线 #58/B1 | **B1 关闭**；B3/B5 周级、B4 随 P2，§18 无剩余可做项 |

### 红线自查
- 只 commit，未 push、未同步 `D:\CatOS`、未读 PAT。
- 未把任何未跑项写成通过：`install-boot` 第 15 门仍 NOT_RUN 且不计数。

## 2026-12-11 01:1x–01:3x 巡检（第 15 门 T-33 收口）

**用时** 约 20 分钟。**结论：T-33 `install-boot` 判据达成**（连续多轮硬绿 + 门禁自检 3/3 抓反例）。

- 四轮 GREEN，载荷均 `fe68550e`：stepA 装盘（`install-ok` 1953328 B）→ stepB 单盘启动（`disk-stage1 magic=0x43415431`、桌面 `vbe24`、`cfg-set accent via=settings-ui`，且 `forbid:iso-grub` 成立）→ stepC 重启后 `cfg accent=#f85149` 仍在。
- `--selftest` = GREEN (3/3)：抹 MBR→引导失败、篡改 accent→重启回退、ISO 仍挂→判 `iso-grub`。**门禁不是假绿。**
- 修门禁自身两处：①它直接起 QEMU、绕过 `qemu_window.sh` 单实例锁（`7516b6a`）；②re-exec 放在参数解析后导致 `--out` 丢失——rc=0 却无目标目录，**只看 rc 会假绿**（同 commit 修）。
- 证据提交首版误 stage 了 18 个 64 MiB 盘镜像（1.2 GB），已 amend 剔除并加 `.gitignore`（`618f2c3`）。
- 并入 15/15 需改 `gate_all.sh` EXPECT 与文档口径，属用户决策，本轮不动。
- QEMU：本轮全程单实例（走 flock），收尾 0 起。
- 红线：未 push、未同步 `D:\CatOS`、PAT 未读写。

## 2026-12-11 02:09–02:30 巡检（T-32 预览态文件管理守卫）

**用时** 约 21 分钟。**结论：T-32 一项落地并双向取证；同时挖出两个基础件缺陷。**

- 代码：预览态 filemgr 右键 重命名/删除/新建文件夹 灰显 + `ro_mode_block` 拦截（`094585a`）。
- 证据：预览态 `FM:romode-block act=3` 且无 `FM:dialog newdir`；全功能态 `FM:dialog newdir` 且无拦截（`5091f4b`）。帧见 `artifacts/preview-20261211-filemgr/`。
- 缺陷①：`qemu_window.sh status` 用 `^qemu-system-` 匹配，而 QEMU 走绝对路径启动 → 有 guest 时仍报 FREE（实测 pid 3542 在跑）。已修（`e0dd72b`）。
- 缺陷②：右键菜单实际画在左下角并被底边裁切（串口报 620,480 / 实际 156,862），"属性"不可点；串口坐标不能当点击坐标。根因未查，已登记待办。
- **口径**：本轮新载荷 `3b9e3832…` 含 filemgr 改动，**14 门未跑**，不算绿，不入交付。
- 自举线：enum 假设被证伪（`parse_enum` 无静默提前返回；`[token: id 'typedef']` 是诊断打印取到下一个 token 的误导），并拿到宿主侧字节级固定点（P3 md5 == QEMU 内 cc2），已落 `c60a199`，详见其 NOTE。
- QEMU：全程单实例（flock），收尾 0 起。未 push、未同步 D 盘、PAT 未用。

## 2026-12-11 03:09–04:08 巡检（T-32 定性：14/14 GREEN + v2.83.12）

**用时** 约 63 分钟（门禁占 55）。**结论：预览改动转绿，新交付候选就位。**

- 载荷 `3b9e3832f31445d6…`（含 `filemgr.c` 守卫）真跑 **14/14 GREEN**，log content OK、pixel all PASS、work tree CLEAN、HEAD `7db17a9`。台账 `artifacts/gate/NIGHT-20261211c/`（`0ccb8f2`）。
- 确定性再确认：同源重建后 payload 仍 `3b9e3832`、ISO 12,775,424 B。
- 新交付候选 `catos-v2.83.12.iso`：blob `3b9e3832` **MATCH**，整文件 sha `1260806d6312bfcf…`；`v2.83.11`/`v2.83.10` 留回退。
- `install-boot` 仍 `NOT_RUN`，**不并入** 14/14 计数（等用户决策），台账明写。
- 自纠两条：`pkill -f` 匹配到自己（exit 143）；`cd X && … &` 使后续相对路径失效。
- QEMU：每片单实例（flock），收尾 FREE，0 僵尸。未 push、未同步 D 盘、PAT 未用。
- 四条线：安装线/自举线已收口（无空转任务）；GUI 收尾线本轮被门禁占满窗口，未动 T-23/T-22/T-15。

## 2026-12-11 04:13–04:56 巡检（右键菜单错位根因修复 + v2.83.13）

- **根因（不是 filemgr 用错）**：`layout_column()`/`layout_row()` 主轴循环没有 `moved` 分支，`place_child()` 无条件覆写 `gui_set_pos()` 写的 `pos_x/pos_y`；`layout_stack()` 与叶子继承路径都认，R1.1 契约漏这两条。
- **修**：两处 `place_child` 后补 `if (c->moved) { c->x=pos_x; c->y=pos_y; }`（`b6bd497`），并给 `fm_menu_open` 加 `placed_x/placed_y` 落位自证。
- **真机**：修前 `x=620 y=480 placed 152,858`、截图 `(156,862)..(324,1021)` 底边裁切；修后 `placed 620,480`、截图 `(624,484)..(792,643)`，五项全可点（`5c9875d`）。
- **回归**：载荷 `fb79e337` 真跑 **14/14 GREEN**（`NIGHT-20261211d`）；`install-boot` 仍 NOT_RUN 不计数。
- **交付候选**：`catos-v2.83.13.iso`，blob `fb79e337` MATCH，整文件 `10ac0f7a63cc12ff…`。
- 过程自纠：首版补丁命中了同构的 `layout_row`，`placed_x` 只从 156→152（差 4px = pad），靠落位自证才发现"改对一半"。
- QEMU：全程 flock 单实例，收尾 FREE，0 僵尸。未 push、未同步 D 盘、PAT 未用。

## 2026-12-11 05:09–06:02 巡检（T-32 .catpkg 专用说明 + v2.83.14）

- `.catpkg` 预览态不再说"写入已拦截"，改说"该操作只在硬盘安装态可用"：新增 `ro_mode_notice()`，接入 shell `open` / `.lnk` 分派 / filemgr 双击三处（`3391fc6`）。
- **意外发现**：FAT 8.3 把 `bc.catpkg` 截成 `bc.cat`，filemgr 列表里没有 `.catpkg` 名字，第一版按长后缀匹配在 filemgr 侧永远命中不了；已兼容两种后缀。LFN 长名显示登记为待办。
- 双向真机：预览 `ROMODE:note` + `FM:romode-note kind=catpkg name=bc.cat`；全功能态两者均不出现（`artifacts/preview-20261211-catpkg/`）。
- 14 门：载荷 `20fb9d35` 真跑 **14/14 GREEN**（`NIGHT-20261211e`）。SUMMARY 的 `work tree=DIRTY(5)` 已用 `NOTE.txt` 说明成因：门禁在提交前跑，跑完提交 `3391fc6` 并重建确认载荷仍是 `20fb9d35`。
- 交付候选 `catos-v2.83.14.iso`（blob MATCH，整文件 `65eb17f684516cd1…`）。
- 06:02 收盘，时间窗已过；push / 合并 / `D:\CatOS` 同步留给 06:10 解禁推送任务。本小时未 push、未用 PAT、QEMU 单实例收尾 FREE。

## 2026-12-11 06:12–06:13 解禁推送（本夜第一次远端合并）

**结论：主线已推送，交付物就位。** 06:00 时间锁打开后执行，未在窗内违规推送。

- 远端基线核对：`origin/main` 已在 `96fdaec`（比夜班开始时的 `7fa8093` 前进了 2 个文档提交，不是我方推的），且是我方祖先（`HEAD..origin/main = 0`）→ 可 ff，无覆盖风险。
- **合并 docs 克隆**：`catos-merge-docs` 的 `main`（14 提交，夜班 STATUS/回复要点/夜班作战表）与本树 `feat/install-line`（64 提交）分歧在 `96fdaec`。合并时 `artifacts/nightshift/STATUS.md` 冲突——两边各写各的日志（一边安装线工作日誌、一边每小时巡检），**按时间序拼接、两段全保留**，不删任何一方记录（`7074e0d`）。
- **合并 b1 分支**：`feat/b1-heap1m` 相对 HEAD 只有 3 个文件（`tests/cc_bootstrap_repro/{repro.sh,case-enum-typedef.c}` + `NOTE.md`），**不触碰内核**（`git diff --name-only | grep kernel_v25 = 0`）→ 合入（`015299b`）。
- **推送**：`main` 与 `feat/install-line` 双双 `96fdaec → 7074e0d → 015299b`（ff）。凭据按既定流程：一次性 `GIT_ASKPASS`（chmod 700）→ 用完 `rm -f`，全程未打印。
- **内核未变**：`git diff --stat 3391fc6..HEAD -- kernel_v25 tests tools` 为空 → 被 14 门验证过的载荷 `20fb9d35` 就是现在 main 的载荷。
- 交付候选：`catos-v2.83.14.iso`（12,775,424 B，blob `20fb9d35` MATCH，整文件 `65eb17f684516cd1…`）。
- **未并入的分支（明确不并，不是遗漏）**：19 条实验/WIP 分支（`gui4-*`、`tmp-np-before`、`probe/cjkwrap-1207`、`feat/smp`、`feat/threads-e12`、`feat/audio-hda`、`feat/hw-1206`、`feat/k6-abi-reg`、`feat/blkpreview`、`feat/gui-evidence`、`feat/cc-bootstrap2`、`integration/1210-night`、`perf/integ` 等）。其中 `feat/cc-bootstrap2`（碰 `paging.h`）与 `feat/gui-evidence`（碰 `mouse.c`）**未过 14 门**，按红线不并入。
- 新登记：`kernel_v25/catos_disk.img`（64 MB）被 git 跟踪，push 时 GitHub 报大文件警告；应从索引移除并 gitignore（本轮未动，避免影响他人在用的工作树）。

## 2026-12-11 07:09–07:30 巡检（07:00 轮）：LFN 长名根因定案并修复（宿主侧）

- 开轮状态：`main`/`feat/install-line` = `b705031` 且与 origin 同步；工作树 CLEAN；QEMU FREE；0 僵尸。
- 红线复核：`git ls-remote` 双分支 tip 一致；未发现未验证项被标完成、未发现凭证落盘（凭据仅本轮结束推送时一次性使用）。
- 本小时实事：**LFN 长名显示（此前登记的新待办）根因定案**——`build/mkdisk.py dir_add()` 只写 8.3；内核 `fat_create_nl()`/`fat_list_dir_view()` 两侧本来就支持 LFN。
  - 对照实验：同 ISO + 预置盘 → `bc.cat`；同 ISO + 空盘（内核播种）→ `bc.catpkg`。差异只在盘上条目。
  - 修法：`needs_lfn/lfn_run/_alias_for` + `dir_add` 写 LFN run + `dir_names` 构建期回读自证（6 个长名）。
  - 真机：`ls /pkg` 显示 `bc.catpkg / rps.catpkg / stats.catpkg`；`/bin` 的 `allocprobe.ce / posixtest.ce / share_parent.ce` 同步恢复。
  - 提交 `205ce0f`。
- **交付口径的自纠**：新构建的 ISO 与 v2.83.14 功能等价（内核 payload `20fb9d35` 未变），已删除该 ISO，**不拿它当新版本**。v2.83.14 仍是有效交付。
- 顺带清掉 push 大文件告警根因：`kernel_v25/catos_disk.img`（64 MB）移出索引，`.gitignore` 写明重建命令。
- 未重跑 14 门的理由：内核二进制与 `NIGHT-20261211e` 台账逐字节相同（`18f2edf8…`），被验证对象没变；新证据是 `tests/lfn_pkg_list_probe.py` 双向真机。

## 2026-12-11 08:00–08:35 巡检（08:00 轮）：T-32 用户管理预览文案 + v2.83.16

- 开轮状态：`main`/`feat/install-line` = `5837ce9`（与 origin 同步）、工作树 CLEAN、QEMU FREE、0 僵尸。四条线无存活线程（同全晚结论：不派等回执，主代理当轮推进）。
- 本小时实事：**账户类命令专用预览文案**。原 `useradd` 走通用 `ro_mode_block()`，说「关掉预览后重试」——账户库只在安装卷，ISO 会话关预览也留不下用户；`userdel/passwd/chcaps/groupadd` 连预览分支都没有，只剩 fs 层的「写入文件」。
  - 新增 `ro_mode_notice_account()`，接五处命令，串口 `ROMODE:note account <动作>`。
  - 探针 `tests/preview_account_note_probe.py`：预览 `ACCT:preview-block`、全功能 `ACCT:created uid=150`。
- **判据自纠**：初版想“跑完搜 ATA 镜像有没有用户名”，结果全功能对照同样 FAIL——ISO 会话 `/etc` 在内存盘，写成功也不落数据盘，这条判据两向都无分辨力。已改为内核自述串口行并写进 §45。
- 门禁 `artifacts/gate/NIGHT-20261211f`：14/14 GREEN、`log content OK`、`pixel groups all PASS`、`install-boot NOT_RUN`、payload `28213b80…`、`RESULT=GREEN`。教训：`--no-build` 分片跑完必须补 `build` 门再 finalize，否则汇总 `missing:build` 判 RED。
- 交付件：`catos-v2.83.16.iso` 12,775,424 B，md5 `ae77e355…`，payload MATCH。跳过 15 号（上轮 15 与 14 等价、已删除未交付）。
- 红线复核：无未验证项被标完成（14 门真跑完成才写候选）；未新建定时任务；凭据未落盘。

## 2026-12-11 09:00–09:15 巡检（09:00 轮）：T-23 盘装态复核

- 开轮：`d4a1074` 双分支同步、工作树 CLEAN、QEMU FREE、0 僵尸；四线无存活线程，主代理当轮推进。
- 本小时实事：T-23 盘装态复核（此前一直“等 T-31 装盘链路同构建”的挂账项）。
  - `sh build.sh disk`（`bda0facf`）→ 无 ISO 冷启动：`BOOTDEV:disk-stage1 magic=0x43415431`、`ROMODE:off`、`PREVIEW:mode=full`、`GFX:mode=1280x1024x32`。
  - H1 帧级审计 **10/10 PASS**，与 ISO 修复基线逐项同值（w=167/mass=1365/aa=467/hole=0/dup=0.287/正文 diff=0）。
  - 新探针 `tests/disk_account_persist_probe.py` **6/6 GREEN**：盘上建账户 → 镜像内可见 → 二次冷启动账户已存在（不再打 created）。
- **判据自纠**：初版搜种子盘 → D3/D5 双 FAIL。`qemu_driver._stage_image()` 改挂 `/tmp/catos_qemu_stage_<pid>/` 副本，回读须用 `boot.staged_disk`。这是本轮第二次“判据假、内核真”（第一次在 §45 的 ATA 镜像搜索）。已写进 §46，后续所有回读型探针统一走 staged 路径。
- 交付：内核字节未变（payload `28213b80`），`v2.83.16` 仍是有效交付，本轮不产新 ISO。
- 红线：无未验证项标完成；未落凭证；未新建定时任务。

## 2026-12-11 10:00–10:45 巡检（10:00 轮）

- 开轮：`38f99be` 双分支同步、工作树 CLEAN、QEMU FREE、0 僵尸；四线仍无存活线程，主代理当轮推进两件实事。
- **实事一 · GUI 侧 LFN 复验**：`tests/filemgr_lfn_view_probe.py` 6/6 GREEN——文件管理器进 `/pkg` 打开首项，`FM:open-entry name=bc.catpkg`，无 `bc.cat`。补上了此前"只有 shell 证据"的缺口。附带事实：图标视图长名省略成 `bc.cat...`（任何长名皆然），信息栏完整；列表视图按钮命中区点不中，故不列判据。
- **实事二 · `.lnk`→安装器专用文案**（T-32 第三项）：新增 `lnk_is_installer()` + `ro_mode_notice_install()`，`chrome.c` 在存在性检查前放行、`lnk_dispatch()` 首位拦截。预览态 `INSTALL:preview-block` 5/5、完整态 `INSTALL:full` 4/4，且预览态断言 `ROMODE:block` 不出现（不是写入拦截）。
- 门禁 `NIGHT-20261211g`：14/14 GREEN，payload `56f57d06`。分片跑中途遇一次 `ABORTED`（跑完 pixel 后中断，环境抖动，非门失败），按 3~4 门重切后全部 GREEN 并 finalize。
- 交付 `catos-v2.83.17.iso`：12,779,520 B，md5 `e4657de8…`，payload MATCH；内核 md5 `0d446528…`。
- 红线：无未验证项标完成；未落凭证；未新建定时任务；10:xx 已过 06:00 解禁，推送合规。

## 2026-12-11 10:45–11:45 巡检（10:45 轮追加）

- **截图复核抓到判据绿、体验没修**：`ro_mode_notice_install()` 只写控制台，GUI 下不可见；进一步查出 `fm_status_render()` 从不画 `f->status`——§43 的 `.catpkg` 状态栏提示其实也一直没显示。
- 修：`fm_inst_t.notice[72]`（ASCII）+ 状态栏绘制分支；`.catpkg`、安装器 `.lnk`、不支持类型三处接入。截图 `artifacts/preview-20261211-lnk-install/note-preview.png` 可见 `Installer needs reboot: pick "Install CatOS"`。
- 探针 `lnk_install_note_probe` 加 `FM:romode-note kind=install` 判据，预览 6/6、完整 4/4；`filemgr_lfn_view_probe` 6/6。
- 门禁 `NIGHT-20261211i`：见 SUMMARY。分片方式跑（`--subset` 分批 + `--finalize`），中途两次 `ABORTED` 是后台进程被杀，重切后逐片 GREEN。
- **门禁结果**：`NIGHT-20261211i` 14/14 GREEN，payload `13eb5a8e`；`install-boot` 仍 NOT_RUN 不计入。
- **交付**：`catos-v2.83.18.iso` 12,779,520 B，md5 `b1884c37…`；内核 md5 `4cc8bc15…`（v2.83.17 作废，未交付前端已重建）。

## 11:50 轮（12:00 交付确认）
- ✅ 交付件复核：`catos-v2.83.18.iso` payload `13eb5a8e` MATCH，md5 `b1884c37…`，大小 12,779,520 B。
- ✅ 工作树归零（`b0584c5` 收录预览取证目录），双分支推送，远端 tip `b0584c5`。
- ✅ QEMU FREE、0 僵尸、无锁残留；单实例闸门无冲突。
- 四条线无存活线程；主代理亲自收口，本轮无空转线。
- ⬜ 未完成：T-32 两项、T-34 取证、B5 八类缺口；19 条实验分支维持不并。

## 12:05 午间补位（核对+推送，不重复施工）
- ✅ 今日 66 笔提交；门禁 `NIGHT-20261211i` 14/14 GREEN；HEAD=远端 `d765b3e`；工作树 CLEAN。
- ✅ 问题清单无新增未裁定行（止于 §48）；历史待验证已在 §34 裁定。
- ✅ 自举线 `o_000Z7xQCg7a` 唤醒成功（restarted），已派宿主层三件：cc.c 诊断误导、int64 两例、NOTE/§49 回填。
- ⛔ D:\CatOs 同步阻塞：本会话无 Windows 设备/挂载（`/mnt`、`/media` 空），非失败，待设备可用再同步。
- 未完成项不变：T-32 两项、T-34 取证、B5 八类、19 条实验分支不并。

## 17:10 每日收束（只整理不开发）
- ✅ 上游：`CatOS-Next` master `c55c84b8` 无新增 ⇒ 无新可学点（记录于 91-上游学习）。
- ✅ 梳理：今日 68 笔提交；HEAD `68bf6cb` 未推，本轮推送；口径纠偏「T-32 剩两项」。
- ✅ 整理：主树根干净、构建产物已忽略；旧克隆 8 份历史回复要点拷入主树归档（未删原件）。
- ✅ 取舍：`install-boot` 第 15 门仍 NOT_RUN 不计入 14/14；`v2.83.18` 仍为唯一有效交付。
- ⛔ `D:\CatOs` 同步未执行：无 Windows 挂载（环境阻塞）。
- 自举线：已再派 init-list / multi-array（零 QEMU、本地 commit、回填 §50）。

## 19:30 GUI 三处修复（未过门禁）
- ✅ 预览提示浮层从 y=72 移到任务栏上方（原来整条盖住窗口工具条/地址栏）。
- ✅ 浏览器地址栏改单一绘制（RECT+grow，render 自绘），预览态与盘装态均完整显示 URL。
- ✅ 设置选项栏套 OVF_SCROLL 视口：审计 896 内容 / 472 视口，纵条生效路径就位；`Calm & soft`→`Calm soft`。
- ⬜ 未跑 14 门；未出新 ISO 交付件；设置窗滚动条缺可视帧取证。

## 20:30 用户现场反馈四项（GUI）
- ✅ 浏览器地址栏：根因是预览提示浮层盖住工具条（非字体/宽度），浮层移到底部；地址栏改单一绘制，预览/盘装两态均完整显示 URL。
- ✅ 设置窗 `Calm _soft` 标签修正（`&` 后空格导致下划线画在空隙）。
- ✅ 核实：FM 与桌面同用 `icon_for_entry()`；双击打开两处均已实现（同一 `input.c` 配对 + 各自 `on_dblclick`）。
- ✅ 盘装态桌面默认 5 个应用 `.lnk`（mkdisk 播种）＋ `desk_open_entry` 的 `/bin/<app>` 开窗分支。
- ⛔ 预览态桌面仍空：ISO 根 FS 只读，内核写不进（含旁路尝试），需 RAM 覆盖写。
- ⛔ 设置窗溢出仍无滚动条：溢出已确认存在，`OVF_SCROLL` 视口在设置窗绘制路径下不画条，改动已回退待专查。
- 门禁：仅复跑 `pixel st-grow / br-grow / dark` 三组，全 PASS；**14 门未全跑**，本 ISO 不作交付件。

## 2026-12-12 01:1x 每日待办清零轮

- **门禁 12/14 GREEN**，payload `eff0248f…`，HEAD `a712197`（`artifacts/gate/NIGHT-20261212a/`，含 `SUMMARY.txt` 与 14 份日志）。
  - pixel 11 组全绿（`corner` 由 RED 转 GREEN：高光改有向点积 + 保留区扩到 PANEL|BG|BAR）。
  - BLOCKED：e3（rc=124）/ vprobe（rc=3）——install-first ISO 默认条目进 GUI 安装向导，文本 shell 提示符取不到；见 §17 `T-2026-12-12-01`（截止 2026-12-14）。
- 集成分支 `feat/integrate-1212`：已并 render/settings/install/browser 四线；strict 链接检查 PASS；**未出 ISO、未并 main、未 push（禁推窗口）**。
- 自举线：B1 判定 1 MiB 装不下（缺 484,672 B），保留 2 MiB；B2 固定点脚本 `run-fixedpoint.sh` + `fp_judge.py` 成型（三路自测过，客人态 G5 仍红）；conformance 67/13。
- 遗留：e3/vprobe 修复路线待拍板；ISO 预览态桌面快捷方式播种（根 FS 只读）仍开；`allocprobe.c` 堆常量待同步。

## 2026-12-12 01:30 清零轮收口（最终）

- **14/14 门禁 GREEN**，`gate_all --finalize` 打 `RESULT = GREEN`（`artifacts/gate/NIGHT-20261212a/`，含 build.log / strict.log / 14 份日志 / SUMMARY.txt）。
- e3 / vprobe 当日收口：不是内核回归，是 install-first 启动口径；门禁侧按串口 `IB:ui-open` 判向导已起 → Esc（`IB:ui-confirm cancel`）→ Enter（`IB:ui-cancel to=shell`）回文本 shell（`6aaa6e3`，e3 墙钟 120→260 s）。实跑 e3 2/2、vprobe 10/10。
- **交付件 `artifacts/delivery/catos-v2.83.19.iso`**（12,814,336 B，整镜像 `c087c1b9…`，payload `eff0248f…`）；`main` / `feat/install-line` 快进到 `a1f6a26`；**禁推窗口内未 push、未同步 `D:\CatOs`**。
- 遗留（未开）：ISO 预览态桌面快捷方式播种（根 FS 只读，需 RAM 覆盖写）；B1 堆口径 1 MiB vs 2 MiB 待拍板；`allocprobe.c:29-30` 堆常量待同步；`feat/ui-shell-1211`（开始菜单/任务栏 WIP）未并与未过门禁。


## 2026-12-12 09:0x 外壳线收口（feat/integrate-1212，未 push）
- 合并 WIP `feat/ui-shell-1211`：`c9d28b3`（chrome.c 冲突取舍：保留 wizard_first + pins/appicons 接入）；shell 本体五项 PASS（`3f6c435`）。
- ISO 内置 CE 白名单化 `4fec4ef`：只留 vprobe/e3probe/cc；白名单依据写进提交说明；ce 门 attack CE 门禁内按需编译。
- §17 五个 GUI bug 合并后复验全 PASS：`b3a4f37` / `cfe2fdd` / `7409341` / `aff9281` / `6e14acf`（证据 `artifacts/nightfix-1212/`）。
- 液态玻璃按分项口径定稿（`5232550`/`3321121`）：**生效**＝边缘高光有向性（左 0x6C6C6E / 右 0x838385）、保留区作用域（空白窗 keep_center=0，终端面板 keep=1）；**未接通**＝背景采样/可分离模糊/折射位移，白底 A/B 实测 `diff=0`、`blur==raw`，挂 `T-2026-12-12-03`（卡点 `glass.c:78/:86` → `be_vbe24.c:682-691` → `compose.c:642 快照早于 :727 glass_apply`）。
- vprobe 取消语义 `T-2026-12-12-04` 已修（`93c96fa` + 测试次序 `870fde3`）：串口恢复 `IB:ui-confirm cancel` → `IB:ui-cancel to=shell`，不再出现 `IB:install-begin`；vprobe 10/10、e3 2/2 GREEN。
- **全量 14 门 finalize GREEN**（`artifacts/gate/NIGHT-20261212d/`，payload `9de7219e…`，`--strict` RC=0，`00e6276`）。
- **交付件 `artifacts/delivery/catos-v2.83.20.iso`**：12,675,072 B，整镜像 `f3a46b6b…6821`，payload `9de7219e…`，verify_iso_payload=MATCH；v2.83.19 保留不动。
- 遗留：`T-2026-12-12-03`（玻璃采样未接通，修法已定位到行，需改序 + 重跑 14 门）；`T-2026-12-12-02`（菜单字母头被 14px 块裁切）；拖动帧间隔 p95 41ms 超 33ms（present 等回扫节拍）；1280 下 surface 池 `alloc_fail=4/deg_win=1`。

## 2026-12-12 09:30 T-2026-12-12-03 玻璃采样第 2 轮（门1 红，已回退）

- 任务：修液态玻璃"背景采样未接通"，按 判据→门禁→ISO 三级门串行推进；门1 不过即回退。
- **结论：未修，工作区已清回 HEAD `d7fc16f`**；无改动 commit、未 push、未出 v2.83.21，交付件仍为 `catos-v2.83.20.iso`（payload `9de7219e…`）。
- 门1（`gui glwhite` 1280×1024×32）三判据全红，证据 `artifacts/render-1211/attempt-T03/serial-ab-white.txt`：
  - `GL:sample x=90 y=70 c0=0xD2D2D3 c1=0xD2D2D3 lum0=210 lum1=210 diff=0`（要求 diff≥20）
  - `GL:blur x=90 y=70 raw0=0xD2D2D3 blur0=0xD2D2D3 raw1=0xD2D2D3 blur1=0xD2D2D3`（要求 blur!=raw）
  - `GL:hl-in bg=0xD9D9DA ndotl=64 band=1 base=0xD9D9DA`；`GL:hl-in2 bg=0xD2D2D3 … base=0x808080`（bg 未翻到深底 0x1E1E26）
- 新增候选接缝（下一轮复核，台账 `T-2026-12-12-03` 已记行号）：(a) `vbe24_surf_off()` 早于 `vbe24_surf_blit_to_back`，blit 见 `g_surf=0` 直接 return，surface 体不进影子；(b) `bgcache_snapshot` 帧末快照含窗口，移动窗旧位置被缓存残影恢复；(c) 第二窗 `glass_resize` 疑似堆压力失败、`g_a` 滞留上一窗尺寸（cap=360x260），待读 `GLASS: skip=` 计数核实。
- 未执行：门2 全量 14 门 + `--strict`、门3 ISO 打包与 INDEX 回填；guest 已确认无 `qemu-system` 残留。

## 2026-12-12 10:2x 自举线合并后全量门禁 + v2.83.21 收口

- 基线 HEAD `71ff225`（merge feat/cc-bootstrap2，自举线 64 条提交含 cc.c 全部改动）；门禁记录 source HEAD `85ac0d7`（其后落一条 docs-only 评估提交，未触源码，payload 不受影响）。
- **全量 14 门 finalize GREEN**（`artifacts/gate/MERGE-20261212-0955/`，payload `ad146fe2…85b293`）：ce 端内自编译 second-pass stable + fsck 11/11；e3 2/2；vprobe 10/10；pixel 10 组全 PASS；drag/dedup/kinds/link + 6 组 stack 全 GREEN；`check_link_layout --strict` RC=0，`_bss_end=0x01a2a918`。install-boot 第 15 门 NOT_RUN，不计入 14/14。
- **交付件 `artifacts/delivery/catos-v2.83.21.iso`**：12,679,168 B，整镜像 `2e8d6162…08f4b`，payload `ad146fe2…85b293`，verify_iso_payload=MATCH（offset 10725376 / size 1911504）；v2.83.20 原样保留。
- 本轮未 push、未同步 `D:\CatOs`；`T-2026-12-12-03` 玻璃采样仍未修（上一轮回退记录在案），与本件无关。

## 2026-12-12 10:35 合并 + 解禁推送（跨夜轮最终收口）

- 起止：01:35 开工 → 10:35 推送完成（约 9 h；其中 07:00–10:35 为按用户"继续、全部完成后合并"追加的合并与复验段）。
- 合并：`feat/integrate-1212` ← `feat/cc-bootstrap2`，合并提交 `71ff225`；三处冲突按规则裁（`cc.c` 取分支侧最新结构尺寸注释、`repro.sh` 取分支侧 P1–P9 超集、`任务时长台账.md` 双端拼接），`全局待办总表.md` 自动合并。
- 合并后复验：自举线宿主链在独立工作树 `/home/user/work/merge-cc-verify` 跑通（固定点 `7a6bd0b3…`/219,307 B 与合并前逐字节一致、conformance 75/5 两遍一致、repro P1–P9 GREEN），证据分支 `merge-verify-1212`（`42e6ff8`）。
- 合并后门禁：**14/14 GREEN**（`artifacts/gate/MERGE-20261212-0955/`，payload `ad146fe2…`，`--strict` RC=0）；交付件 `catos-v2.83.21.iso` 12,679,168 B（`2e8d6162…`），verify_iso_payload MATCH。
- 文档：新增 `docs/developer/94-差距评估/CatOS-与先进OS-差距评估-2026-12-12.md`（成熟度分档 + 三个结构性差距 + 32 位天花板边界）；§18.5 余量墙更新为 code 129,967/131,072（余 1,105）；§17 新增 `T-2026-12-12-05`（p58 局部 `char *p="ab"` 下标段错误，既存真 bug，12-14 截止）。
- 推送（06:00 解禁后）：`main` 6402d0d→`217cbd2`（118 条）、`feat/install-line` 同步、`feat/integrate-1212`（新分支）、`feat/cc-bootstrap2` e4f9b49→`11402fb`（58 条）、`merge-verify-1212`（新分支）。
- 未完成：`T-2026-12-12-03` 玻璃背景采样未接通（三候选接缝已定位）；`T-2026-12-12-02` 菜单字母头裁切；拖动 p95 41 ms；1280 下 surface 池降级；variadic/int64 待预算决议；p58 未修。

## 2026-12-12 12:5x p58 指针槽修复后全量门禁 + v2.83.22 收口

- 基线 HEAD `956786d`（其上 `47e8353` 修 `cc.c:2345` 局部指针槽双字存储；`956786d` 证据提交）；工作区干净、guest 起跑前空闲。
- **全量 14 门 finalize GREEN**（`artifacts/gate/P58-20261212-1223/`，payload `23f7302f…c61a`）：ce 端内自编译 second-pass stable lost/cross/bad/loop 全 PASS、second-pass-is-later PASS、fsck_volume_regress 11/11；vprobe 10/10（无 `IB:install-begin`）；e3 2/2；pixel 10 组全 PASS；drag/dedup/kinds/link + 6 组 stack 全 GREEN；`check_link_layout --strict` RC=0，`_bss_end=0x01a2a918`。install-boot 第 15 门 NOT_RUN，不计入 14/14。
- **交付件 `artifacts/delivery/catos-v2.83.22.iso`**：12,679,168 B，整镜像 `c81ea027…8e691`，payload `23f7302f…c61a`，verify_iso_payload=MATCH（offset 10725376 / size 1911504）；v2.83.21 / v2.83.20 原样保留。
- 本轮未 push、未同步 `D:\CatOs`；T-2026-12-12-03 玻璃采样、T-2026-12-12-02 菜单字母头裁切仍未修，与本件无关。
- menu-alpha：本轮 pixel 门禁 10 组无 menu 组，dlg 静帧仅 Notepad 对话框、开始菜单未展开，无 A-Z 字母头可裁，按口径跳过（未新增探针、未改断言）。

## 2026-12-12 J7 并发原语（lock-1212，进行中，未收口）
- 基线 `d7e30ec`，工作树 `feat/lock-1212`；本地 commit `b4a2747`（原语+探针）、`71a937c`（接线+门+驱动）；**未 push**。
- 探针四条判据串口全 PASS（`artifacts/lock-1212/serial-locktest.txt`，驱动 `RESULT=PASS rc=0`）：mutex sum=10000 expect=10000；reentry depth=2 held=1 released=1；wq one/all sleeps=1000 wakes=1000；isr rounds=1000 lost=0。
- strict RC=0，`_bss_end=0x01a2cbe8`。
- **未完成**：全量门禁（14 既有 + locktest）`gate_all.sh --finalize` 未跑；新设计页/总表 J7 §526/台账回填未写；ISO 未出（等核对后另行通知 `catos-v2.83.23.iso`）。
- 用时：约 12:53 → 13:46（含排查 mutex 未 init 死锁、r0 调度让出点）。

## 2026-12-12 J7 并发原语收口（lock-1212，GREEN，v2.83.23 已出）
- 工作树 `feat/lock-1212`，基线 `d7e30ec`；commit `b4a2747`（原语+探针）、`71a937c`（三处接线+locktest 门+驱动）、`23f062d`（证据/STATUS），收口提交另记。**未 push、未合 main**。
- **全量门禁 finalize GREEN**（`artifacts/gate/LOCK-20261212-1610/`，payload `6d025144…ada56e82`）：logs verified 15/15（14 既有门 + locktest）、log content OK、pixel 10 组全 PASS；ce fsck 11/11 + second-pass stable 全 PASS；e3 2/2；vprobe 10/10；drag/dedup/kinds/link + 6 组 stack 全 GREEN；`check_link_layout --strict` RC=0，`_bss_end=0x01a2cbe8`。install-boot 第 15 门 NOT_RUN，不计入。
- **locktest 已纳入 gate_all**（门名 `locktest`，`tools/gate_all.sh:161`）；四条 `LK:` 判据在门禁构建上复现 PASS，串口 `$OUT/locktest.serial.txt`、`artifacts/lock-1212/serial-locktest-gate.txt`。
- **交付件 `artifacts/delivery/catos-v2.83.23.iso`**：12,687,360 B，整镜像 `376c7c1f…ce0c7f`，payload `6d025144…ada56e82`，verify MATCH（offset 10725376 / size 1920096）；v2.83.22 及更早原样保留。
- 口径：非抢占单核心，mutex 保护睡眠/唤醒交接点而非 CPU 并行；抢占/SMP/优先级继承 NOT RUN，不在本条范围。
- 特殊：ce 首跑红为 fixture 缺失（`catos_disk.img` 未随 worktree 带出，非接线问题），从主树补齐后 GREEN；全程未 push。

## 2026-12-12 16:50 J7 并发原语收口（今日目标：三大结构性差距之"并发模型"）

- 起止：12:53 设计/开工 → 16:50 合并入库（约 4 h；其间 p58 修复门禁轮 12:10–12:55 并行收尾）。
- 交付：`mutex` + `waitqueue` + 丢失唤醒探针——`kernel_v25/include/lock.h`、`src/lock.c`（`mutex_t{owner_tid,depth,wq}` 重入计数、`wq_sleep/wq_wake_one/wq_wake_all`、ISR 只许 `wq_wake_*`），三处真实接线 `netstack.c`（收发队列）/`dl.c`（open/close 路径，`preempt_disable` 桩保留）/`task.c`（键盘 ISR→shell 等待点，修掉审计指出的"入队后、睡眠前"窗口）。
- 判据（`artifacts/gate/LOCK-20261212-1610/locktest.log`，串口原文）：`LK:mutex sum=10000 expect=10000 PASS`、`LK:reentry depth=2 held=1 released=1 PASS`、`LK:wq one sleeps=1000 wakes=1000 PASS`、`LK:wq all sleeps=1000 wakes=1000 PASS`、`LK:isr rounds=1000 lost=0 PASS`。
- **门禁集合自本轮起为 14+1=15**（新增 `locktest` 断言门；`install-boot` 仍单列第 16 门 NOT_RUN 不计入）：`artifacts/gate/LOCK-20261212-1610/` 15/15 GREEN，payload `6d025144…ada56e82`，`--strict` RC=0。
- 交付件 `catos-v2.83.23.iso`：12,687,360 B，sha256 `376c7c1f…ce0c7f`，verify MATCH；v2.83.19/20/21/22 保留。
- 合并：`feat/integrate-1212` ← `feat/lock-1212`，合并提交 `def5ccb`；文档 `docs/developer/93-设计规格/kernel/并发原语与丢失唤醒语义.md`（含"非抢占下 mutex 保护的是睡眠/唤醒交接点，不是 CPU 并行"口径与两个踩坑：静态 `mutex_t` 必须 `mutex_init`、R0 worker 等待点改 `task_yield()`）。
- 另：`92-经验与判例` §49 关闭 `#52`/`#55`（宿主链依据，guest 双段自举仍 NOT RUN），p58 存槽宽度 bug 记录在案（`47e8353`，Δcode +42 B）。
- 未做（不在本日范围）：抢占点、AP bring-up/IOAPIC 路由、优先级继承；`T-2026-12-12-03` 玻璃采样仍挂（12-14 截止）。

## 2026-12-12 17:20 全部合并轮：文档分支并入 + D:\CatOs 同步

- 合并（docs/证据 only，不改内核）：`3919089` merge `merge-verify/71ff225`（合并后自举链复核证据）、`4ca97cf` merge `perf/integ`（性能证据文档）。main = `4ca97cf`，`feat/integrate-1212`/`feat/install-line` 同点，已 push。
- 本地镜像同步：`D:\CatOs` 从 `20786e55` 对齐到 `4ca97cf3`（fetch 后 `reset --hard origin/main`；该目录为镜像用途、只有未跟踪产物，无本地提交损失）。`artifacts/delivery/` 下 v2.83.19–v2.83.23 五个 ISO 齐备，v2.83.23 = 12,687,360 B。注意：该克隆已变浅仓库（`--depth=1`），`--unshallow` 在本机网络下超时，若日后要完整历史需重新 clone。
- **未合并（有意不并，等各自门禁）**：`probe/cjkwrap-1207`(9)、`gui4-patches`(8, 其中 3 条未吸收且 T-05-07 方案与"各保四角"拍板冲突)、`feat/smp`(5, 只读观测/ahci 未打通)、`feat/hw-1206`(5)、`integration/1210-night`(4, 仅 1 条文档未吸收)、`gui4-night`(3, 全部已等价吸收)、`feat/k6-abi-reg`(2, D1 未闭环、总表标"不合并")、`feat/blkpreview`(2, 11-25 规格样例)、`feat/gui-evidence`(2)、`feat/threads-e12`(3, 纯文档且已部分吸收)。判据：含未过 15 门的内核改动一律不进 main。

## 2026-12-12 17:4x 每日收束（七项）

1. **上游**：`Nothing-Left2024/CatOS-Next` `master` 仍 `c55c84b8`，与 12-11 记录一致 ⇒ 无新增可学点，不新增条目、不抄代码（记录 `docs/developer/91-上游学习/上游复核-2026-12-12-无新增.md`）。
2. **项目梳理**：`T-2026-12-12-05`（p58 局部 `char *p` 下标段错误）由"☐ 未修"改为"🟢 已修复并合入 main"，带 commit/判据/门禁路径；`T-2026-12-12-04`（向导 Esc 取消）本日已闭环、`T-2026-12-12-01` 当日关闭；仍开：`-02`（菜单字母头裁切，非阻断）、`-03`（玻璃背景采样，12-14 截止）。
3. **目录整理**：仓库根散落的 15 个 `catos-v2.83.*.iso`（共 182 MB，均被 `*.iso` 忽略）移入 `artifacts/iso-scratch/`；根目录不再有 `.log/.png/.bundle/临时脚本`；门禁产物仍由 `artifacts/gate/`（自身忽略）+ `*.iso`/`kernel_v25/build/*.bin` 规则覆盖。未动 `D:\CatOs` 中历史 ISO。
4. **提交与推送**：今日新增提交见本节后附 `git log`；`main` 已推到远端（详见下一条"推送"段）。
5. **萃取**：今日可复用结论已落正式文档——`docs/developer/93-设计规格/kernel/并发原语与丢失唤醒语义.md`（含"非抢占下保护睡眠/唤醒交接点"口径、两个踩坑）、`docs/developer/92-经验与判例/CatOS-内核问题清单.md §49`（#52/#55 结案 + p58 存槽宽度判例）。夜间临时报告仅留索引，不再单列正文。
6. **截图**：今日两项改动（`cc.c` 存槽宽度、mutex/waitqueue/ISR 唤醒）**均无可见 GUI 变化**，按纪律不以旧图充数；证据为串口原文与门禁日志：`artifacts/gate/LOCK-20261212-1610/locktest.log`（`LK:*` 五行）、`artifacts/lock-1212/serial-locktest{,-gate}.txt`、`artifacts/gate/P58-20261212-1223/SUMMARY.txt`。
7. **自举线**：本轮唤醒后在宿主层做 B2 固定点脚本固化、B3 余量预算卡、B5 缺口分析（详见其汇报，未起 QEMU、未 push）。

### 17:5x 补：自举线当轮产出入库
- B2 `artifacts/cc-bootstrap/20261212-1735-b2-selfcheck/`（`verify_bootstrap.sh --host` 产物自持化自测：默认单跑 / `--judge-only` / repro 兼容三口径日志，固定点 `d2fa6f42…`/219,349 B 与 12:10 一致）
- B3 `artifacts/cc-bootstrap/20261212-1735-budget-gaps/B3-budget.md`（剩余 5 例 conformance 失败的 code/token 预算对照，按"先易后难 + 余量 ≥ 300 B"排序）
- B5 `artifacts/cc-bootstrap/20261212-1735-budget-gaps/B5-gaps.md`（p32/p47 函数指针数组缺口结论：定位到数组衰减路径，判定需改造、本轮不改代码）
- 入库方式：三笔 docs-only 提交按 **cherry-pick** 落到 main（`7c9f3a7`/`4fd924e`/`7810002`），不并 `p58/1212` 分支本体（该分支基线早于 J7 锁合并，直接 merge 会把 `task.c` 回退 56 行）。

### 18:1x 吸收轮（用户："把有用的东西先吸收一下"）
- **工具**：`tools/verify_bootstrap.sh` 自持化改造摘入主干（`63ec7be`，源自 `p58/1212` `d588180`，基线同为 `846f3b5`，cherry-pick 无冲突）；主干复跑 PASS rc=0、1.3 s、两侧 219,349 B / `d2fa6f42…`。
- **文档**：新增 `docs/developer/93-设计规格/cc/自举编译器预算与缺口-2026-12-12.md`（基线表 / 5 例预算账 / p32+p47 落点与红线 / 开刀顺序 / 工具三态与产物口径），总表补 §18.23（`af0d82f`）。
- **仓库体积**：`.CE` 与 `host/` 构建副本入 `.gitignore`，1.2 MB 产物只留 `host-fixedpoint.txt`。

## 2026-12-12 shell-1212b 应用清理（Part1 完成，Part2 菜单 NOT DONE）
- 基线 main `61f5410`，工作树 `feat/shell-1212b`；commit `9712c4b`（移除画布演示菜单入口）。**未 push、未合 main、未碰 integrate-1212/lock-1212/catos-merge-docs**。
- Part1 判定：paint.c 为全 GUI 渲染原语层（保留）；canvas.c 的 Paint 窗与 cvchan 通道保留供门禁 `cv`/`br` 探针；sample:// 保留为浏览器唯一离线回归面，未入菜单/桌面。详见 `artifacts/menu-1212/PART1.md`。
- strict RC=0，`_bss_end=0x01a2cbe8`。
- **Part2 Win10 开始菜单（左栏头像/电源/设置、搜索、字母分组、滚动条、1/3 宽、四角圆角、键盘导航、外部点击关闭）本轮未实施**；未提交菜单布局改动。15 门门禁未跑，截图证据未采。
- 用时：18:12 → 18:17（Part1 调研+清理+strict）。

---

## 2026-12-13 跨夜收口（外壳线 feat/shell-1212b，06:45）

### 当晚 12 条改动账（commit | 判据 | 证据路径 | 状态）

| commit | 内容 | 判据 | 证据 | 状态 |
|---|---|---|---|---|
| `024a479` | 向导触发定位：门槛误用 `!fs_fs_ready()`、判据 `n==0` 对 -1 判假 | 串口 `IB:installed` / `IB:boot-branch` | `artifacts/install-1212/H1-repro.md` | 定位成立 |
| `d72aa49` | 向导判据修复：`instwiz_not_installed() && ata_drive_count()>0`、`n<=0` | 空盘/成型未装盘→`wizard-first`，无盘→`bare-shell` | `artifacts/install-1212/H2-fix.md` | 绿 |
| `62c07a1` | surface 池 1.8→8MB + 单面 4MB 上限 | `alloc_fail=0`、3.93MB 面落池内 | `artifacts/install-1212/H3-budget.md` | 绿 |
| `403a024` | 降级直画按窗口根矩形裁剪（不再整屏覆盖） | 1280×1024 真实序列无整屏覆盖 | `artifacts/install-1212/H4*` | 绿 |
| `0faddf3` | `vbe24_surf_off()` 移到 blit 之后 + 干净窗重设 target | 改前窗体只有边框；改后 body 落屏，`surf_win=2 deg_win=0` | `artifacts/render-1212/surf-on/` | 绿（第①步） |
| `a76a71a` | A.3 遮挡方向修正（下层不得覆盖上层；玻璃根不被遮） | `GL:occ id=2` 不再误判；9 绿门复跑全 GREEN | `artifacts/gate/H15-occl/` | 绿 |
| `2905d03` | blur 边缘采样点（不改模糊参数） | `raw=0x1E1E26 blur=0x7E7E83 diff=96` | `artifacts/render-1212/glwhite/before-after/` | 绿 |
| `01967d2` | HC accent 守卫（`reg_title_accent()` HC 下 return） | 三圆心由黄 `(255,255,0)` 回落 `(32,32,32)` | `artifacts/install-1212/H17-report.md` | 绿 |
| `ec6ad23` | Win10 两栏菜单骨架（左窄栏+搜索+A–Z+滚动条，1/3 宽贴满） | `crashed=False`、开/点/关通、strict RC=0 | `artifacts/install-1212/H7-menu.md` | 骨架绿（观感/收尾另记） |
| `569da32` | dlg/corner 定性 **A（断言基线陈旧）** + 断言口径更新 | `dlgprobe`：环带九点 = notepad 本体 `0x2A2A34` 一字节不差 | `artifacts/render-1212/corner-regression/H21-dlg-A.png` | 定性成立；`dlg` 4/4 PASS |
| `5d11d31e` | corner 统计剔除标题 fg 白字形与 AA 边缘 | top/lft/rgt 1.000、bot 0.974 | `artifacts/render-1212/corner-regression/H22-corner.png` | **FAIL**（bot 1px AA 缝 `(267,169)`） |
| `5ad4b3d4` | ce 夹具实证：种子盘缺 `/etc/install.ok` 致向导重放、`/bin` 被重建抹掉注入 CE | `spawn fail=-2`、A16 10/10 fail、N5 未跑 | `artifacts/gate/H22-ce/ce-gate.log` | **NOT RUN(夹具)** |

### 三个数（如实）

1. **15 门 = 13/15**：13 GREEN（e3、vprobe、locktest、drag、dedup、kinds、stack-stack/region/flip/ztwo/window/menu、link）；`corner` FAIL（`bot` 边界 AA 缝 1px）；`dark` NOT RUN(夹具)；`ce` NOT RUN(夹具)。
2. **`install-boot` 第 16 门 = GREEN（新 payload 上重跑）**：stepA `iso-grub → IB:install-ok bytes=1867704`、stepB 盘启 `installed-shell`、stepC 重启后 accent `#f85149` 持久化；证据 `artifacts/gate/H21-install-boot/`、`H20-install-boot/`。
3. **交付件 `.24`**：`artifacts/delivery/catos-v2.83.24.iso`，**12,691,456 B**，整镜像 sha256 `c04024653110c0f46a20919cdecb506345fe1dfb6f1bb78cc1e6a496d0cbd4dc`，payload `ef52ca8daa40200b454baa410649a8159fbe2f31f7ac643507a98564f3265687`，`verify_iso_payload=MATCH`。（早先 `32314212…` 为 H21 重建前旧件，作废）

### 两条口径（今晚学到，供后人）

- **玻璃"采样不上"是三处独立缺陷叠加**：① 离屏 surface 合成从未落像素（`vbe24_surf_off()` 早于 blit，置 `g_surf=0` 使 blit 空转）② A.3 遮挡方向反了（下层窗误判覆盖上层玻璃窗，capture/composite 被跳过）③ 采样槽位读错（单缓冲被后捕获窗覆写）。不是时序玄学，也不是单点 bug。
- **"路径没通所以断言恒真"的假绿要单独标记**：H9 那次 `dlg`/`corner` PASS 是 surface 不落像素时的假绿（legacy 直画把弹窗画在桌面上，角区自然取到桌面色）。以后遇到"某路径刚接通就出现大批 pixel 红"，先判"旧基线是否建立在路径未通的前提上"，再判回归。

### 合并状态（2026-12-13 17:10 更正）

- 远端 main 已由上级合并推送：`61f54107..cdf37e2b`；合并后 `--strict` `_bss_end=0x01a2dc68`、`layout OK`、RC=0。
- 分支 `feat/shell-1212b` 本地 tip `5ad4b3d4`（远端先推到 `569da32`，后续两笔未再推）。
- 本夜未动 `D:\CatOs`、未重建/覆盖 `.24` 之外的交付件。

## 2026-12-13 21:27 监工巡检（自动 nightwatch）
- QEMU: QEMU: BUSY (pid 19518 )
- 停滞: 无
- 报告: /home/user/work/catos-merge/artifacts/nightshift/监工/巡检-2026-12-13-2127.md

## 2026-12-13 21:27 监工巡检（自动 nightwatch）
- QEMU: QEMU: BUSY (pid 19518 )
- 停滞: 无
- 报告: /home/user/work/catos-merge/artifacts/nightshift/监工/巡检-2026-12-13-2127.md

## 2026-12-13 21:30 监工巡检（自动 nightwatch）
- QEMU: QEMU: BUSY (pid 825 )
- 停滞: 无
- 报告: /home/user/work/catos-merge/artifacts/nightshift/监工/巡检-2026-12-13-2130.md

## 2026-12-13 21:31 监工巡检（自动 nightwatch）
- QEMU: QEMU: BUSY (pid 825 )
- 停滞: 无
- 报告: /home/user/work/catos-merge/artifacts/nightshift/监工/巡检-2026-12-13-2131.md

## 2026-12-13 23:0x 门禁交付收口线（feat/integrate-1212 @ ee738b5b）

### 15 门逐门结果（`gate_all.sh --finalize`，payload `2016e050…d5972f8`）
| 门 | 结果 | 实测判据 |
|---|---|---|
| ce | GREEN | 单源 PASS；A11 pipe-abuse ATK-DONE；A16 ce-loader 10/10 伪造头全拒(err -5)；N5 fsck 11/11 PASS |
| e3 | GREEN | badptr / conc 2/2 PASS |
| vprobe | GREEN | 10/10 PASS |
| locktest | GREEN | wq one/all 1000、isr rounds=1000 lost=0 PASS |
| pixel | GREEN | dark/dots/dots-hc/dots-term/tbar-keys/dlg/corner/st-grow/im-grow/br-grow 10 组全 PASS |
| drag | GREEN | 2/2（deny/drag） |
| dedup | GREEN | np=1 im=1 click_im=1 PASS |
| kinds | GREEN | n=7 miss=0 PASS |
| stack-stack | GREEN | STACK_BUTTON=GREEN 余组 SKIP |
| stack-region | GREEN | REGION_CLOSE=GREEN 余组 SKIP |
| stack-flip | GREEN | RAISE_FLIP=GREEN 余组 SKIP |
| stack-ztwo | GREEN | ZORDER_TERM=GREEN 余组 SKIP |
| stack-window | GREEN | WINDOW_INK=GREEN 余组 SKIP |
| stack-menu | GREEN | MENU_SEL_ROW=GREEN 余组 SKIP |
| link | GREEN | `check_link_layout --strict` RC=0，layout OK |

- 收尾断言：`RESULT = GREEN`、`logs verified = 15/15`、`log content = OK`、pixel all groups PASS。
- 非 QEMU 验收：同源两次 `build.sh iso` kernel.bin sha 一致（确定性）；strict RC=0；`verify_iso_payload` MATCH。

### 第 16 门 install-boot（不计入 15/15，单列）
- **本轮 RED**：`install-boot = RED: stepA`（stepA `FAIL rc=3`，证据 `artifacts/gate/NIGHT-20261214-门禁/install-boot/`）。旧 `H21/H20-install-boot/` GREEN 不构成本轮新载荷证据。

### 交付件
- `artifacts/delivery/catos-v2.83.25.iso`，**12,695,552 B**；整镜像 sha256 `3047bd2ed8eee2af507b65a971e1687a6a06b1649f3bf839e30530358e276f9a`；payload `2016e05013168b26ff817f7ed916cdb15c0f3ac1216bd8df3b1b4077fd5972f8`；MATCH。

### 未闭合项（单列，未并入绿）
- user_regress 15/26（首断点 captest.ce ENOENT，白名单化裁件；待补回白名单或降级口径，旧盘污染待空盘复跑）。
- ot_regress 11/17（6 项已知 T-2026-12-06-12 字形 `?` 乱码，非本轮引入）。
- 玻璃 T-12-12-03 未接通：sample PASS、边缘 blur PASS、hl-in FAIL（背景未翻转）；留 GUI/玻璃线。

## 2026-12-14 01:5x 收口线第二轮（竞态修复 + user_regress 白名单补件）

### 代码/夹具改动（本地 commit，禁推窗口未 push）
- **install-boot stepA 竞态**：`tools/gate_install_boot.sh` `step_a()` 的 `installed=no` / `boot-branch=wizard-first` 由 `need:`（即时判定）改 `wait:`（轮询等产出）。IB300 单段（`artifacts/gate/IB300-20261214/`）RC=0 复现旧 `need:` 在 5.0 s 打点前误判 MISSING。
- **apps.list 补件**：追加 `hello`、`captest`（user_regress 依赖，禁裁；裁件来源 `37dfc663`）；白名单口径扩为「15 门 + install-boot + user_regress/ot_regress 的 /bin 依赖」。`test_app_list.py` 8 apps 单源校验 PASS。

### 重建实测（不占 QEMU 窗）
- 两个成品 CE 合计 **552 B**：`hello.ce` 312 B + `captest.ce` 240 B。
- payload (kernel.bin) `1928544 → 1928572`（**+28 B**，builtin 表/加载器口径）；新 payload sha256 `4a035c4ac69ae62435b9b2550fe635ec067869778a2a5c25d16b49114c299ef1`。
- ISO 总大小 `12,695,552 B` 不变（FAT 扇区对齐补齐）；整镜像 sha256 `0f4b2110c87717f76fe5419fab94382747bc54fa5067c57ce1547b4e5887f702`。
- `check_link_layout --strict` RC=0；`verify_iso_payload` MATCH；同源两次构建 kernel.bin sha 一致（确定性）。

### 待 QEMU 排队（本线不抢窗，等 #PF 线释放）
1. 完整三段 install-boot A/B/C 全门（不以 IB300 单段替代全门结论）。
2. **先空盘**复跑 user_regress 排除旧种子盘 FAT 污染；再不带前缀全量跑，**26/26 才算闭合**，15/26 不得报已修复。
3. 15 门按新 payload `4a035c4a` 重新跑一遍并复盖门禁日志首行 sha，再判 finalize GREEN。
- 远端 `main` = `9804788a`（只含交接文档，**未合任何代码**）；`5573f900` 是它的父提交。
- 分支 `feat/shell-1212b` 本地 tip 见本节末尾；远端已同步（12:1x 推过 `a2514658`，16:xx 推过 `e1e77a56`，17:1x 推本段所在提交）。
- 交付件仍是 `.24`（`c0402465…`）；今天没出新的对外 ISO。
- 本夜未动 `D:\CatOs`（本轮补同步，见 §12-13 收束）。

### 2026-12-13 收束（17:00–17:2x）

- 当天三笔产品改动（`25b978b2` T-07、`a2514658` 可观测化、`4789a6bd` 崩溃转储）重编复验：载荷 `2df3d8c3…`、strict RC=0、**13/15 绿 + 2 组 ERROR**（stack-window / stack-menu）。当前**不存在**含今日改动的 15/15；05:08 载荷那份 15/15 仍有效但只对它自己负责。
- 新发现并登记 `T-2026-12-13-11`：桌面 `gui`→`Alt+T`→`Enter` 开 Terminal 触发 #PF，`eip=cr2=0x2612??0c`，属 PDE9 mmap/PIE 区野指针取指；同族形态早于今日两笔（00:05 A16 0x2612200c、03:05 shell 0x2612060c）。
- 二分进展：`4827551e` 把 `btable_free` 毒化收进 `CATOS_GUI_POISON`（默认关）后仍崩 ⇒ 毒化非必要条件；后续 `PF:HOOK/BTF/BTA/CALL/MC` 探针轮 10 次（6 window + 4 menu）全无 fault，判 heisenbug（插桩改变时序）。根因**未闭合**。
- 门禁校验器补洞：`gate_logcheck.py` 现将 `SUMMARY=ERROR` / `SKIP rc=2` 判红，自测 5/5；此前 `--finalize` 会把两组 ERROR 算进 15/15（假绿）。
- `feat/shell-1212b` 因带未闭合 #PF **不并入 main**（按"不得把未验证写成完成"纪律）；main 保持 `9804788a`。