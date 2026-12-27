# §0 主因 D 修复 · 分支门禁记录（2026-12-27 07–08 档）

- 分支：`feat/v298-links-dup`（基线 `main` `0a405661`，**未合并、未推送**）
- 判决：**BLOCKED — 不可合 main**。全量 21 门 + install-boot 未在一致构建下跑完，不满足「21/21 + install-boot GREEN」的唯一验收；main 未回退、未裸推。
- 现场根因：`artifacts/review/links-http/ROOTCAUSE.md`（主因 D：dup/dup2 缺失 + fd 直映射错位）。

## 1. 改动（仅 `kernel_v25/src/task.c`，fd 层）

- 新增 `lx_close_slot(task_t*, int s)`：把既有 `close(6)` 的释放语义抽成静态辅助（socket 调 `net_tcp_reset()`；管道缓冲仅在无其它槽引用同一 `pidx` 时释放；清空 used/off/wr/sock）。`close` case 改为调用它。
- 新增 `lx_copy_slot(task_t*, int src, int dst)`：freestanding 循环拷贝 `used/wr/sock/pipe/pidx/off` 与 `path[160]`（无 libc memcpy）。
- 补三个 dispatch case：
  - `dup(41, oldfd=ebx)`：源槽无效 → `EBADF`；取最低空闲槽（不复用源槽），复制元数据，返 `BASE+新槽`；无空闲 → `EMFILE(24)`。
  - `dup2(63, oldfd=ebx, newfd=ecx)`：`newfd==oldfd` 直返；目标越界 → `EBADF`；目标已占用先 `lx_close_slot` 释放再复制；返 `newfd`。
  - `dup3(330, oldfd=ebx, newfd=ecx, flags=edx)`：`oldfd==newfd` → `EINVAL(22)`；其余同 dup2；`O_CLOEXEC` 等 flags 本轮忽略（槽表无 close-on-exec 位），注释注明。

## 2. 构建与产物

- `kernel_v25/sh build.sh iso` rc=0；产物 `kernel.pe` 3,408,616 B / `kernel.bin` 3,249,464 B / `catos.iso` 14,016,512 B（07:05）。
- 载荷 sha256（ISO_BLOB_SHA256）：`616e92fda0d6e6ea24a996bd96a60d82a279eee36aacb7948ed56aea6daee098`（all/all2/all3 三个续跑目录一致）。
- 构建警告：`cc.c:1609`、`be_text.c`、`be_vbe24.c`、`intr.h`、`task.c:1676 perf_now` 均为基线既有警告；**本轮 fd 层新增 hunk（≈1998–2170）无新增警告**。

## 3. 门禁证据（PARTIAL，非全绿）

续跑目录：`artifacts/gate/v298-dup/all/`、`all2/`、`all3/`。

| 门 | 结果 | 日志 |
|---|---|---|
| ce | GREEN | `all3/ce.log`（second-pass 全 PASS、fsck 11/11） |
| e3 | GREEN | `all3/e3.log`（steps=2 ok=2 fail=0） |
| vprobe | GREEN | `all3/vprobe.log`（10/10） |
| locktest | GREEN | `all3/locktest.log`（mutex/reentry/wq/isr 全 PASS） |
| pixel | GREEN（10 组 rc=0） | `all3/pixel.log`；`gate_pixel3.log` `GREEN pixel` |
| logcheck-selftest | GREEN（自测必须转红，符合预期） | 各 `logcheck-selftest.log` |

**未跑完 / 未判**：drag、dedup、kinds、stack-stack/region/flip/ztwo/window/menu、link、playwav、playedge、smp、netproof、animcontent、bootlogin；**install-boot 本分支未运行**（无对应输出目录）。

## 4. 卡点与原因

- 全量门禁在 pixel 片被环境反复重置杀掉：后台 shell 退出，`SUMMARY.txt` 未生成，无残留 gate/qemu 进程；子代理按 `.pixel-resume` 断点在 all2/all3 续跑了部分片，但 15 门 + install-boot 未取得一致判决。
- 按「门禁是唯一验收，不绿不算完成」：**不合并 main、不 push 远端**；改动保留在本地分支 `feat/v298-links-dup`。

## 5. 未闭环缺口（接班续做）

1. **socket alias 引用计数**：dup 出的第二条引用 close 时，当前 `lx_close_slot` 一见 `lx_sock` 就 `net_tcp_reset()`，会在原引用仍打开时重置共享 TCP 上下文；需 per-slot refcount 或「最后引用才 reset」。
2. **live trace 闭环**：fd7 确切出生序列；Links 实际发包 syscall（write/sendto/sendmsg/writev）。需补 `CATOS_RX_TRACE`/syscall 面包屑（交付前清零），起 webdump `http://` 复现。
3. **B 项 per-fd 就绪判定**（本轮只评估未动手）：poll/select 读全局 `tcp.active/rcv_buf_len`（task.c:2384-2385、2405-2406），多 fd 并存时误判；需按槽位记账，netstack 仍单例，真正多连接是后续工程。
4. 发送族：`sendmsg(370)/recvmsg(372)` 仍 ENOSYS；独立 `send(9)/recv(10)/sendto(11)/recvfrom(12)` 无 case；`writev(146)` 显式拒绝 socket —— 视 trace 结果补。
5. `O_CLOEXEC` 忽略；`fcntl(F_SETFL,O_NONBLOCK)` 仍 no-op、connect 阻塞语义。

## 6. 下一步

- 在干净 OUT 重跑全量 `sh tools/gate_all.sh`（+ `gate_install_boot.sh --no-build`）；21/21 + install-boot GREEN 后再 `--no-ff` 合 main、按 extraHeader 补推、finalize 复核 sha。
- 若红：定位失败门日志，留在分支，main 不动。
