# 判例：自编译后"0 tokens"——从症状倒推到指针参数

**场景**：cc 编自身得 CC2，CC2 再编任何源都打 `N bytes, 0 tokens` 后空指针崩（`cr2=0x0`）。宿主同源正常。

## 三步口径（下次照做）

1. **先分清是谁在说"0"**：`0 tokens` 是客人自己在 `cc.c:3065` 打印 `g_ntok`；宿主驱动只抓屏、不解析 token（`tests/cc_bootstrap_driver.py` 无 token 逻辑）。别把客人前端失败误判成"驱动读丢"。
2. **沿数据流往上游退一格**：`g_ntok` 只在 lexer 自增 → 查 lexer 没进 → 查它的输入 → `pp_process` 的 `*olen=o`（`cc.c:828`）为 0 → 再查 `while (i<n)` 是否执行（加 `L i= e=` 打点，RUN2 证明循环正常）→ 剩下唯一出口就是"写函数一个字都没写"。
3. **给"静默早退"找条件**：`pp_putc`（`cc.c:654-658`）第一句 `if (*o >= cap) return;` 不打日志。指针参数取值错了就整段静默空转——**看到"没有输出也没有报错"，优先找这种无 else 的守卫**。

## 两次证伪（方法比结论值钱）

- **栈帧假设**：反汇编 CC2 全部 134 个函数，统计 `sub $0x0,%esp` 且使用负偏移局部的函数数 = **0**；`frame < 最大局部偏移` = **0** → 栈帧分配不足**不成立**，当场写证伪，不留"疑似"。
- **多声明符初始化假设**：`cc.c:696 int n=slen(in), i=0;` 拆成两句（006 补丁）后重跑，仍 `0 tokens`，且 CC2 的 code/data/image 字节数与拆分前完全相同 → **推翻**。

## 可复用工具
`artifacts/cc-bootstrap/fixedpoint/fp_judge.py`（产物判读 0/1/2）、`tests/cc2_probe_small.py`（一次启动跑"CC2 编极小源"）、反汇编统计脚本思路：按 `push %ebp` 切函数、比对 `sub $N,%esp` 与 `-0xM(%ebp)` 最大偏移。
