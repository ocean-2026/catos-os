# posix-1206 回复要点（未确认前不得清理）

## 结论：三态探针 + 两条既有回归已在当前 ISO 跑通；14 门仅 2/14 GREEN，finalize 未做，尚未过坎
- 当前 ISO live：posixtest **3/3 PASS**（T0 exit0 status=0、T1 exit7 status=7、T2 signaled `0x8000000A` 信号 10）；p12 管道 **7/7**；bg 后台 **PASS**。
- 门禁当前 ISO：**link、e3 GREEN（2/14）**；pixel/drag 被 QEMU 让位中断（不完整）；ce/vprobe/dedup/kinds + 6 个 stack 门未跑；`--finalize` 未执行。不把 8/14 旧基线算进当前计数。
- 工作树改动未 commit，HEAD 仍 `c68d385`；禁 push/merge/rebase。

## 当前产物 sha（两次重出可复现，verify_iso_payload RESULT=MATCH）
- PE   `ec0953b4c71eaa9208ff3b3172750091d676725a0416498bf4716aa723c882f9`
- bin  `3b5b27befa1545dc2259882b3a47a7f24a57b08d6d921dcc1c2dc1df3fa51a21`（门禁首行记此）
- ISO  `59eeea06018f3c0ee2f2de0a8f4d0207b89f870f93963ec57bcdf4f25e7ecda6`
- 记录：`artifacts/posix-1206/run/build8.sha`；报告 `artifacts/posix-1206/REPORT.md`。

## RCA 实验（本轮）
- 4.3 帧改写 + 正常 return 进新镜像：**回归**（#PF eip=0x0200022e cr2=0xffffffe0），已回退 cpu_frame_resume 路径。
- 4.1 fork 帧 memset 归一化 segs=UDATA：**回归**（抹掉 `%gs=SEL_TLS`），已回退 memcpy 留 TLS。
- 4.2 loader 入口 task 指针范围护栏：**保留**（纯范围校验，不加 tid!=slot，避免误杀新 spawn 槽）。
- 方向 A 全绿后再议；21:45 前做不完记「未做」。

## QEMU 暂停到 21:40（让给 GUI 线 4 个现场缺陷）
- 此期间只做零 QEMU 活：已重出 ISO、记 sha、回填 REPORT.md。
- 21:40 后顺序：先补 pixel/drag → ce/vprobe/dedup/kinds → 6 stack 门 → `--finalize` 断言 14 份日志 sha=`3b5b27be…`、RESULT=GREEN → commit。
- 探针/p12/bg 若在 finalize 前重出 ISO，需按新 sha 复跑。

## 最小闭环之外（未覆盖，留后续）
无 COW（整页复制）；waitpid 仅阻塞指定 pid（无 WNOHANG/进程组/用户态 handler）；SIGCHLD 仅置 pending；exec 失败半态恢复不完整；堆/TLS/arena 深拷贝未逐项核对。

## 边界遵守
未改 sec.c caps、未改既有调度；旧 syscall 编号语义未动；兼容层在新文件；未改版本串、未动既有 catos-v2.83 ISO、ISO 不入库；凭证未入日志/文件。
