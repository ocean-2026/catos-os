# cc → cc2 → cc3 固定点（B1）判定口径与执行脚本

> 归属：自举线 B1 / B2；硬指标见 `docs/developer/90-待办/全局待办总表.md` §18.1（B1、B2）、§18.3 第 5 条。
> 脚本：`tools/verify_bootstrap.sh`、`tools/ce_diff.py`、`tests/cc_bootstrap_driver.py`。
> 更新：2026-12-05（R14 前准备，**只备不跑**）。

## 1. 判定层级（顺序不能颠倒）

| 层 | 问题 | 判据 | 不通过的后果 |
|---|---|---|---|
| L0 写盘 | 客人写文件后，**QEMU 实际打开的 stage 盘**里能不能读到 | `fs_persist_probe.py` 三组 `exists=True` 且内容一致 | 什么都不能谈，先修宿主桩或内核写路径 |
| L1 stage1 | `/bin/cc.ce /SRC/CC.C /BIN/CC2.CE` 出不出 cc2 | guest 打印 `OK ->` 且镜像里有 `CC2.CE` | 修 cc 或源/预算 |
| L2 确定性 | 同一输入**连跑两次** stage1 的 cc2 一不一致 | `verify_bootstrap.sh --determinism`：两次 size/md5/sha256 全等 | cc2≠cc3 不可能成立，先修不确定性 |
| L3 固定点 | `cc2.ce` 与 `cc3.ce` 一不一致 | 字节级全等（size + md5 + sha256） | 记 B1 未成立，用 `ce_diff.py` 定位 |

**关键口径**：L2 是 L3 的前置。两次同输入都编不出同样的 cc2，去比 cc2 与 cc3 毫无意义——先钉确定性。

## 2. 谁生成、放哪

| 产物 | 生成者 | 路径 | 说明 |
|---|---|---|---|
| `cc2.ce` | guest 内 `/bin/cc.ce`（阶段-1 编译器） | `<out>/cc2.ce` | 阶段-1 产出 |
| `cc3.ce` | guest 内 `cc2.ce`（阶段-2 编译器，自编译） | `<out>/cc3.ce` | 阶段-2 产出 |
| 确定性两次 | guest 内 `/bin/cc.ce` ×2 | `<out>/det1/cc2.ce`、`<out>/det2/cc2.ce` | `--determinism` 模式 |
| 定位报告 | 宿主 `tools/ce_diff.py` | `<out>/cc-diff.txt`、`<out>/determinism-diff.txt` | 不一致时自动落盘 |

**硬规矩**：回读一律针对 **QEMU 实际打开的那份 stage 盘副本**（`qemu_driver.boot.staged_disk`），不是复制前的种子盘。R11/R12 就是在这个点上误判成"内核写不落盘"（见 §18.18）。

## 3. 命令

```sh
# 0) 前置：写盘成立（三组，含 writethrough 对照）
python3 tests/fs_persist_probe.py --iso kernel_v25/catos.iso \
        --src kernel_v25/extapp/cc.c --out <out>/persist --port 4711
#    期望三行 exists=True，且 VERDICT 不含 "real write failure"

# 1) 确定性（同一输入两次 stage1）——先跑这个
sh tools/verify_bootstrap.sh --src kernel_v25/extapp/cc.c \
        --out <out>/det --iso kernel_v25/catos.iso --determinism
#    rc=0：两次 cc2 字节一致；rc=1：cc 输出不确定

# 2) 固定点（stage1 + stage2 一次编完）
sh tools/verify_bootstrap.sh --src kernel_v25/extapp/cc.c \
        --out <out>/stage --iso kernel_v25/catos.iso --port 5555
#    rc=0 固定点成立；rc=1 失败（自动附 ce_diff 定位）；rc=2 参数/环境错误

# 3) 只比对已有产物（不起 QEMU）
python3 tools/ce_diff.py <out>/stage/cc2.ce <out>/stage/cc3.ce
python3 tools/ce_diff.py --code-a 117253 --code-b 117253 \
        <out>/stage/cc2.ce <out>/stage/cc3.ce    # 给出 code 段长度时能判 code/data 区段
```

## 4. md5 怎么比、为什么还要 sha256

- **判等**：size 相等 **且** md5 相等 **且** sha256 相等 `<=>` 字节级一致（`ce_diff.py` 还会做逐字节比较，不靠哈希下结论）。
- **记录**：每次跑都把 `size / md5 / sha256 / image_size / api_off / bss / entry` 写进证据，便于跨轮对比。
- **禁止**：拿历史产物（HOSTCC2_REF.CE、simout2/CC2.CE、上一轮的 cc2.ce）当基准。固定点只比**同一次会话里**产出的 cc2 与 cc3。

## 5. 不一致时怎么定位（`ce_diff.py` 的输出怎么读）

输出顺序即排查顺序：

1. `header: identical | DIFFERS` —— 头部四个字段（entry / bss / api_off / image_size）。
   头部就不同，说明两次编译的**段布局**就不同，先查预算与分配（`SRC_MAX/TOK_HEAP/DATA_MAX`）有没有触顶。
2. `RELATION: A is a PREFIX of B` —— 短的是长的前缀 = **截断**，不是内容错。
   典型含义：写文件写到一半失败（`cc: write failed`），或 `save_image` 的 16 KiB 分块有一块没落。
   此时看 `image_size`（头里声明的）与 `file-size-20`（实际体长）是否相等——**不等就是短写**。
3. `first divergence: file offset N -> 区段` —— 精确到字节。
4. `run @offset len=...` —— 连续差异区段，最多 12 段。
5. 区段归类：`header[..]` / `body+N`；给了 `--code-a/--code-b` 时能分 `code+N` / `data+N`。

经验映射：

| 现象 | 指向 |
|---|---|
| 头部不同 + `image_size` 差异小 | 段尾少量代码/数据差 → 语言面或优化路径不确定 |
| `image_size` 相同、首差在 `data+` | 数据段内容不确定（未初始化缓冲、指针值入输出、常量池顺序） |
| 一个是另一个的前缀、且头部 `image_size` > 实际体长 | **短写**：`save_image` 分块写失败，先查 `file_write` 返回值与内核 `fat_append_file` |
| 两者都在 ~68 KiB 处断 | 写大文件的中途失败（历史案例：cc2 头声明 205,211 B，实际只有 69,744 B） |

## 6. 退出码与记账

- `0` 通过；`1` 不通过/产物缺失/阶段未跑；`2` 参数或宿主环境错误。
- 每轮把 rc、size、md5、sha256、定位摘要写进 `artifacts/cc-bootstrap/<日期-rNN>/evidence/`，并在总表 §18.x 记一行。
- **一律不许**用 `--subset` 或跳过门禁来"凑"固定点结论；碰 `src/**` 必带 `--strict` + 全量 14 门。

## 7. L2 层插桩判据：区分"指针越界"与"循环边界算错"

**先给出可证伪的静态结论**：`save_image` 的循环
`for (off = 0; off < g_olen; ) { n = min(g_olen - off, 16384); file_write(out, g_ob + off, n, off ? 1 : 0); off += n; }`
在 `off`、`n`、指针全为 32 位、`n ≤ 16,384`、迭代 ≤ ⌈g_olen/16384⌉ 的前提下**不可能回绕**，且 `g_ob + off ≤ g_ob + g_olen`。所以"第 7 块失联"要么是**没发出去**，要么是**发出去没落地**，不是算错。

判据（在 `src/task.c` 的 `SYS_FILE_WRITE` 打点，`[E]` 入口 / `[X]` 出口）：

| 观测 | 结论 | 下一步 |
|---|---|---|
| 第 7 块**无 `[E]` 行** | guest 侧没发：cc 侧逻辑/崩溃/提前 return | 查 cc 的 `save_image` 循环与 `g_ob/g_olen`，看 `total != g_imglen` 的 `short write` 是否出现 |
| 有 `[E]`、无 `[X]` | 卡在内核（死循环/极慢），不是越界 | 查 `fat_append_file` 链遍历、journal `ovf`、`fat_alloc` 扫描；用 `t` 增量判定是否吞吐问题 |
| 有 `[E]` 有 `[X]` 且 `rc < 0` | **拒绝**：`validate_uaddr`（-3）或 `fs_perm_check`（-13）或 fs 内部（-1） | 打印 rc 原值定位：-3=用户指针区间不合法（**这才是"指针越界"**）、-13=权限、-1=fs |
| 有 `[E]` 有 `[X]`、`rc = 0` 但 `landed < size` 或落盘体长 < 声明 | **短写**（最隐蔽） | 查 `sizeof(wbuf)`（指针=4）与 append 的"全或无"语义；cc 侧的 `<0` 判断看不见这种失败 |

**已知硬隐患（判为 `rc=0` 但**不**代表全落盘的现实例子）**：`src/task.c:2134` 用 `sizeof(wbuf)`（指针 = 4）当段长上界，而缓冲是 `E3_FW_CHUNK = 4096`——16 KiB 的调用会被切成 4,096 次 4 字节追加。修 `sizeof(e3_fw_buf[0])` 后重跑 L2，若 `[X]` 的 `t` 从"每块数秒"降到"每块毫秒级"，即证吞吐放大是主因。

**通过线**：L2 要求三次 stage1 的 `CC2.CE` size + md5 + sha256 全等，且 `[X] landed == size` 逐块成立；不满足就停在 L2，不进入 L3 比对。
