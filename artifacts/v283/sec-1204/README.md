# sec-1204 证据与闭环状态（T-2026-12-03-01 / 02）

工作树：`/home/user/work/catos-sec`，分支 `fix/sec-1204`，基线 `ea013c8`。
约束遵守：未改 CE ABI、未改块 kind、版本号仍 2.83；未 push、未建定时任务、未再派代理；改动只在本工作树。

## 构建门禁

- `sh build.sh iso`（kernel + ISO）：RC=0。
- `tools/check_link_layout.py build/kernel.pe --strict`：**RC=0**，RISK 关键表 0 个（见 `strict-link.log`）。
- 未跑全量 14 门（按要求合并后统一跑）。

## T-01 `sudo` 自授权绕过 —— 方案 B'（root 口令）

代码：`kernel_v25/src/shell.c` `cmd_sudo()`（约 4590–4680 行）。

实现要点：
1. 提示 `Password: `，经 `kb_readline_masked` 读入（只回显 `*`，不回显明文到控制台/串口/日志）。
2. 三路处理 root 口令记录：
   - 未设密码：一律拒绝提权（不当空密码放行），审计 `sudo/root-no-pw`，计数 +1；
   - 密码错：拒绝，`g_sudo_fail` 计数 +1，审计 `sudo/auth-fail`（rc=计数，不记明文），`g_uid` 不变；
   - 密码对：临时 `g_uid=UID_ROOT` 执行包裹命令，结束后恢复原 uid/gid/caps。
3. 口令栈缓冲用后 `memset` + `__asm__ volatile(""::"r"(buf):"memory")` 清零，防优化保留。
4. 已是 uid 0 的会话无需二次提权，直接执行（不再走 CAP_USERADM 直通，也无白名单）。

### 闭环状态：**代码完成，运行时负例未全部采到（未闭环）**

已建探针 `tests/sec1204_probe.py`（sudo 段：未设密码拒绝 / 错密码拒绝+计数 / 对密码进 root / 明文不出现在屏幕·审计·串口）。
本次预算内 sudo 段只完成启动到 format，三路屏幕对照与泄漏 grep 未落盘（`sudo-stage.txt` 缺）。卡住点：
- 探针第二次 QEMU 会话交互时序；`passwd root` 交互式两次输入的盲打节奏需复测；
- `audit` 命令不接受数字参数（`audit 20` 报 `extra operand`），审计计数断言需改成 `audit` 无参或正确参数后重跑。

待补证据（重跑探针即可）：
- 无密码用户提权失败（g_uid 不变）；
- 错密码不进 root（g_uid 不变 + 审计计数行）；
- 对密码才进 root（包裹命令内 `whoami=root`，退出后恢复 user）；
- 口令串不出现在屏幕快照 / 审计环 / `serial-sudo.log` 的 grep 证据。

## T-02 `/etc/grants` 授权血缘 —— 方案 B

代码：`kernel_v25/src/user.c` grants 段 + `include/user.h` 导出；`shell.c` 接入 `useradd/chcaps/userdel` 与新内建命令 `grants`。

格式：`grantor:grantee:caps:ts`（文本存 `/etc/grants`，不改 `/etc/passwd` 格式）。
- 子集校验：`grants_can_grant()` 在授权层复核，授予者必须持有该能力子集（root 豁免）；越权授予拒绝并审计 `deny`。
- 级联撤销：`grants_revoke_cascade()` 沿血缘向下剥离被撤销位，递归到下游；`userdel` 先级联再 `grants_purge_user()` 清行。
- 审计：`grant` / `deny` / `revoke` 入审计环；`grants` 内建命令列出现行血缘行。

### 闭环状态：**运行时负例已在 QEMU 采到（见 `grants-stage.txt`），1 条审计断言待修**

实测记录（新鲜盘、format 后）：
1. `useradd alice 101 101 11`（NET|USERADM）、`useradd carol 103 103 0` → 均 added；`grants` 出现 `root alice 0x11`。
2. `login alice` → `chcaps 1 carol` 成功；`id carol` = `caps=0x1 (net)`。
3. **越权授予被拒**：alice 无 KILL，`chcaps 3 carol`（NET|KILL）→ `chcaps: cannot grant capabilities you do not hold`。
4. `grants`：`alice carol 0x1` 血缘行在。
5. **级联撤销**：`login root` → `chcaps 0 alice`；`id carol` = **`caps=0x0 (none)`**；`grants` 中 alice→carol 行已消失（仅余 `root alice 0x0`）。

未闭环点：
- `audit 20` 参数用法错误，审计环 `revoke`/`grant` 行的屏幕快照未采到；改为无参 `audit` 重跑即可补这条证据。
- 持久化 `/etc/grants` 掉电重启后的重载（`grants_init`）未做冷启动复测。

## 改动文件

- `kernel_v25/src/shell.c`：sudo 口令化、grants 接入、`grants` 内建、命令表补名。
- `kernel_v25/src/user.c`：grants 表 / 记录 / 子集复核 / 级联撤销 / 清理 / 生效位复核。
- `kernel_v25/include/user.h`：grants 导出原型。
- `tests/sec1204_probe.py`：两段 targeted 探针（非全量 14 门）。
- 调试残留：`tests/sec1204_smoke.py`、`tests/sec1204_debug.py`（提交前可删）。

## 提交状态

**尚未 commit**。按任务要求应为两条独立 commit（T-01、T-02 各一），本次预算耗尽停在工作树脏状态；未 push。
