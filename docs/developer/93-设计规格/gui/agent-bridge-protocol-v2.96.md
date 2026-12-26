# 内置 computer-use bridge（agentd）协议与安全边界 — v2.96.0

> 状态：M1 已落地（`kernel_v25/src/gui/agentd.c`，`agent_poll()` 由 `chrome.c:gui_idle_step()` 每拍调用）。
> 外部探针：`tests/v296_agent_bridge_probe.py`。

## 1. 传输层

- 复用内核已有的 **COM1 polled 115200 UART**（`serial_log.c`）：收发均无中断，TX 走 `ser_write`，
  RX 新增 `ser_try_getc()`（轮询 LSR bit0 → inb(RBR)）。不依赖 Links / HTTP / 网络栈。
- QEMU 下把串口接成双向 chardev 即可外部收发：
  `-chardev socket,id=ser0,path=<unix-sock>,server=on,wait=off -serial chardev:ser0`
  （`-serial file:` 是只写的，不能用于本协议）。
- **按行 JSON**（UTF-8/ASCII，一行一条，`\n` 结束，`\r` 忽略，单行上限 1199 字节）：

  请求（宿主 → 客态）：
  ```
  {"id":1,"method":"screen.capture","params":{"x":0,"y":0,"w":320,"h":200}}
  ```
  成功响应（客态 → 宿主）：整行以 `@@RPC ` 开头（其它串口行是内核日志，宿主按前缀过滤）：
  ```
  @@RPC {"id":1,"result":{...}}
  ```
  失败响应：
  ```
  @@RPC {"id":1,"error":{"code":-32602,"message":"unknown key"}}
  ```

- 请求串行处理：同一时刻只处理一条（其余字节先留在行缓冲），`screen.capture` 等长响应在
  桌面单拍内阻塞写完（115200 波特 ≈ 11.5 KB/s，全屏 RLE 约 1~3 秒量级，期间 GUI 暂停）。
- 探针用 `gui shot-settings 1 0 classic` 进入常驻桌面循环后，`agent_poll()` 每拍轮询串口。

## 2. 方法表

| method | params | result |
|---|---|---|
| `ping` | — | `{"pong":1,"version":"2.96.0","enabled":0/1}` |
| `bridge.status` | — | `{"enabled":0/1,"version":"...","audit_count":N}` |
| `bridge.enable` | 可选 `{"enable":0/1}` | `{"enabled":1}` |
| `bridge.disable` | — | `{"enabled":0}` |
| `bridge.estop` | — | `{"enabled":0,"estop":true}` |
| `bridge.audit` | — | `{"count":N,"entries":[{"seq","method","ok","synth"}]}`（最近 16 条，环形） |
| `wait` | `{"ms":N}`（0..3000，向上截断） | `{"waited_ms":N}`；睡眠期间仍轮询串口/急停 |
| `screen.capture` | 可选 `{"x","y","w","h"}`；缺省全屏；越界自动裁剪/钳制 | `{"x","y","width","height","format":"rle","encoding":"base64","rle_bytes":N,"data":"...","cursor":{"x","y","shape","name"}}` |
| `input.mouse` | `{"action":"move\|click\|rclick\|double\|drag\|scroll\|down\|up","x","y","to_x","to_y","button":"left\|right","dz"}` | `{"ok":true,"action":"...","x":..,"y":..}`（坐标已钳制后回显） |
| `input.key` | `{"action":"type","text":"..."}` / `{"action":"press","key":"..."}` / `{"action":"hotkey","mods":"ctrl+alt","key":"x"}` | `{"ok":true,...}`（`type` 附 `n` = 生成按键数） |
| `window.list` | — | `{"screen":{"w","h"},"focused":<inst id 或 0>,"count":N,"windows":[{"id","kind","title","x","y","w","h","z","visible","focused"}]}` |
| `app.launch` | `{"name":"settings"\|"notepad"\|"files"\|"term"\|"browser"\|"taskmgr"\|"image"\|"calc"\|"preview"...,"path":"(可选)"}` | `{"ok":true,"name":"..."}` |

### screen.capture 的像素格式

- 像素来自 `gfx24_getpx(x,y)`（与 GUI 画笔同一帧缓冲/读回通道，**与 window.list 的 rect 同一坐标系**，
  左上原点，单位像素；屏幕尺寸 `screen.w/h` 由 `gfx24_info` 读回，-vga vmware 下 1280×1024）。
- `data` = base64( RLE 流 )，每条记录 4 字节 `[count u8][R u8][G u8][B u8]`，`count` 1..255，按行优先顺序，
  总像素必须等于 `width*height`。解码示例（Python）：
  ```python
  raw = base64.b64decode(res["data"]); i = 0; out = bytearray()
  while i < len(raw):
      cnt, r, g, b = raw[i], raw[i+1], raw[i+2], raw[i+3]; out += bytes((r,g,b))*cnt; i += 4
  img = Image.frombytes("RGB", (res["width"], res["height"]), bytes(out))
  ```
- `cursor` 字段不是画进像素的，而是独立汇报：`x/y` = 指针逻辑坐标（`gui_cursor_get`），
  `shape/name` = 当前光标形状（0 arrow / 1 move / 2 hres / 3 vres / 4 dres，`gui_cursor_shape_get`）。
- 目前只实现 `format:"rle"`（带 base64）；不返回整屏 BMP 落盘。

### input.mouse

- 所有事件经 `mouse.c` 的**真实事件环**（`enqueue_event(..., abs=1, synth=1)`），由 `gui_pump_input()`
  按真实路径消费：命中测试 / 焦点与 z-order / 拖拽状态机（`drag_mode`、`sb_drag_target`）/ 滚轮。
- `move` = 绝对移动 hover；`click`/`rclick` = 按下+抬起；`double` = 连续两对按下/抬起；
  `drag` = 起点按下 → 8 段线性插值移动（触发 `on_drag_move`）→ 终点抬起；`scroll` = 滚轮（`dz` 正负由
  `on_wheel` 约定消费）；`down`/`up` 手动半程。
- 坐标一律先钳制到 `[0, screen-1]`（与 `mouse.c` 的 `m_max_x/m_max_y` 同源）。

### input.key

- 键盘事件经 `kbd_feed_byte_synth(sc)` 写入**真实 scancode 环**（`scq[]` + 平行 `scq_syn[]` 打标），
  由 `kb_getkey_timed()` 正常解码 → `gui_pump_input()` 的焦点 / `key_hook` / 菜单加速键 / Tab / Esc 全部走原路径。
- `type`：ASCII 可打印字符（字母/数字/符号），大写与 Shift 符号自动插入 `0x2A`/`0xAA`（取码表 `sc_unshift/sc_shift` 同源规则）；
  `\n`/`\r`→Enter，`\t`→Tab，`\b`→Backspace。非 ASCII 忽略。
- `press`：键名 → scancode：单字符同上；`enter/ret/esc/tab/space/backspace/delete/insert/home/end/pageup/pagedown/up/down/left/right/f1..f12`；扩展键自动加 `0xE0` 前缀。
- `hotkey`：`mods` 为 `+` 分隔的 `ctrl`/`alt`/`shift`，先按 mod make（`0x1D/0x38/0x2A`）→ 键 make/break → mod break（`0x9D/0xB8/0xAA`）。

### window.list

- 枚举 GUI 实例 registry（`inst_iterate()`，上限 `GUI_REG_CAP=16`）：`id`=inst_id，`kind`=`k_inst_kinds[].name`（settings/notepad/files/term/browser/taskmgr/image/...），`title`=registry 标题，
  `x/y/w/h/z/visible` 取根块 `btable_get(rec.root)`，`focused`=该实例 `active`，顶层 `focused` 为当前 `inst_active()`（无则 0）。
- 注意 `title` 可能含 UTF-8（如「设置」），JSON 原样转义输出。

### app.launch

- 复用 `cua.c` 的固定开窗表 `cua_open_name(name, path)` + `layout_run()` + `gui_frame()`（新导出 `cua_launch_app()`），
  与 CLI `gui open <name>` 同一条路径；未知名 → 错误 `-32602 "unknown app name"`。不开任意可执行文件/shell。

## 3. 错误码

| code | 含义 |
|---|---|
| `-32700` | （保留）解析失败；M1 用 `-32600` 统一报 |
| `-32600` | 非法请求：不是 `{...}` 或缺 `method` |
| `-32601` | 方法不存在（不在白名单） |
| `-32602` | 参数非法：未知 action/key、缺字段、未知 app、launch 失败 |
| `-32001` | bridge 已禁用（`bridge.disable` 或急停命中），操作类方法全部拒绝；`ping`/`bridge.status/audit/enable` 仍可用 |
| `-32003` | 内存不足（截图缓冲 `kvmalloc` 失败） |

## 4. 安全边界（M1）

- **只读 + 有限注入**：没有任意内核内存读/写、没有任意 shell/命令执行、没有文件写入方法；
  方法硬编码白名单分发；`app.launch` 只认 `cua_open_name` 固定名单。
- **可开关**：默认 `ag_enabled=1`；`bridge.disable` 立刻拒绝一切操作类方法；`bridge.enable` 恢复。
- **全局急停热键 Ctrl+Alt+X**：在 `keyboard.c:scq_pop()` 入口消费（任何模式都先命中，不落应用），
  置位 `estop_req`；`agent_poll()` 下一拍读到后 `ag_enabled=0` 并串口打 `AGENTD:estop by=hotkey` + 审计。
  急停态下仅 `ping/bridge.status/bridge.audit/bridge.enable` 可用（需显式 `bridge.enable` 才恢复）。
- **审计**：每次请求记一条 `{seq, method, ok, synth}` 进 16 条环形缓冲，同时串口打
  `AGENTD:audit seq=N method=... ok=0/1 [synth=1]`；`bridge.audit` 可回读最近 16 条。
  构造性输入另打 `AGENTD:inject kind=mouse|key action=... synth=1` 与 GUI 消费端的 `SYNTH:mouse ...` / `SYNTH:key code=...`。
- **synthetic 打标**：鼠标事件 `mouse_event_t.synth=1`；键盘 scancode 平行环 `scq_syn=1`，
  消费端 `kb_last_key_synth()` 可取；GUI 输入队列消费处打 `SYNTH:*` 串口标记。
- **坐标与截图同源**：`screen.capture` 读 `gfx24_getpx`，`window.list` 读根块 rect，`input.mouse` 写入
  `mouse.c abs_x/abs_y`（同一 `m_max_x/m_max_y` 钳制），没有第二套坐标。
- **已知边界/未做（M1）**：不做多客户端并发；不保序跨连接；串口无认证（物理/宿主串口即信任边界）；
  长响应阻塞桌面单拍；`input.key type` 仅 ASCII；`double` 是否触发双击取决于状态机按同帧时钟的判定。

## 5. 实测

`python3 tests/v296_agent_bridge_probe.py [--iso kernel_v25/catos.iso] [--out artifacts/review/v296-agent]`
→ `serial.log`、`cap-*.png`、`window-list-*.json`、`audit.json`、`report.md`（逐项 PASS/FAIL）。