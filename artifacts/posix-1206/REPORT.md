# posix-1206 — POSIX 兼容层最小闭环：验收报告

- 工作树：`/home/user/work/catos-fork`，分支 `posix-1206`（基线 `main=1f86add`）
- 范围（不做全兼容）：fork（地址空间 / 文件描述符复制，task_t clone 变体）→ exec（复用现有 `.ce` 加载）→ wait（拿到 exit code；区分正常退出 / 被信号终止）→ SIGCHLD 通知。
- 结论先行：**本坎未过。** 内核侧骨架、syscall 槽位、ABI 追加、测试 `.ce` 与复跑脚本均已落地并通过编译/链接；但现场 live 验证中 **exec 路径在加载器内 #PF 崩溃**，三条用例（exit 0 / exit 7 / signaled）均未取得 PASS 证据，管道/后台回归与 14 门本轮未由本代理复跑。"过了入口（编译/启动）"不等于"过了坎"，下文逐条分列已验证 / 未验证。

## 改动清单（提交于分支 posix-1206，未 push / 未 merge / 未 rebase；最终 HEAD 以 `git log -1` 为准）

新增：
- `kernel_v25/src/posix_proc.c`、`kernel_v25/include/posix_proc.h` —— 新进程语义（fork / exec / waitpid / 状态字编码）。
- `kernel_v25/extapp/pecho0.c`（exit 0）、`pecho7.c`（exit 7）、`posixtest.c`（三场景编排）。
- `tests/posix_probe.py`（live 探针）、`tests/posix_run.sh`（一条命令复跑：构建 → posix 探针 → 管道回归 → 后台回归 → 14 门）。

修改（均为追加，不改既有编号语义）：
- `kernel_v25/src/task.c`：syscall 枚举 append 槽 100 `SYS_POSIX_FORK` / 101 `SYS_POSIX_EXEC` / 102 `SYS_POSIX_WAITPID`；`nargs` 表追加；`task_t` 新增 `exit_sig` 字段；正常退出 / 被杀 / 缺页终止分别记录；子进程退出向父进程置 `pending_sig=SIGCHLD`；抽出 `ce_load_into` 供 spawn 与 exec 共用（spawn 行为不变）；暴露少量内部访问器。
- `kernel_v25/include/task.h` / `vma.h` / `ce.h` / `ce_abi.h`：字段、VMA 列表操作原型、API 表尾追加三个函数指针。
- `kernel_v25/build.sh`：登记 `posix_proc.c`；`kernel_v25/build/apps.list`：登记 pecho0 / pecho7 / posixtest。

边界遵守：未改 `sec.c` caps；未改既有调度语义；旧 syscall 编号语义未动；兼容层在新文件；未改版本串；未动既有 `catos-v2.83` ISO；未把 ISO 放仓库根；凭证未入日志/文件。

## 状态字约定（内核 ↔ ring3）

- bit31 = 1：被信号终止，低 7 位 = 信号号（`POSIX_SIGKILL=10`）。
- bit31 = 0：正常退出，低 8 位 = 退出码。
- 宏：`POSIX_WIFSIGNALED / POSIX_WIFEXITED / POSIX_WEXITSTATUS / POSIX_WTERMSIG`。

---

## 一、已验证（带命令与输出）

### V1. 内核树在改动后可编译、可链接，无 error / undefined reference

命令（单文件编译预检）：
```
cd kernel_v25 && gcc -m32 -ffreestanding -fno-pic -std=c99 -Iinclude \
  -DuECC_WORD_SIZE=4 -c src/posix_proc.c -o /tmp/pp.o
gcc ... -c src/task.c -o /tmp/tk.o
```
输出：两个对象 `rc=0`，无 `error:`（`task.c` 仅存既有 `perf_now` 隐式声明告警，与本次改动无关）。

全量构建（日志 `artifacts/posix-1206/run/build3.log`，含一处 exec 路径自检防护，见 U1）：
```
sh kernel_v25/build.sh iso
```
结果：`kernel.pe` 1,906,819 字节（sha256 `cbd338051a2d87fddf31c324198f2013a6838c10b122800ed68e9f8468641f84`），`catos.iso` 12,564,480 字节（sha256 `7216f2b55432d7bfd0867d29b0e064bbc2dd5593df4e3a11286997e8b748fff8`）；日志中无 `error:`、无 `undefined reference`、无 `cannot find`，`posix_proc.o`（3,472 B）已入链接。

### V2. 三个测试 `.ce` 可独立构建，ABI 槽位追加两侧对齐

命令：
```
sh kernel_v25/extapp/build_ce.sh pecho0.c
sh kernel_v25/extapp/build_ce.sh pecho7.c
sh kernel_v25/extapp/build_ce.sh posixtest.c
```
输出：
```
OK -> bin/pecho0.ce   image=68   bss=0x0  api_off=0x40
OK -> bin/pecho7.ce   image=68   bss=0x0  api_off=0x40
OK -> bin/posixtest.ce image=964 bss=0x0  api_off=0x3c0
```
`ce.h` 与 `ce_abi.h` 函数指针成员数一致（各 103 槽 + 3 追加），追加槽位 100/101/102 两侧同名同序。

### V3. 镜像可引导，probe 命令能拉起 posixtest.ce，fork 子任务被创建并进入 exec

live 探针命令：
```
sh tools/qemu_window.sh run posix 10 -- python3 tests/posix_probe.py
```
现场屏幕（`tests/qemu_shots_posix/last_screen.txt`）显示：
```
task  posixtest             tid 2
EIP=0x01005968  ERR=0x00000000  CR2=0xF000EFDE
EIP-> ce_load_into+0x00000308
```
判读：shell 正常引导，`posixtest.ce` 被拉起；父进程（tid1）`posix_fork` 成功创建子任务 tid2；子任务恢复后调用 `exec`，进入 `ce_load_into`。说明 **fork 的"返回两次 + 子任务恢复"基本通路走到了 exec 入口**；崩溃发生在 exec 加载阶段（见 U1）。

---

## 二、未验证 / 未通过（带命令、输出与缺口）

### U1. 【阻塞】exec 在 `.ce` 加载器内 #PF，三场景无一 PASS

命令同 V3。探针断言（`tests/posix_probe.py`）要求屏幕同时出现：
```
T0-exit0 PASS
T1-exit7 PASS
T2-signaled PASS
POSIXTEST SUMMARY 3/3
```
实际输出：
```
!!! PANIC !!!  CPU EXCEPTION 0x0000000E #PF  PAGE_FAULT_IN_NONPAGED_AREA
FATAL  RECOVER: NO  CPU 0  ring 0
task  posixtest  tid 2
EIP=0x01005968  CR2=0xF000EFDE  EIP-> ce_load_into+0x00000308
FAIL missing marker: T0-exit0 PASS
FAIL missing marker: T1-exit7 PASS
FAIL missing marker: T2-signaled PASS
FAIL missing marker: POSIXTEST SUMMARY 3/3
```
两次 live 运行（build1 与含防护改动的 build3）崩溃现象逐字节一致：`tid 2`、`EIP=0x01005968`、`CR2=0xF000EFDE`、`ce_load_into+0x00000308`。

反汇编（`build/task.o` 中 `_ce_load_into`，函数基址 `0x1bf0`，偏移 `+0x308 ≈ 0x1ef8`）定位到取 `task_t->vm`（偏移 `0x5C`）的指令：
```
1efd: 8b 43 5c   mov 0x5c(%ebx),%eax     ; ebx = task_t *t
51ee: 85 c0      test %eax,%eax
```
`CR2=0xF000EFDE` 对应 `[ebx+0x5C]` 非 present，即 **ebx（任务指针本身）是脏值 ≈ 0xF000EF82**，而不是 VMA 节点链走坏。加载器收到的 task 参数在此处已不是合法 `&tasks[slot]`。已排除/已尝试：
- 怀疑"exec 在 `task_cleanup` 后对子任务 task 结构 / VMA 状态与加载器'全新空闲槽'假设不一致"——保留为待查方向。
- 已加一处防护：exec 原位重载时不再清零当前正在使用的内核栈（`ce_load_into` 仅在 `t != cur_task` 时 scrub 空闲槽栈），避免擦除活动 C 帧；**该改动未改变崩溃**，EIP/CR2 与首次运行相同。
- 本轮在共享 QEMU、11 分钟切片限制下未能取到 COM1 串口栈帧/寄存器，任务指针脏值的来源（fork 拷贝帧？调度切到子任务时 `cur_task` 落位？exec 调用约定？）尚未锁定。

移交定位线索：先抓串口 dump 出 `ebx`/`tasks[]` 基址与 `tid2` 槽地址；核对 `posix_fork` 克隆的返回帧在子任务被调度运行时 `cur_task` 是否正确落位；再核对 `task_exec_into_current` → `ce_load_into` 之间 task 指针在寄存器/栈上的保存。

缺口对照判据：
- exit=0 用例：**未取得 PASS**（U1 崩溃阻断）。
- exit=非0（7）用例：**未取得 PASS**，父进程拿到的码是否与子进程一致 **未验证**。
- 被信号终止（WIFSIGNALED）：**未验证**；`exit_sig` 编码与 kill/fault 落位仅为静态实现，未 live 观察到 signaled 区分。
- 仅写了 fork 没有跑通 exec/wait：按口径属于"未过坎"。

### U2. 现有 shell 管道 / 后台任务未在本轮复跑回归

计划命令（已挂进 `tests/posix_run.sh`，本轮未执行）：
```
python3 tests/p12_pipe_regress.py   # A | B 管道
python3 tests/bg_probe.py            # 后台任务 / jobs / log TID
```
代码层面未改 `shell.c` 管道/后台路径；但"不回归"的结论必须以这两条探针 GREEN 为准，本轮 **未取得证据**。

### U3. 14 门未跑

计划命令：
```
sh tools/gate_all.sh --no-build
```
本轮未执行 `gate_all.sh`；**没有** 14/14 GREEN 记录，门禁日志首行 HEAD 与 payload sha **未采集**。fork/exec 改动是否影响既有 CE / e3 / vprobe / pixel / stack / link 各门，**未验证**。

### U4. 其余已知未覆盖项（最小闭环之外，留待后续）

- fork 深拷贝：堆/TLS/扩展 arena 的帧与 VMA 复制完整性未逐项核对；父子写时复制未实现（无 COW，当前为整页复制）。
- `posix_waitpid` 仅支持阻塞等待指定 pid；`WNOHANG`、进程组、信号投递给用户态 handler 均未实现。
- SIGCHLD 仅置父进程 `pending_sig` 提示，未实现用户态安装 handler / 投递语义。
- exec 失败时子任务处于已拆除旧镜像、新镜像未加载的中间态，错误恢复路径不完整。

---

## 复跑方式

```
sh tests/posix_run.sh            # 构建 + posix 探针 + 管道 + 后台 + 14 门
# 或分步：
sh kernel_v25/build.sh iso
python3 tests/posix_probe.py
python3 tests/p12_pipe_regress.py
python3 tests/bg_probe.py
sh tools/gate_all.sh --no-build
```

## 待办（移交下一轮）

1. 定位 U1：先抓 COM1 串口栈帧 / 寄存器，确认传入 `ce_load_into` 的任务指针（ebx）为何是脏值 ≈0xF000EF82；核对 fork 克隆返回帧被调度时 `cur_task` 落位、exec 调用约定下 task 指针在寄存器/栈上的保存，以及 `task_cleanup` 后被复用的字段。
2. 修通后按 T0(exit0) → T1(exit7) → T2(signaled) 顺序逐条过探针。
3. 补跑管道/后台探针与 14 门，采集门禁日志 HEAD + payload sha。
