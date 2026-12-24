# CatOS v2.92.7 — VMware 显卡适配 / GUI 失败诊断 修复报告

> 阶段：本阶段只做根因、修复、QEMU vmware-svga 矩阵实测与交付物；**未跑全量门禁 / PF 压测 / 三主题实拍 / 审美复审**（见 §7 未完成项，由下一阶段接手）。
> 基线 HEAD `5d723256`；继承 v2.92.6 设置页液态玻璃整改（`kernel_v25/src/gui/settings.c` 未回退，见 §6）。

## 1. 用户实机反馈（VMware Workstation 17.6.1，guestOS=other）

1. 开机就应该进 desktop；
2. 开机动画应在进入 desktop 过程中播放，播完不应回命令行；
3. 输入 `desktop` 之后仍回命令行，仅播了开机动画。

QEMU 下 v2.92.5 无盘 Live / 已装盘均可自动进 desktop，仅 VMware 失败回 shell。

## 2. 根因分析

### 2.1 代码链路（desktop 入口）
`shell.c: cmd_gui → gui_shell_cmd()`（`gui/chrome.c:8026`）：
`con_request_mode(CON_MODE_VBE24)` → `switch_backend(&be_vbe24)` → `v24_enter()` 逐级尝试回退链。
- 模式进入失败：旧代码只回 `CON_ENODEV`，桌面入口打印一行通用的 `gui: 进入图形块桌面失败`，串口仅 `IB:desktop-fail mode=vbe24`，**不带任何后端/模式/失败原因**。
- 模式进入成功：`gui_begin()` → `gui_boot_login_flow()` → `bu_boot_play()`（开机动画）→ 自动登录 system → 桌面。动画在模式成功之后才播放。

### 2.2 QEMU 复现（v2.92.6 ISO，`/home/user/qemu-root/usr/bin/qemu-system-i386`，`-m 256 -net none`）

| VGA | 结果 | 串口证据 |
| --- | --- | --- |
| `-vga vmware`（16MB VRAM，默认） | ✅ 自动进 desktop | `GFX:mode=1280x1024x32 src=svga`，`IB:desktop-up`，`GUI:login auto system` |
| `-vga vmware -global vmware-svga.vgamem_mb=4` | ✅ 自动进 desktop | 1280x1024x32(SVGA) 因 4MB < 5.24MB 帧缓冲失败 → 落到 1280x1024x24(dispi)；`GFX:mode=1280x1024x24 src=bochs` |
| `-vga std` | ✅ 自动进 desktop | `GFX:mode=1280x1024x32 src=bochs` |
| `-vga cirrus` | ❌ 回 shell | 8 个候选模式全部落空；旧串口无任何原因 |

### 2.3 真实 VMware 与 QEMU 的关键差异
- 真实 VMware 提供 **SVGA II PCI（15AD:0405/0710）**，**没有** Bochs dispi ID 端口（0x1CE/0x1CF）。QEMU 的 `-vga vmware` 设备复用公共 VGA 核，仍应答 dispi ID，所以 QEMU 上 24bpp dispi 兜底能成；**真实 VMware 上 dispi 档一律落空**，24bpp 候选全部无效，只剩 32bpp SVGA 档兜底。
- 旧回退链 32bpp SVGA 只有 1280×1024 / 1024×768 两档，缺 800×600 / 640×480 的 32bpp SVGA 档；小显存或设备限制分辨率时缺少低档兜底。
- `svga_mode_set()` 旧实现不读设备通告的 `R_MAX_WIDTH/R_MAX_HEIGHT`，也不区分失败原因（无 FB / 无 FIFO / VRAM 不足 / FIFO 过小 / LFB 映射失败 / 回读不符）。
- 真实 VMware 的 SVGA 帧缓冲/FIFO 走 PCI MMIO，`vbe_lfb_map()` 已按 UC（PCD）映射（`paging.c:501`），这一路径保留未动。

> 结论：真机上最可能的失败面是 ① SVGA 模式被设备拒绝（分辨率超 maxWidth/Height 或 VRAM/FIFO 不足）后，dispi 兜底在真机不存在；② 失败被吞成通用报错，无法定位。本阶段在 QEMU 可复现的等价面是 `-vga cirrus`（既无 SVGA 也无 dispi），用于验证诊断输出与回退链行为。

## 3. 本轮修复（v2.92.7）

改动文件（产品源码 6 个 + 头文件 2 个）：

| 文件 | 改动 |
| --- | --- |
| `src/svga.c` / `include/svga.h` | ① 新增 `svga_last_fail()` 失败原因串；`svga_mode_set()` 各失败分支打标签：`no FB_START / BAR1 address`、`no FIFO / BAR2 address`、`framebuffer size reported 0`、`FIFO size reported 0`、`width/height readback mismatch`、`pitch too small`、`VRAM too small for mode`、`FIFO window too small`、`FB/FIFO LFB map failed`、`FIFO ring too small`、`enable readback failed`。② 读 `R_MAX_WIDTH/R_MAX_HEIGHT`，请求尺寸超通告上限即判失败（不再等回读不符）。③ 新增 `SVGA_INFO_MAX_WIDTH/HEIGHT` 信息选择器。probe 缺失设备记 `no VMware SVGA II PCI device (15AD:0405/0710)`。 |
| `src/be_vbe24.c` / `include/gfx24.h` | ① 回退链补 800×600×32、640×480×32 两个 SVGA 档（真实 VMware 上 dispi 不存在时的低档兜底）；候选表 8 档全覆盖。② 新增 `vbe24_last_diag()`：汇总最后一次进入失败原因（SVGA 设备在但模式被拒 → `SVGA II: <svga 原因>`；两者都无 → `no SVGA II PCI device and no Bochs dispi ID port`；dispi 在但模式失败 → 具体 dispi 原因）。③ 每档尝试写一行 `GFX:try WxHxBPP` 串口轨迹，便于真机定位卡在哪一档。 |
| `src/gui/chrome.c` | desktop 入口模式失败分支：打印 `gui: 进入图形块桌面失败: <具体原因>`，串口 `IB:desktop-fail mode=vbe24 why=<原因>`（旧版只有通用行 + 无 why）。 |
| `include/catos_version.h` | 版本 `2.92.6` → `2.92.7`。 |

未改：`be_vbe.c`（纯文本 VBE 后端，desktop 不走它）、MTRR/滚动/影子缓冲、`settings.c` 液态玻璃逻辑。

### 3.1 回退链（v2.92.7，顺序即尝试顺序）
1. 1280×1024×32 (SVGA)
2. 1280×1024×24 (dispi)
3. 1024×768×32 (SVGA)
4. 1024×768×24 (dispi)
5. 800×600×32 (SVGA)  ← 新增
6. 800×600×24 (dispi)
7. 640×480×32 (SVGA)  ← 新增
8. 640×480×24 (dispi)

### 3.2 二轮：开机动画 / 登录会话静默回落修复（用户补充症状）

用户补充：真机上「动画播完又回命令行；输入 `desktop` 也是播完动画又回命令行」。`gui_shell_cmd()` 先 `con_request_mode(VBE24)` 成功才进 `gui_boot_login_flow()` 播 bootanim，**动画能播说明 VBE 模式已成功**；回 shell 的更可能分支在登录流程内部，本轮补齐：

**(a) bootanim 阶段退出标志打断进桌面**（`gui/bootui.c: gui_boot_login_flow()`）
- 旧：`rc < 0 || gui_should_exit()` 直接 `return 0`，Esc / 上一轮残留 `exit_requested` 会在动画阶段就把流程打回 shell。
- 新：`rc < 0` → 串口 `GUI:login bootanim-skip rc=<n>`；`gui_should_exit()` → 串口 `GUI:login bootanim-skip exit-flag`；两种情况都先 `gui_input_reset()` 清退出标志（含拖拽/焦点栈），**继续走登录 → 桌面**，不打断。桌面阶段 Esc 回文本 shell 的逻辑不变。

**(b) 自动登录缺用户 → 内置兜底会话**（`shell.c: gui_session_login()`）
- 旧：`user_by_name(name)` 失败即 `return -1`；bootui 只串口 `GUI:login auto system failed` 就 `return 0` 落回 shell，屏幕无提示。
- 新：兜底链依次 `请求名 → system → root → guest`；任一存在即切身份（`g_uid/g_gid/g_caps + session_apply`，脏表落盘）；全部缺失时落到内置兜底会话（`UID_ROOT / CAP_ALL`，即会话默认值），串口 `GUI:login fallback session (uid=root caps=all)`。正常成功仍返回 0；兜底也返回 0，调用方不再区分。登录卡片路径传入的是已校验口令的记录，行为不变。

**(c) 每个 `return 0` 分支都打串口 + 屏幕原因**（`bootui.c` + `chrome.c`）
- 新增 `s_flow_reason` + `gui_boot_flow_reason()`：自动登录失败 / 登录卡片打不开 / 卡片等待中 Esc 三个退出分支分别写原因（`autologin session failed` / `login card unavailable` / `login cancelled by esc`）。
- `chrome.c` 流程退出分支：`gui_end()` → `con_force_text()` 后，屏幕 `gui: 登录流程退出: <why>`，串口 `IB:boot-flow-fail why=<why>`，不再静默回 shell。

改动文件：`kernel_v25/src/gui/bootui.c`、`kernel_v25/src/shell.c`、`kernel_v25/src/gui/chrome.c`、`kernel_v25/src/gui/gui_int.h`；首轮 VBE 诊断/回退改动（`svga.c`/`be_vbe24.c`/`gfx24.h`/`svga.h`）全部保留。


## 4. 构建与载荷校验

- 构建口径：`cd kernel_v25 && export PATH=/home/user/bin:$PATH && sh build.sh iso`；CFLAGS 未加 `-fstack-protector-all`（build.sh 本就 `-fno-stack-protector`）。
- 编译：本轮改动文件无新 error；告警仅既有（`be_vbe24.c:v24_diag` misleading-indentation、`chrome.c` 既有 unused-function/volatile-discard、`shell.c` 既有 implicit/escape-sequence，均在未改动函数）。
- 交付 ISO：`artifacts/delivery/catos-v2.92.7.iso`
  - 大小 **12,861,440 B**；sha256 **`79100810d6364645ced33000709a15d95ec83b22cafa2f20e16786cf06b38e49`**
  - 载荷 `kernel_v25/build/kernel.bin`：**2,093,296 B**；sha256 **`d6f03aa0f816ac7506001a742e4a31f8567710ed40b0b4a47b2434813a6cc0bf`**，offset 10,725,376。
  - `python3 tools/verify_iso_payload.py artifacts/delivery/catos-v2.92.7.iso kernel_v25/build/kernel.bin` → **RESULT=MATCH**（`ISO_BLOB_OFFSET=10725376 SIZE=2093296`）。

> 二轮（登录/动画回落）后重建，覆盖首轮 12,857,344 B / `4d2acbbc…` 的旧包；旧包已被同名文件替换。

## 5. QEMU 实测证据（v2.92.7 ISO）

探针脚本：`tests/v2927_vga_probe.py`（冷启矩阵）、`tests/v2927_desktop_reenter.py`（Esc 回 shell 后盲打 `desktop` 复核）。QEMU 二进制 `/home/user/qemu-root/usr/bin/qemu-system-i386`（6.2.0）；`-m 256 -net none -display none`。

| # | 场景 | QEMU 参数 | 结果 | 截图 | 串口日志 |
| --- | --- | --- | --- | --- | --- |
| 1 | VMware SVGA 16MB | `-vga vmware` | ✅ 冷启 bootanim→自动登录→desktop | `artifacts/review/v2927/ui/vmware16.png` | `artifacts/review/v2927/serial/vmware16.serial.txt`（`GFX:try 1280x1024x32` → `GFX:mode=1280x1024x32 src=svga`，`IB:desktop-up`，`GUI:login auto system`） |
| 2 | VMware SVGA 4MB 显存 | `-vga vmware -global vmware-svga.vgamem_mb=4` | ✅ 自动进 desktop（32bpp 档 VRAM 不足，落到 24bpp dispi） | `artifacts/review/v2927/ui/vmware4.png` | `artifacts/review/v2927/serial/vmware4.serial.txt`（`GFX:try 1280x1024x32` → `GFX:try 1280x1024x24` → `GFX:mode=1280x1024x24 src=bochs`） |
| 3 | std VGA | `-vga std` | ✅ 自动进 desktop | `artifacts/review/v2927/ui/std.png` | `artifacts/review/v2927/serial/std.serial.txt`（`GFX:mode=1280x1024x32 src=bochs`） |
| 4 | cirrus（无 SVGA / 无 dispi，失败对照） | `-vga cirrus` | ❌ 回 shell，**带明确原因** | `artifacts/review/v2927/ui/cirrus.png` | `artifacts/review/v2927/serial/cirrus.serial.txt`（8 档 `GFX:try` 全落空；`IB:desktop-fail mode=vbe24 why=no SVGA II PCI device and no Bochs dispi ID port`；控制台同行可见 ASCII 原因） |
| 5 | 盲打 `desktop` 复核（vmware） | `-vga vmware` | ✅ Esc 回 shell → 盲打 `desktop` → 第二次 `IB:desktop-up` | `artifacts/review/v2927/ui/reenter-vmware.png` | `artifacts/review/v2927/serial/reenter-vmware.serial.txt`（`IB:desktop-up` ×2，两次 `GFX:mode=1280x1024x32 src=svga`） |
| 6 | 盲打 `desktop` 复核（std） | `-vga std` | ✅ 第二次 `IB:desktop-up` | `artifacts/review/v2927/ui/reenter-std.png` | `artifacts/review/v2927/serial/reenter-std.serial.txt`（`IB:desktop-up` ×2，两次 `GFX:mode=1280x1024x32 src=bochs`） |

证据口径：串口以 `IB:desktop-up` / `IB:desktop-fail` / `GUI:login auto system` / `GUI:bootanim done` 为准；截图为 HMP `screendump` 转 PNG。cirrus 属内核当前不支持的显卡（既无 SVGA II 也无 Bochs dispi），失败是预期行为，本轮目标是让失败**可诊断**而非强行驱动 cirrus。

二轮复测（同一 v2.92.7 ISO，登录/会话修复后重建）：vmware16 / std / vmware4 冷启均 `GUI:bootanim done` → `GUI:login auto system` → `IB:desktop-up`；reenter-vmware / reenter-std 各两次 `IB:desktop-up`。正常启动串口**未出现** `GUI:login fallback` / `bootanim-skip` / `IB:boot-flow-fail`（预期：本机种子用户 `system` 存在，未触发兜底/跳过分支）。

### 5.1 失败场景（人为极小显存）说明
4MB 档下 1280×1024×32（5.24MB）被拒属预期；当前 QEMU vmware 设备仍应答 dispi 故 24bpp 兜底成功。真实 VMware 无 dispi，此时由新增的 800×600×32 / 640×480×32 SVGA 档兜底；若仍不足，桌面入口会打印 `SVGA II: VRAM too small for mode`（或对应标签），不再是通用静默报错。

## 6. v2.92.6 液态玻璃整改继承

- `kernel_v25/src/gui/settings.c` 的 v2.92.6 整改**全部保留**（卡片磨砂面/高光/内阴影、fresh teal 描边、classic 行条透明、`st_pill` 上游胶囊开关、classic 说明行 `ADAFBC`、开关槽位 `tg_n=0` 复位）；本轮未改该文件逻辑。
- 版本号单源 `catos_version.h` 已升 2.92.7；设置页/关于界面读到的版本来自该常量。
- v2.92.6 已编 ISO `artifacts/delivery/catos-v2.92.6.iso`（sha `04f8c878…`）仍在交付目录，未删除。

## 7. 未完成 / 风险（移交下一阶段）

- **全量门禁 g23/g24 未跑**：21 门 + install-boot GREEN 未证实；`tools/run_g23.sh` 断点续跑状态见 v2926 交接。
- **#243 PF 压测 3 轮未跑**；三主题 9 张实拍 + glass on/off 对照未采集；审美 r6 复审、独立功能验收终审未发起。
- 真实 VMware Workstation 真机未由本阶段验证（本环境只有 QEMU）；真机 SVGA FIFO/MMIO 行为与 QEMU 仍可能有差异，需 MainAgent 在 `D:\CatOs` 新 VM 上用 v2.92.7 ISO 复核。
- 二轮兜底分支**未做运行时触发**：① `system/root/guest` 全缺的内置兜底会话、② bootanim 阶段 Esc/残留退出标志的跳过续进，本轮只做代码走查与正常路径回归；未用种子盘/探针在 QEMU 里人为删掉 `system` 用户或在动画窗口注入 Esc 复现。下一阶段可借 `userdel system`（盘上持久化）+ 重启验证兜底落 root 会话。
- cirrus / 纯 8bpp 索引显卡仍无可用后端（内核限制，非本轮修复面）。
- 跨重启 `glass=` 持久化、真实指针点击端到端实拍等既有 caveat 沿用。
- 本轮源码 + 报告**未 commit / 未 push**（门禁 GREEN 前不推 main，沿用既有口径）。

## 8. 推荐 VMware vmx 参数（供 MainAgent 新建 VM）

基于 `vmware/CatOS.vmx`（当前 `svga.vramSize=268435456` / `svga.autodetect=TRUE`）与本驱动口径：

```ini
memsize = "256"
guestOS = "other"

# 显卡：保留 SVGA II（默认），不要选 legacy VGA
svga.autodetect = "TRUE"
svga.vramSize = "33554432"      # 32 MiB；下限 16 MiB（16777216），1280x1024x32 帧缓冲约 5.24 MiB + FIFO
svga.maxWidth = "1920"
svga.maxHeight = "1080"
mks.enable3d = "FALSE"           # 本内核不走 3D 加速路径，关掉避免 3D 渲染分支

# 声卡 / 总线
sound.present = "TRUE"
sound.autoDetect = "TRUE"
sound.pciSlotNumber = "16"
usb.present = "FALSE"            # USB 栈未在本机验证，先关
```

说明：
- 驱动按 PCI `15AD:0405`（SVGA2）/ `15AD:0710`（SVGA1）识别；vmx 不要把显卡换成 Cirrus / QXL。
- `svga.vramSize` 低于 16MiB 时 1280×1024×32 可能被拒，内核会自动降到 1024×768 / 800×600 / 640×480；日志以 `GFX:mode=` 与 `IB:desktop-up` 为准。
- 真机若仍回 shell，串口应出现 `IB:desktop-fail mode=vbe24 why=...`，把该 why 值回填即可定位是设备缺失 / VRAM / FIFO / 映射哪一环。

## 9. 收尾闭环（2026-12-24，需求变更后如实记录）

> 需求变更：HTTPS curl + VMware 声卡 + sndtest 报错将合并为 **v2.92.8**；v2.92.7 收尾不再要求跑完剩余 g23 分片。本轮源码、ISO、探针脚本与既有证据保持不变，**未改源码、未重编**。

### 9.1 g23 门禁（部分跑完，未闭环）

- 脚本 `tools/run_g23.sh`（OUT `artifacts/gate/g23`，`--no-build`，挂 `artifacts/delivery/catos-v2.92.7.iso`）；booted payload sha256 = `d6f03aa0f816ac7506001a742e4a31f8567710ed40b0b4a47b2434813a6cc0bf`，ISO↔kernel.bin `verify_iso_payload.py` = **MATCH**（门禁首行 SHA 与该载荷一致）。
- 应父代理要求，在当前分片结束后停止后续分片，**未生成 `SUMMARY.txt`，RESULT 不作 GREEN 结论**。已跑完的 8 个分片均 `EXIT rc=0`（`.ok-*` 标记齐备），逐门结果如下：

| 分片 | 覆盖门禁 | 结果 | 证据 |
| --- | --- | --- | --- |
| ce | ce | GREEN（fsck 11/11 PASS） | `artifacts/gate/g23/ce.log` |
| pixel-a | pixel: dark / dots / dots-hc | 3 组 RESULT=PASS | `pixel.log` |
| pixel-b | pixel: dots-term / tbar-keys / dlg / corner | 4 组 RESULT=PASS | `pixel.log` |
| pixel-c | pixel: st-grow / im-grow / br-grow | 3 组 RESULT=PASS | `pixel.log` |
| e3-vprobe | e3 / vprobe | 双 verdict PASS | `e3.log` / `vprobe.log` |
| small1 | locktest / drag / dedup / kinds | 全 PASS | 对应 `.log` |
| stack1 | stack-stack / stack-region / stack-flip / stack-ztwo | 四项 GREEN | 对应 `stack-*.log` |
| stack2 | stack-window / stack-menu / link / smp | 全 GREEN（SMP-GATE PASS） | 对应 `.log` / `shard-stack2.log` |

- **未跑（未触发，不计结论）**：`netproof`、`playwav`、`playedge`（audio-net 片）、`animcontent`、`bootlogin`（anim-login 片）、`install-boot`。被中途终止的 audio-net 片只留下半成品 `playwav.log` / `shard-audio-net.log`，**不判 PASS**。
- 口径：上述 8 分片通过是分片级 `rc=0` + 日志内容复核；全量 21 门 + install-boot GREEN **未在 v2.92.7 证实**，留给 v2.92.8 首轮复跑。

### 9.2 本轮未做（按需求变更取消/顺延 v2.92.8）

- **#243 PF 压测 3 轮**：未跑（`tests/pf_repro_mouse.py --group terminal --trajectory hscan --step 24 --interval 0.25 --duration 30`，输出 `artifacts/review/v2927/pf/`）。
- **三主题 + 液态玻璃实拍 9 张 + glass on/off 对照**：未采集；既有证据仍为 §5 的 6 张 VGA 矩阵截图（`artifacts/review/v2927/ui/`）。
- 真机 VMware Workstation 复核、兜底会话 / bootanim-skip 分支运行时触发、审美 r6 复审、独立功能验收终审：均未做（见 §7）。
- v2.92.8 待合并范围：HTTPS curl、VMware 声卡（ES1371/SB16）适配、sndtest 报错修复；合并后需重跑 g23 全量 21 门 + install-boot、PF 3 轮、三主题实拍再出闭环结论。

### 9.3 交付物（本轮随 commit 入仓）

- 源码：`kernel_v25/include/{catos_version.h,gfx24.h,svga.h}`、`kernel_v25/src/{svga.c,be_vbe24.c,shell.c}`、`kernel_v25/src/gui/{bootui.c,chrome.c,settings.c,gui_int.h}`（settings.c = v2.92.6 液态玻璃整改，完整继承）。
- 探针：`tests/v2927_vga_probe.py`、`tests/v2927_desktop_reenter.py`、`tests/v2926_ui_shots.py`、`tools/run_g23.sh`。
- 报告/证据：本报告、`artifacts/review/v2926/`、`artifacts/review/v2927/`（6 张矩阵截图 + 6 份串口日志）、`artifacts/review/v291/handoff-v2927.md`、`handoff-v2928.md`、`history.md`、`CatOS-内核问题清单.md`。
- ISO：`artifacts/delivery/catos-v2.92.7.iso`，12,861,440 B，sha256 `79100810d6364645ced33000709a15d95ec83b22cafa2f20e16786cf06b38e49`；载荷 kernel.bin sha256 `d6f03aa0f816ac7506001a742e4a31f8567710ed40b0b4a47b2434813a6cc0bf`。按仓库 `.gitignore`（`*.iso`）ISO 不入库，沿用 v2.92.5/2.92.6 先例，由 MainAgent 同步到 `D:\CatOs`。
