# L3 自宿主证据（2026-12-25）

本轮两件事：cc 子集链接器 `ldce.ce` 真实 QEMU 客态多模块闭环；`cc/as.c` 与宿主
`as386.c` 指令编码对等对照（50 样例字节一致）。

## 一、真实 QEMU 客态：多模块链接闭环

探针 `tests/l3_ldce_guest_probe.py`（可重复跑；先 `sh tools/qemu_lease.sh acquire
l3-selfhost 15`，结束 `release`）。ISO 内嵌 `l3ldce.ce`、`l3packce.ce` 及宿主
as386 生成的两个 `.o32` 对象（`/bin/L3MAIN.O32`、`/bin/L3LIB.O32`）。

客态 shell 三段链（注意：`ldce` 用法为 **输出文件在前**，对象在后）：

```
run /bin/l3ldce.ce /bin/L3MULTI.BIN /bin/L3MAIN.O32 /bin/L3LIB.O32
run /bin/l3packce.ce /bin/L3MULTI.BIN /bin/L3MULTI.CE 0 52
run /bin/L3MULTI.CE
```

串口退出码（`[CE] exited pid=1 code=0`）：

- `l3ldce` code=0 —— `ldce: 2 module(s) image=56 bss=0 globals=4`
- `l3packce` code=0 —— `packce: OK image=56 bss=0 api=0x00000034`
- `L3MULTI` code=0 —— `multi-module link OK`

无 `#PF` / `#GP` / `panic` / `Oops` / `undefined` / `cannot open` / `oom`。

证据：
- `guest/guest_serial.txt`（串口全量，385 146 B）
- `guest/guest_screen.txt`（VGA 文本屏）
- `guest/guest_screen.ppm`（截图帧，gitignore）

## 二、汇编器指令覆盖对照

`tests/l3_as_coverage_test.py`：同一组 `.s` 样例分别由宿主 gcc 版 `as386.c` 与
cc 编译的 `as.ce`（`ce_sim.py` 模拟机）汇编，产物逐字节比对。实测 **50 PASS / 0 FAIL**，
覆盖：mov/lea/push/pop、add/sub/and/or/xor/cmp/imul/neg/not 的 reg,reg 与 reg,imm、
push imm32、ret、db/dw/dd、jmp/call rel32、全部 jcc 条件码（je/jne/jb/ja/jbe/jae/
jl/jg/jle/jge/js/jns）、`[reg+disp]` 寻址、`call [r]`/`jmp [r]`、绝对符号引用、push label。

## 复现

```
python3 tests/l3_as_coverage_test.py     # 50 PASS
python3 tests/l3_selfhost_test.py         # 30 PASS
# 客态探针需先取 QEMU 租约，构建 ISO 后：
python3 tests/l3_ldce_guest_probe.py kernel_v25/catos.iso \
    --serial artifacts/l3/20261225-selfhost/guest/guest_serial.txt
```

## 未覆盖（宿主 `as386.c` 本身也未实现，非 cc 侧缺口）

- `inc/dec`、`test`、`imul reg,imm`、`mov reg,imm8` 符号扩展形式；
- 十六进制立即数在 `is_number` 下不被识别（宿主/cc 行为一致，imm 需十进制或符号）；
- `global/extern/resb` 指令与 `.o32` 对象产出仅在宿主汇编器；`cc/as.c` 为扁平单子模块；
- 更多寻址（SIB、[reg+reg*scale]）、16 位操作数、段前缀。
