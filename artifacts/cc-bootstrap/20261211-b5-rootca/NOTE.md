# B5 24 例 FAIL 的“公共根”复核（2026-12-11 01:0x，宿主侧，无 QEMU）

## 结论：原假设不成立

“CC2 自编 cc.c 报 `SRC_MAX [token: id 'typedef']` 是 `parse_enum()` 提前收尾”**不成立**，三条实测都指向同一个结论：那是 #56/#57/#58 那一族 codegen 缺陷的**下游症状**，在 B1 + 三刀之后已消失。

| 实测 | 命令 | 结果 |
|---|---|---|
| 宿主 cc 解析 enum 体 + typedef | `tests/cc_bootstrap_repro/repro.sh` P1 | rc=0，99 B 镜像 |
| 当前 CC2（209,651 B）解析同一文件 | 同上 P2 | rc=0，99 B 镜像 |
| 当前 CC2 自编 cc.c | 同上 P3 | rc=0，`image 209651`，md5 **0d917c9d20479ec1fb6d0afb4497ff90** == CC2 自身（字节级固定点，宿主侧独立复现） |
| 旧预算（SRC_MAX 139,264 / TOK_HEAP 28,500）编当前 cc.c | `cc_old_host` | 仍 rc=0（138,018 B / 28,412 tokens，恰好塞得下）→ **不是预算不够** |
| pre-#57 的 CC2（`R16/g5/cc2.ce` 207,349 B）编同一文件 | `ce_native32` | **`0 tokens` 后 SIGSEGV**（rc=139）→ 坏编译器确实被抓到 |

负控制 N1 就是最后一行：同一份输入交给旧代 CC2 立刻死，说明上面的 PASS 不是“探针失灵”。

## 诊断文本为什么会误导

- 报错拼接：`kernel_v25/extapp/cc.c:2644-2645` 先 `err_set("unsupported type or qualifier")` 再把当前 token 文本接在 `g_msg` 尾部；
- 打点位置：`cc.c:3139-3146` 打印 `g_msg` + `g_tok[g_ti]`；
- 而 `cc.c:2647` 在 return 前已经 `g_ti++`，所以方括号里打印的是**出错 token 的下一个** token —— `[token: id 'typedef']` 并不表示解析器停在 typedef，真正出错的是 `g_msg` 尾部的 `SRC_MAX`。

## 产物

- 用例与脚本：`tests/cc_bootstrap_repro/{case-enum-typedef.c,repro.sh}`（纯宿主，无 QEMU）
- 退出码约定：0=GREEN，1=RED，2=NOT RUN（无 CC2 产物时，绝不当通过）
