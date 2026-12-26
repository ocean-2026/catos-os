# v2.96 cc 路线重排：北极星「独立编译 Chrome/Chromium」差距评估与阶段路线

- 日期：2026-12-26
- 工作树：`/home/user/wt/cc-chrome`（独立 worktree，分支 `exp/cc-chrome`，基线 `15678ed7` = v2.95.0；本批提交为该分支 HEAD，未 push main）
- 基线：`origin/main` 对齐点 `15678ed7`；**未改** `/home/user/wt/integ`（父代理 v2.96 agent bridge 独占）
- 证据目录：`artifacts/review/v296-cc-chrome/`
- 事实边界：**本轮没有、也不能宣称 cc 已能编译 Chrome / Chromium / Blink**。本报告只交付：现状实测、差距清单、解除自举预算约束后的阶段路线、一个可运行的最小验收样例。

> 参考材料：本 worktree 内另有一份外部克隆的参考浏览器源码 `artifacts/review/_northstar_src/northstar/`
> （GPL-3.0，C 写的极简浏览器，自有 HTML/CSS/布局引擎，无 Blink/WebKit/Gecko）。它只作为
> 「现实中段目标」的尺度参照，**不进入本分支 commit**。

---

## 0. 一句话结论

CatOS cc 当前是一个 **freestanding C 子集编译器**：i386 32 位、单翻译单元、扁平 CE 镜像、经 vsyscall 表访问运行时；
宿主侧一致性套件 401/401 通过，宿主版 cc 可以完整解析自身源码。它与「编译 Chromium」之间隔着
**64 位代码模型、多 TU 链接、C++ 前端、libc/libc++、标准头文件、宿主构建工具链、GB 级内存/磁盘预算**
整条链路。合理路线是把北极星拆成三级锚点：**P1 真实通用 C + 标准头 → P2 完整 C 语言面 / ABI / 诊断优化 → P3 C++ 子集前端**；
中段现实目标是编译一个 Northstar 级别的 C 极简浏览器，而不是一上来对齐 Chromium。

---

## 1. 北极星目标范围：二选一

### 1.1 候选 A：完整 Chromium 构建（`chrome` / `content` / Blink 全量）

官方构建要求（来源：chromium.googlesource.com Linux/Windows build instructions、`compiler/BUILD.gn`）：

- 架构：x86-64（32 位 Windows 旧路径已基本退出；64 位为默认）。
- 内存：≥ 8 GiB，推荐 16 GiB+；链接阶段 OOM 是常见失败点，需 `is_debug=false`、`symbol_level=0`。
- 磁盘：≥ 100 GiB（精简口径 35 GiB + 1.5M inode）；源码 + 目标文件 + ThinLTO 缓存。
- 语言/标准：C++20 基线（`/std:c++20` / `-std=c++20`），C++23 可选；C 侧 `-std=c23`。
- 工具链：clang 为官方唯一受支持编译器；**libc++ 是唯一受支持 STL**；GN 生成 + Ninja 执行；Python 3.9+（CI 用 3.11）。
- 宿主生成代码：大量模板、宏、Python/perl 预处理、bison/yacc 类生成步骤，构建机与目标机分离。

与 CatOS 现状的硬冲突（详见 §3）：

| 维度 | Chromium | CatOS cc 现状 | 冲突 |
|---|---|---|---|
| 位宽 | 64 位 | i386 32 位，4 GiB 寻址上限 | 不可调和，须先有 64 位用户态/代码模型 |
| 镜像/堆 | 数百 MB~GB 级目标文件 | CE 镜像 ≤ 320 KiB，用户堆 2.75 MiB | 数量级差 ~10³ |
| 语言 | C++20 + 模板/异常/RTTI/STL | C 子集，无 C++ 前端 | 差整条前端 |
| 标准库 | libc++ + libc | 无 libc，仅 `cc_rt.h` 纯函数运行时 | 差整套库层 |
| 链接 | ld.lld / 节合并 / 符号 / 调试信息 | 单 TU 扁平镜像，无独立链接器 | 差链接层 |
| 构建 | GN/Ninja/Python/宿主生成 | cc 本身无构建系统对接 | 差构建层 |

**判定：完整 Chromium 不在 P1–P3 任何一阶段的交付边界内，只作为长期北极星锚点。**

### 1.2 候选 B：最小浏览器内核 / 壳（headless 最小子集 / 仅 Blink 核心 / 先用 cc 编译一个真实 C 浏览器内核程序）

中间参照：Northstar 参考源码（本 worktree 克隆，只读）实测尺度：

- 151 个 `.c` + 156 个 `.h`，合计约 **296 k 行**；C 语言档 `gnu2x/c2x/c11`（meson `c_std`）。
- 系统头使用频次（`src/` 内 `#include <...>`）：`string.h` 115、`math.h` 47、`stdlib.h` 29、`stdio.h` 16、`errno.h` 10、`unistd.h` 7、`stdint.h` 6、`time.h` 5、`pthread.h` 3、`signal.h` 1；其余为 glib/gobject/gio、cairo、pango、harfbuzz、fontconfig、sqlite3、libcurl、GTK4 等第三方栈。
- 即便剥离 GUI/媒体/字体依赖，纯 C 内核部分（HTML/CSS/解析/字符串/IO）依然需要：完整 C89/C99 语言面、`string/stdlib/stdio/errno/time` 头、多 TU 编译与链接、若干变长结构与动态分配。

**判定：选 B。** 但 B 内部再分两步：
- **B1（P1 锚点）**：cc 编译并运行「使用标准头的真实通用 C 程序」（本轮已落地最小样例，见 §4）。
- **B2（P3 锚点）**：cc 能吃下一个 Northstar 级别、剥离 glib/GTK/cairo 依赖的纯 C 文本浏览器内核；Blink/headless Chromium 子集列为更后的远期项。

理由：A 在 32 位 / 2.75 MiB 堆 / 无 C++ 前端的前提下没有可执行的最小改造路径；B 与现有 freestanding C 路线连续，每一步都能留下可运行证据。

---

## 2. cc 现状基线（本轮实测，基线 `15678ed7`）

### 2.1 工程位置与规模

| 文件 | 行数 | 作用 |
|---|---:|---|
| `kernel_v25/extapp/cc.c` | 5103 | 宿主/客态共用的 cc 编译器主体（词法、预处理、解析、codegen、CE 镜像打包） |
| `kernel_v25/extapp/cc_self.c` | 2322 | 自举变体（去掉宿主 only 构造，供 stage-1 cc 二次编译） |
| `include/cc_std/cc_rt.h` | 230 | freestanding 运行时：mem/str 函数、atoi、snprintf（%d/%u/%x/%c/%s/%%） |
| `include/cc_std/*.h` | 167 合计 | `stdint/stddef/stdarg/stdbool/limits/float/iso646/stdalign/stdnoreturn` 占位头 |

### 2.2 宿主一致性套件（无 QEMU、无 ISO）

命令：

```sh
cd /home/user/wt/cc-chrome
python3 tests/cc_conformance/run.py
```

结果（快照 `artifacts/review/v296-cc-chrome/baseline/results.md`）：

- 用例总数 **401**；PASS **401**；FAIL **0**。
- 覆盖类别：算术/提升、结构体成员、初始化、float/double、数组退化、指针、字符串字面量、类型声明、标准头、控制流、位运算、函数指针、多维数组、预处理器、有符号性、sizeof、const 语义、int64、变参、无符号、union、运行时、括号解引用左值、位域、宏注释、定宽类型。
- 其中 98 例带 `* exit: N`，经 `tests/ce_sim.py`（宿主 CE/x87 模拟器）运行并校验返回值与 x87 栈平衡。

### 2.3 宿主自举自解析

命令：`sh tests/cc_self_probe.sh`（把 `cc.c` 喂给宿主版 cc 做完整解析）

- 本轮宿主自解析：`probe_rc=0`，完整解析通过（日志 `baseline/selfparse.log`）。
- 上一记录的两阶段固定点（cc2 ≡ cc3，259 349 B，md5/sha256 一致，verdict PASS）见
  `artifacts/cc-bootstrap/v295-host/host-fixedpoint.txt`；本轮未在 QEMU 内重跑两阶段。
- 注意：本 worktree 工作树里另有一份**不属于本分支**的并行 cc.c cast 解析小补丁
  （`gen_postfix` 的 long/short/signed 类型词），见 §8 与 handoff；本 commit 不收录它，
  报告中编译器能力以基线 `15678ed7` 源码为准。

### 2.4 cc 已确认支持的语言/运行时面（据源码 + 用例实测）

- **类型**：`int/char/void/short/long/long long/float/double/unsigned/signed`，指针，1–3 维数组，`typedef`，`struct/union/enum`，位域，const（接受但只读不强制，见 §3 缺口 G-Const）。
- **声明**：全局常量初始化、局部变量、字符串字面量、静态局部/全局、函数指针声明与赋值、结构体按值传参/返回/赋值（sret 隐藏槽）。
- **语句**：`if/else`、`while`、`for`、`do/while`、`break/continue`、`return`、`switch/case/default`、`goto` 与标号。
- **表达式**：全套赋值/算术/位/比较/逻辑/三元、一元 `- ! ~ * &`、取下标、解引用、函数调用、`sizeof`、cast、字符串/字符字面量转义。
- **预处理器**：对象式/函数式宏、`#include`（双引号 / `<>`、包含守卫、深度上限）、`#ifdef/#ifndef/#if/#elif/#else/#endif`、宏串化 `#`、token pasting `##`。
- **运行时接口**：经 `api-><name>(...)` 直调 vsyscall 表槽位（write/putc/print_int/print_hex/alloc/free/file_read/file_write 等）；`cc_rt.h` 提供 mem/str/atoi/snprintf。
- **目标 ABI**：i386 cdecl，栈帧 EBP 基址，返回值 EAX（结构体 sret 隐式首参），x87 浮点。

### 2.5 cc 运行时模型约束（影响后续所有设计）

- 镜像：CE01 头 + 扁平 body，加载于 `0x02000000`；`CE_MAX_IMAGE = 320 KiB`，`CE_MAX_BSS = 256 KiB`（`kernel_v25/include/ce.h`）。
- 用户堆：`USER_HEAP_MAX = 2.75 MiB`（`kernel_v25/include/paging.h`），mmap 溢出区在 PDE10。
- 单翻译单元：无独立目标文件、无全局符号表链接、无节/重定位合并；编译器工作集在源码内有固定池上限（`OB_MAX/SRC_MAX/TOK/SYM/STRUCT/...`，见 `cc.c` 头部枚举）。
- 32 位：无 PAE，物理寻址上限 4 GiB；64 位用户态/代码模型在 cc 侧尚未开始。

---

## 3. 差距逐项清单（Chromium 构建链 × CatOS cc 现状）

> 分级：🔴 阻断级（不补就无法谈下一目标）；🟠 显著缺口；🟡 体验/完善项。

### 3.1 C++ 标准与前端

| 维度 | Chromium 要求 | 现状 | 级别 | 说明 |
|---|---|---|---|---|
| 语言标准 | C++20（C++23 可选） | 仅 C 子集 | 🔴 | cc 无语法层区分 C/C++，无类/继承/访问控制/重载/名字空间/名字查找/重载决议。 |
| 模板 |  heavy use（STL、containers、trait） | 无模板机制 | 🔴 | 最近的近似是函数式宏 + 代码克隆；非真正模板实例化。 |
| 异常 | （Chromium 部分组件禁用异常，但库/STL 预期其存在） | 无 `try/throw/catch`，无栈展开 | 🔴 | 远期方案：P3 先做「禁用异常」子集，类似 Chromium 的 `-fno-exceptions` 口径。 |
| RTTI | 库层预期 typeid/dynamic_cast | 无 | 🟠 | P3 子集先不产出 RTTI。 |
| RAII / 析构 | 广泛使用 | 无对象生命周期概念 | 🔴 | 结构体是裸聚合，无析构回调。 |
| STL | libc++ 唯一受支持 | 无 STL，无模板容器 | 🔴 | 字符串/向量/哈希需以后续库层提供，而非 cc 前端内建。 |

### 3.2 C 语言剩余缺口（相对通用 C 程序 / Northstar 内核）

| 维度 | 现状 | 级别 | 证据 / 备注 |
|---|---|---|---|
| 标准头文件 | 仅 freestanding 占位（§2.1）；**缺 `stdio.h/stdlib.h/string.h/math.h/errno.h/time.h/unistd.h/signal.h/pthread.h`** | 🔴 | Northstar 内核最高频就是 string/stdlib/stdio。 |
| 变参槽对齐 | `%s`（指针槽）之后的局部 int 实参 va_arg 错位 | 🟠 | 本轮 scratch 实测，见 §5 G-VA-1。 |
| 条件编译宏污染 | 跳过分支内 `#define` 仍注册进宏表 | 🟠 | 本轮 scratch 实测，见 §5 G-PP-1。 |
| 数组元素函数指针调用 | `fa[0](x,y)` 未打通（下标链结束后不回查尾随 `(`） | 🟠 | 继承自 B5-gaps p32，见 §5 G-FP-1。 |
| const 只读 | const 修饰被接受但不做只读检查 | 🟡 | `stddef.h` 头注释已注明；指针穿透写 const 不报错。 |
| 定宽 64 位别名 | `stdint.h` 未定义 `int64_t/uint64_t/intptr_t` | 🟡 | 头内留注释；编译器侧 long long 已部分支持。 |
| 诊断质量 | 错误停在首条 `cc:` 行，无列号/修复建议；无 warning 级别 | 🟡 | 影响写真实大型 C 程序的效率。 |
| 优化 | 栈机直出，无常量折叠/公用子表达式/死码删除/寄存器分配 | 🟠 | 当前 codegen 每表达式留 EAX，二目运算压 ECX；真实程序体积/速度都吃亏。 |
| 64 位类型 ABI | long long 运算/传参/回读部分落地 | 🟡 | 用例 015–019 在套件内，边界仍需扩。 |
| 对齐 / 位域 | 位域可读可写 | 🟡 | 跨编译器布局兼容性未对齐全标准。 |

### 3.3 libc / libc++ / 运行时库

| 维度 | 现状 | 级别 |
|---|---|---|
| 堆抽象 | 经 `api->alloc/free`；cc_rt 不持有通用 malloc/realloc 语义 | 🔴 |
| 字符串族 | `cc_rt.h` 有 memcpy/memset/memmove/memcmp/strlen/strcmp/strncmp/strcpy/strncpy/strchr/strrchr/strstr/atoi；**缺 strcat/strncat/strncpy 全语义/strdup/memchr 等** | 🟠 |
| IO 族 | 无 FILE*、无 printf/scanf 族；snprintf 仅 `%d/%u/%x/%c/%s/%%`，无 `%p/%f/%ld/精度/宽度` | 🔴 |
| 数学库 | 无 math.h（sin/cos/sqrt/abs/浮点比较） | 🟠 |
| errno / 信号 / 时间 / 线程 | 无对应头与语义 | 🔴（对浏览器内核） |
| libc++ | 不存在 | 🔴 |

### 3.4 链接器 / 目标文件 / 重定位

| 维度 | 现状 | 级别 |
|---|---|---|
| 多 TU | 不支持；一个源文件 = 一个镜像 | 🔴 |
| 符号解析 | 无全局导出/导入符号表；调用 site 在编译末打补丁 | 🔴 |
| 目标文件格式 | 不产出 ELF/COFF；产出 CE01 扁平镜像 | 🟠 |
| 重定位 | 仅 code→data、call rel32、函数地址、api 槽、data→data 几类内建重定位 | 🟠 |
| 调试信息 / 节合并 / 字符串去重 | 无 | 🟡 |
| 链接脚本 / 段布局 | 固定 code→data→api 槽尾布局 | 🟡 |

### 3.5 构建工具链 / 宿主生成代码

| 维度 | Chromium | 现状 | 级别 |
|---|---|---|---|
| 构建系统 | GN 生成 + Ninja | cc 侧无对应；宿主侧 `build_ce.sh` 走 gcc/ld/objcopy/python 打包 | 🔴（远期） |
| 宿主生成代码 | Python/perl/模板/语法生成器在构建期产出 C 代码 | cc 无构建期概念 | 🟠 |
| 编译器前端 | clang 官方 | cc 自研 | — |
| 语言/库探测 | pkg-config / sysroot | 无 | 🟡 |

### 3.6 位宽 / 内存 / 磁盘 / 寻址

| 维度 | Chromium | CatOS 现状 | 级别 |
|---|---|---|---|
| 位宽 | x86-64 默认 | i386 32 位 | 🔴 |
| 物理寻址 | 64 位地址空间 | 32 位 PSE、无 PAE，上限 4 GiB | 🔴 |
| 编译期内存 | 8–16 GiB 编译机 | cc 工作集在 2.75 MiB 用户堆 + 静态池内 | 🔴 |
| 镜像/运行体积 | 目标文件数百 MB 级 | 镜像 ≤ 320 KiB、BSS ≤ 256 KiB | 🔴 |
| 磁盘 | 35–100 GiB | 小磁盘 / FAT 类 | 🟠 |

> 说明：这些数量级差距不代表「要把 cc 塞进 2.75 MiB 去编 Chromium」；而是要在路线上**先解除**当前把编译器池大小当硬约束的做法（见 §6），并在后续阶段重估目标机的内存/磁盘预算。

---

## 4. 本轮已落地的最小可运行证据（P1 样例 A）

### 4.1 样例与运行方式

- 源码：`artifacts/review/v296-cc-chrome/probe/src/probe_p1.c`
- 宿主 cc：`artifacts/review/v296-cc-chrome/probe/cc_host`（由 `gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c kernel_v25/extapp/cc.c` 构建）
-  staged 输入：`artifacts/review/v296-cc-chrome/probe/stage/INPUT.DAT`（内容 `seed`，4 B）
- 复现命令：

```sh
cd /home/user/wt/cc-chrome
# 1) 构建宿主 cc
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include \
    tests/host_shim.c kernel_v25/extapp/cc.c \
    -Wl,--allow-multiple-definition \
    -o artifacts/review/v296-cc-chrome/probe/cc_host
# 2) 编译样例
./artifacts/review/v296-cc-chrome/probe/cc_host \
    artifacts/review/v296-cc-chrome/probe/src/probe_p1.c \
    artifacts/review/v296-cc-chrome/probe/out/probe_p1.ce
# 3) 模拟器运行（stage 输入 + dump 产物）
python3 tests/ce_sim.py artifacts/review/v296-cc-chrome/probe/out/probe_p1.ce \
    --file artifacts/review/v296-cc-chrome/probe/stage/INPUT.DAT INPUT.DAT \
    --dump-dir artifacts/review/v296-cc-chrome/probe/out
```

### 4.2 实测结果（日志在 `probe/out/compile.log`、`probe/out/sim.log`）

- 编译：源码 3 010 B / 2 275 tokens；**code 8 211 B / data 202 B / 镜像 8 437 B**；退出码 0。
- 运行：`steps=5759`，**rc=89**（sum 62 + best 27，与手算一致）。
- 控制台输出：`probe_p1: sum=62 best=27`。
- 产物 `RESULT.DAT`：**14 B**，内容 `sum=62 best=27`（`probe/out/RESULT.DAT`）。

### 4.3 样例覆盖的验收点

- 标准头：`#include <stdint.h>`、`<stddef.h>`、`"cc_rt.h"`（内部引 `<stdarg.h>`）。
- 条件编译：`#define P1_MODE 1` + `#if/#else/#endif` 选择编译哪一个比较函数。
- 结构体：全局 `struct record { int id; int score; char name[12]; }` 数组，成员赋值。
- 循环 / 分支 / 三元 / 比较 / 指针算术：`for` 遍历表，累加 + 取极值。
- 函数指针：单槽 `int (*fp)(int,int)`，从函数名赋值后间接调用。
- 运行时：`rt_strcpy/rt_strcmp/rt_strlen/rt_atoi/rt_snprintf`。
- 文件 I/O：`api->file_read` 读 staged 输入、`api->file_write` 落盘产物、`api->write` 控制台跟踪。

### 4.4 样例刻意避开的已知缺口

为保证 P1 验收样例干净通过，源码没有使用：条件分支内定义、后被字符串展开的宏（G-PP-1）；`%s` 后接局部 int 的变参格式（G-VA-1）；数组元素函数指针调用（G-FP-1）。这些在 §5 留了 scratch 探针与下一步修法。

---

## 5. 本轮新定位 / 复核的 cc 缺口（scratch 证据）

探针目录：`artifacts/review/v296-cc-chrome/probe/scratch/`。

### G-PP-1 🟠 跳过条件分支内的 `#define` 仍污染宏表

- 现象：`#if M == 1` 取真分支，但 `#else` 分支里的 `#define L "min"` 仍然覆盖了真分支的 `#define L "max"`。
- 探针：`probe_if5.c`（`M=1`，比较 `L` 展开值）；ce_sim 返回 **2**（落到 `"min"` 分支判定），预期应为 1（`"max"`）。
- 根因位置：`kernel_v25/extapp/cc.c` `pp_process()` 的 `#define` 分支（约 1275 行起）**没有**像 `#include`（1241 行，`if (!pp_cond_skip())`）那样先判条件跳过；跳过判定只在正文行 1353 行生效。`#undef` 分支同理。
- 修法：把 `#define` / `#undef` 指令也包进 `if (!pp_cond_skip())` 门控；过门后复跑 conformance 017 类预处理用例与本探针。
- 影响：真实 C 程序里常见 `#ifdef DEBUG #define LOG(...) ... #endif`，当前会误注册调试宏。

### G-VA-1 🟠 变参 `%s`（指针槽）后局部 int 实参槽位错位

- 现象：`rt_snprintf(out, 32, "%d %s %d", a, "bravo", d)` 中，`%s` 之后的 `d` 读出的是字符串指针/陈旧槽值（输出 `62 bravo 117571611`）；两个局部 int 的 `"%d %d"` 正常（`sum=62 best=27`）；全字面量用例 359 `"%d %s %x"` 通过。
- 探针：`probe_var.c` / `probe_var3.c` / `matrix.c` / `probe_atoi2.c`（对照）。
- 待定位：调用侧 `push_args()`（1958 行，右→左压栈，cdecl 顺序本身正确）与 callee 侧 `va_arg`  lowering（2387 行起，`step = asz`，指针类型步进）之间，指针槽与局部 int 槽的口径不一致；需在 ce_sim 里打槽位快照对齐。
- 修法方向：核对 `parse_type()` 对 `char*` 的 `asz/aptr` 取值与 `va_arg` 步进是否同为 4 B；确认调用侧字符串字面量实参压槽是否占 1 槽。
- 影响：浏览器内核里大量 `printf(fmt, str, n)` 类日志/格式化路径，必须修。

### G-FP-1 🟠 数组元素上的函数指针调用未打通

- 现象：`fa[0](1,2)` 中，下标链消费完后不回查尾随 `(`；裸名 `fp(...)` 与 `(*fp)(...)` 两条路径可用。
- 来源：`artifacts/cc-bootstrap/20261212-1735-budget-gaps/B5-gaps.md` p32；本轮 conformance 032 仅声明通过、未回读元素调用。
- 落点：`gen_postfix` / `gen_lvalue`（cc.c，旧行号 1336/1260–1309/1566–1573）；复用已有 `push_args()` + `FF D0 call eax` 发射。
- 修法：lvalue 链结束后补「元素类型为函数指针/裸指针」的尾随 `(` 判定与间接调用；不得改写裸名/解引用既有路径。

### 其他已记录的完善项

- G-Const 🟡：const 只读不强制（见 `include/cc_std/stddef.h` 注释）。
- G-Int64Alias 🟡：`stdint.h` 64 位定宽别名未定义。
- G-Diag 🟡：无列号、无 warning、无修复建议。
- G-Opt 🟠：无折叠/CSE/死码/寄存器分配。

---

## 6. 重排后的 cc 路线（解除「自举固定点 / 自举代码池大小」唯一硬约束）

> 旧路线以「cc 能否在 2.75 MiB 堆 / 320 KiB 镜像内二次编译自身」作为主要闸门，导致每步改动先算 code/token 预算（见 `20261212-1735-budget-gaps/B3-budget.md`）。新路线把自举固定点降级为**回归门禁之一**，而不是架构设计的硬约束；编译器能力、标准头、ABI、诊断优先于池大小。池预算只在「落到客态镜像前」做一次复核，不再逐刀卡代码字节数。

### P1：真实通用 C 程序 + 标准头文件（ freestanding → hosted 雏形）

目标：cc 能编译并在 ce_sim / 客态跑通使用常见标准头的真实 C 程序，语言面覆盖日常命令行/文本处理程序。

**P1-验收样例 A（已通过）**：`probe_p1.c`，见 §4。rc=89，产物 14 B。

**P1-验收样例 B（待落地：标准头最小映射）**
- 新增 `include/cc_std/string.h`、`stdlib.h`、`stdio.h` 最小占位，把调用映射到现有 api 表 / `cc_rt.h`：
  - `string.h`：补 `strcat/strncat/strdup/memchr` 与现有族的完整语义；
  - `stdlib.h`：`malloc/free/realloc/calloc` 经 `api->alloc` 语义对齐，`atoi/abort` 占位；
  - `stdio.h`：最小 `puts/putchar/printf` 子集（`%d/%s/%c/%x`），IO 经 `api->write`。
- 源文件：`probe/src/probe_std.c`（拟）：一个用 `string.h` 拼接、`stdlib.h` 分配、`stdio.h` 输出的小过滤器。
- 期望：宿主 cc 编译退出码 0；ce_sim 返回预期码；stdout/产物字节与手算一致。
- 运行方式：同 §4.1 三条命令，换源文件与 staged 输入。

**P1-验收样例 C（待落地：条件编译 + 宏干净）**
- 先修 G-PP-1；样例在真假两分支各定义不同宏，程序展开后必须取真分支宏。
- 期望：`probe_if5.c` 类探针返回 1（`"max"`）而非 2。

**P1 门禁**：conformance 套件保持全绿；新增样例进 `tests/cc_conformance/cases/` 并带 `* exit: N` 断言；宿主自解析 `cc.c` 仍通过。

### P2：更多 C 语言特性 / ABI / 优化 / 错误报告

目标：补齐通用 C 程序会踩到的语言面与 ABI 细节，让 cc 编出的目标在体积和正确性上可接受。

**P2-验收样例（逐项，均给源文件 + 期望 + 运行方式）**
1. **数组元素函数指针调用**（修 G-FP-1）：`int (*fa[2])(int,int); fa[0]=add; return fa[0](2,3);` 期望返回 5；ce_sim 跑通。
2. **变参槽对齐**（修 G-VA-1）：`"%d %s %d"` 局部 int 末参读出正确值；补 `%ld/%p/%f` 与精度宽度到 `rt_vsnprintf`。
3. **多块动态数组 / 变长局部**：`probe_alloc.c`：循环 `malloc` 若干记录、回填、遍历释放，返回计数；ce_sim 堆模型不泄漏。
4. **64 位定宽 ABI**：补 `int64_t/uint64_t`，加减乘除/比较/传参/回读写对；用例对照现有 015–019。
5. **诊断质量**：错误带行号+列号+令牌；新增 `--E`（仅预处理）/ `--S`（仅汇编文本）调试出口；负向用例干净拒绝。
6. **基础优化**：常量折叠、局部只读常量、死码删除；对同一样例前后镜像字节数对比记录（不要求 -O2 级别）。
7. **const 强制 / 类型检查**：const 变量穿透写报错；隐式窄化给 warning。

**P2 门禁**：每个样例进 conformance；ce_sim 栈平衡与返回值断言；宿主 cc 解析自身不回退。

### P3：C++ 前端 / 后端子集规划（先易后难，不做异常/RTTI）

目标：在不引入完整 C++ 前端的前提下，用 C 后端表达浏览器内核所需的少量 C++ 抽象。**异常、RTTI、虚多重继承、模板特化、异常安全 RAII 明确不在 P3 范围。**

**P3 子项与可验收样例**
1. **结构体 + 函数指针表 = 类/虚函数的近似**：C 侧 `struct { int (*draw)(void*); int (*free)(void*); }` + 构造函数式初始化；样例实现两个多态「节点」类型，经表调用。期望：cc 编译跑通，返回分派结果。
2. **名字空间 = 名字前缀 mangling**：链接期把 `ns::foo` 规约为 `ns_foo` 符号；先做单命名空间。
3. **模板子集 = 宏克隆**：对「容器/对」这类单参数模板，用函数式宏 + 实例化清单克隆出具体类型；先不支持偏特化/友元。
4. **C++ 词法准备**：解析 `::`、`.hpp` 后缀、`//` 注释（已有）、引用形参（近似指针 + 解引用语法糖）。
5. **评估是否引入真实 C++ 前端**：到 P3 末复核——是继续自研前端子集，还是把 clang/llvm 后端作为目标机后端（对照 `/home/user/wt/clang` 既有评估），由那时的代码规模与预算决定。

**P3 门禁**：C 套件不回退；每个 C++ 子集样例有等价 C 版本对照输出；明确记录「哪些 C++ 特性仍拒绝」。

### 阶段路线图（北极星对齐）

| 阶段 | 锚点 | 典型产物 | 不做什么 |
|---|---|---|---|
| P1 | 真实通用 C + 标准头 | 可编译小型过滤器/文本处理程序；stdio/stdlib/string 最小映射 | 不碰 C++、不碰多 TU、不碰优化 |
| P2 | 完整 C 语言面 + ABI + 诊断/优化 | 浏览器内核可吃到的 C 语言子集；变参/64 位/动态分配打通 | 不做模板/异常/RTTI |
| P3 | C++ 子集前端 | 类表/命名空间/模板克隆；决定后端路线 | 不上完整 STL、不禁用异常外的栈展开 |
| 远期 | Northstar 级 C 极简内核 → Blink/headless 子集 → 完整 Chromium | 多 TU 链接、libc/libc++、64 位用户态、构建系统对接 | 远期项，不在本批交付承诺 |

---

## 7. 在 CatOS 上独立编译 Chrome 的最小改造清单（远期前置，不承诺本批完成）

1. **64 位用户态与代码模型**：cc 后端产出 x86-64（至少 userspace 64 位）；当前 i386 codegen、32 位 ABI、4 GiB 寻址都需重做。
2. **多 TU 链接器**：目标文件 / 全局符号表 / 节与重定位 / 链接脚本；支持外部符号引用与静态库归档。
3. **标准库层**：libc 等价物（IO/串/堆/时间/errno/信号），再往上 libc++ 或等价 STL。
4. **标准头全量**：stdio/stdlib/string/math/errno/time/unistd/pthread/signal 等。
5. **构建对接**：cc 能被外部构建系统驱动（多文件、依赖追踪、命令行开关）；宿主生成代码与目标编译解耦。
6. **内存/磁盘预算重估**：编译机与目标机的 RAM、磁盘、镜像上限需要按目标量级重新核定；当前 2.75 MiB 堆 / 320 KiB 镜像只够 freestanding 小程序。
7. **调试信息与可观测性**：符号表、行号、基础调试信息，支撑大型程序排错。
8. **后端选型决策点**：自研 codegen 到 P2 末的实际质量，决定 P3/远期是继续自研还是接入成熟后端。

---

## 8. 未完成项 / 阻塞点 / 下一步命令

### 本轮未完成（明确记录，不留模糊）
- 未在 QEMU 客态跑 cc 与样例；证据全部为宿主 gcc + `ce_sim.py` 模拟器链。两阶段自举固定点未在 guest 重跑。
- 未新增任何标准头文件；`stdio/stdlib/string` 仍是缺口（§3.2/3.3）。
- G-PP-1 / G-VA-1 / G-FP-1 仅定位与留探针，**未修**。
- 未改动 `cc.c` / `cc_self.c` / 内核 build 脚本；本轮为纯评估 + 证据落地。

### 下一步建议命令（接手即可跑）
```sh
# 复现基线
cd /home/user/wt/cc-chrome
python3 tests/cc_conformance/run.py
sh tests/cc_self_probe.sh

# P1-B 探针（待建）
./artifacts/review/v296-cc-chrome/probe/cc_host \
    artifacts/review/v296-cc-chrome/probe/src/probe_std.c \
    artifacts/review/v296-cc-chrome/probe/out/probe_std.ce
python3 tests/ce_sim.py artifacts/review/v296-cc-chrome/probe/out/probe_std.ce \
    --dump-dir artifacts/review/v296-cc-chrome/probe/out
```

### QEMU 使用约束（本批遵守）
- 本轮未起 QEMU；客态复验时须先 `tools/qemu_lease.sh acquire <owner> <min>`，结束 `release <owner>`。
- QEMU 二进制：`/home/user/qemu-root/usr/bin/qemu-system-i386`，`export PATH=/home/user/bin:$PATH`。

### 是否需要父代理在 build.sh 做集成改动
- **本轮不需要**。本分支未改编译器/内核/打包脚本，无 `kernel_v25/build.sh` 精确行号改动待集成。
- P1-B 落地新头文件后，如需把新 `.h` 纳入种子清单 / 内置 app 列表，再由父代理在 build 脚本对应文件清单处加项（届时给出行号与文件名）。

---

## 9. 证据文件索引

| 路径 | 内容 |
|---|---|
| `artifacts/review/v296-cc-chrome/gap-report.md` | 本报告 |
| `artifacts/review/v296-cc-chrome/handoff-cc.md` | 交接说明 |
| `artifacts/review/v296-cc-chrome/baseline/results.md` | 401/401 conformance 快照 |
| `artifacts/review/v296-cc-chrome/probe/src/probe_p1.c` | P1 验收样例 A 源码 |
| `artifacts/review/v296-cc-chrome/probe/stage/INPUT.DAT` | 样例 staged 输入（4 B，`seed`） |
| `artifacts/review/v296-cc-chrome/probe/out/compile.log` | 编译日志（code/data/镜像字节数） |
| `artifacts/review/v296-cc-chrome/probe/out/sim.log` | 模拟器运行日志（steps/rc） |
| `artifacts/review/v296-cc-chrome/probe/out/probe_p1.ce` | 编译产物镜像（8 437 B） |
| `artifacts/review/v296-cc-chrome/probe/out/RESULT.DAT` | 样例写出的产物（14 B） |
| `artifacts/review/v296-cc-chrome/probe/scratch/` | G-PP-1 / G-VA-1 / G-FP-1 对照探针 |
| `artifacts/review/v296-cc-chrome/scripts/` | 可复现脚本（见 §4.1） |
