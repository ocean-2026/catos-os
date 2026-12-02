# 跨夜 14 件终表（2026-12-02 夜，截至 22:45）

- 基线：`origin/main 14255ee` → 本地 main，HEAD `9c2e1c6` 之后（详见 `git log`）。
- 口径：✅ 仅当"代码/文档 + 验收证据 + 门禁绿"三者齐；🔶 有产出但未闭环；blocked 写清缺什么。
- **重要**：B12 的 M2 载荷（`d41b1fd0…`）**尚未在 14 门上复跑**，因此 #9 不是 ✅；主工作树构建正常，但 06:00 push 前必须先补跑全量门禁。

| # | 事项 | 状态 | 证据 / 阻塞 |
|---|---|---|---|
| 1 | K1 185 槽差异台账 | ✅ | 185 行，直通 33/shim 33/不支持 119，`tools/gen_abi_diff.py` 可复现 |
| 2 | K2 L1 直通验证 | ✅ | hello/add 同 `.ce` 逐字节 PASS；ls 为 shell 内建（`fe617f2 src/shell.c:2797`）判 n/a，裁决 `artifacts/abi-diff/k2/LS-口径-2026-12-02.md` |
| 3 | E12a 线程收口与 3B 根因 | 🔶 | 根因报告 `artifacts/nightshift/E12a-根因.md`：7/3=fr/cat/fw 三例，涉事 WIP `bec0d3d`（未合、无 revert），排除汇编偏移/切栈/TSS；**本轮不重试**；前置=闭环 threads `eip=0` |
| 4 | J3 FAT 全卷只读 fsck | ✅ | `fat_fsck_volume()` 迭代队列 + 堆位图，`lost/cross/bad/loop`；负例 10/10；14 门 GREEN `6030f6d2…`；commit `1c5ce03` |
| 5 | J7 mutex/waitqueue + 丢失唤醒 | 🔶 | 审计完成（365 行方案）：**键盘 ISR 唤醒窗口是唯一敞开点**（`task.c:1854-1855`/`:1748`），pipe/wait_child/join 在 UP 协作式下闭合但次序脆弱；本轮不新增睡眠锁 |
| 6 | K6 应用 ABI 注册表 100..104 | 🔶 | 设计 43 处引用：errno -36..-41 空闲；同 uid 用 `task_t.uid`；1000 次无泄漏探针定义；实现需 ABI 三处同序 + `build.sh:160` 登记 |
| 7 | D4/J2 AHCI 块层读写 | 🔶 | block 抽象设计完成：现有 ATA 直连 **32 处**、`ata_read` 上限 128 扇区；三批迁移与写后回读验收已定；AHCI 读写未接 |
| 8 | I2 配置持久化 + Settings | 🔶 | 方案完成，关键根因：shell `PAL_ACCENT` 与 GUI 令牌 accent 是两套存储（`settings.c:113` vs `chrome.c:1443`）；`cdeconf_save_theme` 写失败被静默（`cdeconf.c:231`） |
| 9 | B12 运行时语言切换 | 🔶 | M1+M2 已提交 `9c2e1c6`：`gui_lang_sync()` + 度量缓存失效 + 8 组件钩子 + 整树标脏/强推帧；探针 5/5（zh=1/en=1 帧、无双提交）；payload `d41b1fd0…` MATCH；**14 门未在 M2 载荷复跑**；CE 窗口不跟随（ABI 缺口） |
| 10 | J8 CE 负例套件 | 🔶 | 8 条最小集已出（`docs/developer/93-设计规格/ce负例用例表-2026-12-02.md`），建议 5 条进 14 门；N4/N5 有构造器，N1/N2 待补 |
| 11 | A7.2/A7.4/A7.5 GUI 契约 | 🔶 | A7.2 六条不可逆效应（带 file:line）✅；A7.4 帧日志字段规格、A7.5 键冲突赢家 + 6 条矩阵已出，矩阵未跑 |
| 12 | K3 L2 兼容表 | 🔶 | 419 行设计：双层表 + 33 槽五类包装 + 119 槽/越界 `-8 ENOSYS` + 进程级方言；实现未开始 |
| 13 | D2b TLS 真站点 | blocked | 握手/GCM/SNI/ECDSA 已有（`tls.c:655`/`:175`/`:501`）；缺 RSA PKCS#1 验签、X.509 链、主机名、可信时间（`tls.c:10` 自承）；自签 MITM 无法拒绝。方案 `docs/developer/93-设计规格/net-pkg/D2b-TLS真站点方案-2026-12-02.md` |
| 14 | I1 install 文字版 | blocked·需用户拍板 | 卡在引导路径选型（A 自研两段式 / B 内嵌 GRUB / C 外置）；非空盘拦截、写前计划、YES 确认、MBR 回滚已定；方案 `docs/developer/93-设计规格/kernel/I1-install-引导方案选项-2026-12-02.md`；未拍板前不写盘、不改启动路径 |

## 待办（06:00 前必须做）

1. **补跑 B12 M2 载荷的 14 门**（`--subset` 分片 + 同 `--out` + `--finalize`），三方一致后才可把 #9 升 ✅ 并 push。
2. 06:00 后统一 push + `D:\CatOs` 快进（22:00–06:00 窗口内只本地 commit）。
3. 09:30 冻结内核；11:30 用本表 + 门禁证据收口。
