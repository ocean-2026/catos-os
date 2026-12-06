# posix-1206 本轮 RCA 加固结果（截止 2026-12-06 夜间，预算耗尽）

## 状态口径：真实失败照写，未通过项不粉饰

### 上一已知 PASS 基线（build6，live 探针 3/3 + pipe 7/7 + bg PASS）
- PE  `4307b3d8d7cdb560e5fb351f2e272f8046946a3536e3570bdd665d8d709aa6e7`
- ISO `0eedc91ae2ffd108ec5201a32bb458f1b1ee044e269af90b19d8f069d9554f61`
- 该版本源码改动尚未 commit。

### 本轮尝试落地的 RCA 补丁（对照 /home/user/work/catos-rca/artifacts/posix-rca/RCA.md）
1. **RCA 4.3 / 首选改法：exec 不再 cpu_frame_resume，改为改写当前 trap 帧 f 的
   eip/esp/cs/ss/eflags/segs 后正常 return，由 syscall 退出 iretd 进入新镜像。**
   - live 复核：**REGRESS（回归）**。T0/T1 子进程进入新镜像后 ring0 #PF，
     `eip=0x0200022e cr2=0xffffffe0`，T0-exit0 FAIL、T1-exit7 FAIL；仅 T2-signaled PASS。
   - 判定：帧改写路径在本内核的 syscall 退出/段/TLS 上下文下不可用。**已在源码中回退**
     到 build6 的 `cpu_frame_resume(cur->ksp, ...)` 路径，原型与 dispatch 调用同步还原。
2. **RCA 4.1：fork 帧 memset 清零后只填 eip/cs/eflags/esp/ss，ds/es/fs/gs=UDATA。**
   - 单独保留该项、exec 已回退后复核：**仍 REGRESS**，同一 #PF（eip=0x0200022e，
     cr2=0xffffffe0）。根因初判：归一化把父帧的 `%gs=SEL_TLS` 抹成 UDATA，ring3 TLS
     解析缺失即触发；父帧 memcpy 保留 TLS 选择子是必需的，不能按 spawn 样板整帧归一。
   - **已在源码中回退**为 build6 的 `memcpy(cf, f, ...); cf->eax=0;`。
3. **RCA 4.2：ce_load_into 入口 task 指针护栏。**
   - 保留。实现为**纯范围校验**：`t < &tasks[0] || t >= &tasks[MAX_TASKS]` 返回 -7；
     **未加 `t->tid != slot` 判定**——新建 spawn 槽在 loader 盖 tid 之前进入，加 tid 匹配
     会误杀合法 spawn。护栏同时 ser_hex 打印 t/slot/cur_task 作为最后防线取证。

### 当前源码 vs 磁盘产物（重要）
- 源码树：build6 工作 resume 路径已还原；仅多保留 4.2 范围护栏；4.1/4.3 改动已撤。
- **磁盘上的 `kernel_v25/catos.iso` 是回归中间构建，不能作为证据**；下一轮必须先
  `bash kernel_v25/build.sh iso` 重出，再复跑 posix 探针与门禁，探针/门禁结果方可信。
- 本轮重出的两个回归构建 sha（仅存档，非 PASS 基线）：
  - build7 PE `5714af2efdda7066faef4298e7322242cd8919bdece64f71f7640d0d90eed23e`
    ISO `ea72bc9b9dd0c4794ba713ecff9dd7e776b2c25b74977118ca6af1d6b8db56b5`

### 门禁进度（基于 build6；本轮未重跑）
- 已 GREEN：link、e3、ce、vprobe、pixel、drag、dedup、kinds（8/14）。
- 未完成：stack-stack、stack-region、stack-flip、stack-ztwo、stack-window、stack-menu；
  `gate_all.sh --finalize` 未执行，14 份日志齐全性 + 载荷 sha 一致性未断言。
- 注：drag 曾一次静默瞬时失败，单门复跑后 GREEN；再遇无输出/超时先判 QEMU 争用再复跑。

### 仍红 / 下一步（下一轮）
1. 重出 ISO 后先复跑 `tests/posix_probe.py` 确认回到 3/3，再跑 p12_pipe_regress.py、
   bg_probe.py，最后分片补齐 6 个 stack 门并 `--finalize`。
2. RCA 4.3 帧改写重构**暂缓**：在没有搞清楚 syscall 退出 iretd 对 gs/TLS/usp 的依赖前，
   不要再次整帧改写；C1 活动栈重叠隐患当前靠 `ce_load_into` 仅在 `t != cur_task` 时
   scrub 空闲槽栈这一防护压住。
3. 提交前把本轮改动与 build6 已知 PASS 基线对齐核对；仍禁 push/merge/rebase。
4. REPORT.md 旧「未过坎」初稿口径尚未回填本轮证据；待重跑取证后再改写。
