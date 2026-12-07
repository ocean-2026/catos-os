# 004（P2：`SYS_FILE_WRITE` 返回实际落盘字节）兼容性判据

补丁：`patches/004-p2-return-landed-bytes.patch`（15 行，未落地）
语义变更：成功路径返回值从 **0** 改为 **实际交给 fs 的字节数（>0）**；失败仍为负数。

## 1. 会读返回值的调用点（穷举自 `grep -n "file_write(" extapp/*.c tests/*.py`）

| # | 位置 | 旧语义判定 | 004 落地后 | 结论 |
|---|---|---|---|---|
| 1 | `extapp/fwprobe.c:40` `return r == 0 ? 0 : 1;` | rc=0 → 退出码 0 | rc=16,384 → **退出码 1** | **必须改**：`return r >= 0 ? 0 : 1;` |
| 2 | `extapp/vprobe.c:120` `if (file_write(...) != 0) return 0;` | 成功=0 才继续 | 成功≠0 → **整个用例返回 0（自判失败）** | **必须改**：`< 0` |
| 3 | `extapp/test_ab.c:31` `if (... != 0) { FAIL; return 1; }` | 同上 | **直接报 file_write FAIL** | **必须改**：`< 0` |
| 4 | `tests/fw_chunk_probe.py:268` `fails.append("rc=%r (expect 0)")` | 宿主判 `rc == 0` | rc=16384 → **PASS 探针翻红** | **必须改**：`expect rc in (0, size)`，并新增 `rc==size` 打印 |
| — | `extapp/cc.c:2877/2887/2899/2910` | 003 已改双模 `total += r > 0 ? r : n` | 正确按真实字节累加 | 兼容（无需再改） |
| — | `extapp/cc_self.c:2131..2153` | 只判 `< 0` | 兼容 | 不动 |
| — | `extapp/e3probe.c:134-135` | 只把 r1/r2 当"负=拒绝"比较 | 兼容 | 核对打印即可 |

**净结论**：004 不是"改了内核就完事"，它同时要求 **3 处客人探针 + 1 处宿主判据** 一起改口径；否则 P0 已经 PASS 的 `SYS_FILE_WRITE 4B 分块` 门会**假红**。

## 2. 改后必须仍 PASS 的探针清单（回归矩阵）

| 探针 | 判据（改后） | 为什么必须过 |
|---|---|---|
| `tests/fw_chunk_probe.py`（客人 `/BIN/FWPROBE.CE`） | 单次 16 KiB 写：`rc == size`（不再要求 0）、`ms` < 阈值（说明一次调用、非 4096 次 append） | 直接验证 P0+P2 的语义与性能 |
| `vprobe.c` 用例（`/VPROBE.DAT` 8 KiB） | `< 0` 才算失败 | 门禁里的通用写用例，不能被语义变更带红 |
| `test_ab.c`（big.txt 分块 append） | `< 0` 才算失败；回读 md5 与源一致 | append 模式回归 |
| `cc` 自身 `save_image`（003 双模） | `total` 之和 == `image_size`（`g2_judge.py` G2-a） | 这是 B1 的主判据，不能被 P2 打回单模 |
| ce 门 **N6**（写后回读字节一致） | 与返回值无关，按回读判 | 保证语义变更不掩盖真实短写 |

## 3. 落地顺序（硬要求）

1. 先改上表 1–4 的口径（同一 commit），**再** apply 004；
2. `kernel_v25/build.sh` → `check_link_layout.py --strict` RC=0；
3. **全量 14 门（1024 套）**，不许 `--subset`；
4. 全绿后才允许在 G1 里同时用 002 + 004（此时 `landed` 与 `rc` 互证）；
5. 任一门 `NOT RUN` → 只记 NOT RUN，不许写成 PASS。

**风险评级**：中（跨客人/宿主两侧口径），**不可与 002 混在一个未验证窗口里上**；建议 002 先单独跑 G1，P2 作为独立一刀。
