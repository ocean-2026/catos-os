# v2.95 任务管理器（taskmgr）修复取证 — 2026-12-25

分支：`feat/gui-taskmgr-1225`（基于 `v2.94.0` / `2f966835`）
探针：`tests/v295_taskmgr_probe.py`
证据目录：`artifacts/review/v295-taskmgr/`

## 根因

`taskmgr.c` 的列表数据源**只**遍历内核 PCB：`task_stat(slot, …)` 扫 `tasks[0..MAX_TASKS-1]`，
口径与 shell 的 `ps` / `top` / `jobs` 完全一致。

本内核的进程模型里，**块桌面与各 GUI 窗口（终端 / 文件 / 浏览器 / 记事本 / 图片 / 设置…）
都在 shell 同一个协作进程内运行**，没有为它们单独建 PCB（`task.c` 里除 shell 外，
只有按需 `task_spawn_r0` 的 `sshd` 守护线程、以及 CLI `task_spawn_ce` 出来的 ring3
CE/Linux 进程才占用独立 PCB 槽位）。这些在跑的 GUI 窗口登记在 `registry.c`
（`inst_iterate`），而任务管理器此前**从不读 registry**。

于是在一个普通桌面会话里，PCB 快照合法地只剩 shell 一条；用户从开始菜单打开的
文件/设置等窗口不会进表，表现为「任务管理器始终只有 shell 一个进程」。

## 改动（仅 `kernel_v25/src/gui/taskmgr.c`）

1. **合并两类在跑实体**（`tm_refresh`）：
   - `src=0` 内核 PCB 任务（shell / ring0 守护 / ring3 CE-Linux 进程），字段沿用
     `task_stat`（PID/状态/ring/CPU/内存）；
   - `src=1` GUI registry 窗口会话（`inst_iterate`），合成 PID = 注册表句柄，
     状态标 `GUI`，ring 标 `3`。
2. **类型列 `T`**：`K`=内核(ring0)、`U`=用户(ring3)、`G`=GUI 窗口会话；区分内核任务与
   用户进程 / 同进程窗口。
3. **结束任务保护**：
   - 保留既有「不能结束自身进程」；
   - 新增：ring0 内核关键线程 / shell 不可从 GUI 结束（`TM:kill refuse ring0`）；
   - GUI 窗口会话不是可杀进程，结束任务被拦截并提示从窗口标题栏关闭（`TM:kill refuse gui`）。
4. **探针打点**：`TM:open nr=`、逐行 `TM:row pid= src= ring= name=`，供真机回归回验；
   注册自身之后再刷一次快照，任务管理器自己的会话也进表。

## 回归探针结果

`python3 tests/v295_taskmgr_probe.py` → **RESULT=PASS (7/7)**

```
PASS shell prompt
PASS desktop-up
PASS taskmgr opened
PASS tm list has >=2 entries                    nr=2
PASS shell PCB row present                      pcb=[('0', '0', '0', 'shell')]
PASS non-shell entry present                    rows=[('0', '0', '0', 'shell'), ('1', '1', '3', 'Task')]
PASS no crash/fault in serial
```

串口记录（`v295-taskmgr.serial.txt`）：

```
IB:desktop-up mode=vbe24
TM:inst=1
TM:open nr=2 sel=0
TM:row pid=0 src=0 ring=0 name=shell
TM:row pid=1 src=1 ring=3 name=Task Manager
```

截图：`v295-taskmgr.png` — 两行：`0 K shell RUN`、`1 G Task Manager GUI`。

## 剩余限制 / 后续

- 探针的非 PCB 条目是任务管理器自身会话；文件管理器 / 设置 / 浏览器等打开的窗口走
  同一条 `inst_iterate` 路径进表，但本次自动化探针没有做开始菜单鼠标点击，未逐一截图
  覆盖。
- ring0 内核任务（shell/守护）的内存页不进 `task_pages_of`，MEM(K) 显示 0；ring3
  CE/Linux 进程按既有口径报告。
- GUI 窗口会话的「结束任务」当前只做保护拦截（提示在窗口内关闭），尚未接线到各应用
  的 `*_close_all` 通用关窗。
- 列表仍为打开 / 结束任务时的快照，无驻留自动刷新（沿用 v1 行为）。
- 未改动 `extapp/cc.c`、`catos_version.h`；未 push、未改 integ / 主工作树。
