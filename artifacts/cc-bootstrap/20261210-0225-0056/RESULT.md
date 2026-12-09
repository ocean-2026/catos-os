# #56 根因：cc.c 的「原型符号重复登记」导致所有前向声明函数调用跳到错误地址（纯宿主实测）

时间：2026-12-10 02:0x–02:3x　工作树：`/home/user/work/catos-merge`（main，HEAD `0075d2f`，含 #53/#54）
方法：`tests/ce_sim.py` 宿主直跑 `.ce` + `objdump --adjust-vma=0x2000000`，**未占 QEMU**

## 一、结论（实测，非推测）

**#55「CC2 在顶层声明/类型解析上整体失效」的真因不是 codegen 少解引用，而是 cc.c 自身的符号表逻辑：**
函数**原型**与**定义**各登记一个 `SY_FUNC` 符号，原型那个的 `addr` 被写成 `ob_at()`（=**原型之后第一个函数的入口**），
而 `gfind()` 从头扫 `g_sym[]` 返回**第一个**命中 ⇒ 所有「先原型、后定义」的函数调用，全部跳到「原型声明之后紧接着的那个函数」。

`cc.c:1058` 的 4 个原型（`parse_type` / `gen_expr` / `gen_assign_expr` / `gen_unary` …）后面紧跟的就是 `local_new()`，
所以 CC2 里 `call parse_type` 实际执行的是 `local_new`（"too many locals" 那个函数）。

### 硬证据 1：CC2 镜像里 `parse_type` 零调用者

```
$ objdump -D -b binary -m i386 --adjust-vma=0x2000000 /tmp/cc59.bin   # 带 [pty] 打点的 freestanding CC2
[pty] in kind= 串 @0x2032666 → 唯一引用 0x2013856 → 函数起点 0x201384d → **被调用点：0 个**
parse_program 里五参调用站点：20195d8  call 0x200b250      ← 不是 0x201384d
0x200b250 = push ebp; sub $0x40; mov $0x202c46f; cmp 0x80; 引用串 "too many locals"  → local_new()
```

⇒ 打点法现象链闭合：`[pty] in` 一行都没打（函数体没执行）→ 但 `[57] pt ok ti=0` 打了（`local_new` 失败时返回 0/成功返回 1，
这里返回 1 被当成"解析成功"）→ `g_ti` 不动 → 在 `;` 处报 `expected ; after declaration`。

### 硬证据 2：原生最小复现（gcc 编出的 cc 本身就错，不需要 QEMU）

源码 `cases/pp.c`：
```c
static int b(void);
static int a(void) { return b(); }
static int b(void) { return 7; }
int ce_main(void) { return a(); }
```
`/tmp/host_cc`（gcc -DCC_HOST 编 cc.c）产出 `pp.ce`，反汇编（`recon/pp-before.asm`）：
```
2000000: jmp 0x200003b          ; 头部跳到 ce_main
2000005: push %ebp ...          ; a()
200000e: call 0x2000005         ; ← a 调 b，跳回 a 自己（b 的原型 addr = 5）
2000020: push %ebp ...          ; b()
200003b: push %ebp ...          ; ce_main
2000044: call 0x2000005         ; ce_main 调 a（a 无原型，正确）
```
⇒ **静默递归/错调用**，无报错、无崩溃，比页错误更难发现。

### 硬证据 3：一行修法即可翻转 #55 的 7 个用例

`proposal/fix-proto-sym.diff`（`cc.c` parse_program 的函数定义分支）：
```c
- sym_t *f = sym_new(nm->sp, nm->len, SY_FUNC);
+ sym_t *f = gfind(nm->sp, nm->len);          /* 复用原型符号 */
+ if (!f || f->kind != SY_FUNC) f = sym_new(nm->sp, nm->len, SY_FUNC);
```
修后 `ppf.ce`：`a()` → `call 0x2000020`（b 真入口）；ce_main → `0x2000005`（a 真入口）——`recon/pp-after.asm`。

修后镜像（`/tmp/hostfix` 编 patched cc.c）：`cc2fix.ce` 207,558 B / md5 `cefa346a78ec06700ba4e45be11f1c90`
（对照 buggy `cc2_main.ce` 207,402 B / `6dace84da22b6dd65faf35f445665a58`）。

`tests/ce_sim.py` 直接跑 7 例（同一份 CC2，唯一的差别是重定位修法）：

| 用例 | 修前 cc2_main.ce | 修后 cc2fix.ce |
|---|---|---|
| C1 `int f(void){return 1;}` | line 1: expected ; after declaration [id 'f'] | **line 2: no ce_main** |
| C1B `int f(){return 1;}` | 同上 [id 'f'] | **line 2: no ce_main** |
| C2 `static int f(void){...}` | line 1: ... [id 'int'] | **line 2: no ce_main** |
| C3 typedef+`u8 g`+f | line 1: expected ; [id 'char'] | **line 4: no ce_main** |
| C4 `static int f(int a,char **b)` | line 1: ... [id 'int'] | **line 2: no ce_main** |
| C5 三 enum（含 33554432/139264） | line 2: ... [id 'int'] | **line 3: no ce_main** |
| C6 三 typedef+enum | line 1: expected ; [id 'int'] | line 4: `unsupported type or qualifier api_t`（本用例用的是 `api_t`，freestanding 无此 typedef，**属正常诊断**） |

⇒ 解析层已恢复：6/7 从"第 1 行语法错"变成"只报 `no ce_main`（语义要求）"，C6 的失败点也推进到第 4 行的**类型名不认识**（真语义）。

## 二、与 #53/#54 的关系（定性更正）

- #53（`g_star_no_load` 泄漏）、#54（call 结果 `->member` 多解一层）都是 CC2 **生成码**层面的真缺陷，修法保留。
- 但 #55 的"CC2 整体不认声明"是**符号表/重定位**缺陷，与上述两处**不同层**；三者叠加才导致 stage2 崩。
- 因此 012 的 `0x02018ec7` 崩溃 与 #55 现在可以分开归因：崩溃是 codegen（#53/#54 已修，仍有一处未定），"不认声明"是 #56。
- **#56 不是 codegen**，所以**不需要**"改 codegen 走单独 build+strict+14 门"那套重流程；但因为它改的是 `cc.c` 源码语义（影响所有自举产物），仍建议和 #53/#54 一起排在同一个窗口过门禁。

## 三、同类审计（用户要求）

- `sym_new` 是纯 append，**没有任何去重**；`gfind` 是**首次命中即返回**（`cc.c:905`）。凡"先原型后定义"的函数都会中招。
- 影响面：`cc.c:1058` 的 4 个原型 + 任何 block 内原型（`lfind` 亦是首次命中）。
- `g_lv_sz`/`g_lv_step`/`g_apin` 一类 one-shot 全局：本轮未再发现新的"错误路径不复位"实例；`g_star_no_load` 仍是唯一（详见 013）。

## 四、修法候选（**未改仓库 cc.c**，等窗口）

1. **首选**（本文件 diff，4 行）：定义分支复用已存在的 `SY_FUNC` 符号。
2. 次选：原型分支**不要**写 `f->addr = ob_at()`（留 0 并标记 unbound），定义时再回填；需要 fixup 阶段增加"未定义函数"诊断。
3. 备选：`gfind` 改为"从后往前扫"（最后定义优先）——能治标，但会掩盖重复登记，不建议单独用。

## 五、复现命令

```sh
# 1) 造 buggy / fixed 两个宿主编译器
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c kernel_v25/extapp/cc.c \
    -Wl,--allow-multiple-definition -o /tmp/host_cc
gcc -DCC_HOST ... /tmp/ccfix.c ... -o /tmp/hostfix        # ccfix.c = cc.c + proposal 的 4 行
# 2) 各自编出镜像
/tmp/host_cc  kernel_v25/extapp/cc.c /tmp/cc2_buggy.ce    # 207402 / 6dace84d…
/tmp/hostfix  /tmp/ccfix.c          /tmp/cc2_fixed.ce    # 207558 / cefa346a…
# 3) 宿主跑用例
python3 tests/ce_sim.py /tmp/cc2_fixed.ce /SRC/C1.C /BIN/C1.CE --file cases/C1.c /SRC/C1.C
# 4) 看重定位
tail -c +21 /tmp/pp.ce > /tmp/pp.bin; objdump -D -b binary -m i386 --adjust-vma=0x2000000 /tmp/pp.bin
```

## 六、未完成 / 未判定

- **B1 固定点仍未判定**：`cc2fix.ce` 编 `cc.c` 在 `ce_sim` 里需要 >3M 步（默认上限），已改 80M 步后台重跑，**结果见 `CC3.md`**（本文件先不写结论）。
- 013 的 `0x02018ec7` 崩溃在修 #56 之后是否复现：**未跑**（需 QEMU 窗口，归主线）。
- `--strict` / 14 门：**未跑**（未改仓库源码）。

## 产物

- `proposal/fix-proto-sym.diff`、`cases/{C1..C6,pp}.c`、`recon/{pp-before,pp-after}.asm`
- 镜像：`/tmp/cc2_main.ce`(buggy 207402/6dace84d)、`/tmp/cc2fix.ce`(fixed 207558/cefa346a)
