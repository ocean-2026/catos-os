# R12 — cc 自举线第八刀（写盘断电点定位，17:00 收束轮）

- 时间：2026-12-05 17:05–17:11 +08（约 6 min）；基线 `261644e`（R11）。
- 窗口约束：主线今天占门禁/交付 ISO 窗口；本刀**不改** `kernel_v25/src/**`、**不改** `paging.h`、
  不跑全量门禁；QEMU 仅在空闲且 10 min 内可跑完时使用。

## 固定三行回报

`B 段结论：写盘不成立（真写失败；优雅退出 / 直接 kill 两组皆缺，排除缓存假象） | 断电点（最可疑一行）：ata.c:257-258（FLUSH 后未读 ERR，写失败被报成功）；次疑 fat.c:78 / ata.c:208 卷-盘映射 | 固定点：否（B 未证明写盘成立，C 段跳过；cc2/cc3 仍 MISSING）`

## A 段：读码定位（必做，宿主层）

调用链逐行标注、四问回答、断电点表、补丁草案行号清单，见
`diagnosis.md`。要点：

- 目录条目/数据簇在写入当时就经 `fat_write_cluster:303 → ata_write:238` 直写 ATA，
  不延迟到关机；`fs_sync_all`（`power.c:263`→`fat.c:1987`）只补刷 FAT journal。
- `ata_write` 发 `CMD_WRITE 0x30`、每扇区等 DRQ/ERR，但 FLUSH `0xE7` 后
  `ata.c:257` 只等 BSY、**未回读 ERR**，`:258` 无条件 `return 0`。
- 两处错误被弱化：`fat.c:1150` 零簇写返回值未接；`fat_flush` 失败不回传上层。

## B 段：对照实测（QEMU 空闲，已跑）

- 探针：`tests/fs_persist_probe.py`（可复跑，不提交 guest 产物）。
- 结果（`persist/persist-result.txt`）：
  - graceful：`echo hello > /TMP/P.TXT` → `shutdown` → 回读 **P.TXT MISSING**；
  - kill：`echo hello > /TMP/Q.TXT` → 直接 `kill_qemu` → 回读 **Q.TXT MISSING**。
- 判定：**两组皆缺 → 真写失败**，排除“脏块未在强杀前落盘”的 D5 假象。

## C 段：固定点

按规则仅当 B 证明写盘成立才跑；B 不成立，**跳过** cc→cc2→cc3 复跑。cc2/cc3 仍 MISSING。

## 改动文件

- 新增：`tests/fs_persist_probe.py`（B 段对照探针）。
- 新增证据：`artifacts/cc-bootstrap/20261205-r12/diagnosis.md`、`persist/persist-result.txt`。
- 未改：`kernel_v25/src/**`、`paging.h`、`extapp/cc.c`。
- `tests/cc_conformance/results.md` 时间戳残留、`artifacts/gui-p3a/dmg-evidence.txt` 非本刀，未 add/改。

## 下一卡点（一句话）

R13 先在 ATA 状态寄存器 ERR 采样与卷-盘映射上打点确认根因，再按 `diagnosis.md` 第 4 节
草案落地补丁（`ata.c:257`、`fat.c:1150`、`fat.c:227/236/237`、`fat.c:1987/1993`）；
补丁落地后需 `--strict` + 全量 14 门复验，再重跑固定点。

## 收工清理

- 已清本任务 `/tmp/catos_qemu_stage_r12_*` 与进程；未碰他人 QEMU 实例。
