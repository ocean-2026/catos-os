# v298-glib — cc/Northstar C 运行环境层（glib-lite v2 + 标准头补全）

- 工作树：`/home/user/wt/glib`，分支 `feat/v298-glib`，基线 `c532dcb6`
- 范围：`include/cc_std/**`、`tests/cc_std/**`、`artifacts/review/v298-glib/**`
- 未触碰：内核 `src/`、`build.sh`、QEMU、`push`；`kernel_v25/extapp/cc.c` 的语法/解析逻辑**零改动**（仅在本机临时加过诊断打印，已还原，`git diff` 为空）。
- 许可：GLib 本体为 LGPL，本层只按 API 形状自研最小语义，**未复制上游源码**；各文件头均注明 "API-compatible minimal reimplementation, no upstream code"。

## 1. 交付清单

### 1.1 新增标准头（`include/cc_std/`）

| 头文件 | 提供的最小 API / 类型 | 备注 |
|---|---|---|
| `math.h` | `fabs / floor / ceil / sqrt / fmin / fmax / round`（static 双精度桩）、`HUGE_VAL`（枚举=0）、`M_PI` | 无真实 libm；除法/幂运算未提供 |
| `errno.h` | 枚举 `ENOENT/EACCES/ENOMEM/EIO/EINVAL/ERANGE`，全局 `int errno` | 错误号取 Linux ABI 值 |
| `time.h` | `time / clock`（返回 0 桩）、`difftime` | `time_t/clock_t` 不注册别名，直接用 `int`（别名表已满，见 §4）；无 `struct tm` 及日历换算 |
| `unistd.h` | `read / write / close / lseek / getpid / sleep` 桩，`pid_t` 别名 | 真实 CE 文件访问走 `api->file_read/file_write` |
| `fcntl.h` | 枚举 `O_RDONLY/O_WRONLY/O_RDWR/O_CREAT/O_TRUNC/O_APPEND` | 用枚举而非对象宏（宏表 48 项上限） |
| `wchar.h` | `wcslen`；`wchar_t` 沿用 `<stddef.h>` 的 `int` 占位 | 无宽字符 I/O、无宽串运算 |
| `signal.h` | 枚举 `SIGINT/SIGABRT/SIGKILL/SIGTERM`、`raise` 桩 | `signal()` 未声明（处理器需函数指针形参，cc 语言面暂不支持，见 §3） |
| `glib/gstdio.h` | `g_open / g_close / g_unlink` 桩 | 经 `<glib/gstdio.h>` 路径包含 |

### 1.2 既有标准头补全

| 头文件 | 补齐内容 |
|---|---|
| `string.h` | 对象宏别名 `memchr/memrchr/strnlen/strspn/strcspn/strtok_r/strcasecmp/strncasecmp`，既有 `memcpy/memmove/memset/memcmp/strlen/strcmp/strncmp/strcpy/strncpy/strchr/strrchr/strstr/strtok` 保留 |
| `stdlib.h` | `abs/atof/strtod/strtol/exit/calloc`；`malloc/free/realloc`；`qsort/bsearch`（比较器以 `void *` 形参传入，函数内部转局部函数指针调用，规避 cc 不支持函数指针形参声明） |
| `stdio.h` | `FILE` 占位结构、全局 `stdin/stdout/stderr` 空桩；`snprintf/sprintf/vsnprintf` 别名；`puts/putchar/printf`；`fopen/fclose/fread/fwrite/fflush` 空桩 |
| `stddef.h` | `SIZE_MAX`；`NULL`、`ptrdiff_t/size_t/wchar_t` 保留 |
| `stdint.h` | 定宽 8/16/32 类型与极值；`intptr_t/uintptr_t` **未注册**（别名表已满，见 §4） |
| `limits.h` | `LONG_MIN/LONG_MAX/ULONG_MAX` |
| `cc_rt.h` | 新增运行时例程：`rt_memchr/rt_memrchr/rt_strnlen/rt_strspn/rt_strcspn/rt_strtok_r/rt_strcasecmp/rt_strncasecmp/rt_strtod`（既有 memcpy/memset/memmove/memcmp/strlen/strcmp/strncmp/strcpy/strncpy/strchr/strrchr/strstr/atoi/vsnprintf/snprintf 保留） |

### 1.3 glib-lite v2（`include/cc_std/glib.h` + `cc_glib.c` + `glib/gstdio.h`）

定义文件 `cc_glib.c` 由 runner 拼接进单 TU（cc 无链接器、预处理不能递归 include `.c`）；头文件只放类型/结构/原型/宏。

| 类别 | 提供 |
|---|---|
| 标量与宏 | `gint/guint/gunichar/gboolean/gpointer` 别名；`TRUE/FALSE`；`G_BEGIN_DECLS/G_END_DECLS`；`GUINT_TO_POINTER/GPOINTER_TO_UINT/GINT_TO_POINTER/GPOINTER_TO_INT`；`#include <stddef.h>` 暴露 `NULL/size_t` |
| 分配 | `g_malloc/g_free/g_realloc/g_strdup/g_strndup/g_snprintf` |
| ASCII 串 | `g_ascii_is_digit/is_alpha/is_space/tolower/toupper/strcasecmp/strncasecmp/strdown/strup`、`g_strcmp0` |
| 哈希基础 | `g_str_hash`（djb2 33 倍累加）、`g_str_equal` |
| `GError` | `g_error_new/g_error_free/g_set_error`（二次设置先 free 旧错误） |
| `GString` | `g_string_new/sized_new/append/append_len/append_c/truncate/free`（2 倍容量增长，堆上分配） |
| `GPtrArray` | `g_ptr_array_new/add/set_size/free`（起步容量 4，2 倍增长） |
| `GList` | `g_list_append/prepend/find/free`（双向链） |
| `GSList` | `g_slist_append/prepend/find/free`（单向链） |
| `GHashTable` | `g_hash_table_new/insert/lookup/remove/destroy`；字符串键、16 桶线性探测；桶与节点走任务堆 |
| Unicode 最小集 | `g_unichar_type`（按 GLib `GUnicodeType` 编号：5 大写/4 小写/9 数字/12 空格/29 符号/0 未分配）、`g_utf8_char_len/next_char/strlen` |

## 2. 明确不做项及原因

| API / 能力 | 不做 | 原因 |
|---|---|---|
| `gchar/guchar/gint64/guint64/gsize/gssize/gulong/gconstpointer`、8/16/32 宽别名 | 不注册 typedef | cc 的 typedef 别名表硬上限 24 项；定宽类型、stddef 占位、glib 容器结构已占满（实测注册顺序见 §4）。需要时直接用基础类型 `char/unsigned char/long long/unsigned long long/unsigned int/int/long/const void *` |
| `intptr_t/uintptr_t`、`time_t/clock_t` | 不注册别名 | 同上别名表上限；用 `int/unsigned int` 占位 |
| GLib Unicode 类别常量（`G_UNICODE_UPPERCASE_LETTER` 等） | 不暴露宏 | 预处理宏表硬上限 48 项；类别编号只写在 `glib.h` 注释与 `cc_glib.c` 实现里 |
| `signal()` / 信号处理器注册 | 不声明 | 处理器类型是函数指针形参，cc 解析形参类型时只认关键字/typedef 别名/尾随 `*`，函数指针形参声明不可解析（语言面另一条线在改 `cc.c`） |
| 容器 destroy-notifier 回调、排序插入、可变迭代器 | 不做 | 同上函数指针形参限制 |
| `GVariant/GObject/GIO/主循环/信号/闭包`、`GArray/GQueue/GTree`、正则、locale、完整大小写折叠 | 不做 | 超出本轮 freestanding 最小集；无事件循环与对象系统 |
| 真实文件/目录/流 I/O、`scanf/fscanf/sscanf/fseek/ftell/remove/rename/fileno` | 不做 | CE 目标经 `api->file_read/file_write` 访问文件；标准流抽象未实现 |
| 64 位整型、`long long` 运算语义 | 不做 | 属 B3 第一批语言面；64 位别名未冒充 64 位 ABI |
| 容器变长扩展的内存审计 | 最小实现 | `GHashTable` 删除后不做墓碑回填压缩；容量上限未做水位线收缩，满足最小语义即可 |

## 3. 自测

Runner：`tests/cc_std/run_std_tests.sh`。

流程：
1. 宿主 cc 构建：`gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o <out>/cc_host`；
2. 每个用例：把 `include/cc_std/cc_glib.c` 与用例源码拼成单 TU（cc 无链接器、预处理不能递归 include `.c`），宿主 cc 编成 `.ce`；
3. `python3 tests/ce_sim.py <x.ce>` 跑模拟，解析 `rc=`，与用例头注释 `* exit: NN` 比对；
4. 独立循环：为每个 `include/cc_std/*.h`（含 `glib/gstdio.h`）生成只含一个 `#include` + 空 `ce_main` 的冒烟程序，编译成镜像，证明头可被 cc 单独摄入。

### 3.1 用例结果（10/10 PASS，日志在 `out/<case>.sim.log`）

| 用例 | 特性 | 声明 rc | 实测 rc | steps | 镜像字节 |
|---|---|---:|---:|---:|---:|
| `std_headers_smoke` | 全部标准头摄入并调用最小 API（abs/fabs/sqrt/strcpy/wcslen/SIZE_MAX/O_*/SIGINT） | 0 | 0 | 2430 | 28748 |
| `string_extra` | memchr/memrchr/strnlen/strspn/strcspn/strcasecmp/strtok_r 两段 | 42 | 42 | 4847 | 23169 |
| `stdlib_extra` | abs/atof/strtod 十进制对拍 | 42 | 42 | 1440 | 25430 |
| `qsort_bsearch` | qsort/bsearch 与独立手算序列对拍；比较器经 `void *` 传入 | 42 | 42 | 6039 | 25794 |
| `gstring_append_truncate` | GString append/append_c/append_len 拼接与 truncate | 42 | 42 | 2989 | 22620 |
| `gptrarray_grow` | GPtrArray 多次增长与遍历取值 | 42 | 42 | 1122 | 22621 |
| `glist_chain` | GList append/prepend 链表与 find | 42 | 42 | 591 | 22519 |
| `ghashtable_ops` | GHashTable 插入/查找/删除（字符串键） | 42 | 42 | 6121 | 22673 |
| `gerror_propagate` | GError 二次 `g_set_error` 覆盖与 free 释放 | 42 | 42 | 1558 | 22592 |
| `utf8_unichar` | g_unichar_type ASCII 分类与 g_utf8_strlen/char_len 边界 | 42 | 42 | 732 | 22629 |

镜像上限：最大 28748 B ≈ 28.1 KiB，远低于 CE 镜像 ≤320 KiB 约束。

### 3.2 头独立解析检查

22 个头全部编译通过：`cc_rt/errno/fcntl/float/glib/iso646/limits/math/signal/stdalign/stdarg/stdbool/stddef/stdint/stdio/stdlib/stdnoreturn/string/time/unistd/wchar` + `glib/gstdio.h`（见 `out/runner.log` §3）。

## 4. 实测的 cc 语言面约束（本轮踩坑记录，勿重复踩）

- **单 TU、C89 声明位置、one-pass**：被调函数须定义在调用者之前；前置原型声明可行。
- **不支持函数指针形参声明**：`parse_type` 只认关键字/typedef 别名/尾随 `*`。`qsort/bsearch` 比较器以 `void *` 形参传入，函数内赋局部函数指针再调用（探针验证 rc=42）。
- **typedef 别名表 `TALIAS_MAX=24`**：本轮实测注册序列为 glib 标量 5 + glib 结构 7 + `va_list` + `FILE` + stdint 6 + stddef 3 + `pid_t` = 24，已到上限。新增别名必须先挪走既有项。
- **预处理宏表 `PP_MAC_MAX=48`**：`#define` 别名与包含守卫共同占用；新头尽量用枚举常量代替对象宏。
- **嵌套头展开缓冲 `hbuf/hout[16384]`**：头内递归展开的子头输出须一起装入该缓冲；`glib.h` 内只内联很小的 `stddef.h`，运行时例程所在 `cc_rt.h` 由 `cc_glib.c` 引入。
- **枚举常量名截断 23 字符**；复合字面量/指定初始化器/VLA/`static inline`/`__attribute__` 均不支持；`(*err)->` 括号解引用箭头不可解析，须先取局部指针再 `e->field`。
- 不支持从 `.c` 递归 include；runner 用 `cat` 拼接。
- `api->name(...)` 是 cc 内建特判表达式（write/putc/alloc/free/exit/file_read/file_write…）。

## 5. 验收命令与真实输出

### 5.1 自测 runner

```
$ sh tests/cc_std/run_std_tests.sh
```

真实输出（`out/runner.log`，节选）：

```
  PASS gerror_propagate (rc=42)
  PASS ghashtable_ops (rc=42)
  PASS glist_chain (rc=42)
  PASS gptrarray_grow (rc=42)
  PASS gstring_append_truncate (rc=42)
  PASS qsort_bsearch (rc=42)
  PASS std_headers_smoke (rc=0)
  PASS stdlib_extra (rc=42)
  PASS string_extra (rc=42)
  PASS utf8_unichar (rc=42)
== [3/3] standalone header parse check ==
  PASS header cc_rt.h
  ... (22 个头)
  PASS header glib/gstdio.h
--------------------------------------
cases: PASS=10 FAIL=0 ; headers parsed: PASS=22 FAIL=0
ALL STD CASES PASS
```

### 5.2 Tier-0 回归（datetime.c 逐字源 + glib-lite 垫片）

```
$ sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh
```

真实输出（`out/tier0.log`，节选）：

```
== [4/4] run ce_sim, expect rc=91 ==
[ce_sim] steps=3987 rc=91
[ce_sim] wrote RESULT.DAT (21 bytes)
RESULT.DAT:
d2=20813 ms=45045500
TIER0 PASS: rc=91
```

Tier-0 未回退：仍 `rc=91`。

### 5.3 边界确认

- `git diff kernel_v25/extapp/cc.c`：空（语法/解析逻辑零改动）。
- 未运行 `build.sh`、未起 QEMU、未 push；未改内核 `src/`。
- 宿主 cc 构建有一条 baseline 既有的 `dimprod const 限定符` 警告（`add_alias` 调用点，非本轮引入），不影响镜像生成。

## 6. 遗留项 / 风险

1. 别名表已满：后续 Northstar 源若强引用 `gsize/gulong/gchar…` 等，需先等 `cc.c` 语言面放宽别名表容量，或在 cc_rt 内把对应类型收敛到基础类型。
2. `GHashTable` 删除位不做墓碑回填；桶数固定 16，高冲突场景探测链变长，未做扩容。
3. Unicode 分类只覆盖 ASCII 区间；非 ASCII 码位返回 0（未分配）。
4. `g_realloc` 本轮未做真实搬迁（返回新块 + 旧块留待 free），与 GLib 语义有差，后续按 Northstar 实际用量补。
5. `stdlib.h` 的 `strtol` 只支持十进制/给定 base 的最小解析，未处理前导空白与非法尾部。
