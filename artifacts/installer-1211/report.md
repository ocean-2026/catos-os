# CatOS 首启安装向导（install-firstboot-1211）验收报告

- 分支：`feat/install-firstboot-1211`（基于 `20786e5`）
- 工作树：`/home/user/work/wt-1211-inst`（独立 worktree，未 push）
- 源码根：`kernel_v25/`
- 起止：2026-12-11 20:35 → 21:16（CST）；本机 2 核 3GB，构建全程 `flock /tmp/catos-build.lock`，未并行构建
- 门禁：`tools/gate_install_boot.sh --no-build` → **install-boot = GREEN**（原文见文末）

---

## 1. 真因（先证据后结论）

### 1.1 诊断方法
用当前工作树 `kernel_v25/catos.iso`（HEAD=20786e5）在 QEMU 真跑一轮，抓串口 + 首帧；
同时从 ISO 内抽取实际 `GRUB/GRUB.CFG` 比对，不预设结论。诊断帧：`frames/01-grub-menu.png`、
`frames/01-shell-after-boot.png`，串口：`frames/diag-serial.log`。

### 1.2 GRUB 侧不是主因
最终 ISO 内实际 grub.cfg（从 `kernel_v25/catos.iso` 抽取，未改 `build/patch_work_iso.py`）：

```
set timeout=5
set default=0

menuentry "CatOS 安装 Install (writable)" {
    multiboot /kernel.bin catos.mode=full
    boot
}

menuentry "CatOS 试用 Preview (read-only)" {
    multiboot /kernel.bin catos.mode=preview
    boot
}
```

- 双条目齐全；`default=0` 指向「Install (writable)」；`timeout=5`；full/preview cmdline 正确。
- 首帧 `01-grub-menu.png`：首条目前带高亮星号 `*`，即默认项确为安装项。
- 串口：`IB:boot=iso-grub magic=0x2badb002`、`BOOTDEV:iso-grub ... cmdline="catos.mode=full"`、`PREVIEW:mode=full`。

### 1.3 真因
内核以 full 模式起来、`/etc/install.ok` 不存在（串口 `IB:installed=no`）之后，**桌面/Shell 流程里没有任何“弹出 GUI 安装器”的接线**：
- 安装器只有命令行一条路径：`src/shell.c:4437` 的 `cmd_install()` → `install_run()`（`src/install.c`）；
  不在 Shell 手动敲 `install`，就不会触发任何装盘动作。
- 代码里不存在首启 GUI 安装向导；`src/task.c` 桌面启动路径、`src/gui/chrome.c` 桌面入口都没有自动打开安装器的钩子。
- 诊断帧 `01-shell-after-boot.png`：进系统后停在 Shell 提示符，无安装窗口；串口全程无任何向导打点。

> 附带观察（历史现状，非本次引入）：本构建默认 `GUI_AUTOSTART=0`，ISO full 会话落地到 Shell 提示符；
> 向导在「桌面起来后」自动弹出（见 §2.1），与既有 install-boot 门禁 stepA 依赖 Shell 提示符的约定保持一致。

### 1.4 排除项
- 不是 GRUB 默认项选错、不是超时被改坏、不是 preview 模式误判、不是 `install.ok` 误判为已装。
- 诊断串口无 `IB:ui-open`（向导未注册），与 §1.3 结论一致。

---

## 2. 改动清单（文件:行号）

### 2.1 新增 `kernel_v25/src/gui/instwiz.c`（358 行）
四步 GUI 安装向导，自绘正文 + 按钮行，复用现有块/事件框架（口径同 `taskmgr.c`）。

| 位置 | 职责 |
|---|---|
| `iw_gather_disks()` `:85` | 枚举 ATA 盘，判定口径与 `install.c pick_target()` 一致：`sec > 1`（排除只读/零容量/空槽） |
| `iw_body_render()` `:113` | 按步骤自绘：语言 → 磁盘 → 确认 → 进度/结果 |
| `iw_do_install()` `:190` | 先进「进度」页刷一帧，再同步调用 `install_run()` 装盘；回写 `IB:ui-done code=N` |
| `iw_rebuild_footer()` `:233` | 按步骤重建按钮行：取消/下一步、上一步/下一步、上一步/安装、关闭 |
| `iw_key()` `:261` | 键盘钩子：↑↓ 选择，Enter 前进/确认，Esc 关闭 |
| `gui_instwiz_open()` `:297` | 打开向导；preview 模式直接拒绝并打点 `IB:ui-open skip reason=preview` |
| `instwiz_not_installed()` `:354` | 读 `/etc/install.ok`，判据与 `src/shell.c:8386` 的 `IB:installed=` 打点**同一口径** |

串口可断言打点：
- `IB:ui-open` —— 向导打开
- `IB:ui-step=lang|disk|confirm|result` —— 步骤切换
- `IB:ui-done code=N` —— 装盘结束（`N=0` 成功；其余为 `INST_ERR_*`，结果页带错误码与 `install_strerror()` 原因）

### 2.2 `kernel_v25/src/gui/chrome.c`（桌面入口接线）
- `:6155` 枚举追加 `APP_INSTWIZ`。
- `:6237` 命令解析：`installwiz` → `APP_INSTWIZ`（手动重装进桌面入口）。
- `:6392-6394` 自动弹出接线：
  ```c
  if (app_open == APP_INSTWIZ ||
      (app_open == APP_NONE && !boot_mode_is_preview() && instwiz_not_installed())) {
      gui_instwiz_open();
  }
  ```
  即：full 引导态且未安装，桌面起来后自动弹向导；preview 不弹；已安装（install.ok 存在）不弹。

### 2.3 `kernel_v25/src/shell.c`（手动触发入口）
- `:401` help 行：`installwiz`。
- `:8208` 内建命令名表追加 `installwiz`。
- `:8785` 分派：`installwiz` → `cmd_gui("installwiz")`，从 Shell 手动打开向导（重复安装入口）。

### 2.4 `kernel_v25/include/gui/gui.h`
- `:170-174` 声明 `gui_instwiz_open/close_all/active`、`instwiz_not_installed`。

### 2.5 `kernel_v25/build.sh`
- `:223` 编译循环追加 `src/gui/instwiz.c`。
- `:242` `KERNEL_OBJS` 追加 `build/instwiz.o`。

### 2.6 未改动
- `src/install.c`（装盘/校验/回滚/写 `install.ok` 全部沿用原实现）。
- `build/patch_work_iso.py`（GRUB 双条目/default=0/timeout=5 本就正确，未改）。
- 诊断期临时加过的键盘/输入调试打点已全部回退，`git diff` 中 `input.c`、`keyboard.c` 无残留改动。

---

## 3. 四步向导行为

1. **语言选择**：中文（简体）/ English；↑↓ 或点击选择。
2. **目标磁盘**：列出符合 `sec > 1` 的 ATA 盘（槽号 + 容量 MiB）；无可用盘时给出提示。
3. **确认页**：写明将格式化哪块盘（槽号 + 容量），提示现有数据将被清除；按钮「上一步 / 安装」。
4. **进度/结果页**：先显示「正在安装，请稍候…」，`install_run()` 返回后：
   - 成功（`code=0`）：「安装完成。请重启计算机进入系统。」
   - 失败：错误码 + `install_strerror(rc)` 原因。

只读根 FS 约束：向导本身**不向根 FS 播种任何文件**；落盘内容仍由 `install.c` 写目标盘完成。

---

## 4. 真机（QEMU）验收记录

### 4.1 ISO full 首启 → 向导四步 → 装盘成功
镜像：工作树 `kernel_v25/catos.iso`；空盘 64M；串口 `frames/final-serial.log`；帧 `02-wiz-lang / 03-wiz-disk / 04-wiz-confirm / 05-wiz-result.png`。

串口关键行（原文）：
```
PREVIEW:mode=full reason=cmdline:catos.mode=full
IB:boot=iso-grub magic=0x2badb002
BOOTDEV:iso-grub magic=0x2badb002 cmdline="catos.mode=full"
IB:installed=no
IB:desktop-up mode=vbe24
IB:ui-open
IB:ui-step=lang
IB:ui-step=disk
IB:ui-step=confirm
IB:install-begin target=0 sectors=131072
IB:install-seed ok
IB:install-stage1 ok
IB:install-stage2 ok
IB:install-kernel ok bytes=1965616
IB:install-ok
IB:ui-done code=0
IB:ui-step=result
```
四步帧：语言（`02`）→ 磁盘 `ATA0 64 MiB` 选中（`03`）→ 确认页写明目标盘与格式化警告（`04`）→ 结果页「安装完成。请重启计算机进入系统。」（`05`）。

### 4.2 已安装系统重启：直接进桌面，不弹向导
盘：4.1 回读盘；串口 `frames/reboot-serial.log`；帧 `06-disk-desktop.png`。
```
IB:boot=disk-stage1 magic=0x43415431
BOOTDEV:disk-stage1 magic=0x43415431 stage1_param=ok
IB:installed=yes
IB:desktop-up mode=vbe24
```
- 进 Shell 前 `forbid:IB:ui-open` 通过；进桌面后再次 `forbid:IB:ui-open` 通过。
- 与 `IB:installed=yes` 口径一致，不存在「串口说已装、界面又弹向导」的矛盾。

### 4.3 preview 试用：不弹向导、不装盘
串口 `frames/preview-serial.log`；帧 `07-preview-shell.png`。
```
PREVIEW:mode=preview reason=cmdline:catos.mode=preview
BOOTDEV:iso-grub magic=0x2badb002 cmdline="catos.mode=preview"
ROMODE:preview-on (writes blocked) -- save/settings/install/useradd will be refused
```
`IB:ui-open` 未出现；向导在 `gui_instwiz_open()` 内还有第二道 preview 护栏（`:301`）。

---

## 5. install-boot 门禁结果

命令：`sh tools/gate_install_boot.sh --no-build --out artifacts/installer-1211/gate`
（`--no-build`：ISO 已由 `flock /tmp/catos-build.lock sh build.sh iso` 预构建，避免并行构建。）

`artifacts/installer-1211/gate/install-boot.log` 原文：
```
SHA256 9d7bdf9a92780c846fee6d83eaff8fa8239bbacdb79e849ad58921994817a13c
[stepA] IB:boot=iso-grub magic=0x2badb002
[stepA] IB:installed=no
[stepA] IB:cfg accent=none
[stepA] IB:install-begin target=0 sectors=131072
[stepA] IB:install-seed ok
[stepA] IB:install-stage1 ok
[stepA] IB:install-stage2 ok
[stepA] IB:install-kernel ok bytes=1965616
[stepA] IB:install-ok
[stepA] PASS
[stepB] IB:boot=disk-stage1 magic=0x43415431
[stepB] IB:installed=yes
[stepB] IB:cfg accent=none
[stepB] IB:desktop-up mode=vbe24
[stepB] IB:cfg-set accent=#f85149 via=settings-ui
[stepB] PASS
[stepC] IB:boot=disk-stage1 magic=0x43415431
[stepC] IB:installed=yes
[stepC] IB:cfg accent=#f85149
[stepC] PASS
RESULT = GREEN
install-boot = GREEN
```
- 判定：**GREEN**。
- 三步全 PASS；本次改动未导致门禁倒退。stepA 仍走既有命令行 `install` 路径（向导与 CLI 共用 `install_run()`）。
- 无 RED 项；不存在「本次引入的红」需要单独归因。

---

## 6. 限制与遗留

1. **桌面自动进入未打开**：本构建 `GUI_AUTOSTART=0`，ISO full 会话先落地 Shell；向导在桌面入口（`gui` / 既有 autostart）自动弹出。若产品要求「开机即见向导、无需先 `gui`」，后续需单独评估 ISO full 会话自动进桌面，并相应复核 install-boot stepA 的 Shell 提示符约定——本次未改，以免门禁倒退。
2. **手动重装入口**：当前为 Shell 命令 `installwiz`（等价 `gui installwiz`）；尚未在「设置」或桌面播种安装器快捷方式。受只读 ISO 根 FS 限制，桌面 `.lnk` 播种需在装盘后的目标盘流程里处理，列入后续待办。
3. **GRUB 中文渲染为 `??`**：GRUB 字体缺 CJK 字形，两条目英文名可辨、默认项高亮正常；属历史现状，本次未动 GRUB 字体链。
4. **向导语言选择**：当前仅记录会话内语言偏好，未写目标盘 `/etc/lang`（沿用 `install.c` 既有种子逻辑）；如需安装后持久化语言，需在 `install.c` 种子阶段补参数传递。
5. **错误页**：失败原因复用 `install_strerror()`；未在向导内提供重试/重新选盘闭环，失败后由用户关闭向导、从 Shell `install` 或重开 `installwiz` 再来一轮。

---

## 7. 证据文件清单

- `01-grub-menu.png` —— GRUB 双条目，默认安装项高亮。
- `02-wiz-lang.png` —— 向导第 1 步：语言。
- `03-wiz-disk.png` —— 向导第 2 步：目标磁盘。
- `04-wiz-confirm.png` —— 向导第 3 步：确认（目标盘 + 格式化警告）。
- `05-wiz-result.png` —— 向导第 4 步：结果（成功）。
- `06-disk-desktop.png` —— 已安装盘重启直进桌面，无向导弹窗。
- `07-preview-shell.png` —— preview 只读会话，无向导弹窗。
- `frames/final-serial.log` / `frames/reboot-serial.log` / `frames/preview-serial.log` / `frames/diag-serial.log` —— 原始串口。
- `gate/install-boot.log` —— 门禁判定原文。
