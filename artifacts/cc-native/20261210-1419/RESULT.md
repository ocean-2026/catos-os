# ce_native32 与 ce_sim 一致性对照（2026-12-10 14:22:50）

运行器：`tests/ce_native32.c`（32-bit no-libc 原生执行 .ce 镜像），对照基准：`tests/ce_sim.py` 与 `.cc56/cases.tsv` 权威输出。

镜像：`cc2_feat.ce`（修 #56 后，md5 `cefa346a…`，对应 tsv `main_fix` 列）；`cc2_main.ce`（修 #56 前，md5 `6dace84d…`，对应 tsv `main` 列）。

## 对照表

| 镜像 | 用例 | ce_sim 输出（权威） | native 输出 | sim==tsv | native==tsv | sim==native |
|---|---|---|---|---|---|---|
| feat | C1 | `cc: line 2: no ce_main [token: kind 0]` | `cc: line 2: no ce_main [token: kind 0]` | ✅ | ✅ | ✅ |
| feat | C1B | `cc: line 2: no ce_main [token: kind 0]` | `cc: line 2: no ce_main [token: kind 0]` | ✅ | ✅ | ✅ |
| feat | C2 | `cc: line 2: no ce_main [token: kind 0]` | `cc: line 2: no ce_main [token: kind 0]` | ✅ | ✅ | ✅ |
| feat | C3 | `cc: line 4: no ce_main [token: kind 0]` | `cc: line 4: no ce_main [token: kind 0]` | ✅ | ✅ | ✅ |
| feat | C4 | `cc: line 2: no ce_main [token: kind 0]` | `cc: line 2: no ce_main [token: kind 0]` | ✅ | ✅ | ✅ |
| feat | C5 | `cc: line 3: no ce_main [token: kind 0]` | `cc: line 3: no ce_main [token: kind 0]` | ✅ | ✅ | ✅ |
| feat | C6 | `cc: line 4: unsupported type or qualifierapi_t [token: punct *]` | `cc: line 4: unsupported type or qualifierapi_t [token: punct *]` | ✅ | ✅ | ✅ |
| main | C1 | `cc: line 1: expected ; after declaration [token: id 'f']` | `cc: line 1: expected ; after declaration [token: id 'f']` | ✅ | ✅ | ✅ |
| main | C1B | `cc: line 1: expected ; after declaration [token: id 'f']` | `cc: line 1: expected ; after declaration [token: id 'f']` | ✅ | ✅ | ✅ |
| main | C2 | `cc: line 1: expected ; after declaration [token: id 'int']` | `cc: line 1: expected ; after declaration [token: id 'int']` | ✅ | ✅ | ✅ |
| main | C3 | `cc: line 1: expected ; [token: id 'char']` | `cc: line 1: expected ; [token: id 'char']` | ✅ | ✅ | ✅ |
| main | C4 | `cc: line 1: expected ; after declaration [token: id 'int']` | `cc: line 1: expected ; after declaration [token: id 'int']` | ✅ | ✅ | ✅ |
| main | C5 | `cc: line 2: expected ; after declaration [token: id 'int']` | `cc: line 2: expected ; after declaration [token: id 'int']` | ✅ | ✅ | ✅ |
| main | C6 | `cc: line 1: expected ; [token: id 'int']` | `cc: line 1: expected ; [token: id 'int']` | ✅ | ✅ | ✅ |

## 原始日志

- feat/C1: sim `sim/feat_C1.log`，native `native/feat_C1.log`
- feat/C1B: sim `sim/feat_C1B.log`，native `native/feat_C1B.log`
- feat/C2: sim `sim/feat_C2.log`，native `native/feat_C2.log`
- feat/C3: sim `sim/feat_C3.log`，native `native/feat_C3.log`
- feat/C4: sim `sim/feat_C4.log`，native `native/feat_C4.log`
- feat/C5: sim `sim/feat_C5.log`，native `native/feat_C5.log`
- feat/C6: sim `sim/feat_C6.log`，native `native/feat_C6.log`
- main/C1: sim `sim/main_C1.log`，native `native/main_C1.log`
- main/C1B: sim `sim/main_C1B.log`，native `native/main_C1B.log`
- main/C2: sim `sim/main_C2.log`，native `native/main_C2.log`
- main/C3: sim `sim/main_C3.log`，native `native/main_C3.log`
- main/C4: sim `sim/main_C4.log`，native `native/main_C4.log`
- main/C5: sim `sim/main_C5.log`，native `native/main_C5.log`
- main/C6: sim `sim/main_C6.log`，native `native/main_C6.log`

## 结论

**全绿：是**

## 实现说明与偏差记录

- **guest 区域预留方式**：本沙箱钩子拦截了 int $0x80 的 mmap(9)/mmap2(190)，实测 sys9 返回 `-EFAULT(14)`、sys190 未按约定返回映射地址；因此 16 MiB guest 地址空间改由链接脚本 `tests/guest.ld` 作为 RWE PT_LOAD 段固定在 `0x02000000`，语义与内核 spawn CE 一致（体拷入、bss 清零、api 表槽写入表地址）。
- **输出比对口径**：两侧完整 stdout 逐行一致，唯一差别是 ce_sim 在其 `[ce_sim] steps=…` 尾行前多一个空行；native 无该尾行。表中诊断行取两侧最后一条 `cc:` 开头行，与 `cases.tsv` 权威值逐字相同。
- **槽位号对齐**：api 槽严格照 `ce_sim.py` 的 `API_NAMES` 顺序与 `kernel_v25/include/ce_abi.h` 实现：`mmap=55`、`munmap=56`（任务书括号标注的 54/55 为 off-by-one；cc.c 编译路径不调用这两个槽，不影响本批用例）。
- **未建模槽**：除 ce_sim 已有分支（`display_mode`→-8、`snd_info`→0、`snd_play/stop/tone`→-8、`gfx_info`→0、`gfx_rect/blit`→-8）外，其余未建模槽统一返回 `-8`(ENOSYS)。
- **固定点结论**：本轮仅验证运行器语义保真；**未据此判定 cc2==cc3 自举固定点成立或不成立**。
