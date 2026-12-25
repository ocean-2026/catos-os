# B5 cc.c 结构体声明初始化 + 链式赋值缺口修复 — 交接记录

- 日期: 2026-12-25
- 分支: `feat/b5-rem-1224`
- 基线 HEAD: `fa38a3db`
- 改动源码: `kernel_v25/extapp/cc.c`（编译器本体）；回归用例: `tests/cc_conformance/gen_cases.py`（新增 398–401）
- 范围: 宿主侧（host gcc 编 cc_host + ce_sim 模拟器）验证；本轮未起 QEMU 客态（子集可在宿主侧闭环，固定点稳定）。

## 1. 任务目标

补齐两个剩余结构体场景：

1. 结构体声明初始化
   - `struct S a = b;`（用同类型结构体变量初始化）
   - `struct S q = f();`（用返回结构体的函数返回值初始化，含按值返回 struct）
2. 链式赋值 `r = q = p;`（struct / 整数，重点是 struct 右结合）

## 2. 基线现象（HEAD fa38a3db，修复前实测）

宿主 host cc 编译 + `tests/ce_sim.py` 跑 .ce 镜像：

| 复现文件 | 期望 | 修复前实测 | 现象 |
|---|---|---|---|
| `rep1-struct-var-init.c` | rc=12 | 编译 rc=0，**sim rc=5** | 只拷贝了首 dword（x=5），y=7 丢失 → 5+0=5 |
| `rep2-struct-call-init.c` | rc=7 | 编译 rc=0，**sim rc=49283032** | sret 临时槽只拷了首 dword，其余成员为栈垃圾 |
| `rep3-struct-chain-assign.c` | rc=24 | **编译失败**：`cc: line 9: expected ; [token: punct =]` | 内层 `q = p` 未被解析，残留 `= p;` 导致分号预期错误 |
| `rep4-scalar-chain-assign.c` | rc=33 | sim rc=33 | 标量链式赋值本就正常（回归对照） |

## 3. 根因分析

### 3.1 局部结构体声明初始化走了标量路径

`gen_local_decl()` 非括号初始化分支把右操作数一律当标量：`gen_assign_expr()` 后只把
eax（标量首字）写回局部槽位，结构体槽其余字节保持未初始化。

- `struct S a = b;`：裸结构体标识符被 `gen_load(..., want_addr=0)` 按首标量载入 eax，
  块拷贝缺失。
- `struct S q = f();`：sret 调用返回临时槽地址在 eax，通用路径只存了首 dword，
  临时槽其余成员未拷入 q。

### 3.2 结构体链式赋值未递归内层表达式

赋值表达式的结构体拷贝分支在解析 RHS 时，只预判「裸标识符 / 返回结构体调用」两种
形态并直接块拷贝，**从不递归编译嵌套的 `q = p` 赋值**。链式 `r = q = p` 在外层
被当成「r = q 的当前值」处理，内层赋值被跳过；且该分支进入前未消费外层 `=`，
光标停在 `=` 上，后续主解析报 `expression expected` / `expected ;`。

## 4. 修复内容（cc.c）

### 4.1 `gen_local_decl()`：结构体按值初始化

在非括号初始化路径前插入结构体分支（`!is_arr && !ptr && s->stidx >= 0`）：

- RHS 为同类型裸结构体标识符 → 取目标槽地址 ecx，`gen_load(rs, 1)` 取源对象地址，
  按 `(size+3)/4` dword 逐字块拷贝。
- RHS 为返回结构体的调用（`SY_FUNC` + `stidx >= 0`，后跟 `(`）→ 保存目标槽地址，
  `gen_assign_expr()` 编译调用（eax = sret 临时槽地址），再块拷贝临时槽 → 目标槽。
- 其余形态（成员表达式 / 复杂结构体表达式）报 `bad struct initialiser`。

### 4.2 `gen_assign_expr()`：结构体链式赋值右结合

在结构体拷贝分支内新增 `chained` 判定：RHS 标识符自身是结构体符号且其后紧跟 `=`。
命中时：

1. `gen_lvalue(s, 0)` 取目标地址并压栈保存（跨内层赋值保持 dst）；
2. 消费外层 `=`，`gen_assign_expr()` 递归编译内层 `q = p`（内层走既有裸标识符/调用分支）；
3. 弹回 dst，`gen_load(rs, 1)` 取内层结果对象地址，块拷贝 → 外层目标。

标量链式路径未改动。

## 5. 回归结果（修复后实测）

### 5.1 复现/探针用例（ce_sim，宿主模拟器）

| 用例 | 期望 | 实测 rc |
|---|---|---|
| rep1-struct-var-init（8B 变量初始化） | 12 | 12 |
| rep2-struct-call-init（8B 调用初始化） | 7 | 7 |
| rep3-struct-chain-assign（链式 struct，多声明符） | 24 | 24 |
| rep3b-struct-chain-sep（链式 struct，声明分开） | 24 | 24 |
| rep4-scalar-chain-assign（标量链式对照） | 33 | 33 |
| rep5-struct-16b-var-init（16B 变量初始化） | 10 | 10 |
| rep6-struct-chain-call（链式，内层 RHS 为调用） | 22 | 22 |
| rep7-struct-chain-3deep（三层 `a = b = c = p`） | 36 | 36 |
| rep8-struct-call-init-16b（16B 调用初始化） | 20 | 20 |

### 5.2 四项门禁

- `tests/cc_conformance/` 全量：**cases=401 PASS=401 FAIL=0**（基线 397/397；新增 398–401 四条永久用例）
- `tools/check_cc_std.sh`：**PASS: all 9 cc_std headers compile clean**（float/iso646/limits/stdalign/stdarg/stdbool/stddef/stdint/stdnoreturn）
- `tests/cc_self_probe.sh`：**probe_rc=0**，宿主 cc 完整解析 cc.c 至完成（输出镜像 259349 B）
- `tools/verify_bootstrap.sh --host`：**PASS: CC2 == CC3**，连续两次运行产物字节级一致。

### 5.3 宿主固定点

| 阶段 | 大小 (B) | md5 |
|---|---|---|
| 基线 fa38a3db（CC2/CC3） | 256496 | `e5d2d112f775e6b440773a8c39ccfbdc` |
| 修复后（CC2/CC3，第 1 次） | 259349 | `4dd76c58c3847d525c0b4337102f93d7` |
| 修复后（CC2/CC3，第 2 次） | 259349 | `4dd76c58c3847d525c0b4337102f93d7` |

- 大小 +2853 B、md5 变化来自本次 cc.c 新增的解析/代码生成分支（自举镜像含编译器本体），
  两次连续构建 CC2==CC3，自举稳定。
- 证据目录: `artifacts/cc-bootstrap/20261225-b5struct/`、`artifacts/cc-bootstrap/20261225-b5struct-2/`
  （产物 .ce 被 .gitignore 忽略，不入提交）。

## 6. 新增永久回归用例（tests/cc_conformance/cases/）

- `398-struct-var-init.c`：局部结构体用同类型变量初始化（exit 12）
- `399-struct-call-init.c`：局部结构体用返回结构体的调用初始化（exit 7）
- `400-struct-chain-assign.c`：结构体链式赋值 `r = q = p`（exit 24）
- `401-scalar-chain-assign.c`：标量链式赋值回归对照（exit 33）

## 7. 剩余限制（未闭环项）

1. **全局结构体**仍不能用其他全局变量 / 函数返回值初始化（子集既有约束：全局仅常量初始化，本轮未动）。
2. 声明初始化 RHS 仅支持裸结构体标识符或返回结构体的调用；成员表达式（`a.b`）、
   嵌套/复合结构体表达式作初始化器仍会被 `bad struct initialiser` 拒绝。
3. 链式赋值新分支只覆盖裸标识符目标；指针/数组/结构体成员作为链式目标未接线。
4. 结构体赋值表达式的结果不按左值地址向外层表达式回传；当前支持语句级链式
   （三层语句链已验证），不支持在其他表达式嵌套中使用结构体赋值结果。
5. 本轮为宿主侧验证（host cc + ce_sim），未做 QEMU 客态实测；上述场景均在宿主模拟器闭环。

## 8. 复现方法

```sh
cd /home/user/wt/b5-rem
# 构建宿主 cc
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c \
    kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o tests/cc_conformance/build/cc_host
# 编译 + 跑模拟器
tests/cc_conformance/build/cc_host artifacts/review/b5-struct-1225/rep1-struct-var-init.c /tmp/r1.ce
python3 tests/ce_sim.py /tmp/r1.ce     # rc=12
```
