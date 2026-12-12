# 差分自测报告（gcc 参考 vs cc 原生退出码比对）

- 轮次：R19 刀14，2026-12-12 08:05 留尾
- 基线 HEAD：`07601a9`（修复提交），分支 `feat/cc-bootstrap2`
- 口径：宿主原生执行，不起 QEMU。同一份探针分别 ① gcc 原生编译取退出码作参考；② 宿主 `cc_host` 编成 `.ce`，由 `tests/ce_native32 --exitval` 取退出码逐例比对。
- 平台约束：本机 gcc **无 `-m32` multilib**（`Scrt1.o` / 32-bit libgcc 缺失），探针全部限定在 `int` / `char` / `short` 语义；**不**使用 `long`、`sizeof(指针)`、指针相减、指针强转等 32/64 位天然不一致的构造。负整除/取模结果经 8-bit 退出码两侧同掩蔽，仍可比对（p11 −3→253、p12 −2→254）。
- 退出码为 8-bit，探针返回值均控制在 <256。

## 1. 探针规模与覆盖

共 **68** 个探针（`artifacts/cc-bootstrap/diff/probes/`，生成器 `gen_probes.sh`），覆盖 cc 声称支持的语言面：

| 类别 | 探针 |
|---|---|
| 算术 / 整型提升 | p01–p14（加减乘除取模、优先级、括号、一元负、复合赋值、前后缀自增、负除/负模、均值） |
| 类型与位运算 | p15–p24（char 提升、unsigned char、负 char、short、与/或/异或/取反、左移/右移） |
| 比较 / 逻辑 / 三元 | p25–p30（==、!=、<、>、<=、>=、`&&`、`||`、`!`、三元） |
| 指针与数组 | p31–p39、p41、p59（1-D 下标/写入、数组传参、2-D 下标/写入、3-D 编译拒绝、循环累加、全局数组、扁平嵌套、字符串下标、字符数组字符串初始化） |
| union | p42、p43（成员别名、全局 union） |
| 函数指针 | p44–p46、p47（直接调用、解引用调用、typedef fptr、fptr 数组声明拒绝） |
| typedef / enum / sizeof | p48–p50（枚举值、sizeof(int/char)、typedef 别名） |
| 循环 / switch / 多参 | p51–p57（for 累加、while、if-else 链、switch、嵌套循环、三参函数、表达式实参） |
| struct 布局 | r1–r3（成员读写、char+int 偏移、成员取值） |
| 最小化变体 | q1–q5（全局/局部、单下标、花括号初始化对照） |

## 2. 比对矩阵结论

三份矩阵 TSV 存 `artifacts/cc-bootstrap/diff/`：

- `matrix_base.tsv`：修复前基线 cc（HEAD `1436c83`）
- `matrix_patch.tsv`：scratch 补丁原型 cc
- `matrix_main.tsv`：修复落地后主干 cc（HEAD `07601a9`）

列：`probe  gcc_rc  cc_rc  cc_compile  match(Y/N)`。

| 阶段 | 总探针 | 一致 Y | 不一致 N |
|---|---:|---:|---:|
| 修复前基线 | 68 | 59 | 9 |
| 落地后主干 | 68 | **63** | **5** |

### 2.1 本轮修复后翻绿的 4 例（局部 char 数组字符串初始化错值）

| 探针 | 源码要点 | gcc | 修复前 cc | 修复后 cc | 结果 |
|---|---|---:|---:|---:|---|
| p41 | `char s[]="ab"; return s[0]+s[1];` | 195 | 86 | **195** | Y |
| p59 | `char s[]="hello"; return s[0];` | 104 | 62 | **104** | Y |
| q2 | 局部 `char s[]="ab"; return s[0];` | 97 | 62 | **97** | Y |
| q3 | 局部 `char s[]="ab"; return s[1];` | 98 | 0 | **98** | Y |

对照证据（修复前后 TSV 行）：

```
< p41  195  86  ok  N   →  > p41  195  195  ok  Y
< p59  104  62  ok  N   →  > p59  104  104  ok  Y
< q2    97  62  ok  N   →  > q2    97   97  ok  Y
< q3    98   0  ok  N   →  > q3    98   98  ok  Y
```

根因：局部 `char s[] = "..."` 走标量赋值分支，把数据段字符串**地址当 4 字节指针**存进局部栈槽，字符字节读回为垃圾；全局路径（FIND-03）早已按字节内联，局部路径漏修。修复按解码字节逐字节存入 ebp 栈槽并补 NUL；指针初始化与花括号初始化路径不变。

### 2.2 落地后仍不一致的 5 项（分类）

| 探针 | gcc | cc | 编译 | 分类 | 说明 |
|---|---:|---:|---|---|---|
| p36 | 8 | −1 | 拒绝 | **已知限制** | 3-D 嵌套花括号初始化：`int c[2][2][2]={{{...}}}`，编译器报 `nested initialiser: >2 dimensions unsupported`。 |
| p40 | 99 | −1 | 拒绝 | **已知限制** | 字符串字面量直接下标 `"abc"[2]`，字面量不作为可寻址左值进入 postfix 下标链。 |
| p47 | 3 | −1 | 拒绝 | **已知限制** | 函数指针数组声明符 `int (*fa[2])(int,int)` 解析拒绝（`expected ; [token: punct (]`）。 |
| p58 | 195 | 139 | 编译通过，运行**段错误** | **真 bug（既存）** | 局部 `char *p="ab"; p[0]+p[1]` 运行时段错误；**修复前基线同样崩溃**，非本轮回归。工单 `T-2026-12-12-05`，详见留尾目录。 |
| p60 | 131 | 172 | 通过，值错 | **已知限制** | 字符串内 `\x41` 十六进制转义：`str_decode` 仅支持 `\n \t \r \0 \\ \"`，缺 `\x` 分支，转义序列被逐字符误解码。 |

> 既有 conformance 5 FAIL（016/017 int64、034–036 variadic）与已知未实现面（va_arg 真实栈取参、位域真实掩码打包、浮点真值）不在本批探针内，沿用既有边界。

## 3. 已修项与门禁

- 代码 commit：`07601a9` `fix(cc-bootstrap): 局部 char 数组字符串字面量初始化按字节拷栈槽（差分 p41/q2/q3/p59）`
- 改动：`kernel_v25/extapp/cc.c` +25 行，0 删除；仅新增 `is_arr && sz==1 && !ptr && TK_STR` 局部字符数组字符串分支。
- 门禁（宿主链，证据见 `20261212-0805-differential/`）：
  - conformance **75 PASS / 5 FAIL**，两遍剥离第 3 行时间戳后逐字节一致（`logs/conformance-pass1.md` / `pass2.md`）。
  - 自举固定点 **CC2 == CC3**：size **219,307 B**，md5 `7a6bd0b3afd152fcfaa889432be4ec5c`，sha256 `11dfa39b50c002e18ecdef97cda952e720043466df904bb4fbf3421d252f9d8f`，verdict PASS（`fp/host-fixedpoint.txt`）。
  - repro **P1–P9 GREEN**，P3 同源 PASS（`repro/repro.log`）。
- code 用量：**129,967 / 131,072 B（余 1,105 B）**；tokens 30,005 / 32,500；源码 149,817 / 172,032；data 89,316 / 131,072。本修复 Δcode **+728 B**。

## 4. p58 最小复现（既存真 bug）

探针：`artifacts/cc-bootstrap/diff/probes/p58.c`

```c
int ce_main(int argc, char **argv) { char *p="ab"; return p[0]+p[1]; }
```

参考（gcc 原生，期望 195 = 'a' 97 + 'b' 98）：

```sh
gcc artifacts/cc-bootstrap/diff/ref_main.c artifacts/cc-bootstrap/diff/probes/p58.c -o /tmp/ref_p58 && /tmp/ref_p58; echo $?
# 期望 195
```

cc 侧（宿主链）：

```sh
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c \
    kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o /tmp/cc_host
/tmp/cc_host artifacts/cc-bootstrap/diff/probes/p58.c /tmp/p58.ce
tests/ce_native32 --exitval /tmp/p58.ce; echo $?
# 实测：编译通过，运行段错误（rc=139）；修复前基线同崩，非本轮回归
```

可疑位置（未定位到根因，待深挖）：
- `cc.c:1344–1354`：`gen_postfix` 中 TK_STR 经 `e_data_addr(o)` 发数据段地址。
- `cc.c:1148`：`gen_load` 局部 `is_ptr` 槽走 `e_mov_eax_ebp` 重载；`cc.c:1267 / 1319–1332`：指针下标解引用 `e_ld_eax_ptr` 路径。
- 局部标量指针初始化 else 分支（`gen_local_decl`，约 `cc.c:2347–2356`）：`gen_assign_expr()` 求值后压栈、按 4 字节存槽。

## 5. 留尾与未办

- p58 工单段落：`artifacts/cc-bootstrap/20261212-0805-留尾/TODO-ENTRY-p58.md`（编号 `T-2026-12-12-05`，截止 2026-12-14）。
- §18.5 余量墙替换行：`artifacts/cc-bootstrap/20261212-0805-留尾/SECTION18-WALL-REPLACE.md`（外壳线合并时贴，本子代理未直接改总表）。
- p36 / p40 / p47 / p60 为解析/解码限制，登记为后续 M1a 语言面缺口，不按真 bug 限期修。
- guest 侧（allocprobe 堆区间、客人态双段固定点、`--strict`、全量 14 门、va_arg 真实栈取参、int64 运算、浮点真值、位域掩码）本轮一律 **NOT RUN**。
