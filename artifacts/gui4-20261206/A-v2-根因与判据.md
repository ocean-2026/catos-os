
---

## 6. 执行结果（2026-12-06 14:00–14:27，QEMU 窗口轮）

### 6.1 做了什么
分支 `gui4-a2`（base 主干 `d32a0ae`）上 `git am` 了 `6877afb`，随后**只把 `desc.c` 的 if 链改回单语句体**：

```c
     if (b->pct_w != s->pct_w || b->pct_h != s->pct_h ||
         b->min_w != s->min_w || b->min_h != s->min_h ||
         b->max_w != s->max_w || b->max_h != s->max_h ||
         b->anchor != s->anchor || b->overflow != s->overflow ||
         b->grow != s->grow)                    /* v3 主轴弹性 */
         geo_changed = 1;
```

`layout.c` / `block.h` / `notepad.c` / `filemgr.c` / `term.c` 与 `6877afb` **逐字节相同**——所以本次改动恰好是 4 行、
且差异只在 `desc.c`：这就是"一发判定"要的对照条件。

### 6.2 结果
| 项 | 读数 | 判定 |
|---|---|---|
| drag（v1 `6877afb`） | `damage_rects=0 damage_area=0 measured=0` | 🔴 |
| drag（v2 `9803b6f`） | `damage_rects=1 damage_area=768 b_same=1 result=1` | 🟢 PASS |
| 全量 14 门 | `logs verified = 14/14`、`work tree = CLEAN`、`RESULT = GREEN` | 🟢 |
| payload sha256 | `b1100c9a554441d9618b600667c38ed107a3e2e0e7260a2ba044e6760ad08b1a` | — |

证据目录 `artifacts/gate/A2-20261206/`（build.log + 14 份门禁日志 + sha.txt + SUMMARY.txt）。
分片：`ce` / `e3 vprobe pixel` / `drag dedup kinds link` / `stack-*×6`，四次持有均在 5 分钟内释放。

### 6.3 因果链（能证到哪里就停在哪里）
- **已证**：只有 `desc.c` 的 4 行不同，drag 从 0/0 翻到 1/768。dangling-if 让 `geo_changed=1` 对每次 `apply_spec`
  无条件成立 → `b->dirty_layout = 1`（desc.c:127）对每个块恒置位，脏位语义整体失真。
- **旁证**：红轮日志里 `measured=0`（`stat_layout_nodes` 为 0）——本帧根本没走到"重排 → 记损伤"，
  drag 的 old∪new 记账整个丢失，所以 rects/area 双双为 0；这与"全树每帧脏、损伤反而变大"的方向相反，
  说明失效点是**帧/布局被整体跳过或脏位被覆盖**，而不是"损伤算大了"。
- **未证**：究竟是 `compose.c:425` 的 same-tick double-commit 早退，还是 `layout.c:485` 的 `snap_old_rect`
  被随后一次全树重排覆盖，单靠 `measured=0` 两者都能解释。要钉死需在探针里加一行 `double_commit=stat_double_commit()`（已在
  `tests/drag_invariant.py` 预留报告位，未接入内核串口），成本约一次构建。**不影响结论**：修复点已由对照实验定位到 `desc.c`。
