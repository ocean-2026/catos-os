# R4 = B3 批② 预处理（宿主层）工作日志

- 分支: `feat/cc-bootstrap`（worktree `/home/user/work/catos-cc-boot`）
- 主树 `/home/user/work/catos-os` 未触碰；未 push；未合 main；本轮不起 QEMU。
- 时间: 2026-12-05 约 09:13 → 09:52 CST（宿主侧，无 QEMU 刀）。

## 1. 结论一行

**总数 71 / PASS 44 / FAIL 27**（对比 R2 的 71 / 39 / 32：**+5 PASS，−5 FAIL**）。
- 固定点自举仍未达（属 B1 后续刀；本轮只做宿主预处理面）。
- `tools/check_cc_std.sh` 仍 **9/9**（gcc `-std=c89 -pedantic` 无 error）。
- 机器无 qemu 实例，`/tmp/catos_qemu_stage_*` 干净。

## 2. 落地项

### 2.1 对象式 `#define` 展开（必做）
- 新增文本预处理器（`pp_process`），在 `tokenize()` 之前跑：解析指令、展开对象宏，
  展开结果回写 `g_src`，词法/解析只看到纯 C。
- 宏替换进入所有常量表达式位置：数组尺寸（`const_size` 路径）、enum 值、
  `case` 标号、全局/局部初始化、位运算常量——文本替换在这些位置自动生效。
- 实测：宿主 cc 解析 `cc.c` **已越过 R3 卡点 line 461**（`FNREL_MAX` 宏数组尺寸）。

### 2.2 `#include`（必做）
- 支持 `<name>` 与 `"name"` 两种形式；搜索路径：`include/cc_std/`、当前目录、`/SRC/`。
- 嵌套深度上限 `PP_INC_DEPTH=8`；已摄入头记入 visited 表去重（重复包含不再二次展开）。
- 摄入守卫头依赖条件编译（见 2.3）；`#ifndef X / #define X / ... / #endif` 链路可用。

### 2.3 条件编译升级
- 支持 `#ifdef / #ifndef / #if / #elif / #else / #endif`、`defined(X)`、
  整数常量表达式比较（`== != < > <= >= && || | ^ & << >> + - * / %`、一元 `- ! ~`、括号、enum 常量表）。
- 条件栈按层记录 `{skip, taken}`；`#else` 分支跳过标志按 taken 正确翻转。

### 2.4 函数式宏（极简）
- `#define F(a,b) ...` 可被识别并记录 argc；在调用点**明确报**
  “function-like macro not supported”，不静默吞。
- `#` / `##` 操作符本轮未实现：替换体不做串化/黏合；遇函数式宏调用即按上条报不支持，
  不产生错误码被忽略的产物。

## 3. 057–065 包含用例翻转明细

| 用例 | 头 | 结果 | 原因 |
|------|----|------|------|
| 057 include-float | float.h | FAIL | cc 无 `float/double` 类型（语言面缺口，非预处理） |
| 058 include-iso646 | iso646.h | FAIL | 用例用 `and` 备选 token；cc 词法层无 alternative 别名 |
| 059 include-limits | limits.h | **PASS** | 头体摄入 + 常量表达式初始化通过 |
| 060 include-stdalign | stdalign.h | FAIL | `alignas(8)` C11 对齐说明符未实现 |
| 061 include-stdarg | stdarg.h | **PASS** | `typedef void *va_list` 摄入通过 |
| 062 include-stdbool | stdbool.h | **PASS** | typedef + enum 布尔名摄入通过 |
| 063 include-stddef | stddef.h | **PASS** | `size_t` 等 typedef 摄入通过 |
| 064 include-stdint | stdint.h | **PASS** | 定宽 typedef + `-MAX-1` 常量初始化通过 |
| 065 include-stdnoreturn | stdnoreturn.h | FAIL | `noreturn` 说明符；R2 起明确报不支持 |

**5 个翻转 PASS：059、061、062、063、064。**
剩余 4 个 FAIL 均为既有语言面缺口（浮点类型 / 备选 token / 对齐说明符 / noreturn 说明符），
不是 `#include` 或宏展开链路问题。

## 4. 宿主自解析探针（B1 下一次前置判据）

- 脚本: `tests/cc_self_probe.sh`（可复跑，不起 QEMU）。
  - 构建宿主 cc → 喂 `kernel_v25/extapp/cc.c` → 报告解析到第几行 / 下一处失败。
  - 用法: `sh tests/cc_self_probe.sh [source.c]`；RC 0=解析完成，1=解析期失败，2=构建失败。
- 本轮输出（留存 `evidence/self-probe.txt`）:
  - 98,303 bytes, **21,766 tokens**
  - **下一失败: line 620 — `bad local array initialiser [token: punct ,]`**
  - 对应构造: 指针数组用字符串字面量做花括号初始化
    （`static const char *dirs[] = { "include/cc_std/", "", "/SRC/", 0 };`）。
  - 归类: 既有语言面缺口——花括号初始化元素只接受 NUM/CHR（字符串仅支持字符数组），
    指针数组字符串初始化未落地；**非预处理问题**。

## 5. 下一轮 QEMU 刀备料（只写算式/方案，未改常量、未跑 QEMU）

### 5.1 `SRC_MAX` 提额后的字节预算重算表

堆 arena payload = `USER_HEAP_MAX(1 MiB) − sizeof(heap_hdr_t=8 B)` = **1,048,568 B**。
八项 cc_alloc 工作集（i386：token_t 24 B、sym_t 76 B、stdef_t 1,952 B）:

| 工作集 | 算式 | 字节 |
|--------|------|------|
| OB_MAX 代码缓冲 | 131,072 | 131,072 |
| SRC_MAX 源缓冲 | 见下 | 98,304 / 114,688 / 131,072 |
| TOK token 池 | 25,000 × 24 | 600,000 |
| DATA_MAX 数据缓冲 | 65,536 | 65,536 |
| SYM_MAX 符号表 | 1,024 × 76 | 77,824 |
| STRUCT_MAX 结构表 | 16 × 1,952 | 31,232 |
| REL_MAX 重定位 | 2 × 1,024 × 4 | 8,192 |
| CALLMAX 调用链 | 2 × 1,024 × 4 | 8,192 |

| SRC_MAX 档位 | 八项合计 | 对 payload 余量 | 结论 |
|--------------|----------|-----------------|------|
| 96 KiB (98,304) 现状 | 1,020,352 | +28,216 B（27.6 KiB） | 当前 R3 档位 |
| **112 KiB (114,688)** | **1,036,736** | **+11,832 B（11.6 KiB）** | **可落地组合**：源提到 112 KiB 仍在 1 MiB 堆内，余量偏紧但为正 |
| 128 KiB (131,072) | 1,053,120 | −4,552 B（−4.4 KiB） | 超限；需同步压 token 池/符号表或扩堆，不能单独提 SRC_MAX |

建议: 下一刀若要装下 106.7K 的 cc.c，先按 **SRC_MAX=112 KiB** 组合；若后续源继续增长到
128K 档，必须配套削减 token 池或上移堆/栈布局（见 5.2）。

### 5.2 T-2026-12-05-01 堆/栈 VMA 重叠：两种修法

现状（`kernel_v25/include/paging.h`）:
- `USER_HEAP_BASE 0x2100000`，`USER_HEAP_MAX 0x100000` → 堆区间 `[0x2100000, 0x2200000)`。
- `USER_STACK_TOP 0x2200000`，`USER_STACK_SZ 0x20000` → 栈区间 `[0x21e0000, 0x2200000)`。
- **重叠 `[0x21e0000, 0x2200000)` = 128 KiB**；堆向上增长逼近 1 MiB 工作集时会侵入栈区。

**修法 A：抬栈（栈整体上移，保留 1 MiB 堆）—— 推荐**
- 改动: `paging.h` 的 `USER_STACK_TOP` `0x2200000 → 0x2300000`（栈底 `0x22e0000`）；
  核对 `task.c` 栈 VMA 建立处与任何“栈顶=0x2200000”的硬编码。
- 映射影响: 栈 VMA 整体上移 1 MiB；堆区间不动；新堆尾 `0x2200000` 与栈底 `0x22e0000` 之间
  留 **896 KiB 隔离带**；栈顶 `0x2300000` 仍低于 `USER_ARENA_END 0x2400000`。
- 风险: 功能风险较低（栈 VMA 独立重定位，不削 cc 工作集预算）；需回归栈溢出守卫页
  （`USER_STACK_GUARD`）与任务切换取栈址的路径。

**修法 B：缩堆（栈不动，堆顶压到栈底以下）**
- 改动: 仅 `paging.h` 的 `USER_HEAP_MAX` `0x100000 → 0xe0000`（堆 896 KiB，堆尾 `0x21e0000`，
  刚好贴栈底）。
- 映射影响: 只改堆 VMA 上限；栈区间、守卫页不变。
- 风险: 代码改动最小，但**牺牲堆容量**——B1 已证明 512 KiB 喂不饱 cc 工作集，896 KiB 对
  106.7K 源 + 21.7K token 仍偏紧；且只是把重叠推到边界，堆接近满载时仍可能触栈。
- 适用: 仅当不能动栈映射、且 cc 工作集实测 <896 KiB 时的折中。

**建议顺序**: 优先 A（抬栈、保堆容量）；B 作为 A 不可行时的退路。两法都属布局刀，
需在 QEMU 门禁里回归深栈递归与堆分配压力。

## 6. 踩的坑

1. **嵌套 `#include` 输出缓冲复用**: 初版递归 `pp_process` 与外层写同一个 `g_pp`、都从偏移 0
   起写，头文件把主源内容覆写，尾部留下 NUL 填充，词法报 `bad character 0x00`。
   改为递归先写临时 `hout[16384]` 再回填外层偏移。
2. **`#else` 跳过标志取反写反**: 初版 `c->skip=!c->taken`，导致 if/else 两支都被跳过；
   正确为 `c->skip=c->taken`（else 活跃当且仅当 if 未命中）。
3. **插入的预处理辅助函数被自解析当成函数式宏**: 初版用 `#define PP_DIR(a)(...)` 辅助宏，
   cc 自解析时把它登记成 fn 宏并在调用点报“function-like macro not supported”。
   改为静态内联辅助函数 `pp_is_dir(...)`，去掉该 `#define`。
4. **`/tmp` 在命令间被沙箱清理**: 探针/临时源必须落在仓库工作目录内，不能依赖 `/tmp` 残留。
5. **全局标量初始化只收单字面量**: `-MAX-1` 这类常量表达式原先解析到 `-` 就报 `expected ;`；
   本轮补了 token 级常量表达式求值器 `cexpr_value()`（优先级覆盖 单目→乘除→加减→比较→相等），
   供全局静态初始化折叠。

## 7. 剩余问题 / 下一刀建议

- 预处理链路已通；B1 自举下一卡点: 指针数组字符串花括号初始化（探针 line 620），
  其次仍是 `SRC_MAX` 96 KiB 装不下 106.7K cc.c（见 5.1）。
- 语言面待补（独立于预处理）: 浮点类型、iso646 备选 token、`alignas`、`noreturn`、
  long long/int64、union、位域、函数指针链路、可变参数、多维数组参数等（见 results.md FAIL 表）。
- B5 仍未 PASS: 语言面 / 300 例 / 头被 cc 摄入仅完成 5/9 头探针用例，持续跟踪。
