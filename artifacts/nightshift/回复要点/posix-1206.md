# posix-1206 回复要点（未确认前不得清理）

## 结论：本坎未过
POSIX 最小闭环 fork→exec→waitpid **未过坎**。内核骨架/槽位/ABI/测试 .ce/复跑脚本均已落地并编译链接通过；live 探针在子任务 exec 阶段于 `.ce` 加载器内 ring0 #PF 崩溃，exit0 / exit7 / signaled 三用例均无 PASS 证据。详见 `artifacts/posix-1206/REPORT.md`（已验证 V1–V3 / 未验证 U1–U4 分列）。

## 任务现场
- 工作树 `/home/user/work/catos-fork`，分支 `posix-1206`，基线 `main=1f86add`；**未 push / 未 merge / 未 rebase**。
- 构建产物：`kernel.pe` sha256 `cbd338051a2d87fddf31c324198f2013a6838c10b122800ed68e9f8468641f84`；`catos.iso` sha256 `7216f2b55432d7bfd0867d29b0e064bbc2dd5593df4e3a11286997e8b748fff8`（build3，日志 `artifacts/posix-1206/run/build3.log`）。

## 阻塞点 U1（移交下一轮定位）
- 两次 live 运行崩溃一致：`tid 2`，`EIP=0x01005968`，`CR2=0xF000EFDE`，`ce_load_into+0x308`。
- 反汇编：该指令取 `task_t->vm`（偏移 0x5C），`CR2` 表明任务指针（ebx）本身脏值 ≈0xF000EF82，而非 VMA 链走坏。
- 已尝试防护：exec 原位重载不再清零当前活动内核栈（仅 `t != cur_task` 时 scrub 空闲槽栈）；**未改变崩溃**。
- 待抓：COM1 串口栈帧/寄存器、`tasks[]` 基址、tid2 槽地址；核对 fork 克隆返回帧在子任务被调度时 `cur_task` 落位，以及 exec 调用约定下 task 指针的保存。

## 尚未取证（报告 U2–U4）
- 管道回归 `tests/p12_pipe_regress.py`、后台回归 `tests/bg_probe.py` 本轮未跑。
- 14 门 `tools/gate_all.sh --no-build` 未跑，门禁 HEAD + payload sha 未采集。
- 最小闭环之外：无 COW；waitpid 仅阻塞指定 pid（无 WNOHANG/进程组/用户态 handler）；SIGCHLD 仅置 pending；exec 失败错误恢复不完整。

## 边界遵守
未改 sec.c caps、未改既有调度；旧 syscall 编号语义未动；兼容层在新文件；未改版本串、未动既有 catos-v2.83 ISO、未把 ISO 放仓库根；凭证未入日志/文件。

## 复跑
`sh tests/posix_run.sh`（构建 → posix 探针 → 管道 → 后台 → 14 门）；分步命令见 REPORT.md。
