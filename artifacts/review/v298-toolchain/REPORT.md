# v298-toolchain — cc3 遗留 minor/nit 收口 + glib-lite/标准头缺口（两批续做）

- 工作树：`/home/user/wt/toolchain`，分支 `feat/v298-toolchain`，基线 main `de74326d`；第一批提交 `01df2259`（conformance 440/440）。
- 范围：`kernel_v25/extapp/cc.c`、`tests/cc_conformance/**`、`include/cc_std/**`、`tests/cc_std/**`、本报告目录。
- 红线：不起 QEMU、不跑全量门禁 / install-boot、不 push、不合 main；未改 `include/ce_abi.h`、未增删 syscall 槽位、未抬高任何 MAX 上限、未碰并行线避让文件（task.c / vma.c / paging.c / posix_proc.c / netstack / tls.c / browser.c / ahci.c / part.c）。
- 许可：glib-lite 与标准头均为 API 形状级自研最小实现，未复制上游 GLib / libc 源码。

## 0. 结论一览（第二批，2026-12-28）

| 检查 | 结果 |
|---|---|
| cc_conformance | **441 / 441 PASS，FAIL 0**（440 基线 + 新增 1 个诊断负例 441；只增不减） |
| bootstrap 固定点 | **PASS**：CC2 == CC3（size 281,574 B，md5/sha256/逐字节全一致） |
| Tier-0 | **PASS** rc=91 |
| 内核 + extapp 编译 clean | **PASS**：既有 47 条警告，**新增警告 0** |
| cc_std / glib-lite 自测 | **11/11 cases PASS；23/23 头独立解析 PASS** |

证据目录：`artifacts/review/v298-efficiency/fast_check/20261228-130356/`
（conformance.log / bootstrap.log / tier0.log / build.log / warnings-current.txt / warnings-new.txt）

第一批证据目录（2026-12-27）：`artifacts/review/v298-efficiency/fast_check/20261227-211319/`。

---

## 1. cc3 遗留条目逐条处置（M1–M5、N1–N3）

来源：`artifacts/review/v298-cc3/REVIEW.md` §5 Findings、`全部待办.md` §9。

| # | 处置 | 落点 | 说明 |
|---|---|---|---|
| **M1** 用例 438 数组元素串成员未回读 | **已做（第一批）** | `438-global-struct-array-string.c`、`gen_cases.py` | 回读 `table[0].name[0]` / `table[1].name[1]`，退出码 10 → 13，rc=13 PASS。 |
| **M2** goto 标签名 / typedef 别名名未随标识符放宽 | **已做（第一批）** | `cc.c` `alias_t.name`、`g_lbl_name` 平面缓冲、`add_alias`/`lbl_decl` | 标签 stride `24 → NAME_MAX(64)`，别名名 `TAG_MAX(32) → NAME_MAX(64)`；用例 440（52/55 字符）锁定。 |
| **M3** 错误路径未统一走 g_err 上报/守卫 | **部分已做（第二批）** | `cc.c` `pp_expand_body`、`glob_struct_fill` | ① 宏实参个数不符一处直接写 `g_err=1`+`g_msg`，改为走 `err_set`（保留首错守卫与 `g_err_ti` 快照）；② `glob_struct_fill` 入口补 `if (g_err) return;`，前一错误后不再搅动令牌流/数据池。其余前端错误分支已是「err_set + 立即 return + 循环 `!g_err` 守卫」既有风格，未做大范围错误恢复重构。 |
| **M4** 预算表未单列 `const_t`/`alias_t` 增量 | **已做（第一批）** | `cc.c` 头注释预算表 | 补登 const_t/alias_t/label 三行静态 BSS 口径，标注不占堆 arena。 |
| **M5** 二级指针 `Node **p` 的 `obj_st` 语义残留 | **已做（第一批）** | `cc.c` `gen_lvalue` | `mptr>=2` 时 `obj_st = -1`；单级指针行为不变。 |
| **N1** ≥64 字符标识符诊断 | **已做（第二批）** | `cc.c` `sym_new`/`add_alias`/`lbl_decl`；负例 `441-reject-identifier-too-long.c` | 标识符长度 `>= NAME_MAX(64)` 时 `err_set("identifier too long")`，随后仍按 63 截断注册（控制流不变，编译在收尾按 g_err 拒绝）。符号/typedef 别名/goto 标签三处注册点统一加守卫。负例 75 字符局部变量，runner 判定 compile-reject、诊断含 `identifier too long`，PASS。 |
| **N2** 结构体数组行主序/混用近似口径 | **已做（第一批，注释标注）** | `cc.c` 全局结构体数组分支 | 补 `APPROXIMATION` 注释，无逻辑变更。 |
| **N3** 全局初始器 short/float/double 宽度 | **部分已做（第二批）** | `cc.c` `gen_compound_literal`、`glob_struct_fill` 两处结构体成员落槽 | **写侧**：两处数据段结构体成员的标量落槽由「`msz!=1` 恒写 4 B」改为按 `msz` 宽度落字节（`msz>=2/3/4` 分级），short(2 B) 不再越界写下一成员槽位高 2 B。**读侧/浮点未做**：子集 codegen 无 16-bit 半字加载发射器（`e_ldzx/e_ldsx` 仅字节），ce_sim 也只解码 `0xB6/0xBE`；float/double 成员全局初始器沿用既有 FP 路径。本批按「类型宽度/字面量诊断层」收口，半字加载与浮点成员初始器见 §7.1 登记。 |

### 1.1 M2 之外仍未放宽的标识符口径（既有限制，未动）

- 预处理器宏名 `PP_NAME=32`；结构体标签 `stdef_t.tag` 仍 `TAG_MAX=32`。

---

## 2. 第二批逐文件 diff 摘要

### 2.1 `kernel_v25/extapp/cc.c`

1. **M3 错误路径统一**：`pp_expand_body` 宏实参个数不符分支 `g_err=1`/`sncpy(g_msg,…)` → `err_set("macro argument count mismatch")`；`glob_struct_fill` 入口加 g_err 守卫。
2. **N1 超长诊断**：`sym_new` / `add_alias` / `lbl_decl` 三处 `len >= NAME_MAX` 时 `err_set("identifier too long")`。
3. **N3 写侧宽度**：`gen_compound_literal` 与 `glob_struct_fill` 两处结构体成员标量落槽改按 `msz` 分级写字节（替换 `if (msz != 1)` 恒 4 B 写）。

未改：codegen 发射约定、重定位表、符号/成员/枚举缓冲、ABI、MAX 常量、`ce_abi.h`。

### 2.2 `include/cc_std/cc_glib.c`（glib-lite v2）

1. **`g_realloc` 真实搬迁**：新增有界静态指针→尺寸登记表（`GLIB_REG_MAX=128`）。`g_malloc` 登记尺寸；`g_free` 摘除；`g_realloc` 取旧块尺寸 `old`，分配新块后 `rt_memcpy` 复制 `min(old,n)` 字节，摘除并释放旧块，登记新块。旧指针失效后不得再解引用。
2. **`GHashTable` 墓碑回填**：`g_hash_find_slot` 记录首个删除位（tombstone）；插入时优先回填墓碑，不再为已删位重复分配新 `GHEntry`，消除删除-重插的条目泄漏。查表仍线性探针越过墓碑，语义不变。
3. `g_strndup` 改走 `g_malloc`，纳入同一登记表。

### 2.3 测试用例

- `tests/cc_conformance/gen_cases.py`：新增 `441-reject-identifier-too-long.c`（reject，诊断 `identifier too long`）。
- `tests/cc_std/cases/g_realloc_relocate.c`（新）：`g_malloc(8)` 写 `'a'` → `g_realloc(16)` 后回读 `p[0]=='a'`，锁住搬迁内容保留；`g_free` 收尾。
- `tests/cc_conformance/results.md`：runner 再生，441/441。

### 2.4 生成物（不入库为源码）

- `artifacts/review/v298-glib/out/**`、`artifacts/review/v296-cc-northstar/tier0/out/**`：runner 复跑再生的 `.ce/.log/.combined.c`/sim 日志。

---

## 3. 用例与计数

| 用例 | 类别 | 覆盖 | 期望 | 实测 |
|---|---|---|---:|---:|
| `438-…string.c`（改，第一批） | initializer | 数组元素 `char*` 槽位回读 | 13 | rc=13 PASS |
| `440-long-typedef-label-name.c`（第一批） | boundary | 52/55 字符 typedef/label 不截断 | 7 | rc=7 PASS |
| `441-reject-identifier-too-long.c`（新） | diagnostic | 75 字符局部变量名超长拒绝 | reject | compile-reject，诊断含 `identifier too long` PASS |
| `g_realloc_relocate.c`（新，cc_std） | glib_lite | realloc 搬迁内容保留、旧块释放 | 0 | rc=0 PASS |

- conformance：440 → **441**（新增 1 诊断负例，无删除）。
- cc_std：10 → **11** 例；独立头解析 **23**（ctype.h 第一批补入）。

---

## 4. 静态内存 / 堆预算变化

### 4.1 堆 arena（`USER_HEAP_MAX - 保留` = 2,878,400 B）

- 保留堆合计 **2,795,424 B**，口径未变；堆余量 **82,976 B（≈81.0 KiB）**，未抬高 `USER_HEAP_MAX` / 任何 MAX。

### 4.2 静态 BSS

| 项 | 增量 | 说明 |
|---|---:|---|
| glib 尺寸登记表 `128 × (ptr+guint)` | **1,024 B**（并入被编译的应用 BSS，不在 cc 编译器自身镜像） | 有界静态表，freestanding；超 128 个活块时新块不再登记，退化为旧的不搬迁行为 |
| cc.c 既有静态表 | 无新增 | N1/N3 均为分支/写宽判定，未新增大数组 |

- cc 编译器自身镜像：281,259 → **281,574 B**（分支注释/条件 + glib 登记表仅存在于被编译应用，不计入 cc 自身），固定点成立。

### 4.3 栈 / 递归 / 浮点

- 无新增大栈帧、无递归、无浮点运行时依赖、无 SSE/x87；glib 搬迁用 `rt_memcpy`（cc_rt 既有）。

---

## 5. 红线自查

| 红线 | 结论 | 依据 |
|---|---|---|
| CE ABI append-only | 合规 | 未改 `include/ce_abi.h`、未增删 syscall 槽位；`git diff` 无 `src/`、`ce_abi` 文件 |
| freestanding 无 libc | 合规 | 未引入 libc 调用；glib 登记表/搬迁全在子集内；无递归、无浮点运行时、无 SSE/x87 |
| 无 GPL 代码 | 合规 | 未复制上游 GLib/libc/Northstar 源码 |
| 不抬高无关 MAX 上限 | 合规 | 各 `*_MAX` 均未改；glib 登记表上限 128 为新增有界表，不触碰 cc 既有上限 |
| conformance 不回归 | 合规 | 441/441 PASS，新增用例计入总数 |
| 并行线避让 | 合规 | 未改 task.c / vma.c / paging.c / posix_proc.c / netstack / tls.c / browser.c / ahci.c / part.c |
| 不起 QEMU | 合规 | 仅宿主侧 fast_check；无 install-boot / 全量门禁 |

---

## 6. 快验结果与证据

命令：`sh tools/fast_check.sh`（宿主，无 QEMU）。

| # | 门 | 判决 | 证据 |
|---|---|---|---|
| 1 | conformance | GREEN | `441 PASS / 0 FAIL`；`results.md` 总数 441、PASS 441、FAIL 0 |
| 2 | bootstrap --host | GREEN | CC2 == CC3，size 281,574 B，md5 `7888fb4c66cef26b0007d9961dbd1f7b`，sha256 `dcd79a21db846f6619df760df2b5e828d7b7d51d25da7ef28f031c5a4d63e8c7` |
| 3 | Tier-0 | GREEN | `TIER0 PASS: rc=91` |
| 4 | 编译 clean | GREEN | 既有警告 47，`warnings-new.txt` **0 条新增** |

- 补充自测：`sh tests/cc_std/run_std_tests.sh` → `cases: PASS=11 FAIL=0 ; headers parsed: PASS=23 FAIL=0`。

---

## 7. 未闭环 / 遗留项

### 7.1 本轮后置（cc 前端 / codegen / 布局）

1. **N3 读侧半字加载**：子集 codegen 无 16-bit 半字加载发射器，ce_sim 未解码 `0xB7/0xBF`（movzx/movsx word）；`short` 结构体成员按 32-bit 槽读取会读到邻位垃圾。补半字加载需同时改 cc 发射器 + ce_sim 解码，本批按诊断层收口，未做。
2. **N3 浮点成员全局初始器**：float/double 结构体成员在数据段花括号填充实未走 FP 位宽；沿用既有 FP 路径，未扩。
3. **N3 全局标量单对象**：非数组的全局 `short` 标量落槽仍恒写 4 B（槽位自身不邻接成员，越界风险低于结构体成员，登记后续）。
4. **M3 剩余错误恢复**：除宏实参与 `glob_struct_fill` 外，其余前端错误路径的令牌流/堆水位残留属错误恢复重构，本轮未统一重写；现有 g_err 中止语义下不产坏镜像。
5. **M5 限制**：`Node **` 及更深指针链成员穿透子集内不支持；`obj_st` 已清 -1，真正二级链待语言面。
6. 预处理器宏名 `PP_NAME=32`、结构体标签 `TAG_MAX=32` 仍旧限。

### 7.2 glib-lite / 标准头

- `GHashTable` 仍固定 16 桶，无扩容/水位收缩；删除位现已可回填复用（第二批修复），但桶表不增长。
- glib 尺寸登记表上限 128；超出后退化为不搬迁（见 §4.2）。
- Unicode 分类仅 ASCII；非 ASCII 码位返回 0。
- 别名表注册口径近满（数组上限 `TALIAS_MAX=64`）；`gsize/gssize/guchar/gchar` 以对象宏代替 typedef。
- 未映射标准头（当前 lifted 样例未引用，按需再补）：`inttypes.h` / `locale.h` / `stdatomic.h` 等；POSIX/平台头属 B3 层，不在本线。
- netutil / encoding / config / css_calc 所需 glib API（文件/URI/路径/锁/错误传播层）仍待更大一层镜像，见 `artifacts/review/v298-northstar/REPORT.md` §4–§7。

### 7.3 未触碰的 legacy 副本

- `kernel_v25/extapp/cc_self.c`：自托管 legacy 子集变体，构建与 bootstrap 均以 `cc.c` 为准；未同步本批改动。
