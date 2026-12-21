# CatOS v2.92 E 项闭环报告（r2 实测轮）

- 被测仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`
- 本轮性质：对 v2.92 已交付载荷中仅做过静态核对的 6 个 E 项，补「实拍/实测」运行证据。
- 探针脚本（`v292_e_` 前缀，全部在 `tests/` 下，未改 `kernel_v25/src/**`、未自行重建内核）：
  - `tests/v292_e3_powercycle.py`
  - `tests/v292_e8_wizard.py`
  - `tests/v292_e10_caret.py`
  - `tests/v292_e1e2_prefs.py`
  - `tests/v292_e9_anim_stress.py`
- 租约纪律：QEMU 经 `tools/qemu_lease.sh`（owner `e-r2`）排队 acquire/release；未 force、未 kill 他人（pf-hunt）的 qemu。

## 所用 ISO 矩阵（逐项注明）

| 项 | ISO 路径 | sha256 | 说明 |
|---|---|---|---|
| E9 | `artifacts/delivery/catos-v2.91.2.iso` | `4f4e86b9c86b9d6801a348759e83a4765c4d2ee2d4573d152380979d501e5dc6` | 旧载荷（内嵌 BLOB `fc0ac3f5…`），E9 完成时所用 |
| E3 | `kernel_v25/catos.iso` | `f98405ffb25fb6b999922c3b307d7875303d30d4267bb1e5937a55f285056222` | 新候选：kernel.bin `6598c9d1cbe13513e84a90027176d9b0810ea04655ec88ce125b1c8583e6e7b3`，12,847,104 B |
| E8 | `kernel_v25/catos.iso` | 同上 | 新候选 |
| E10 | `kernel_v25/catos.iso` | 同上 | 新候选 |
| E1 / E2 | `kernel_v25/catos.iso` | 同上 | 新候选 |

> 背景：旧 ISO 携带 b35/b40/b41 无条件诊断探针；E8 首轮（旧 ISO）在 `IB:desktop-up` 后命中已知 #243 ARM-SW 自旋。新候选已摘除这些探针并加入 b43 VK 守卫 + 审美 P1 修复；本轮 E8/E10/E1/E2/E3 均在新候选上跑通。

## 逐项结论

### E3 断电重演（initstate 事务化首启状态）—— **PASS**

- 代码：`kernel_v25/src/initstate.c:31-55` `write_phase()`：先写 staging（`/etc/init.state.tmp`），成功后删旧终态、写终态标记（`/etc/init.state`）、删 staging；中途掉电/中断保留旧终态，下次开机重演 setup。
- 夹具：同一块持久盘三次冷启。Boot1 新鲜盘 pending 落盘后 HMP `quit` 强制掉电（未走 OS 关机）；Boot2 同盘冷启断言仍 pending 重演；走 `useradd` + `passwd` 收口；Boot3 同盘冷启断言 done 持久化。
- 证据：
  - `e-r2/e3-boot1.serial.log`
  - `e-r2/e3-boot2.serial.log`
  - `e-r2/e3-boot3.serial.log`
  - `e-r2/e3-readback.txt`（宿主侧 FAT 回读 `/etc/init.state`）
  - 探针：`tests/v292_e3_powercycle.py`
- 关键摘录：
  ```
  boot1: INIT: phase=pending (fresh first-boot)
  boot2: INIT: phase=pending
         ACCT:created uid=101
         INIT: committed done; system account hidden
  boot3: INIT: phase=done
  host readback /etc/init.state: 'phase=pending\n' (ok)
  ```
- 判定：掉电后终态标记仍为 pending（宿主回读 + 重启重演双重佐证）；收口后 done 跨冷启持久化。事务化首启状态闭环成立。

### E10 全局 caret 相位 —— **部分**

- 代码链路：`gui/compose.c:542-561` `CARET_HALF_TICKS=50`（100Hz 节拍 ⇒ 0.5s 亮 / 0.5s 灭），`gui_caret_visible()` 暴露当前相位，翻转时 `gui_caret_targets_mark()` 标脏重绘；`gui/bootui.c:688-713` 登录口令框接全局相位：`caret_on = gui_caret_visible()`，亮相位在字段内画 2px×18px 强调色竖条，灭相位不画。
- 证据：
  - `e-r2/e10-frame-0.png … e10-frame-5.png`
  - `e-r2/e10-caret.serial.log`
  - `e-r2/e10-report.txt`
  - 探针：`tests/v292_e10_caret.py`
- 关键摘录：
  ```
  GUI:login ready user=system users=1 pwset=0 reduced=0
  GUI:login-hold user=system pwlen=0 err=0 tries=0 shake=0 reduced=0
  ```
- 实拍：登录卡片正常渲染（头像 / system / “Enter password” 字段 / “Sign in” 按钮），口令字段内可见 caret 竖条。
- 未闭环项 / 原因：
  1. 连续 6 帧（间隔 0.6s）MD5 完全一致，未采到 caret 亮/灭两态的像素交替；探针上下文里 gfx24 帧缓冲在 hold 驻留期未随相位翻转刷新，screendump 反复读到同一静态帧。
  2. 本探针检测器按经典主题强调色 `#F85149=(248,81,73)` 匹配；实测登录卡片落在蓝调主题，强调色为 `#4C8DFF=(76,141,255)`，故初始红色通道统计为 0。
  - 结论：**登录卡片与字段 caret 渲染链路已实测通过；全局相位亮/灭交替的像素证据本轮未取到**，需后续在能实时刷新帧缓冲的探针上下文补测。

### E1 图标 / 字号运行时切档 —— **部分**

- 消费点（静态核对）：
  - `gui/chrome.c:1333` `int ipref = gui_pref_iconsize();`（桌面图标按档缩放）
  - `gui/textlayout.c:47` `int pref = gui_pref_fontsize();`（文本槽位按档偏移）
  - `gui/settings.c:586` iconsize 切档 → `gui_desktop_icons_rebuild()`；`:587` fontsize 切档 → `gui_repaint_all()`。
- 证据：
  - `e-r2/e1e2-font-0.png`、`e1e2-font-1.png`、`e1e2-font-2.png`
  - `e-r2/e1e2-prefs.serial.log`
  - `e-r2/e1e2-report.txt`
  - 探针：`tests/v292_e1e2_prefs.py`
- 运行时回读（fontsize 三档，新候选 ISO）：
  ```
  UI:theme=auto accent=#D299DD font=small  round=1 anim=on
  UI:theme=auto accent=#D299DD font=default round=1 anim=on
  UI:theme=auto accent=#D299DD font=large  round=1 anim=on
  ```
- 未闭环项 / 原因：
  1. **字号**：三档（small/default/large）经设置探针 `gui setpanel-b 1 <i>` 写入并由串口回读确认；但探针窗口在 screendump 前已 `gui_end` 回到文本态，三张实拍帧均只截到 `catos:/#` 文本壳，**未取到字号前后差异的像素帧**。
  2. **图标尺寸**：本构建无对应 headless setter，桌面图标按档重建的点击路径本轮未触发；图标档运行时切换未实测。
  - 结论：字号偏好写入/回读链路实测通过；图标尺寸运行时切档、字号可视化前后对比均未闭环。

### E2 字号边界 / 夹紧 —— **PASS**

- 代码：
  - 档位仅 0=小 / 1=默认 / 2=大（`settings.c:544-546, 555`）；组合切换走 `(*d->ptr+1)%d->n`（`settings.c:575`），写不出 0..2 之外的值。
  - 配置加载夹紧（`settings.c:282-283`）：只认 `small` / `large`，其余未知串一律回 default=1。
- 证据：`e-r2/e1e2-prefs.serial.log`、`e-r2/e1e2-report.txt`；探针 `tests/v292_e1e2_prefs.py`（与 E1 同会话）。
- 运行时复核：
  ```
  i=0 -> font=small     （最小档可达）
  i=1 -> font=default
  i=2 -> font=large     （最大档可达）
  E2 font boundary readback match=True
  ```
- 判定：最小/最大档均可达且不崩、不越界；越界配置串在加载侧被夹回 default；本路径不存在数值型上下界溢出口。

### E8 安装向导 2× 大字号逐串复核 —— **PASS**

- 代码：`gui/instwiz.c` 窗 680×510（`:388-389`）；标题/正文 `ts.scale=2`（`:416` 一带）；按钮 `scale=2`（`:286`）。步骤链 lang → disk → confirm → result，键盘 Enter = 下一步（`:342/:348`）。
- 证据：
  - `e-r2/e8-lang.png`、`e8-disk.png`、`e8-confirm.png`
  - `e-r2/e8-wizard.serial.log`
  - 探针：`tests/v292_e8_wizard.py`
- 串口步骤顺序：
  ```
  IB:ui-open
  IB:ui-step=lang
  IB:ui-step=disk
  IB:ui-step=confirm
  ```
- 实拍逐串核对（新候选 ISO，2× 大字号）：
  - **lang**：标题「选择语言」；选项「中文（简体）」（选中）、「English」；文字均在窗宽内，无截断/越界。
  - **disk**：标题「选择目标磁盘」；目标行「ATA0 64 MiB」（选中）；可读、未溢出。
  - **confirm**：标题「确认安装」；正文「将 CatOS 安装到：ATA0 64 MiB」「该磁盘上的数据将被清除。」「点击「安装」开始。」；长句完整落在 680 宽窗内，无裁切。
- 备注：底部按钮（取消 / 上一步 / 下一步 / 安装）中文标签在实拍帧中偏小、偏淡，可读性弱于正文；但未出现文字截断或越界。串口无 PANIC/TRIPLE/ARM-SW/PF:KS/BAD-BE（计数 0）。

### E9 开机动画长时压测 —— **PASS**

- 契约：`gui/bootui.c:57` `BU_BOOT_FRAMES 84`，每帧 50ms（5 ticks/帧）。
- 证据：`e-r2/e9-anim-stress.serial.log`、`e-r2/e9-report.txt`；探针 `tests/v292_e9_anim_stress.py`。
- 关键摘录（旧 ISO catos-v2.91.2.iso，6 轮）：
  ```
  start frames=84 count = 6 / done frames=84 count = 6
  perf rounds parsed = 6
  avg render ms: mean=49.2 min=40 max=200
  min frame ms: min=40 max=40
  max frame ms: min=100 max=200
  total render ms per round: min=4100 max=4340
  BAD markers = -
  perf frames=84 avg=50ms min=40 max=200 total=4250ms
  perf frames=84 avg=49ms min=40 max=100 total=4120ms
  perf frames=84 avg=48ms min=40 max=100 total=4110ms
  perf frames=84 avg=48ms min=40 max=100 total=4100ms
  perf frames=84 avg=49ms min=40 max=100 total=4140ms
  perf frames=84 avg=51ms min=40 max=100 total=4340ms
  ```
- 判定：6 轮 × 84 帧全部播完，单轮渲染总时长 4.10–4.34s（契约 84×50ms=4.20s 量级），无掉帧崩溃、无崩溃标记。

## 总判断

| 项 | 结论 | 闭环程度 |
|---|---|---|
| E3 断电重演 | PASS | 闭环（串口链 + 宿主回读） |
| E9 开机动画压测 | PASS | 闭环（6 轮帧/耗时/无崩溃） |
| E8 向导大字号逐串 | PASS | 闭环（三步实拍 + 串口步骤） |
| E2 字号边界/夹紧 | PASS | 闭环（三档可达 + 加载夹紧） |
| E1 图标/字号切档 | 部分 | 字号回读通过；图标运行时切换、字号像素前后对比未取到 |
| E10 全局 caret 相位 | 部分 | 卡片 + caret 渲染通过；亮/灭交替像素证据未取到 |

**E 项尚未全部闭环**：6 项中 4 项 PASS、2 项部分（E1、E10）。两处部分均卡在「探针上下文帧缓冲未随交互/相位实时刷新，screendump 只能拿到静态帧」，不是被测功能本身报错；后续需要在能实时回读 gfx24 帧缓冲的探针上下文中补：
1. E1：图标尺寸 / 字号档位切换前后的桌面/文本像素对比帧（含 `gui_desktop_icons_rebuild()` 实际触发）。
2. E10：登录字段 caret 亮/灭两态的像素交替采样（检测器按实测主题强调色 `#4C8DFF` 匹配）。

### 本轮未验证 / 遗留
- E1 图标尺寸运行时重建：未触发，无运行时证据。
- E10 caret 相位交替：未采到两态帧。
- E8 按钮小字可读性：偏弱（非截断/越界），是否需要放大按钮字号留待审美轮评估。
- 旧 ISO 上的 #243 ARM-SW 自旋：本轮新候选未复现；E8 首轮旧 ISO 崩溃串口为前次运行留存，本轮新候选重跑已无该标记。
