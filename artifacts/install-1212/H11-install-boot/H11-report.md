# H11 install-boot 手工一轮 + ce 会话侧定位（2026-12-13 01:30→01:45）

只 commit 未 push、未出 ISO；payload sha `1b4ed5f6cdee6fd15c19f063e432e18b6f681c14af2e0c25d69022eff1c73f39`。

## 一、install-boot 第 16 门（单独列，不计入 15 门）

### 1. 取消路径（空盘 → wizard-first → 取消回 shell，不得出现 install-begin）
证据：`cancel-serial.log`、`cancel-screen.txt`、`cancel_probe.py`。
- 串口打点按序：
  - `IB:boot=iso-grub magic=0x2badb002`
  - `IB:installed=no`、`IB:boot-branch=wizard-first`
  - `IB:desktop-up mode=vbe24`、`IB:ui-open`、`IB:ui-step=lang`
  - `IB:ui-confirm cancel` → `IB:ui-cancel to=shell`
- **无** `IB:install-begin` / `install-stage1|2|kernel|ok`（grep 空）。
- 判据：取消路径 **GREEN** —— 未安装空盘进向导，取消后回文本 shell，未落盘安装。

### 2. 正路径（选继续安装到 install-begin 即停；实跑走完 install-ok）
证据：`stepA-install.log`、`install-boot.log`、`frames/A1-install-iso.png`。
- stepA 打点：`IB:ui-step=lang→disk→confirm` → `IB:install-begin target=0 sectors=131072` → `IB:install-seed ok` → `install-stage1/2/kernel ok` → `IB:install-ok` → `IB:ui-done code=0`。
- 判据：装盘正路径 **GREEN**（向导三步推进、写盘持久化成功）。

### 3. stepB 单盘启动 + 设置改动（FAIL rc=3，探针标记口径陈旧，非产品装盘失败）
证据：`stepB-disk.log`、`frames/B1-disk-desktop.png`、`B2-desktop.png`。
- 单盘引导：`IB:boot=disk-stage1 magic=0x43415431`、`IB:installed=yes`、`IB:boot-branch=installed-shell`，桌面可达。
- 实际落盘：`CFG:set key=accent val=#f85149`、`SETTINGS:accent-probe idx=3 rgb=#F85149` —— accent 已改成红。
- 门禁 `wait:IB:cfg-set accent=#f85149` 是**陈旧标记**：源码里不存在 `IB:cfg-set` 行；实际打点为 `cfg.c:324 CFG:set key=… val=…` 与 `settings.c:1140 SETTINGS:accent-probe rgb=…`。探针等不到旧标记 → rc=3。
- stepC（重启后 accent 持久化）因 stepB 提前退出未跑。

### install-boot 实况
`install-boot = RED`（gate 脚本判读），但拆开看：**装盘/取消两条产品路径 GREEN**；RED 来自 stepB 探针标记口径不匹配，stepC 未验证。
- 待办（夹具口径，非产品）：`gate_install_boot.sh` stepB 的 `IB:cfg-set accent=` 改为匹配 `CFG:set key=accent val=` 或 `SETTINGS:accent-probe rgb=#F85149`；补跑 stepC 持久化。

## 二、ce 会话侧定位（未跑到 GREEN，剩余卡点如实记录）

### 已排除
- 产品 loader/exec/FAT 无回归：gate 准备盘手动起机，内置 `CC.CE` 与注入 `ATKPIPE.CE` 均跑通（ATK-DONE exit0）；盘上 `ATKPIPE.CE sz=1912 cl=650`，8.3 名正确（见 H9 判定表追加段、`H10-ce-fork/fork-screen.txt`）。
- `-2 = fs_resolve_file ENOENT`（`task.c:3837-3841`、`:3366-3367`）；PE 校验拒是 `-5`。

### 夹具口径瑕疵（已定位行号，本轮 seed 未触发）
- `crash_attack.py:260-289 strip_autostart()` 只在 `/ETC` 下找前缀 `AUTOSTAR` 的条目并标记删除；但内核自启目录是 `AUTOSTART_DIR="/etc/autoexec"`（`shell.c:9158`，8.3 名 `AUTOEXEC`）。名称口径不一致：即便盘上有自启脚本，此夹具也摘不到。
- 本轮 seed `catos_disk.img` 的 `/ETC` 目录为空（无 AUTOEXEC/AUTOSTAR 条目），故此瑕疵未直接造成本轮 -2。

### 剩余卡点（下轮继续，未定位到具体行）
- gate 内 A11 退向导回 shell 后 `run /bin/ATKPIPE.CE` 仍 `fail=-2`，手动起机同盘却可解析；差异落在**起机会话**：退向导/退 GUI 后的根卷与 cwd 与手动直 shell 不同（可能仍解析到 cdrom 卷，或目录项缓存未刷新）。需下轮在 guest 内 `ls /bin`、`pwd`、`mount`/卷标记取证，定位是根卷选择还是目录缓存。
- A16 本轮 OK（10 坏头全拒）；上轮 `#PF` 未复现。

## 三、备注
- 本块未改产品源码；未跑 15 门全量；strict RC=0、BSS 未增。
- H11-install-boot 目录内 `.img` 为临时夹具盘，gitignored。
