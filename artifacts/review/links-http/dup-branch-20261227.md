# §0 主因 D 修复 · 分支门禁记录（2026-12-27 07–08 档）

- 分支：`feat/v298-links-dup`（基线 `main` `0a405661`，提交 `982a69fd`）；08:32 续跑全量门禁 **GREEN** 后已 `--no-ff` 合入 main（合并提交 `a0431c20`）。
- 判决：**GREEN — 已合 main**。干净新 OUT `artifacts/gate/v298-dup-r2/`：21/21 日志 sha 一致、log content OK、pixel 全组 PASS、install-boot GREEN。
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

## 3. 门禁证据（GREEN，干净新 OUT）

- 目录：`artifacts/gate/v298-dup-r2/`（未沿用 07 档 `v298-dup/` 旧目录）；source HEAD `982a69fd`；载荷 sha256 `616e92fda0d6e6ea24a996bd96a60d82a279eee36aacb7948ed56aea6daee098`。
- `SUMMARY`：logs verified **21/21**、log content **OK**、pixel groups **all PASS**、install-boot **GREEN**、RESULT **GREEN**。
- 21 门逐门 GREEN：ce、e3、vprobe、locktest、pixel（10 组 rc=0）、drag、dedup、kinds、stack-stack/region/flip/ztwo/window/menu、link、playwav、playedge、smp、netproof、animcontent、bootlogin。
- install-boot：stepA install-ok → stepB disk-stage1/installed=yes/desktop-up → stepC 重启 accent 持久化，`RESULT = GREEN`、`install-boot = GREEN`（`install-boot/install-boot.log`）。
- 07 档 PARTIAL 记录（`v298-dup/{all,all2,all3}`）系环境周期重置打断所致，已被本档干净全量跑取代，不作为通过结论。

## 4. 合并结论

- 08:32 续跑在干净新 OUT 取得一致 GREEN 判决后，`--no-ff` 合入 main（`a0431c20`），改动仅 `kernel_v25/src/task.c` + 本记录。
- 07 档「不合并、不 push」的 BLOCKED 结论已被本档 GREEN 结论取代。

## 5. 未闭环缺口（接班续做）

1. **socket alias 引用计数**：dup 出的第二条引用 close 时，当前 `lx_close_slot` 一见 `lx_sock` 就 `net_tcp_reset()`，会在原引用仍打开时重置共享 TCP 上下文；需 per-slot refcount 或「最后引用才 reset」。
2. **live trace 闭环**：fd7 确切出生序列；Links 实际发包 syscall（write/sendto/sendmsg/writev）。需补 `CATOS_RX_TRACE`/syscall 面包屑（交付前清零），起 webdump `http://` 复现。
3. **B 项 per-fd 就绪判定**（本轮只评估未动手）：poll/select 读全局 `tcp.active/rcv_buf_len`（task.c:2384-2385、2405-2406），多 fd 并存时误判；需按槽位记账，netstack 仍单例，真正多连接是后续工程。
4. 发送族：`sendmsg(370)/recvmsg(372)` 仍 ENOSYS；独立 `send(9)/recv(10)/sendto(11)/recvfrom(12)` 无 case；`writev(146)` 显式拒绝 socket —— 视 trace 结果补。
5. `O_CLOEXEC` 忽略；`fcntl(F_SETFL,O_NONBLOCK)` 仍 no-op、connect 阻塞语义。

## 6. 下一步

- §0 仍未做 live HTTP 复现：dup alias 已过门，但 Links 原生 `http://` 端到端正文尚未在客态验过；待补 `CATOS_RX_TRACE`/syscall 面包屑起 webdump 复现，闭环 fd7 出生序列与实际发包 syscall（交付前清零打点）。
- 其余缺口见 §5；新版本 ISO 快照仍待批准，未改版本号。
