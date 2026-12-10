# #58 指针算术按元素步长缩放（landed，宿主侧 cc2 == cc3）

- 时间：2026-12-10 21:10–21:25（宿主层，未起 QEMU）
- source HEAD（提交前）：见 `logs/source_HEAD.txt`
- 改动文件：`kernel_v25/extapp/cc.c`（唯一），diff 见 `proposal/fix-58-ptr-arith.diff`（128 行）
- 构建命令（宿主编译器，证据用；正式 `cc.ce` 走 `kernel_v25/extapp/build_ce.sh`）：
  ```
  gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include \
      tests/host_shim.c kernel_v25/extapp/cc.c \
      -Wl,--allow-multiple-definition -o host_58
  ```
- 运行器：`tests/ce_native32`（0.05 s/次，未用 `ce_sim`）

## 1. 缺陷

`gen_binary()` 的 `case OP_MINUS` 只发裸 `sub ecx,eax`，`OP_PLUS` 只发 `add`，
**不看操作数是不是指针**。于是

- `p + 1`（`int*`）只前进 1 字节；
- `q - p` 返回字节数而不是元素个数。

`d - g_st`（`stdef_t*`，`sizeof(stdef_t)=1952`）因此在自举镜像里得 1952 而不是 1，
`g_st[1952]` 越界读到空表 ⇒ `cc: line 437: no such member`（#58 原现象）。

实测扩大了口径：`指针 ± 整数` 同样未缩放，所以只修"相减"不够。

## 2. 修法

新增全局 `g_ex_psz`（"刚发射的表达式的指针元素大小"，0 = 非指针）：

- `gen_lvalue()` 尾部发布：`pdepth > 0` 取 `base_sz`（二级指针取 4）；数组未下标（decay）取 `esize`；其余 0。
- `gen_postfix()` 入口清零，一元 `!/~/-`、`sizeof`、强转、`*p`、前缀 `++/--` 后清 0（保守，宁可漏缩不误缩）；
  `&x` 取 `g_lv_sz`。
- `gen_binary()`：左值发射后抓 `lpsz`，右值 `e_pop_ecx()` 后抓 `g_ex_psz`：
  - `lpsz > 1 && 右非指针` ⇒ `imul eax,eax,imm32`（`69 C0 imm32`，不碰 ecx），只对 `+`/`-`；
  - 两侧都是指针且 `-` ⇒ 先 `sub`，再 `cdq / mov ecx,size / idiv ecx` 得元素个数。

## 3. 修前/修后运行时数值（直接证据）

| 用例 | 期望 | 修前（#56+#57） | 修后（+#58） |
|---|---|---|---|
| `pt.c`：`p=a; p=p+1; q=&a[3]; return *p+(q-p)` | 22 | **11** | **22** |
| `sd.c`：`struct big{int a,b,c,d}(16B); d=&tab[2]; return (d-tab)*10` | 20 | **64**（=2×16×10 低字节） | **20** |
| CC2 自编译 `cc.c` | 完成 | 停 `line 437: no such member` | **完成 137,893 B / 28,412 tokens** |

`g_st[1952]` 越界的直接对应：`sd.c` 的 64 就是"字节偏移当元素下标"的同一个错，
修后 20 说明 16 B 步长已按元素缩放；CC2 编 `cc.c` 从 line 437 一路通过则是该越界消失的端到端证据。

生成码取证（`disasm/pt58.asm`）：
```
p = p + 1 → 69 c0 04 00 00 00   imul $0x4,%eax,%eax
q - p     → 29 c1 / 89 c8 / 99 / b9 04 00 00 00 / f7 f9   sub;mov;cdq;mov $4,ecx;idiv ecx
```

## 4. 回归与固定点

- 7 例宿主回归（`ce_native32`）：C1/C1B/C2/C4 → `line 2: no ce_main`，C3/C5 → `line 3/4: no ce_main`，
  C6 → `line 4: unsupported type or qualifier api_t`。与 #57 落库时逐字一致，**无回归**（`logs/7cases-after.txt`）。
- **B1 固定点（宿主侧）**：`cc2_58c.ce` = 209,651 B / `1d69c0967facb77a707497b70f70a5d5`，
  用它编 `cc.c` 得 `CC3.CE` = **同 size / 同 md5 / `cmp` 字节级一致** ⇒ `cc2 == cc3`。
  且 CC3 编 `pt.c` 再跑得 22 ⇒ CC3 是可用编译器，不是"一致但死"。
  镜像链：#56 207,558 → #56+#57 208,790 → +#58 209,651。

## 5. 边界与未做

- `ce_native32` 只跑 i386 CE 镜像；`cc.ce`（gcc freestanding i386）须在 QEMU 里跑，
  故 **gcc→cc.ce→CC2→CC3 真链路与 `verify_bootstrap.sh` 仍为 NOT RUN**，排在 00:00–03:00 窗口。
- 全量 14 门（`artifacts/gate/NIGHT-20261211`）同样未跑；需先 `build.sh iso` 再 `gate_all.sh --no-build`。
- 容器余量告警：`cc.c` 137,893 B / `SRC_MAX` 139,264（**余 1,371 B**），tokens 28,412 / `TOK_HEAP` 28,500（**余 88**）。
  下一次再动 `cc.c` 必须先扩 `SRC_MAX`/`TOK_HEAP`，两者都吃堆 ⇒ 直接撞 B1。
