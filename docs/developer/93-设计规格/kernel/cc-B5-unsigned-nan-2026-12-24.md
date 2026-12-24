# cc B5 补刀：无符号语义 / NaN 比较 / 源目录 include（2026-12-24）

## 修复内容
- **无符号字面量与变量传播**：数字后缀 `u/U` 在 token 的 `op` 中编码为 `-2`；
  `gen_lvalue` 对标量发布 `g_ex_uns`；`(unsigned ...)` 强制转换同步发布 unsigned 标志。
- **无符号算术**：`/`、`%` 用 `xor edx,edx; div ecx`（原先始终 `cdq; idiv`）；
  `>>` 对无符号用 `shr`（原先始终 `sar`）；`< <= > >=` 按操作数 unsigned 选用
  `setb/setbe/seta/setae`。
- **x87 NaN 无序比较**：`fcomip` 遇到 NaN 会置 ZF=PF=CF=1。`==`/`<`/`<=` 增加
  `setnp dl; and al,dl`，`!=` 增加 `setp dl; or al,dl`；`>`/`>=` 的 `seta/setae`
  因 CF=1 已天然排除 NaN。
- **本地 include**：`pp_resolve` 先尝试源文件所在目录（`g_src_dir`），再尝试
  `include/cc_std/`、当前目录、`/SRC/`；include guard 宏展开生效。
- **预算再校**：`CALLMAX` 2,048→3,072（重复宏定义同步改），九组堆总计
  2,661,888 B ≤ 2,878,400 B。

## 验证
- `tests/cc_conformance/run.py`：**348/348 PASS**（新增 343–348 覆盖 unsigned
  cmp/div/shr/混合提升、三元混合、NaN 六种关系）。
- `verify_bootstrap.sh --host`：CC2==CC3 **256,339 B**，md5
  `c7966a6fb47c7509fb75edbf24ee5599`，PASS；code 181,713 / data 74,602。
- 客态 QEMU 双段固定点：同样 256,339 B / 同 md5 PASS（320 KiB CE image 预算首次实际用上）。
- `tests/ce_sim.py` 同步补 PF 标志、x87 除零产生 NaN/Inf、`and/or al,dl`。
