# posix-1206 — POSIX 兼容层最小闭环：验收报告

- 工作树：`/home/user/work/catos-fork`，分支 `posix-1206`（基线 `main=1f86add`）。
- 范围（不做全兼容）：fork（地址空间 / 重定向 / 堆复制，task_t clone 变体）→ exec（复用现有 `.ce` 加载）→ waitpid（拿 exit code；区分正常退出 / 被信号终止）→ SIGCHLD 通知。
- **结论先行：三态 live 探针与两条既有回归本轮已在当前 ISO 上跑通；14 门只 GREEN 2 门（link / e3），其余被 QEMU 窗口让位（暂停到 21:40）中断或未跑，finalize 未做。本坎尚未以 14/14 GREEN 收口。** 下文已验证 / 未验证分列，数字按当前 ISO 如实记录，不把部分绿写成接近绿。

## 产物 sha（当前工作树源码，两次重出可复现一致）

- `kernel_v25/build/kernel.pe`
  `ec0953b4c71eaa9208ff3b3172750091d676725a0416498bf4716aa723c882f9`
- `kernel_v25/build/kernel.bin`（镜像内被 boot 的载荷，门禁日志首行记的就是它）
  `3b5b27befa1545dc2259882b3a47a7f24a57b08d6d921dcc1c2dc1df3fa51a21`
- `kernel_v25/catos.iso`（12,564,480 字节）
  `59eeea06018f3c0ee2f2de0a8f4d0207b89f870f93963ec57bcdf4f25e7ecda6`
- 载荷一致性断言：`python3 tools/verify_iso_payload.py kernel_v25/catos.iso kernel_v25/build/kernel.bin` → `RESULT=MATCH`（ISO 内就是这份 kernel.bin）。
- 记录文件：`artifacts/posix-1206/run/build8.sha`。
- 工作树改动尚未 commit；`git rev-parse HEAD` 仍停在旧 WIP `c68d385…`，门禁 finalize 会把 work tree DIRTY 状态写进 SUMMARY。

## 改动清单（未 push / 未 merge / 未 rebase）

新增：
- `kernel_v25/src/posix_proc.c`、`kernel_v25/include/posix_proc.h` —— fork / exec / waitpid / 状态字编码。
- `kernel_v25/extapp/pecho0.c`（exit 0）、`pecho7.c`（exit 7）、`posixtest.c`（三场景编排）。
- `tests/posix_probe.py`（live 探针）、`tests/posix_run.sh`（一条命令复跑）。

修改（均为追加，不改既有编号语义）：
- `kernel_v25/src/task.c`：syscall 枚举 append 槽 100 `SYS_POSIX_FORK` / 101 `SYS_POSIX_EXEC` / 102 `SYS_POSIX_WAITPID`；`nargs` 表追加；`task_t` 新增 `exit_sig`；正常退出 / 被杀 / 缺页终止分别落位；子退出向父置 `pending_sig=SIGCHLD`；抽出 `ce_load_into` 供 spawn 与 exec 共用；新增窄访问器 `task_slot_raw`（不过滤 T_UNUSED，供被杀子进程回收后仍可读状态）；`task_exec_into_current`；kstack 防护（仅 `t != cur_task` 时 scrub 空闲槽栈）；loader 入口 task 指针范围护栏（见下「RCA 落地情况」）。
- `kernel_v25/include/task.h` / `vma.h` / `ce.h` / `ce_abi.h`：字段、VMA 原型、API 表尾追加三指针。
- `kernel_v25/build.sh`：登记 `posix_proc.c`；`kernel_v25/build/apps.list`：登记 pecho0 / pecho7 / posixtest。

边界遵守：未改 `sec.c` caps；未改既有调度语义；旧 syscall 编号语义未动；兼容层在新文件；未改版本串；未动既有 `catos-v2.83` ISO；ISO 不入库；凭证未入日志 / 文件。

## 状态字约定（内核 ↔ ring3）

- bit31 = 1：被信号终止，低 7 位 = 信号号（`POSIX_SIGKILL=10`）。
- bit31 = 0：正常退出，低 8 位 = 退出码。
- 宏：`POSIX_WIFSIGNALED / POSIX_WIFEXITED / POSIX_WEXITSTATUS / POSIX_WTERMSIG`。

---

## 一、已验证（带命令与真实输出）

### V1. 当前源码可编译、可链接、可出 ISO，无 error / undefined reference

命令：
```
cd kernel_v25 && sh build.sh iso
```
结果：`OK -> build/kernel.bin`、`OK -> catos.iso (12564480 bytes)`；无 `error:`、无 `undefined reference`、无 `cannot find`。`task.c` 仅存既有 `perf_now` 隐式声明告警（与本次无关）。两次重出 PE/ISO/bin sha 一致（见上），证明产物来自当前 HEAD 工作树源码，不是此前的回归中间件 ISO。

### V2. 三个测试 `.ce` 可独立构建，ABI 槽位两侧对齐

```
OK -> bin/pecho0.ce    image=68   bss=0x0  api_off=0x40
OK -> bin/pecho7.ce    image=68   bss=0x0  api_off=0x40
OK -> bin/posixtest.ce image=964  bss=0x0  api_off=0x3c0
```
`ce.h` 与 `ce_abi.h` 函数指针成员数一致，追加槽 100/101/102 两侧同名同序。

### V3. live 三态探针在当前 ISO 上 **3/3 PASS**

命令（唯一 QEMU 入口）：
```
sh tools/qemu_window.sh run posix 10 -- python3 tests/posix_probe.py
```
屏幕输出（`tests/qemu_shots_posix/last_screen.txt`）：
```
T0-exit0 PASS ret=2 status=0
T1-exit7 PASS ret=2 status=7
T2-signaled PASS ret=2 status=-2147483638
POSIXTEST SUMMARY 3/3
```
串口（`tests/qemu_shots_posix/serial.log`）：
```
[CE] spawn pid=1 /bin/posixtest.ce
[CE] exited pid=2 code=0 name=pecho0
[CE] exited pid=2 code=7 name=pecho7
[CE] exited pid=1 code=0 name=posixtest
```
判读：
- **exit=0**：子进程跑 pecho0，父 waitpid 拿 `status=0`，T0 PASS。
- **exit=7**：子进程跑 pecho7，父 waitpid 拿 `status=7`，T1 PASS。
- **signaled**：父 kill 子进程后 waitpid 拿 `status=-2147483638`（= `0x8000000A`），bit31 置位、低 7 位信号号 10（`POSIX_SIGKILL`），T2 PASS。
- 探针收尾：`POSIX-1206 LIVE PROBE PASS (3/3)`，父进程 `exit(0)`。

### V4. 既有管道回归 **7/7 GREEN**

命令：
```
python3 tests/p12_pipe_regress.py
```
输出末行：`steps=7 ok=7 fail=0`；七条 PASS（plain hello / pipeline SINK / producer 不泄到控制台 / consumer 计 4 行 / 二次管道 SINK / 管道 ls 与纯 ls 行数一致 / 内建左侧管道无 consumer 噪声）。

### V5. 既有后台任务探针 **PASS**

命令：
```
python3 tests/bg_probe.py
```
输出：`BACKGROUND COMMAND LIVE PROBE PASS (tid=1)`；`jobs` 列出后台 spinner 槽位，`log 1` 输出 spinner tick 行。

### V6. 当前 ISO 上已 GREEN 的门禁（载荷 sha `3b5b27be…`）

| 门 | 状态 | 日志 |
|----|------|------|
| link | GREEN | `artifacts/gate/posix1206/link.log` |
| e3   | GREEN | `artifacts/gate/posix1206/e3.log` |

命令：
```
sh tools/gate_all.sh --no-build --subset "link e3" --out artifacts/gate/posix1206
```
输出：`GREEN e3`、`GREEN link`、`PARTIAL = GREEN(本片)`。

> 说明：上一基线 build6 曾 GREEN 过 ce / vprobe / pixel / drag / dedup / kinds（8 门），但那份日志记录的是旧载荷 sha `9b3614b2…`，与当前 ISO 不对应；本轮已清空旧日志，**不计入当前 ISO 的通过计数**。

---

## 二、未验证 / 未通过（如实分列；多数因 QEMU 窗口暂停到 21:40 而未跑）

### U1. 门禁：当前 ISO 仅 2/14 GREEN，12 门未取得有效结论，finalize 未做

当前 ISO（载荷 `3b5b27be…`）门禁状态：

| 门 | 状态 | 说明 |
|----|------|------|
| link | GREEN | V6 |
| e3 | GREEN | V6 |
| pixel | **中断 / 不完整** | 20:21 跑 `dark` 组 `RESULT=PASS`；`dots`、`dots-hc` 两组未跑即被 QEMU 让位中断。需 21:40 后整组重跑。 |
| drag | **中断 / 不完整** | 仅 `=== deny === PASS :: attempt=1` 片段，未到 SUMMARY，被中断。需重跑。 |
| ce | 未跑 | J8 N2/N4/N5 合计约 600s，让位前未启动。 |
| vprobe | 未跑 | 约 420s。 |
| dedup | 未跑 | 约 240s。 |
| kinds | 未跑 | 约 240s。 |
| stack-stack | 未跑 | 待 21:40 后窗口。 |
| stack-region | 未跑 | 待 21:40 后窗口。 |
| stack-flip | 未跑 | 待 21:40 后窗口。 |
| stack-ztwo | 未跑 | 待 21:40 后窗口。 |
| stack-window | 未跑 | 待 21:40 后窗口。 |
| stack-menu | 未跑 | 待 21:40 后窗口。 |

`gate_all.sh --finalize` 尚未执行：14 份日志齐全性、首行 sha 与当前载荷 `3b5b27be…` 一致性、`RESULT=GREEN` 均**未断言**。pixel / drag 的半份日志在重跑前不构成通过证据。

### U2. RCA 候选补丁落地情况（本轮实验，两条回归已回退）

对照只读 RCA `/home/user/work/catos-rca/artifacts/posix-rca/RCA.md`：

1. **RCA 4.3 / 方向 A 首选（exec 不再 `cpu_frame_resume`，改写当前 trap 帧 `f` 的 eip/esp/cs/ss/eflags/segs 后正常 return，由 syscall 退出 iretd 进新镜像）——实验回归，已回退。**
   live 复核：T0/T1 子进程进新镜像即 ring0 #PF `eip=0x0200022e cr2=0xffffffe0`，仅 T2 PASS。源码已还原为 build6 的 `cpu_frame_resume(cur->ksp, cur->space.dir, cur->kstack_top)` 路径。**方向 A 按指示排在全绿之后再议；21:45 前做不完就保留现状并记「未做」。**
2. **RCA 4.1（fork 帧 memset 清零后只填 eip/cs/eflags/esp/ss，ds/es/fs/gs=UDATA）——实验回归，已回退。**
   exec 回退后单独保留仍同一点 #PF。初判：归一化把父帧 `%gs=SEL_TLS` 抹成 UDATA，ring3 TLS 解析缺失触发；`memcpy` 保留 TLS 选择子是必需的，不能按 spawn 样板整帧归一。源码已还原为 `memcpy(cf, f, ...); cf->eax=0;`。
3. **RCA 4.2（loader 入口 task 指针护栏）——保留。**
   `ce_load_into` 入口纯范围校验 `t < &tasks[0] || t >= &tasks[MAX_TASKS] → -7`，并 ser_hex 打印 `t / slot / cur_task`。**刻意未加 `tid != slot` 判定**：新建 spawn 槽在 loader 盖 tid 之前进入，加 tid 匹配会误杀合法 spawn。

### U3. 其余已知未覆盖项（最小闭环之外，留待后续）

- fork 深拷贝：堆 / TLS / 扩展 arena 的帧与 VMA 复制完整性未逐项核对；父子写时复制未实现（无 COW，当前为整页复制）。
- `posix_waitpid` 仅支持阻塞等待指定 pid；`WNOHANG`、进程组、信号投递给用户态 handler 均未实现。
- SIGCHLD 仅置父进程 `pending_sig` 提示，未实现用户态安装 handler / 投递语义。
- exec 失败时子任务处于已拆旧镜像、新镜像未加载的中间态，错误恢复路径不完整。

---

## 三、21:40 后窗口的执行顺序（QEMU 让位结束后）

1. **第一优先：14 门收口**（离过坎最近）。按分片重跑，全部写进 `artifacts/gate/posix1206/`，首行 sha 须为当前载荷 `3b5b27be…`：
   - 先补中断的 pixel、drag；再 ce / vprobe / dedup / kinds；再 6 个 stack 门；link / e3 已 GREEN 可保留日志（首行 sha 已一致）。
   - 最后 `sh tools/gate_all.sh --no-build --finalize --out artifacts/gate/posix1206`，断言 14 份日志齐全、sha 一致、`RESULT=GREEN`。
2. 三态探针 / p12 / bg 当前 ISO 已 PASS；若 finalize 前重出 ISO，需按新 sha 复跑这三条。
3. 全绿后再议 RCA 方向 A（新帧放不与活动 C 链相交的保存区）；21:45 前做不完即在本报告记「未做」。
4. 收口后把工作树改动 commit 到 `posix-1206` 分支（禁 push / merge / rebase），并把最终 HEAD / 载荷 sha 回填本报告。

## 复跑方式

```
sh kernel_v25/build.sh iso
python3 tests/posix_probe.py
python3 tests/p12_pipe_regress.py
python3 tests/bg_probe.py
sh tools/gate_all.sh --no-build --subset "<门名>" --out artifacts/gate/posix1206
sh tools/gate_all.sh --no-build --finalize --out artifacts/gate/posix1206
```

---

## 四、21:40 后门禁补跑进度（21:56 快照，预算截止）

当前载荷 `3b5b27befa1545dc2259882b3a47a7f24a57b08d6d921dcc1c2dc1df3fa51a21`，日志均在 `artifacts/gate/posix1206/`，首行 sha 一致。

| 门 | 状态 | 判据 |
|----|------|------|
| link | GREEN | check_link_layout strict rc=0（仅既有 arena 静态区 warn） |
| e3 | GREEN | badptr 等 verdict PASS |
| pixel | GREEN | dark / dots / dots-hc 三组 RESULT=PASS |
| drag | GREEN | SUMMARY 2/2 PASS（deny + drag） |
| ce | GREEN | RESULT=PASS |
| vprobe | GREEN | 首跑被中断(143)，重跑后 GREEN，verdict PASS |
| dedup | GREEN | RESULT=PASS |
| kinds | GREEN | RESULT=PASS |
| stack-stack | GREEN | STACK_BUTTON=GREEN，其余组 SKIP |
| stack-region | GREEN | REGION_CLOSE=GREEN，其余组 SKIP |
| stack-flip | GREEN | RAISE_FLIP=GREEN，其余组 SKIP |
| stack-ztwo | GREEN | ZORDER_TERM=GREEN，其余组 SKIP |
| stack-window | **未跑（日志 MISSING）** | 待下一轮 |
| stack-menu | **未跑（日志 MISSING）** | 待下一轮 |

**门禁计数：12/14 GREEN；stack-window / stack-menu 缺失；`gate_all.sh --finalize` 未执行，14 份日志齐全性与 sha 一致性未断言，不构成 14/14 结论。** 未为凑绿改任何内核语义；vprobe 首跑 143 为中断/争用，重跑恢复。

冻结 HEAD（21:41 docs-freeze）：`05541d107aa1961047eb70e3879eaa01f7181552`。后续门禁结果只改本报告，docs-only 提交；禁 push/merge/rebase。
