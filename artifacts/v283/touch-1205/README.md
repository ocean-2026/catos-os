# touch-1205 — 触屏 / 绝对坐标指针验收（feat/touch-abs-1205，基线 9f16fdb）

## 结论（逐字口径）

**本次走的是降级路（B 线）：只通“绝对坐标”。USB HID tablet 未通。**

- `mouse_event_t` 已加入绝对坐标标志 `abs`，绝对事件与既有 PS/2 相对事件走**同一个事件环**，没有另起事件通道。
- 可验证入口：shell 命令 `mouse abs <x> <y>`（绝对移动）、`mouse click <x> <y>`（绝对左键按下+松开）。
- **QEMU `-device usb-tablet` 的 HID 指针驱动没有跑通，也没有在本分支声称通过。** 现有 UHCI 驱动只枚举一个 boot-protocol 键盘，无法枚举 / 解码 tablet（见下方“未完成项与剩余工作量”）。

## 侦察结论（开工前盘点内核输入 / USB 栈）

### 既有输入栈
- PS/2 相对鼠标：`kernel_v25/src/mouse.c`，IRQ12 顶半部收包、重组、入环；事件结构 `mouse_event_t`（`include/mouse.h`），内含驱动维护的绝对落点 `x/y`、相对增量 `dx/dy`、滚轮 `dz`、按键 `buttons/changed/down`。
- 消费方：桌面 `src/gui/input.c::gui_pump_input()`，文本/图形控制台 `src/render.c::con_mouse_poll()`，两者都从同一个环 `mouse_poll_event()` 取事件。
- 事件原本**没有**绝对坐标来源标志位；落点全部来自 PS/2 相对增量累积 + 边界钳位。

### USB 栈现状（`kernel_v25/src/usb_uhci.c`）
- 存在 UHCI 主机控制器探测 / 复位 / 帧表调度（PIIX3/PIIX4 `8086:7020/7112`），轮询式（无中断），DMA 固定在 `0x560000` 身份映射区。
- **但是**：整套实现硬编码为**单一设备、单一端点、单一报告缓冲**：
  - 只走默认地址 0 → SET_ADDRESS(1)，无多设备地址分配；
  - 端点 1、8 字节 boot-protocol **键盘**报告，`feed_report()` 按“修饰键 + 6 键槽”解码；
  - 没有读取 / 解析设备描述符、配置描述符、HID 报告描述符；
  - 调度表里只有一条 QH / 一条 TD / 一块缓冲，没有第二个设备或第二个中断端点的传输链；
  - 没有任何 HID 指针 / tablet / 绝对坐标解码代码，全树 grep 无 `tablet` 指针驱动。
- 判定：**不是一个通用 USB 栈**，只是一个键盘专用 UHCI 桩。在 09:05 截止前把它扩成可枚举第二设备、可解码绝对报告的 tablet 驱动，风险高且会动到唯一的键盘调度链，因此按用户已批准的裁剪走 B 线。

## 实测结果（1024×768，`-vga vmware`，表面 1023×767）

验收镜像：`GFX_MODE=1024x768` 构建；串口 `GFX:mode=1024x768x32 src=svga`，内核上限 `m_max_x=1023 m_max_y=767`。

### 四角落点（经 monitor `xp` 直读内核 `abs_x/abs_y`，并核对串口面包屑）

| 角 | 目标 (x,y) | 实测落点 (x,y) | 结果 | 截图 |
|----|-----------|---------------|------|------|
| 左上 TL | (0, 0) | (0, 0) | PASS | `shots/corner-tl.png` |
| 右上 TR | (1023, 0) | (1023, 0) | PASS | `shots/corner-tr.png` |
| 左下 BL | (0, 767) | (0, 767) | PASS | `shots/corner-bl.png` |
| 右下 BR | (1023, 767) | (1023, 767) | PASS | `shots/corner-br.png` |

边界口径为 **W-1 / H-1 = 1023 / 767**，不是 1024 / 768。

串口面包屑（`serial.log`）：

```
MOUSE:abs x=0 y=0
MOUSE:abs x=1023 y=0
MOUSE:abs x=0 y=767
MOUSE:abs x=1023 y=767
```

### 单点点击

- 目标 (511, 383)，`mouse click 511 383`；实测落点 (511, 383)，PASS。
- 事件序列：绝对按下（LEFT 边缘）→ 同点绝对松开；松开后 `btn=0`。
- 串口：`MOUSE:click x=511 y=383`。
- 前后截图：`shots/click-before.png`、`shots/click-after.png`。
- 限制（B 线）：本次点击落在**控制台选择单元**上取证，**没有**点桌面图标 / 标题栏按钮；桌面部件的命中回投未在本轮回调链路上验证。

### 与相对鼠标共存

- 先绝对落到 (511, 383)，再经 monitor 相对位移 `mouse_move +30 +20`，落点变为 (541, 403)。
- 结论：相对增量仍被消费、叠加在绝对落点之上；指针**没有**跳回引导中心 (400, 300)，两个来源共用一个维护落点，不存在第二条抢包队列。PASS。
- 说明：客体内没有真实插第二只 PS/2 鼠标；共存是在“绝对注入入口 + QEMU monitor 相对鼠标注入”两条输入源同环消费的口径下验证的。

## 证据文件（绝对路径，位于本工作树）

- 本说明：`/home/user/work/catos-touch/artifacts/v283/touch-1205/README.md`
- 串口日志：`/home/user/work/catos-touch/artifacts/v283/touch-1205/serial.log`
- 四角截图：`/home/user/work/catos-touch/artifacts/v283/touch-1205/shots/corner-{tl,tr,bl,br}.png`
- 点击前后：`/home/user/work/catos-touch/artifacts/v283/touch-1205/shots/click-before.png`、`click-after.png`
- 探针脚本：`/home/user/work/catos-touch/tests/touch_abs_1205_probe.py`

## 未完成项：USB HID tablet 驱动（明确未跑通）

剩余工作量（按依赖顺序）：

1. **多设备枚举**：按端口做复位 / 速度识别 / 独立 SET_ADDRESS，分配设备地址；读取并解析设备 / 配置 / HID / 端点描述符（当前只读 8 字节设备描述符后直接地址 1）。
2. **第二条中断传输链**：在 UHCI 帧表里为 tablet 端点新增独立 QH / TD / 报告缓冲（当前固定一条 QH + 一条 TD + 一块 8B 缓冲，位于 `0x560000` 区），解决单链被键盘独占的问题。
3. **HID 报告解码**：解析报告描述符，或按 QEMU usb-tablet 固定布局解码（按键位 + X/Y 16 位绝对量 + 逻辑最值），归一到表面像素；处理 HID `SET_PROTOCOL` / `SET_IDLE` 与低速 / 全速识别。
4. **并入同一事件环**：tablet 绝对报告打成 `abs=1` 的 `mouse_event_t`，与 PS/2 相对路径共存回归（四角直达、不抢包、指针不跳飞）。
5. 接线 QEMU `-device usb-tablet`（配合既有 usb 控制器参数），补真实 tablet 上报的串口打点与截图证据。

## 工程约束遵守情况

- 未改版本号（仍 2.83）；未改 ABI / 块 kind；只在本工作树 `feat/touch-abs-1205` 分支改动；**未 push**。
- 未触碰 `/home/user/work/catos-os` 及其它工作树。
- QEMU：`/home/user/.local/bin/qemu-system-i386`，`-vga vmware`，`-vnc :42`，独立串口文件；未使用 VNC :40/:41/:43；结束按 PID 结束本探针自己的 QEMU。

## 起止与用时

- 开工侦察：2026-12-05 07:33:10 (+08)
- 验收通过 / 取证落盘：2026-12-05 07:47:04 (+08)
- 用时：约 14 分钟（含侦察、内核改动、构建、两轮探针调试、证据归档）。
