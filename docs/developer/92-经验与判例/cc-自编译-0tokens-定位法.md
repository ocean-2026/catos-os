# 判例：自编译后"0 tokens"——从症状倒推到指针参数

**场景**：cc 编自身得 CC2，CC2 再编任何源都打 `N bytes, 0 tokens` 后空指针崩（`cr2=0x0`）。宿主同源正常。

## 三步口径（下次照做）

1. **先分清是谁在说"0"**：`0 tokens` 是客人自己在 `cc.c:3065` 打印 `g_ntok`；宿主驱动只抓屏、不解析 token（`tests/cc_bootstrap_driver.py` 无 token 逻辑）。别把客人前端失败误判成"驱动读丢"。
2. **沿数据流往上游退一格**：`g_ntok` 只在 lexer 自增 → 查 lexer 没进 → 查它的输入 → `pp_process` 的 `*olen=o`（`cc.c:828`）为 0 → 再查 `while (i<n)` 是否执行（加 `L i= e=` 打点，RUN2 证明循环正常）→ 剩下唯一出口就是"写函数一个字都没写"。
3. **给"静默早退"找条件**：`pp_putc`（`cc.c:654-658`）第一句 `if (*o >= cap) return;` 不打日志。指针参数取值错了就整段静默空转——**看到"没有输出也没有报错"，优先找这种无 else 的守卫**。

## 两次证伪（方法比结论值钱）

- **栈帧假设**：反汇编 CC2 全部 134 个函数，统计 `sub $0x0,%esp` 且使用负偏移局部的函数数 = **0**；`frame < 最大局部偏移` = **0** → 栈帧分配不足**不成立**，当场写证伪，不留"疑似"。
- **多声明符初始化假设**：`cc.c:696 int n=slen(in), i=0;` 拆成两句（006 补丁）后重跑，仍 `0 tokens`，且 CC2 的 code/data/image 字节数与拆分前完全相同 → **推翻**。

## 2026-12-09 续：又排除三层（007/008/009，全部真跑）

| 探针 | 打什么 | 实测（CC2 侧） | 结论 |
|---|---|---|---|
| 007 | `pp_putc` 的 `&o` / `*o` / `cap` | `&o=0x0234F3C0`、`*o=0`、`cap=139,264` | 入参正常，函数体正常 → 不成立 |
| 008 | `pp_expand_line` **返回后** `out` / `o` / `out[0]` / 行长 | `out=35,822,120`（**与 stage1 同址**）、`o=0`、`out0=0`、`len=33` | out 指针正确；**零写入、指针不自增** |
| 009 | `pp_expand_line` **入口时自己收到的** `out/len/*o/cap` | `out=35,822,120`、`len=33`、`*o=0`、`cap=139,264` | 四项与 stage1 完全一致 → **"cap 传错"遗假设推翻** |

静态侧同步排除：`pp_putc` 本体三处指令正确（守卫 `0x20067e3`、存储 `0x2006835`、自增回写 `0x200684f`）；`pp_process` 的两处调用点实参槽位全对（`0x2009a3a` 取 `0x10(%ebp)`/`lea -0x1c(%ebp)`/`0x1c(%ebp)`，`0x2009a84` 换行 putc 同源）——见 `artifacts/cc-bootstrap/20261207-009/STATIC-CALLSITES.md`。

**由此收敛到的当前假设**：故障在 `pp_expand_line` **函数体内部**（循环入口条件 / `pp_ident` 判定 / 宏查表 `pp_mac_find` 的返回值），不再在传参。下一步 010 打循环首迭代 `i/len/c/pp_ident(c)`。

## 方法教训（新增两条）

4. **探针失效要当场判"无效"，不要算一次排除**：009 v1 把 `catos_api_t *a = __ce_api;` 插进函数体，`cc.c:38 typedef void catos_api_t;` 让内置 cc 直接报 `member access on non-struct`（`cc: line 653`）→ stage1 编不过、CC2 根本没生成。**插桩后先用内置 cc 自己编一遍 `cc.c`**（`/tmp/cc_host2 cc.c out.ce` 看 `OK`），过了再排窗口。
5. **`sh -n` 只查 shell，不查源码语法面**：cc 的语法面是无 `//`、无混合声明、无 `for(int i…)`；`gcc -std=c89 -pedantic` 对本仓有 40 个既有 error，只能做"新增 0"的增量对比，不能当门槛。

## 可复用工具
`artifacts/cc-bootstrap/fixedpoint/fp_judge.py`（产物判读 0/1/2）、`tests/cc2_probe_small.py`（一次启动跑"CC2 编极小源"）、反汇编统计脚本思路：按 `push %ebp` 切函数、比对 `sub $N,%esp` 与 `-0xM(%ebp)` 最大偏移。
