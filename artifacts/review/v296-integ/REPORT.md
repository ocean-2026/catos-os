# CatOS v2.96.0 — 内置 computer-use bridge（agent-use-computer M1）

- 基线：origin/main `15678ed7`（v2.95.0）
- 版本：`kernel_v25/include/catos_version.h` → `2.96.0`
- 最终 ISO：`kernel_v25/catos.iso`，**13,996,032 B**，sha256 `8f059ec4e7a4c944ffacdd227e8220013bd46ebafa45c5b8fa7bad9c7a3dfc1d`
- 协议说明：`docs/developer/93-设计规格/gui/agent-bridge-protocol-v2.96.md`
- 客态探针：`tests/v296_agent_bridge_probe.py`（QEMU 串口 chardev unix socket 双向 JSON-RPC）

## 1. 做了什么（最小闭环）

| 项 | 实现 |
|---|---|
| 传输 | COM1 polled UART 双向：`serial_log.c` 新增 `ser_try_getc()`；`agentd.c` 行缓冲（1199 B/行）按行 JSON-RPC；响应以 `@@RPC ` 前缀单行输出（`@@RPC {"id":N,"result":{...}}` / `@@RPC {"id":N,"error":{"code","message"}}`） |
| 轮询 | `chrome.c:gui_idle_step()` 每拍 `agent_poll()`（在 `cua_pump()` 之后）；急停热键 `kb_estop_requested()` 在每拍入口检查 |
| 方法 | `ping`、`bridge.status/enable/disable/estop/audit`、`wait{ms}`、`screen.capture{x,y,w,h}`（RLE+base64、cursor{x,y,shape,name}）、`input.mouse{action:move/click/rclick/double/drag/scroll/down/up,...}`、`input.key{action:type/press/hotkey,...}`、`window.list`、`app.launch{name,path?}` |
| 同源坐标 | 截图读 `gfx24_getpx`（与 GUI 画笔同一帧缓冲读回），`window.list` 取根块 `btable_get(rect)`，鼠标注入写 `mouse.c abs_x/abs_y` 同一 `m_max_x/m_max_y` 钳制 |
| 真实输入路径 | 鼠标 `mouse_synth_move/button/wheel` → `enqueue_event(...,abs=1,synth=1)` 进真实 `evq` 环；键盘 `kbd_feed_byte_synth()` 写入 `scq[]` + `scq_syn[]` 平行环，经 `kb_getkey_timed()` 正常解码；焦点 / z-order / 拖拽状态机 / 菜单加速键 / Tab / Esc 全部走原 GUI 路径 |
| synthetic 打标 | `mouse_event_t.synth`、`scq_syn[]`/`kb_last_key_synth()`；串口 `AGENTD:inject ... synth=1` 与消费侧 `SYNTH:mouse x=.. y=.. btn=.. chg=.. dz=..` / `SYNTH:key code=..`（探针实测 mouse 20 条、key 18 条） |
| 安全 | 方法硬编码白名单；无内核内存读写 / 无 shell / 无任意文件写；`app.launch` 复用 `cua.c:cua_open_name` 固定开窗表（新导出 `cua_launch_app()`）；`bridge.disable`/`bridge.enable` 可开关；**全局急停热键 Ctrl+Alt+X** 在 `keyboard.c:scq_pop()` 入口消费并置位；16 条环形审计 `AGENTD:audit seq=N method=... ok=0/1 [synth=1]` + `bridge.audit` 回读 |
| 错误码 | -32600 非法请求、-32601 方法不存在、-32602 参数/键/应用名非法、-32001 bridge 已禁用、-32003 内存不足 |

## 2. 实测证据（最终 ISO `8f059ec4` 上）

### 2.1 客态探针 `tests/v296_agent_bridge_probe.py` → **46/46 PASS**

`artifacts/review/v296-agent/report.md`（逐项表）、`serial.log`、`window-list-*.json`、`audit.json` 与截图：

- `cap-full-before.png`（1280×1024 全屏，RLE 75,848 B / base64，约 1.10 s）
- `cap-settings-region.png`（800×600 区域，RLE 58,768 B，约 0.6 s）
- `cap-settings-after-drag.png`：**真实动作 A** —— `input.mouse drag` 拖 Settings 标题栏，`window.list` rect 从 (240,16) → (340,66)，dx=100 dy=50（经过按下/拖拽状态机/释放）
- `cap-notepad-before.png` / `cap-notepad-after-type.png` / `cap-notepad-after-ctrl-a.png` / `cap-notepad-after-line2.png`：**真实动作 B** —— `app.launch notepad`（窗口 id=2 focused，count=2），`input.key type "Hello CatOS"`（11 键，像素 diff 587），`hotkey ctrl+a`（选区 diff 159），`press enter` + `type "line2"`（diff 607）；截图可见记事本正文 `Hello CatOS` / `line2`、状态栏 `行2/2 列6 未保存`
- **真实动作 C** —— `input.mouse click` (348,516) 命中 Settings 窗 → `focused` 由 2 变 1（hit-test + z-order 抬升）；再点 (180,368)（notepad 未被覆盖区域）→ `focused` 回 2；`scroll dz=2` 被接受
- 边界：未知方法 `-32601`；坏 action `-32602`；未知 app `-32602 "unknown app name"`；坐标 `(99999,-50)` → 钳制回显 `(1279,0)`；未知键 `-32602`；坏 JSON `-32600`；`bridge.disable` 后 `input.mouse` → `-32001`、`ping` 仍可用、`bridge.enable` 恢复；`Ctrl+Alt+X` 热键 → 串口 `AGENTD:estop by=hotkey`、`bridge.status` enabled=0、`input.key` → `-32001`、`bridge.enable` 恢复
- `wait 500ms` → 实测 0.62 s（含串口往返）；审计环 16 条含 `input.mouse/input.key synth=1` 与失败项
- 无 crash/panic 标记；所有 `@@RPC` 行均可解析 JSON
- 对照图：`qemu-screendump-final.png`（QEMU HMP screendump）与 `cap-full-after.png` 同一画面（记事本 + 拖动后的设置窗 + 任务栏）

### 2.2 v2.95 回归（不破坏）

- `tests/v295_taskmgr_probe.py`：**PASS 7/7**（`artifacts/review/v295-taskmgr/`）
- `tests/v295_gui_fix_probe.py classic-dark-personal fresh-light-personal`：见 `artifacts/review/v296-integ/reg-v295-gui.log`

## 3. 失败边界（M1 已知限制）

- 串口带宽 115200 baud ≈ 11.5 KB/s：全屏 `screen.capture` 约 1~1.5 s，期间桌面单拍阻塞（GUI 停滞）；区域截图随面积线性。
- 串口无认证/无加密：宿主串口即信任边界；只允许行缓冲 1199 B 请求（超长行丢弃）。
- `input.key type` 仅 ASCII（大写/Shift 符号用 0x2A/0xAA；`\n \r \t \b` 支持；非 ASCII 忽略）。
- `wait` 最长 3000ms；单请求串行处理（`wait` 期间到达的新请求行在 `agent_poll_quiet` 里同步派发，无并发/队列）。
- `screen.capture` 仅 `format:"rle"`（base64），不落盘 BMP；cursor 是独立字段，未画进像素。
- 长响应理论上有被其它任务串口日志插入打断的风险（本次 46/46 未出现）。
- 探针第一次实测暴露的真实缺陷已修：`serial_log.c:ser_putc()` 旧 `SER_GUARD=4000` 在 QEMU chardev 流控下丢 1 字节导致 base64 损坏 → 放宽为 `SER_GUARD*256`。

## 4. 改动文件

- 新增：`kernel_v25/src/gui/agentd.c`、`tests/v296_agent_bridge_probe.py`、`docs/developer/93-设计规格/gui/agent-bridge-protocol-v2.96.md`
- 修改：`kernel_v25/build.sh`（两处清单加 `agentd`）、`include/catos_version.h`（2.96.0）、`src/serial_log.c` + `include/serial_log.h`（`ser_try_getc`、TX guard）、`include/mouse.h` + `src/mouse.c`（`synth` 字段 + `mouse_synth_*`）、`src/keyboard.c` + `include/keyboard.h`（`scq_syn`、`kbd_feed_byte_synth`、`kb_last_key_synth`、`kb_estop_requested`）、`src/gui/input.c`（SYNTH 打点 + `gui_cursor_shape_get`）、`src/gui/cua.c`（`cua_launch_app`）、`src/gui/gui_int.h`、`src/gui/chrome.c`（`agent_poll()`）、`CatOS-内核问题清单.md`、`history.md`、`experience.md`