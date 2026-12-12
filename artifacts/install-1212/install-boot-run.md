# install-boot 第 16 门：手工驱动运行说明（供下轮从 NOT_RUN 升级为真门）

> 本门**不计入** 15 门（`gate_all.sh` 的 `GATES` 不含它），单独报 `GREEN/RED/NOT_RUN`；
> 连续两轮稳定绿之后再议并入总数。本轮状态：**NOT_RUN（未在 H6 窗口内实跑）**。

## 一、脚本位置与入口
- 脚本：`tools/gate_install_boot.sh`（已脚本化，无需手工敲命令，三步骤由 `t31_qemu.py` 步骤驱动）。
- 驱动：`artifacts/t31/t31_qemu.py`（步骤语义 `wait/need/forbid/key/keyraw/shot/sleep`）。
- 单实例锁：脚本经 `tools/qemu_window.sh` 的 flock 自 re-exec；不要在另一个门禁 guest 还活着时并发跑。

## 二、怎么跑（命令）
在工作树根目录：

```sh
# 1) 常规一轮（脚本内会先构建；若 kernel.pe/bin 已就绪可 --no-build 省一轮构建）
sh tools/gate_install_boot.sh --no-build --out artifacts/gate/H6-install-boot

# 2) 反例自测（三类反例必须被本门判红，否则门本身是假的）
sh tools/gate_install_boot.sh --selftest --out artifacts/gate/H6-install-boot-selftest
```

- 超时：单段 `T31_TIMEOUT` 默认 180s，可 `T31_TIMEOUT=120 sh …` 覆盖。
- 产物目录 `$OUT/`：`install-boot.log`、`stepA-install.log`、`stepB-disk.log`、`stepC-reboot.log`、`frames/*.png`。

## 三、三段步骤与判据（看哪几行）

### stepA —— ISO + 64M 空盘，向导装盘（`stepA-install.log`）
序列（脚本 `step_a`）：
1. `wait:IB:boot=iso-grub magic=0x2badb002` —— 确实从光盘引导。
2. `need:IB:installed=no`、`need:IB:boot-branch=wizard-first` —— 未安装、走进向导分支。
3. `wait:IB:desktop-up mode=vbe24`、`wait:IB:ui-open`、`wait:IB:ui-step=lang` —— 向导弹出在语言步。
4. 向导三步 `keyraw:ret` 推进：`lang → disk → confirm`。
5. 装盘四段打点必须依次出现：`IB:install-stage1 ok`、`IB:install-stage2 ok`、`IB:install-kernel ok`、`IB:install-ok`。

**判据**：任一 `wait/need` 超时即 stepA FAIL；`install-ok` 缺失 = 装盘未持久化。

### stepB —— 只挂硬盘（卸 ISO），单盘启动 + 改设置（`stepB-disk.log`）
1. `wait:S9 shell prompt ready`。
2. `forbid:BOOTDEV:iso-grub` —— 不许还从光盘起。
3. `need:BOOTDEV:disk-stage1 magic=0x43415431 stage1_param=ok`、`need:IB:installed=yes`、`need:IB:boot-branch=installed-shell`。
4. `key:gui` → `wait:IB:desktop-up`；`key:gui setpanel-accent 3` → `wait:IB:cfg-set accent=#f85149`。

**判据**：仍报 iso-grub = 引导没真写盘（反例 c）；改完 accent 无 `cfg-set` = 设置没落盘。

### stepC —— 再重启，设置持久化（`stepC-reboot.log`）
1. `wait:S9 shell prompt ready`；`need:BOOTDEV:disk-stage1 magic=0x43415431`；`need:IB:installed=yes`；`need:IB:boot-branch=installed-shell`。
2. `need:IB:cfg accent=#f85149` —— 重启后 accent 仍在（持久化）。

**判据**：重启后 accent 回退 = 设置不持久（反例 b）。

## 四、最终判定（`install-boot.log` 末两行）
- 全绿：`RESULT = GREEN` / `install-boot = GREEN`。
- 有失败段：`RESULT = RED:<FAILS>` / `install-boot = RED`，FAILS 列出 `stepA/stepB/stepC`。
- 缺构建产物：`NOT_RUN: missing build/kernel.bin or catos.iso`。

## 五、反例自测（`--selftest`）必须抓出三类
- a) 抹 MBR 代码区：装盘成功但单盘引导必须失败。
- b) 改落盘 accent 为 `#123456`：引导成功但设置不持久，重启必须回退。
- c) ISO 仍挂 + order=d：必须判成 iso-grub，而不是 disk-stage1。
- 自测全抓出：`install-boot-selftest = GREEN (3/3 counterexamples caught)`。

## 六、本轮备注
- H2（`d72aa49`）已把向导触发判据改为「未安装 + 有目标盘」；stepA 的 `wizard-first` / `ui-open` 断言与此一致。
- 本轮 H6 窗口先跑 e3/vprobe 分片；install-boot 未实跑，记 **NOT_RUN**，下轮按第二节命令驱动一次，
  把结果回填到本文件「本轮状态」与 `SUMMARY.txt` 的 `install-boot =` 行（不混入 15 门计数）。

## 七、wizard-first 会话退到桌面 idle（dark / ce 夹具共用坑）

### 两种引导分支（串口先判 `IB:boot-branch=`）
- `installed-shell`（已安装盘，`IB:installed=yes`）：不弹向导，直接停文本 shell 提示符；
  要桌面就手动 `gui`，可拿到带任务栏的桌面 idle。
- `wizard-first`（未安装 + 有目标盘）：内核 built-in 分支自动 `cmd_gui` 并弹安装向导
  （`IB:ui-open` → `IB:ui-step=lang`）。**这个分支下夹具退不出稳定桌面 idle**，是 dark
  组拿不到桌面底帧的根因。

### 退向导到文本 shell 的命令序列（`reach_text_shell`，qemu_driver.py:387）
1. 先等串口 `_boot_branch` 判定分支；`wait_for_prompt` 4s 兜底。
2. 仅当分支=wizard 且串口出现 `IB:ui-open` 才发取消键（未自开不盲发）：
   - `Esc` → 弹确认框（串口 `IB:ui-confirm cancel`）；
   - `Ret` → 确认取消，cancel to shell；
   - `Ret` 兜底一次。
3. 再等 `S9 shell prompt ready` 或屏上提示符（gfx24 后端不镜像 0xB8000，必须 force_text
   切文本后端后提示符才可读）。

### 已知坑（别再卡）
- 退到文本 shell 后重进 GUI，未安装态仍按首跑自开向导（`wizard-first`），不是桌面 idle；
  dark 组 `gui sample` 落回语言选择向导即此因。**dark 判 NOT RUN(夹具)，不计 FAIL**，产品不动。
- 退向导/auto-gui 后会话 cwd 与目录项缓存可能陈旧（ce 裸名/绝对路径 resolve 曾 -2）：
  夹具起手先 `cd /` 强制一次根目录查找，再发 `run /bin/...`（crash_attack.py run_one）。
- 要复现"带任务栏桌面 idle"帧，需用已安装盘（install-boot stepB/C 那条 `installed-shell`
  路径），或先走完向导装盘；wizard-first 空盘会话给不出该帧。

### H22 复核：ce 夹具 `-2` 根因（种子盘缺 `/etc/install.ok`）
- 现象：crash_attack 注入攻击 CE 到副本 `/bin`，起客后 `run /bin/<ce>` 一律
  `[CE] spawn fail=-2`；A16 十个 BAD*.CE 也全 -2（文件未找到，不是加载器按坏头拒绝）。
- 根因：ce 种子盘 `kernel_v25/catos_disk.img` 的 ETC **没有 `/etc/install.ok`**，内核按
  `wizard-first` 重放安装向导，`ce_install_builtins()` 种子阶段重建 `/bin`，把注入的攻击
  CE 抹掉。对照 install-boot 的 readback/disk 镜像含 `ETC/INSTALL.OK`，走 `installed-shell`
  不重放。
- 一次过：ce `DISK_SRC` 换成含 `install.ok` 的已安装盘，或 `prepare_disk()` 注入后给副本
  补写 `install.ok` 目录项；起手 `cd /` → `ls /bin` 确认注入 CE 在列 → 再 `run`。
  换已安装盘后仍 -2，再查 FS 目录项缓存是否需显式 rescan/重挂卷。
