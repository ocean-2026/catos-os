CatOS[v2.91.1][易错点] kernel_v25 源码表里加/删任何 .c（如诊断用 stackchk.c）都会改变链接布局与载荷 sha（069095b1 → 7c8e02bb），门禁证据随之失效；诊断改动必须回退、删除新增源文件后重编复现原 sha。
CatOS[v2.91.1][易错点] -fstack-protector-all 全局开在 freestanding 内核会 #UD eip=000a0001；只能按文件开，且需自备 __stack_chk_guard/__stack_chk_fail。
CatOS[v2.91.1][易错点] git add -A 碰到 .gitignore 里的 artifacts/delivery/*.iso、artifacts/gate/ 会整条命令失败导致 commit 不产生，要只 add 源文件/文档。
