# H2 — 向导触发判据修复 + install-boot 门可跑（install-boot）

> 块目标：按 H1 根因修；把 `install-boot` 从 NOT_RUN 变成能真跑的脚本。
> 工作树 `feat/shell-1212b`；strict RC=0，`_bss_end=0x01a2cbe8`。

## 1. 根因（H1 定位，本轮确认两处口径错误）

wizard-first 触发条件在三处同源，旧实现都把门槛写成「根盘未成型 `!fs_fs_ready()`」，而正确口径应是「**未安装** `instwiz_not_installed()`」：

1. `shell.c` 分支打点：`no_root = !fs_fs_ready()`；
2. `shell.c` `boot_autostart()` 自启判定：`instwiz_not_installed() && !fs_fs_ready() && ata>0`；
3. `chrome.c` 桌面/弹窗两处：同上。

由此产生两类抑制：
- **成型但未安装的盘**（FAT32 已成型、无 `/etc/install.ok`，半装中断/复用盘）：`fs_fs_ready()==true`，向导门槛被卡，落 `bare-shell`，不再获得安装向导（确定缺陷）。
- 判据 `n == 0` 是第二个坑：`fs_read_text()` 读不到文件返回 **-1**，不是 0；`n==0` 对 -1 为假，必须用 `n <= 0`（与 `instwiz_not_installed()` 同口径）。

## 2. 修复（commit 见末尾）

- `shell.c` 分支：门槛改为 `n <= 0 && ata_drive_count() > 0`（未安装 + 有目标盘），去掉 `!fs_fs_ready()`。
- `shell.c` autostart：`instwiz_not_installed() && ata_drive_count() > 0`，去掉 `!fs_fs_ready()`。
- `chrome.c` 桌面壳与弹窗两处：去掉 `!fs_fs_ready()`，保留 `instwiz_not_installed() && ata>0`。
- 未改排序/置 z/安装器写盘逻辑；未碰 preview 只读分支。

## 3. 实测矩阵（本地构建，三场景冷启动）

| 场景 | 盘 | `IB:installed` | `IB:boot-branch` | `BOOT:autostart` | `IB:ui-open` |
|------|----|----------------|-----------------|------------------|--------------|
| 全新空盘 | 64M 空白 | no | **wizard-first** | wizard-first | **有**（ui-step=lang） |
| 成型盘（无 install.ok） | catos_disk 夹具 | no | **wizard-first** | wizard-first | **有**（ui-step=lang） |
| 无目标盘 | 不挂盘 | no | bare-shell | （无） | 无 |

串口原文（逐字）：

### 空盘 `serial/serial-h2-freshdisk.log`
```
IB:installed=no
IB:boot-branch=wizard-first
BOOT:autostart wizard-first
IB:desktop-up mode=vbe24
IB:ui-open
IB:ui-step=lang
```

### 成型盘 `serial/serial-h2-fixturedisk.log`
```
IB:installed=no
IB:boot-branch=wizard-first
BOOT:autostart wizard-first
IB:desktop-up mode=vbe24
IB:ui-open
IB:ui-step=lang
```

### 无盘 `serial/serial-h2-nodisk.log`
```
IB:installed=no
IB:boot-branch=bare-shell
[btime] 140ms S8 autostart done
```

无 `IB:ui-cancel`、`IB:install-begin`、`PANIC`、`#PF/#GP/#UD`、`eip=/cr2=`。

## 4. install-boot 门现状

脚本：`tools/gate_install_boot.sh`（单实例 flock，三态 GREEN/RED/NOT_RUN）。
- stepA 断言：`IB:boot=iso-grub` → `IB:installed=no` → `IB:boot-branch=wizard-first` → `IB:desktop-up` → `IB:ui-open` → `IB:ui-step=lang`，再 Enter 推进 lang/disk/confirm 到 `install-ok`。上述打点本轮均已实测产出。
- 运行：
  ```
  sh tools/gate_install_boot.sh --no-build --out artifacts/gate/<ts>-install-boot
  ```
  （`--selftest` 跑三类反例抓红；stepB 卸 ISO 单盘持久化、stepC 重启复核设置。）
- 本块**未跑完整三步装盘流程**（stepA→B→C  heavy QEMU 流）；冷启动分支与向导弹出已实测通过。门在汇总口径里仍按独立门单列，未并入 14/14 总数；纳入总数前需连续两轮全绿。

## 5. NOT DONE

- 未跑 stepA→B→C 全流程装盘与持久化复核；未在本轮把 install-boot 计入门禁总数。
- 未重跑 15 门全量；本轮无 GUI 视觉改动。
- 交付 `.22`/`.23` ISO 为预编译，不含本修复；需重新出 ISO 才带此修复。

## 6. 证据路径

- 报告：`artifacts/install-1212/H2-fix.md`（本文件）、`H1-repro.md`
- 串口：`artifacts/install-1212/serial/`（h2-freshdisk / h2-fixturedisk / h2-nodisk + H1 四份）
- 帧：`artifacts/install-1212/frames/`
