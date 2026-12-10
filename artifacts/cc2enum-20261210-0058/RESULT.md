# #55 第一刀：CC2 的失败面比"enum 解析"大得多（2026-12-10 00:5x–01:0x）

## 结论（事实，不是推测）

同一批最小用例，**同一份盘、同一次启动**，分别交给两个编译器：

| 用例 | 源码 | `/BIN/CC.CE`（gcc 编出的 stage-1） | `/BIN/CC2.CE`（stage-1 运行时编出的 CC2） |
|---|---|---|---|
| C1 | `int f(void) { return 1; }` | 解析通过（只报 `no ce_main`，语义要求，非解析错） | **`line 1: expected ; after declaration [token: id 'f']`** |
| C1B | `int f() { return 1; }` | 同上 | **同上（token 'f'）** |
| C2 | `static int f(void) { return 1; }` | 通过（`no ce_main`） | **`line 1: expected ; after declaration [token: id 'int']`** |
| C3 | `typedef unsigned char u8; u8 g; static int f(void){...}` | 通过（`line 4: no ce_main`） | **`line 1: expected ; [token: id 'char']`** |
| C4 | `static int f(int a, char **b) { return a; }` | 通过 | **`line 1: expected ; after declaration [token: id 'int']`** |
| C5 | 三项 enum（含 33554432/139264）+ `static int f` | 通过 | **`line 2: expected ; after declaration [token: id 'int']`** |
| C6 | `typedef unsigned int u32;` ×3 + `api_t *p = 0;` + enum + `static int f` | 通过（`line 7: no ce_main`） | **`line 1: expected ; [token: id 'int']`** |

⇒ **CC2 连 `int f() { return 1; }` 都编不过**，且连 `typedef unsigned int u32;` 都编不过。
所以 #55 不是"enum 体提前收尾"，而是**CC2 这个"由 stage-1 运行时编出的编译器"在顶层声明/类型解析上整体失效**；
054 里那条 `SRC_MAX [token: id 'typedef']` 只是它在 cc.c 里的第一次撞墙点，消息文本本身也不可全信。

## 为什么这条比原来重要

- 原假设（enum 循环被编错）**被证伪**：C5 的 enum 段在 stage-1 侧能过，而 CC2 在 enum **之前**的 `static int f` 行就死了。
- 真正的分界是**编译器自身版本**：`/BIN/CC.CE` 由宿主 gcc 按 `CC_HOST` 分支构建（带 `#include "ce_abi.h"`、
  宏常量），而 CC2 是把**无 `CC_HOST` 的 freestanding 变体**（typedef shim + `enum` 常量表）喂给 CC.CE 编出来的。
  两条源码分支不同 ⇒ 缺陷只出现在 freestanding 变体这条链路。
- 与 #53/#54 的关系：两处修复让"页错误"消失，但**没让 CC2 变成可用编译器**。下一个战场是"freestanding 变体里
  被 stage-1 编错的那几处语句"，而不是 cc.c 的 enum 值域。

## 下一步（可复现）

1. 二分：把 freestanding cc.c 裁到"typedef shim + 一个最小 parse 测试"，看 CC2 在哪一行第一次出错；
   用 `tests/cc2_enum_probe.py` 的同一套（`mkdisk` 挂 `/SRC`、type_text 下命令、`read_screen` 抓屏）即可，
   `python3 tests/cc2_enum_probe.py --iso kernel_v25/catos.iso --out artifacts/<ts> --port <p>`，
   必须在 `tools/qemu_window.sh run` 窗口内跑。
2. 反汇编对照：CC2.CE 里 `parse_type`/`parse_decl` 的机器码 vs 挂载源码的同名函数，找"少一次解引用/表项错位"
   （#53/#54 都是这一类）。
3. 判据不变：`cc2.ce == cc3.ce` 字节级一致 + 14 门 + strict。

## 产物

- `screen-*-s1.txt` / `screen-*-c2.txt` 各 7+1 屏（stage1 vs CC2 对照）
- `disk.img`（含 7 个 `/src/c*.c` 与 `/bin/CC2.CE`）、`com1.log`
- 探针脚本 `tests/cc2_enum_probe.py`（本轮新增）
