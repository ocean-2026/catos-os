CatOS[v2.91.1][易错点] kernel_v25 源码表里加/删任何 .c（如诊断用 stackchk.c）都会改变链接布局与载荷 sha（069095b1 → 7c8e02bb），门禁证据随之失效；诊断改动必须回退、删除新增源文件后重编复现原 sha。
CatOS[v2.91.1][易错点] -fstack-protector-all 全局开在 freestanding 内核会 #UD eip=000a0001；只能按文件开，且需自备 __stack_chk_guard/__stack_chk_fail。
CatOS[v2.91.1][易错点] git add -A 碰到 .gitignore 里的 artifacts/delivery/*.iso、artifacts/gate/ 会整条命令失败导致 commit 不产生，要只 add 源文件/文档。
CatOS[v2.91.1][易错点] 后台 pf_repro 占着 `/tmp/catos-qemu.lock` 租约时，静态/文档轮不要起第二个 QEMU、也不要杀后台任务；等 `artifacts/review/v291/pf-repro-b32.log` 出现 `PF repro summary` 摘要行再做实测。
CatOS[v2.91.1][易错点] #243 的 PF:KS 调度帧守卫区间必须覆盖主栈（011f58a0..011f98a0）与启动期 boot 栈/缓冲（ksp=011f9d84 一带），且按 tid/state 过滤占位帧；否则守卫误拒合法初始任务切换、启动卡死成 INVALID done。b32 已把 `CATOS_PF_KSP_GUARD` 置 0（task.c:54）关闭。
CatOS[v2.91.1][易错点] 文档提交前须还原/保持三处证据文件不变：`artifacts/lock-1212/serial-locktest.txt`、`artifacts/net-proof-1214/GATES.md`、`artifacts/play-wav/capture.wav`；只 `git add` 明确的源文件/文档路径，不用 `git add -A`。
