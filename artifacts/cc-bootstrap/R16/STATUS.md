# R16 STATUS（cc 自举，2026-12-06 20:22 更新）

- 分支：`feat/cc-bootstrap`（**未 push**）
- 阶段：**G1/G2 已按判据关闭**（2026-12-06 20:19–20:22 真跑一次，非"准备重跑"）
- 一句话状态：**G1/G2 关闭**——`run-g1.sh` 端到端 **rc=0**（g1=0 g2=0）：16/16 次写全部 landed，闭合 207,349 = 207,329 + 20 B CE 头，回读 md5 `25b5164d…` 与屏幕 image 一致；G3–G6 未通。
- 本轮实测（命令 `sh tools/qemu_window.sh run cc-boot 12 -- sh artifacts/cc-bootstrap/R16/run-g1.sh`）：
  - `kernel.bin` sha256 `395b79cf5a18de511c8c8189c7c886b8dd27e84a0788f31b7129d08b45f50bd5`
  - 客人屏幕 `code 119171 B, data 88154 B, image 207349 bytes`；`/BIN/CC2.CE` 207,349 B md5 `25b5164d54ca8798a0a21ae91a53f93e`
  - `g1_judge` rc=0 `PASS(complete)`（E=16 X=16，16 次写全 landed）；`g2_judge` rc=0 `PASS complete`
  - **20:48 端到端复跑（判读器 + run-g1 `--cc2` 修好后）：`run-g1.sh` 一次跑到 `== G1 done rc=0 (g1=0 g2=0) ==`**，证据 `R16/g1/EVIDENCE-20261206-2048.md`，`kernel.bin` sha256 `2b423cb8d2bf81c35801c49d3942592cee5b228b56c070ef8dd12cb7a23ec5b8`
  - 观察（不属 cc 线）：两次相同输入构建出不同 `kernel.bin` sha（`395b79cf…` vs `2b423cb8…`），与既有 T-2026-12-04-02「构建非确定性」一致，G6 确定性判据会撞上它
  - 不再停在 98,324 —— R15 的块 #7 断点已消失（见 `g4-prefix-break.md` 追加段）

## 1. 六格差距（G1–G6）

| 格 | 判据 | 现状 | 证据 / 依据 |
|---|---|---|---|
| **G1** stage1 能跑完 | 客态 `cc.ce` 解析整份源、`build_image` 成功、打印 `image N bytes` | ✅ **通（2026-12-06 20:19 实测）**：源 134,121 B / 27,998 tokens → code 119,171 / data 88,154 / image 207,349 B；`g1_judge` rc=0 `PASS(complete)`，E=16 X=16 全 landed | `R16/g1/EVIDENCE-20261206-2020.md`、`R16/g1/serial.txt`、`R16/g1/kernel.sha` |
| **G2** stage1 落盘完整 | 盘上 `/BIN/CC2.CE` 的 size == 串口 `image N bytes`，且等于 landed 之和 | ✅ **通（2026-12-06 20:22 判读）**：`sum(landed)=207,349 == image_size 207,329 + 20 B CE 头`；回读 207,349 B、md5 `25b5164d…`，与屏幕 image 一致；`g2_judge` rc=0 `PASS complete`（staged 临时盘已清理，按设计回落探针回读并 WARN） | 同上；判读器头偏移已修（见 §4） |
| **G3** stage2 能起跑 | `run /BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE` 被 shell 接受、CC2 打印自己的 `image` 行 | ❌ **未通**（R15：stage2 无任何产物、无 CC3） | R15 LOG；`20261205-r10/evidence/blocker.md` |
| **G4** stage2 落盘 CC3 | 盘上 `CC3.CE` 存在、size 合理（与 CC2 同量级） | ❌ **未通**（无 CC3 可核） | 同上 |
| **G5** CC2 == CC3 | `ce_diff.py` 对两份产物判 `IDENTICAL`（逐字节，不用哈希下结论） | ❌ **未通**（缺 CC3）；工具已就绪：同产物 `IDENTICAL` rc=0，人为改 2 字节能精确报 `file offset 100020 -> body+100000` | `R16/dryrun/{diff-identical.txt,diff-mutated.txt}` |
| **G6** 确定性与门禁 | 同输入重复跑一致 + `--strict` RC=0 + **全量 14 门** GREEN + payload 比对 | ❌ **未做**（本轮改动未过门禁；`--strict` 只在宿主构建后跑过 RC=0） | `R16/README.md` 构建自检 |

## 4. 判读器修正（2026-12-06 20:25，工具 bug 非内核）

`g2_judge.py` 一直在 `[12:16]` 上读 `image_size`，那实际是 `api_offset`；`ce_header_t`（`include/ce.h:55-60`）的 `image_size` 在 `[16:20]`。于是任何**完整**产物都会被判成 `short-write-sum`（207,349 vs 207,325）。已改为读 `[16:20]` 并显式按 `image_size + 20 B 头` 闭合，两处分支（staged 盘回读 / 探针 cc2 回落）都改了。

## 2. 备料状态（全部零 QEMU，已完成）

| 项 | 状态 |
|---|---|
| P0 内核修（`sizeof(wbuf)`→`sizeof(e3_fw_buf[0])`，4 B→4096 块） | ✅ 在树内（`f0396c7`） |
| cc 侧加固（`ob8` 溢出标志、`SRC_MAX` 136 KiB 截断显式报错、`TOK 28,500`、`save_image` 按实际字节累加、新旧内核双模） | ✅ 在树内（`8b461ae`、`f0396c7`） |
| `[E]/[X]` 打点补丁 | ✅ 备好未 apply：`patches/002-sys-file-write-trace.patch`（入口 a2/sz/m，出口 rc/landed/t） |
| P0-only 回退补丁（只退打点、保留 P0） | ✅ `patches/001-p0-sizeof-wbuf.patch` |
| P2（file_write 返回已写字节数） | ⏸ 未落地，需 14 门评估兼容性：`patches/004-p2-return-landed-bytes.patch` |
| 宿主构建 + strict + 自检 | ✅ `catos.iso` 12,566,528 B；`--strict` RC=0；probe_rc=0 |
| `verify_bootstrap.sh --dry-run` / `ce_diff.py` 判定链 | ✅ 三段命令正确、`IDENTICAL`/改坏字节两种结果都验过 |
| 一致性套件 27 FAIL 分诊 | ✅ 本轮完成：`R16/conformance-triage.md`（18 A / 3 B / 6 C） |
| G4/G5 读码时序 + 打点位置 | ✅ 本轮完成：`R16/G4G5-trace-plan.md` |

## 3. 窗口时长与前置（给下一个接手的人）

**前置**（缺一不可）：
1. QEMU 空闲（当前 GUI 线 pid 30793 / monitor 4492，**不许抢**）；
2. `feat/cc-bootstrap` @ `d3705be` 工作树干净（他人的 `be_vbe24.c` 等改动不在本仓，勿混）；
3. `kernel_v25/catos.iso` 用当前树构建（**必须重新 build 一次**，因为 P0/cc 改动未进上一版 ISO）；
4. 客人侧 `catos_disk.img` 有可写 `/BIN` 与 `/SRC/CC.C`（`verify_bootstrap.sh` 会准备）。

**时长估算（单窗口，一次构建）**：

| 步骤 | 预估 |
|---|---|
| apply 002 + `sh kernel_v25/build.sh` | 3–5 min |
| stage1-only（客人跑 + 抓串口 + 落盘核对） | 2–3 min |
| revert 002（保留 P0）+ 重建 | 3–5 min |
| `check_link_layout.py --strict` | <1 min |
| 全量 14 门（`--no-build`） | 20–30 min |
| stage2 → CC3 → `ce_diff.py`（G4/G5） | 3–5 min |
| **合计** | **≈ 35–45 min**（不含排队） |

**如果只有 20 分钟**：先做 apply 002 + build + stage1 打点（G2 定位），**不要**开 14 门——半截门禁会污染 payload 证据。

## 4. 交付判据（不许含糊）

- G2 通过 = 串口 `X landed` 之和 == `image N bytes` **且** `staged_disk` 回读 `CC2.CE` 的 size 与之一致；
- G3 通过 = 串口出现 CC2 自己的 `image M bytes` 行；
- G4/G5 通过 = `ce_diff.py` 输出 `IDENTICAL`（rc=0），且两份产物 size 相同、非空；
- G6 通过 = `--strict` RC=0 + 14/14 GREEN + payload `RESULT=MATCH`；`--subset` 不算。
- 任何一环 NOT RUN（无串口行 / ISO 没重建 / 客人没起壳）都记 **NOT RUN**，不得写成 FAIL 或 PASS。

## 5. 与其它线的关系

- 本仓独立于 `catos-os` 的 GUI 线；R16 的 P0 与 catos-os 的 `SYS_FILE_WRITE` 补丁是**同一处缺陷的两份实现**，落地时以本仓 `f0396c7` 为准，避免双改冲突。
- 一致性套件 A 类 18 条缺口**不阻塞** B1：cc 自举只用它自己写的子集。语义层补齐排在 B1 之后。

## 6. 窗口排队与 G1 脚本化（2026-12-06 00:45）

**排队**：GUI 线（落 C/D/A + 06/07，约 60–70 min）→ **自举线（下一个窗口）** → 待办清账。窗口不在我方时一律零 QEMU，只做宿主层。

**G1 已一条命令化**（窗口一到直接跑，不现场拼）：

```sh
cd /home/user/work/catos-cc-boot
sh artifacts/cc-bootstrap/R16/run-g1.sh            # 默认端口 4731
# 可选：--port 4741   --keep-trace（保留打点，调试用）
```

脚本做的事：窗口守卫（有 QEMU 就退出 3）→ `git apply 002` → `build.sh` → `tests/r15_stage1_probe.py`（stage1-only + 串口）→ `g1_judge.py` 判读 → `trap` 里 `git checkout -- task.c` 退打点（P0 已提交，不受影响）。

**判读规则（已脚本化，`g1_judge.py`，退出码 0/1/2）**

| 观测 | 判定 |
|---|---|
| 无 `E` 行 | `NOT RUN`（打点未生效/客人没起壳） |
| `E` > `X` | `FAIL(kernel-stall)` 有调用没返回 |
| 任一 `X rc != 0` | `FAIL(rejected)`，打印 rc 与首次 size/landed |
| 任一 `landed < sz` | `FAIL(short-write)` 短写 |
| `E` 数 < 期望次数（由屏幕 `code N/data M` 算） | `FAIL(guest-stopped)` 客人自己停发 |
| CC2 头 `image_size+20 != 文件大小` | `FAIL(truncated-image)` 前缀镜像 |
| 其余 | `PASS(complete)` |

判读器已用合成轨迹离线自测四条路径（stall / guest-stopped / 全落 / PASS），行为符合预期；**真实客人数据尚未跑过（等窗口）**。

## R16-D（00:5x–01:2x，零 QEMU）补丁就绪度 / G2 判据 / G5 预跑

**窗口排队（父代理统一排班，AGENTS.md §6.1）**：GUI 线（A 一发 + 14 门）→ **自举线第 2 位**。
取窗口：`sh tools/qemu_window.sh status` 看 `artifacts/gate/QUEUE.md` 出现 `gui-A ... RELEASED`
→ `sh tools/qemu_window.sh run cc-boot <分钟> -- sh artifacts/cc-bootstrap/R16/run-g1.sh`（单次 ≤15 min）。

| 补丁 | 状态（`apply-patches.sh check`） |
|---|---|
| 001 P0 `sizeof(e3_fw_buf[0])` | IN-TREE（已在 `f0396c7`） |
| 002 `[E]/[X]` 打点 | **clean-to-apply**（已按当前 HEAD 重生成，33 行；旧版含 P0 段导致 hunk 冲突） |
| 003 cc 全套（SRC_MAX/ob8/TOK/双模累加） | IN-TREE（reverse-check ok） |
| 004 P2 返回实际字节 | clean-to-apply，**不在此 apply**（返回值语义变更，待 14 门拍板） |

**G2 判据脚本化**：`g2_judge.py`（已接进 `run-g1.sh` 第 5 步），四判据：
`sum(landed)==image_size`／`--staged` 必须等于探针 dump 的 `boot.staged_disk`（等于 `seed_disk.txt` 即 FAIL seed-copy-read）／staged 回读 size == 屏幕 `image N bytes`／rc 全 0 且 E/X 配平。
退出码 0/1/2；`NOT RUN` 永不计入 PASS/FAIL。
合成数据四路径自测：PASS(rc=0)、short-write(rc=1)、seed-copy(rc=1)、空串口(rc=2) 全部符合预期。

**G5 工具预跑**：`tools/ce_diff.py` 在新树可直接跑（A/B 合成对：header identical、首差 offset 100020、`run @` 定位正常）；`tools/verify_bootstrap.sh` 语法通过且其 `--determinism` / `cc2 vs cc3` 分支均指向 `ce_diff.py`，路径可用。

**预计占用窗口**：构建 ≈4–6 min + stage1（`--stage-wait 25s` + 关机 ≈1 min）+ 判读零 QEMU ≈2 s → **一轮 ≈6–8 min**，`run-g1.sh` 单轮 15 min 上限内一次跑完，不需拆段。

## R16-E（17:0x 收束轮，零 QEMU）六格现状

| 格 | 状态 | 依据 |
|---|---|---|
| G1 P0 生效（第 7 块是否发出） | **未跑**（今日窗口归收束主线） | 002 已 clean-to-apply，run-g1.sh 一键 6–8 min |
| G2 落盘高度闭合 | 脚本就绪，**无真实客人数据** | `g2_judge.py` 四路径合成自测通过 |
| G3 客人态确定性 | 未证（宿主已证 3×md5 全等） | 需 stage1 连跑两次 |
| G4 stage1 出完整 CC2 | **未达**：断点 = offset 98,324（块 #6 末），缺 109,025 B；头字段正确 | `g4-prefix-break.md` |
| G5 stage2 出 CC3 | 未达（依赖 G4） | — |
| G6 `cc2==cc3` | 未达 | — |

**明天第一件事**：抢第 2 位窗口跑 `run-g1.sh`（带 G2 判读）。若 `sum(landed)` 到 207,329 且 rc 全 0 → G1/G2 同时关闭，直接进 G3/G4；若仍停在第 7 块之前，则 P0 不是唯一原因，转向 `fs_write_raw_mode` 单次全或无（P1）。

**004/P2 独立结论**：需同步改 3 处客人探针 + 1 处宿主判据（`p2-004-compat.md`），**不可与 002 混窗**。

## R16-F（2026-12-06 17:34–18:20，真跑 G1 + G5 分诊）

| 格 | 状态 |
|---|---|
| G1 P0 生效 | **PASS**（sum(landed)=207,349 == image；E/X 各 16；无 rc≠0） |
| G2 落盘闭合 | **PASS**（CC2 完整 207,349 B，md5 `25b5164d…`，头 image_size+20==文件大小） |
| G3 客人态确定性 | 未测（需同条件两次 stage1） |
| G4 完整 CC2 | **PASS（stage1）**，历史前缀系 P0 前形态 |
| G5 stage2 → CC3 | **FAIL**：CC2 预处理输出 0 字节（`pp_len=0`），随后 page fault `eip=0x02018f7f cr2=0` |
| G6 cc2==cc3 | 未达（取决于 G5） |

**G5 下一刀**：定位 cc 代码生成对"多局部数组函数"的栈帧大小计算（CC2 体内 25 处 `sub $0x0,%esp`），最小复现用 67 B 源即可，无需 CC 全量。

**004/P2 口径已改**：`fwprobe.c` / `vprobe.c` / `test_ab.c` / `fw_chunk_probe.py` 四处（`< 0` 或 `rc in (0,size)`，并打印 `rc==size`）。**14 门未跑**（窗口归 GUI 线），004 仍未 apply。
