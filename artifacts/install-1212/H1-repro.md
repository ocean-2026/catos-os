# H1 — ISO 冷启动「无安装向导」复现与根因定位（T-2026-12-12-07 线 / install-boot）

> 块目标：只钉死根因，不修。时间 2026-12-12 21:38–21:55（H1 22:00 前预跑）。
> 工作树 `/home/user/work/wt-shell-1212b`，分支 `feat/shell-1212b`。QEMU 独占，无残留 guest。

## 1. 结论（先看这条）

- **在「全新空盘 + 挂目标盘」条件下，`.22` 与 `.23` 都正常弹出安装向导**：串口均出现 `IB:boot=iso-grub`、`PREVIEW:mode=full reason=cmdline:catos.mode=full`、`IB:installed=no`、`IB:boot-branch=wizard-first`、`IB:ui-open`、`IB:ui-step=lang`。**向导触发链路在 .22→.23 之间没有被改坏**。
- 向导被抑制有两条已实测路径：
  1. **没挂目标盘** → `ata_drive_count()==0` → `bare-shell`，不进 GUI、不弹向导（最贴近「冷启动没看到向导」的常见误操作：只挂了 ISO、没挂硬盘）。
  2. **挂了一块「已成型 FAT32 但无 install.ok」的盘**（半装/复用盘）→ `fs_fs_ready()==true`，向导判据里的 `!fs_fs_ready()` 不成立 → 落 `bare-shell`，即使 `installed=no` 也不再弹向导。**这是确定的代码口径缺口**：向导门槛按「根盘是否成型」判，而不是按「是否已安装」判，导致一块能用但没装完的盘永远进不了安装向导。
- 未观察到（本次样本外）：`installed=yes` → `installed-shell`，按设计不重复弹向导。

## 2. 复现方法（全部从 ISO 冷启动，未用 `-kernel` 直启）

驱动：`artifacts/t31/t31_qemu.py`；QEMU `/home/user/.local/bin/qemu-system-i386`；空盘 `truncate -s 64M`。
命令模板（以 .23 空盘为例）：

```
python3 artifacts/t31/t31_qemu.py \
  --iso artifacts/delivery/catos-v2.83.23.iso \
  --disk <blank-or-fixture.img> \
  --serial <serial.log> --frames <frames> --timeout 90 \
  --step "wait:IB:boot=iso-grub" --step "wait:IB:desktop-up" \
  --step "sleep:10" --step "shot:<name>"
```

三场景对照（均为 `.23`，另对 `.22` 空盘复跑一遍）：

| # | 场景 | 挂载 | `PREVIEW:mode` | `IB:installed` | `fs_ready` | `ata>0` | `IB:boot-branch` | `IB:ui-open` |
|---|------|------|----------------|----------------|-----------|---------|------------------|--------------|
| A | 全新空盘 | disk23.img（64M 空白） | full（cmdline:catos.mode=full） | no | 否 | 是 | **wizard-first** | **有** |
| B | 无目标盘 | 不挂盘 | full（cmdline:catos.mode=full） | no | 否 | 否(0) | **bare-shell** | 无 |
| C | 成型盘（无 install.ok） | catos_disk.img 夹具 | full（cmdline:catos.mode=full） | no | 是 | 是 | **bare-shell** | 无 |

## 3. 串口原文（逐字摘录）

### 场景 A — .23 空盘（`serial/serial-23-freshdisk.log`）
```
PREVIEW:mode=full reason=cmdline:catos.mode=full
IB:boot=iso-grub magic=0x2badb002
BOOTDEV:iso-grub magic=0x2badb002 cmdline="catos.mode=full"
IB:installed=no
IB:boot-branch=wizard-first
IB:cfg accent=none
BOOT:autostart wizard-first
IB:desktop-up mode=vbe24
IB:ui-open
IB:ui-step=lang
```
`.22` 空盘（`serial/serial-22-freshdisk.log`）同上：`wizard-first` / `IB:ui-open` / `IB:ui-step=lang`。

### 场景 B — .23 无目标盘（`serial/serial-23-nodisk.log`）
```
PREVIEW:mode=full reason=cmdline:catos.mode=full
IB:boot=iso-grub magic=0x2badb002
IB:installed=no
IB:boot-branch=bare-shell
IB:cfg accent=none
[btime] 170ms S8 autostart done
```
（无 `BOOT:autostart wizard-first`，无 `IB:ui-open`，停在 shell prompt。）

### 场景 C — .23 成型盘（`serial/serial-23-fixturedisk.log`）
```
PREVIEW:mode=full reason=cmdline:catos.mode=full
IB:boot=iso-grub magic=0x2badb002
IB:installed=no
IB:boot-branch=bare-shell
IB:cfg accent=none
[btime] 490ms S6 builtins installed
[btime] 530ms S8 autostart done
```
（`S6 builtins installed` 只在 `fs_fs_ready()` 分支出现，证明根盘已成型；但仍 `installed=no`、落 `bare-shell`。）

异常/取消标记：三个场景串口均**未**出现 `IB:ui-cancel`、`IB:install-begin`、`PANIC`、`#PF/#GP/#UD`、`eip=/cr2=`。

## 4. 触发条件源码核对

向导（wizard-first）判据，两处同源：

- `kernel_v25/src/shell.c:8399-8405`（分支打点）：
  ```c
  int no_root = !fs_fs_ready();
  if (boot_mode_is_preview()) branch = "preview-desktop";
  else if (n > 0)             branch = "installed-shell";
  else if (no_root && ata_drive_count() > 0) branch = "wizard-first";
  else                        branch = "bare-shell";
  ```
- `kernel_v25/src/shell.c:9322-9325`（autostart 拉起 GUI）：
  ```c
  } else if (instwiz_not_installed() && !fs_fs_ready() &&
             ata_drive_count() > 0) {
      ser_write("BOOT:autostart wizard-first\n");
      cmd_gui((char *)0);
  }
  ```

谓词整理（wizard-first 当且仅当同时成立）：

```
!boot_mode_is_preview()            // mode=full（cmdline catos.mode=full）
&& instwiz_not_installed()         // 无 /etc/install.ok（installed=no）
&& !fs_fs_ready()                  // 根盘未成型
&& ata_drive_count() > 0           // 至少挂一块目标盘
```

- `instwiz_not_installed()`（`instwiz.c:431-434`）：`fs_fs_ready()` 时读 `/etc/install.ok`，读不到即未安装；与 `IB:installed=` 同源。
- `fs_fs_ready()`（`fs.c:440`）：根 FAT32 是否成型。
- `ata_drive_count()`（`ata.c:229`）：扫描到的硬盘数。

## 5. 根因定位

1. **链路未坏**：空盘挂盘条件下向导正常弹出，`.22`/`.23` 行为一致，排除「J7 或最近改动把向导触发改坏」。
2. **抑制路径 B（无盘）**：谓词要求 `ata_drive_count()>0`；只挂 ISO 不挂硬盘时计数为 0，落 `bare-shell`。这是安装器对「无目标盘」的合理边界，但当前 `bare-shell` 直接退文本 shell、GUI 里也没有任何「请先挂载安装目标盘」的提示，用户观感就是「没向导、装不上」。
3. **抑制路径 C（成型盘缺口，确定缺陷）**：向导门槛用 `!fs_fs_ready()`（根盘未成型）而不是 `!instwiz_not_installed()`（未安装）。一块已经有 FAT32、但没有 `install.ok` 的盘（半装中断、复用旧盘）会让 `fs_fs_ready()==true`，于是既不进 `installed-shell`（无 install.ok），也不进 `wizard-first`（根盘已成型），落 `bare-shell` —— **未安装却不再获得安装向导**。
   - 修复方向（H2 再做，本块不改）：wizard-first 判据应把「根盘未成型」放宽为「未安装」，即 `instwiz_not_installed() && ata_drive_count()>0`；`fs_ready` 只用于区分向导内是否需要先 mkfs。
4. **待用户/现场确认**：用户实测机器到底挂了几块盘、目标盘是空白还是旧盘。若现场是「空机单挂 ISO」，对应路径 B；若「挂了旧盘/半装盘」，对应路径 C。

## 6. 本块 NOT DONE（按切块纪律）

- 未改任何源码、未修判据（H2 范围）。
- 未跑 `install-boot` 全流程（装盘→卸 ISO→持久化）；本块只核冷启动分支与向导弹出。
- 未跑 `--strict` 与全量门禁；本块无代码改动。
- 证据帧 `frames/`：`wizard-23-freshdisk.png`、`wizard-22-freshdisk.png`（向导首屏；深色主题，串口以 `IB:ui-open` 为准）。

## 7. 证据路径

- 本报告：`artifacts/install-1212/H1-repro.md`
- 串口：`artifacts/install-1212/serial/`（23-freshdisk / 22-freshdisk / 23-nodisk / 23-fixturedisk）
- 帧：`artifacts/install-1212/frames/`
- 原始工作目录：`artifacts/bug-1212/p01-boot/`（含 readback 夹具与中间帧）
