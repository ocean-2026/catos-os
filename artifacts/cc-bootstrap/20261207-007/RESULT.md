# 007 探针：pp_putc 入参三值（&o / *o / cap）

## 判据（写死，只认这三条）

| 代号 | 判据 | 含义 |
|---|---|---|
| **H1** | CC2 侧 `cap == 0` | 5+ 参数调用的第 5 个实参丢失（`ocap` 传不下来） |
| **H2** | CC2 侧 `&o` 不在 `[0x2000000, 0x2400000]` | 取址局部没有落到镜像数据区（地址被折叠/错算） |
| **H3** | CC2 侧 `*o != 0` | 调用前 `o` 必为 0，读到非 0 即解引用错位 |

三条都不成立 → **假设推翻**，如实写"未复现"，不许凑结论。

## 跑法与产物

```
sh artifacts/cc-bootstrap/20261207-007/run-007.sh --dry-run   # 只打印
sh artifacts/cc-bootstrap/20261207-007/run-007.sh             # 需 QEMU 窗口（build ≈5 min + 一次启动 ≈3 min）
```
脚本会 `git apply 007-pputc-probe.patch` → build → `cc2_probe_small.py` → `judge007.py` → `trap` 回退 `cc.c`。
产物落 `out/`：`build.log`、`run/s1_cc.txt`（stage1）、`run/s2_t1_noinclude.txt`（CC2）。

## 结论

**（待窗口后填写；填之前此栏保持空，不许预填"成立/不成立"）**
