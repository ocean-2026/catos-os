# sec-1204 补采运行时证据（2026-12-05）

工作树：`/home/user/work/catos-os`，main HEAD `d40daa4`。
约束：串行、QEMU 单实例；只跑探针补证据，未改内核产品代码（探针/runner 在 tests·artifacts）；未改版本号/ABI；未 push。
runner：`_sec_evidence.py`（子命令 `sudo` / `grants` / `reload`；端口 4751/4752/4753）。
测试口令：`S3cretpw`（R3 正确）、`wrongpass`（R2 错误）；屏幕经 `kb_readline_masked` 只回显 `*`。

## T-2026-12-03-01 sudo 自授权绕过（B'，root 口令）

证据：`negative-sudo.log`、`sudo-results.txt`、`serial-sudo.log`、`grep-zero-hit.txt`。

| # | 判据 | 结果 | 证据要点 |
|---|------|------|----------|
| 1 | root 未设口令时 `sudo` 必须拒绝提权，`g_uid` 不变 | **PASS** | `sudo: permission denied (root password not set)`；提权后 `whoami=user`，`id uid=100` |
| 2 | 错口令后 `g_uid` 不变且失败计数 +1 | **PASS** | `sudo: permission denied (incorrect password)`；仍 `user`/`uid=100`；审计环 `DENY sudo auth-fail` 行在 |
| 3 | 正确口令才 `g_uid=UID_ROOT` 且能执行特权命令 | **PASS** | `sudo whoami` → `root`；`sudo id` → `uid=0 gid=0 ... caps=0xFFFFFFFF (all)`；退出会话后恢复 `user` |
| 4 | 口令串不出现在屏幕回显 / 串口日志 / 审计日志 | **PASS** | `grep -F S3cretpw` 屏+串口+审计命中 0；`grep -F wrongpass` 命中 0（见 `grep-zero-hit.txt`） |

12 项子断言全部 PASS（见 `sudo-results.txt`）。

## T-2026-12-03-02 grants 授权血缘

证据：`grants-runtime.log`、`grants-results.txt`、`audit-snapshot.txt`、`grants-reload.log`、`reload-results.txt`、`serial-grants.log`、`serial-reload.log`。

| # | 判据 | 结果 | 证据要点 |
|---|------|------|----------|
| 1 | `/etc/grants` 冷启动重载：重启后血缘仍在 | **PASS** | 同一持久盘冷启动后 `grants` 列出 `root alice 0x0 10159`（`grants-reload.log`） |
| 2 | audit 环快照（无参 `audit`）采到 grant/revoke/auth-fail 行 | **PASS** | `audit-snapshot.txt` 含 `DENY grant carol` / `DENY deny carol` / `DENY revoke alice`；auth-fail 行见 sudo 会话审计快照 |
| 3 | 越权授予被拒 + 级联撤销 `caps 0x1→0x0` | **PASS** | alice `chcaps 3 carol` → `chcaps: cannot grant capabilities you do not hold`；root `chcaps 0 alice` 后 `id carol` = `caps=0x0 (none)` |

补充：alice→carol NET 授予 `caps=0x1 (net)` 成功（`grants` 行 `alice carol 0x1 7127`）；级联撤销后该下游位被剥离。

## 说明

- format 确认流：runner 先轮询屏幕出现 `Proceed? (y/n)` 再答 `y`，避免确认键粘连导致盘未格式化；本批日志 `could not persist` 计数为 0。
- `audit` 翻页正确用法为无参（dump 最近环内条目）；`audit 20` 报 extra operand，未使用。
