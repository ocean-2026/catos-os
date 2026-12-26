# v298-cc 语言面收口报告

- 分支：`feat/v298-cc`，基线 `c532dcb6`
- 范围：CatOS 自研 C 编译器 `kernel_v25/extapp/cc.c` 语言面（指定初始化器 / 复合字面量 / 函数指针变量下标回调）+ 回归用例 407–410
- 日期：2026-12-26

## 1. 结论一览

| 门禁 | 结果 |
| --- | --- |
| `python3 tests/cc_conformance/run.py` | **cases=410 PASS=410 FAIL=0**（编译列、行为列 rc==expect 全部通过） |
| `sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh` | **TIER0 PASS: rc=91** |
| `sh tools/verify_bootstrap.sh --host` | **PASS: CC2 == CC3**（大小/md5/sha256/字节级一致，宿主固定点成立） |
| 宿主 cc 重建 | `gcc -DCC_HOST ...` REBUILD OK（见 §5 命令） |
| 镜像预算 | 自举镜像 268060 B ≤ 320 KiB（327680 B） |

提交记录（一个能力一个 commit）：

| sha | 能力面 |
| --- | --- |
| `19581e07` | G-FP-1：函数指针数组变量下标间接调用 `fa[i](a,b)` |
| `1446e7a2` | G-DI-1：指定初始化器 `.member = v` / `[k] = v`（局部 + 全局） |
| `4d124246` | G-CL-1：复合字面量 `(type){...}` 落到匿名对象地址 |
| `9c5ec646` | 回归用例 407–410 + 支撑（fptr 形参 / 本地结构体数组指定初始化） |

## 2. FAIL 用例根因、修法、验证

### 2.1 405-designated-initializer.c — 指定初始化器

**基线报错（真实输出）：**
```
cc: bad constant expression [token: punct .]
```

**根因（`kernel_v25/extapp/cc.c`）：**
- 局部声明 brace 初始化走通用位置顺序回填：`gen_local_decl` 的 brace 分支（现 3869 行附近）逐个元素调用 `init_elem`，元素值经 `cexpr_value()` 折叠。
- 解析器只识别位置顺序元素，从未识别 `.member` 设计符与 `[k]` 数组设计符；遇到 `.` 时 `cexpr_value()` 把它当常量表达式而失败。
- 全局路径（4716 行附近）同样只做位置顺序回填，无按名回填。

**修法：**
- 新增 `init_struct_design(s, base_off)`（3679 行）：局部/全局结构体共用，按 `.m = v` 按名回填，未点名成员按声明顺序位置兜底；`base_off` 让整体对象与数组元素槽位复用同一回填路径。
- 局部一维数组元素分支（3905、3913 行）识别 `[k] = v` 数组设计符；全局数组分支（4883 行）同样识别 `[k] = v`。
- 全局结构体 brace（4716 行附近）加入 `.m = v` 按名回填与位置兜底。
- 回填全部复用既有 `init_elem()` / 既有 `g_data` 直写，未新增符号表、未新增 `.bss` 缓冲。

**验证：**
```
$ /tmp/cc_host tests/cc_conformance/cases/405-designated-initializer.c /tmp/405.ce
$ python3 tests/ce_sim.py /tmp/405.ce
[ce_sim] steps=26 rc=5        # expect 5（d.a=3, d.b=2 → 3+2）
```
结果行：`405 | 405-designated-initializer.c | ... | **PASS** | 107 | rc=5 expect=5`。

### 2.2 406-compound-literal.c — 复合字面量

**基线报错（真实输出）：**
```
cc: line 7: undeclared name [token: id 'int']
```

**根因（`kernel_v25/extapp/cc.c`）：**
- `gen_postfix` 的 cast 识别是纯前瞻匹配（2223 行附近）：先认类型关键字，再沿 `*` 序列吃到 `)`；数组 declarator `[]` 不在识别集合内，`(int[]){...}` 前瞻失败被当成普通括号表达式。
- 落到括号表达式路径后，`int` 被按未声明标识符处理，于是报 undeclared name。编译器此前没有“匿名对象”这一概念，也没有把 brace 初始化器挂到匿名对象上的路径。

**修法：**
- 新增 `gen_compound_literal()`（3717 行，前向声明 1886 行）：在普通 cast / 括号表达式之前先尝试匹配 `( 类型 [*] [N] ) { ... }`。
  - 类型走既有 `parse_type`；数组 declarator 走 `const_size`。
  - 匿名对象布局进 data section：结构体按名/位置回填成员，一维数组按下标回填标量/指针；编译期常量直接写 `g_data`。
  - EAX 出对象地址，并发布指针元数据（`g_ex_psz / g_ex_pdepth / g_ex_bsz`）。
- 匹配失败（非类型、无尾随 `{`）时把游标回滚到 `(`，不影响普通 cast 与括号表达式。
- 接入点：`gen_postfix` 的 `OP_LP` 分支（cast 前瞻之前）。

**验证：**
```
$ /tmp/cc_host tests/cc_conformance/cases/406-compound-literal.c /tmp/406.ce
$ python3 tests/ce_sim.py /tmp/406.ce
[ce_sim] steps=22 rc=2        # expect 2（p[1]=2）
```
结果行：`406 | 406-compound-literal.c | ... | **PASS** | 105 | rc=2 expect=2`。

### 2.3 G-FP-1 — 函数指针数组变量下标调用

**基线缺口：** 404 只覆盖常量下标 `fa[0](...)`；`fa[i](...)` 中变量下标走完通用 lvalue 链后，尾随的 `(` 未被识别为间接调用，解析器把它当游离 `(` 报错。

**根因（`kernel_v25/extapp/cc.c`，2576 行附近）：**
- fptr 分支仅在 `peek(1)` 为 TK_NUM 且 `peek(2)==RSB && peek(3)==LP` 时走常量下标专用路径；非常量下标直接落到通用尾部，没有“链到元素地址 → 保存地址 → 求值实参 → 重载 fptr → call eax”的间接调用序列。

**修法（2598 行附近）：**
- 仅在形态确认为 `fa[i](...)`（`]` 后跟 `(`）时接管：`gen_lvalue(s, 0)` 走到元素地址，`edx` 暂存元素地址，`push_args()` 求值实参，重载元素地址、`e_ld_eax_ptr()` 取 fptr，`call eax` 间接调用。
- 普通 `p[i]` 取值（无尾随调用）不进入该分支，回落共享 lvalue 尾部，既有下标语义不变。

**验证：**
```
$ /tmp/cc_host /tmp/probe_varidx.c /tmp/probe_varidx.ce   # i=1 → mul(5,6)
[ce_sim] steps=37 rc=30
$ /tmp/cc_host /tmp/probe_varassign.c /tmp/probe_varassign.ce  # 变量下标赋值 + 调用
[ce_sim] steps=37 rc=17
```
404 回归：`404 | ... | rc=41 expect=41` 不变。

## 3. 新增回归用例（407–410）

| 编号 | 文件 | 覆盖能力 | 真实行为输出 |
| --- | --- | --- | --- |
| 407 | `407-designated-nested.c` | 嵌套指定初始化：数组设计符 + 成员设计符 `[0] = { .x=1, .y=2 }, { .x=3, .y=4 }` | `rc=10 expect=10`（1+2+3+4） |
| 408 | `408-compound-literal-addr.c` | 复合字面量取地址 / 赋指针：`(int[]){...}`、`&(struct S){...}` | `rc=45 expect=45`（30+7+8） |
| 409 | `409-fptr-param.c` | 函数指针作形参传入，变量下标选择后间接回调 | `rc=17 expect=17`（11+6） |
| 410 | `410-designated-struct-array.c` | 本地结构体数组 `[1] = { .x=2, .y=3 }` 指定初始化 | `rc=5 expect=5`（2+3+0） |

用例均登记在 `tests/cc_conformance/gen_cases.py`，由 `run.py` 重新生成到 `cases/`，`results.md` 重新落表。

### 409 支撑改动（fptr 形参）
- `parse_func` 参数循环在 `parse_type` 之后识别 `(*name)(...)` 函数指针形参（4322 行附近），复用既有 `parse_fptr_local` 注册 SY_FPTR 槽位，槽位偏移按参数槽 `poff` 排布。

## 4. 约束核对

- **freestanding**：未引入 libc 调用；新代码无 `#include`；无递归（`init_struct_design` 非递归，结构体数组元素槽位由 `base_off` 偏移复用而非嵌套调用）。
- **.bss / 栈缓冲**：未新增静态表；匿名对象走既有 data section（`g_data`），未放大 `.bss`；未引入大栈缓冲。
- **镜像预算**：自举镜像 268060 B（code 192554 / data 75043 口径见 bootstrap 输出），≤ 320 KiB。
- **改动边界**：仅改 `kernel_v25/extapp/cc.c`、`tests/cc_conformance/**`、`artifacts/review/v298-cc/**`；未改 `tools/verify_bootstrap.sh`；未碰内核 `src/`、`build.sh`；未跑 build.sh、未起 QEMU、未 push。
- **CE ABI 表**：append-only，未改动既有 ABI 记录。

## 5. 复现命令与真实输出

### 5.1 宿主 cc 重建（验收命令原样）
```
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c \
    kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o /tmp/cc_host
```
结果：REBUILD OK（仅有一条基线既存的 `dimprod` const 限定符告警，非本次引入）。

### 5.2 conformance 全套
```
$ python3 tests/cc_conformance/run.py
cases=410 PASS=410 FAIL=0 -> tests/cc_conformance/results.md
```

### 5.3 Tier0
```
$ sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh
[ce_sim] steps=3987 rc=91
TIER0 PASS: rc=91
```

### 5.4 自举固定点
```
$ sh tools/verify_bootstrap.sh --host
stage1 (NEW2): CC2.CE size=268060 md5=02a4f14d852dcfc26c649a9eb358aee ...
stage2 (NEW3): CC3.CE size=268060 md5=02a4f14d852dcfc26c649a9eb358aee ...
PASS: CC2 == CC3（大小 / md5 / sha256 / 字节级全一致，宿主固定点成立）
```

## 6. 剩余风险与已知缺口

1. **函数指针返回类型声明符未支持**：`int (*f(void))(int,int)`（函数返回函数指针）的外层 `(*f)(...)` declarator 未接入全局声明解析；409 仅覆盖 fptr 作形参 + 变量下标回调。返回 fptr 的写法仍会报 `function pointer: expected )`。
2. **全局结构体数组 brace 回填未扩**：本地数组元素为结构体时支持 `{ .m=v, ... }`；全局 `struct P g[3] = { [1] = { ... } }` 元素 brace 仍走标量常量路径，报 `bad constant expression [token: punct {]`。410 用本地形态覆盖。
3. **结构体嵌套 brace 成员**：`struct A { struct B b; };` 中成员 `b` 由内层 brace 整体回填尚未支持（与基线 145 成员链穿透缺口相关）；本次用“数组设计符 + 成员设计符”的两层指定形式覆盖嵌套语义。
4. **复合字面量初始化器仅限编译期常量**：匿名对象初始值为字面量/常量折叠；含非常量表达式（运行期计算值）的 brace 初始化不在本 cut 内。
5. **标量/指针成员为限**：指定初始化与复合字面量回填的成员/元素以标量、指针为限；浮点、结构体成员块、二维数组元素的 brace 组合未逐一枚举验证。
6. 基线既存的 FAIL 标签用例（145 成员链穿透、016/017 long long、020–027 union/位域、029/031/032 fptr 既存形式、034–036 varargs、040/041 brace 多维、047/048 多维参数、057/059/061–065 头文件、144 enum、147/148/149 const/alias、171 字符串拼接、251–253、255–258 等）不在本轮边界内；本次未改动其判定。
