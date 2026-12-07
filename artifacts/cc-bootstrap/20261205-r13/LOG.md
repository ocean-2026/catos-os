# R13 工作日志（2026-12-05）

## 时间记录

- 开工：18:37　收束：19:20　用时：约 43 min（时间盒 90 min，带未决卡点收手）
- 分支：`feat/cc-bootstrap`　基线：`9e647be`　未 push

## 本轮做了什么

1. **先打点、不改行为**：在 `ata_write`（命令前/每扇区 DRQ/FLUSH 后）与卷-盘映射处加串口打点，重建诊断 ISO 跑探针。
2. **实测排除内核写盘故障**：读/写同盘 `0x1F0/0xE0`；STATUS `0x50`、ERR=0、DF=0；writethrough 对照亦通过。排除“ERR 拒绝”“挂错设备”“QEMU 缓存/FLUSH 语义”三种假设。
3. **定位真根因**：宿主测试桩回读了开机前种子副本，未读 QEMU 打开的 stage 副本；且 `read_back` 只扫 `/BIN`。内核写盘一直正常。
4. **修测试桩**（`tests/**`，零内核改动）：`qemu_driver` 记录 staged_disk；探针/驱动回读 stage 副本；`read_back` 遍历所有子目录；新增 writethrough 对照组与 stage2 诊断探针。
5. **写盘复验**：graceful / kill / writethrough 三组全部 `exists=True`，size=7，内容 `hello \n`，md5 一致 → 写盘成立。
6. **门禁**：`--strict` RC=0；全量 14 门 `RESULT=GREEN`（14/14，link MATCH），未用 `--subset`。
7. **固定点未达成**：CC2.CE 落盘，CC3.CE 缺失；stage2 卡点未定位（见下）。

## 证据路径

- 根因诊断：`artifacts/cc-bootstrap/20261205-r13/evidence/diagnosis.md`
- 写盘对照：`artifacts/cc-bootstrap/20261205-r13/evidence/persist/persist-result.txt`（+ `graceful/kill/wt.serial`）
- strict：`evidence/strict.txt`、`evidence/strict.rc`
- 门禁：`gate/status.md`、`gate/raw/`（SUMMARY + 14 份日志 + sha.txt）
- 固定点现场：`evidence/bootstrap/`（`cc2.ce`、`bootstrap-screen.txt`、`cc2-stage1/ls/stage2.txt`）

## 门禁结果

- strict RC=0；14/14 GREEN（ce e3 vprobe pixel drag dedup kinds stack-stack stack-region stack-flip stack-ztwo stack-window stack-menu link）。

## 固定点（B1）结论

- **未成立**：`cc2 == cc3` 无法判定——CC3.CE 未产出。
- Stage1：CC2.CE 落盘（CE01；on-disk 大小两次 69764 / 49656 B，**非确定**，待查）。
- Stage2：`/BIN/CC2.CE` 未产出 CC3。两种可能待区分：① 新写 CE 被加载/执行口径拒绝；② CC2 加载后自编译崩溃。VGA 回读在首个长任务后卡死，需串口/进程表信号定位。

## Bug 台账处置

- **T-2026-12-05-02**（kernel fs/ATA 写未提交）：**建议销项/证伪**——写盘真实落盘，原现象为宿主测试桩回读副本错误（依据 diagnosis §1、§4）。
- **新卡点（转入下一阶段）**：stage2 `CC2.CE` 不出 `CC3.CE`；先分清加载拒绝 vs 自编译崩溃；并复查 CC2.CE on-disk 大小非确定。

## 纪律与清理

- 未改 `kernel_v25/src/**`（临时打点已 revert，`git diff --stat src/` 为空）；未改 `paging.h`；未跑 `--subset`。
- 未 push；仅准备提交本轮自有 `tests/**` 与 `artifacts/.../r13/`。
- 已清本任务 `/tmp/catos_qemu_stage_r13_*` 与临时种子盘；无残留 QEMU 进程。
- 未触碰 `artifacts/gui-p3a/dmg-evidence.txt`、`tests/cc_conformance/results.md`（历史残留，保持未提交）。

## 下一卡点（一句话）

先用串口/进程表确认 `CC2.CE` 在客人态到底“没被加载执行”还是“加载后自编译崩溃”，再决定修 CE 执行口径还是修 cc 自生成代码。
