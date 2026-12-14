# CLI CUA：命令行键鼠注入（v1 规格，2026-12-13）

> 目标：在内核 shell 里提供 `gui` 命令族，把键盘/鼠标事件从命令行注入到块桌面的真实
> 输入路径（命中 / 拖拽 / 焦点 / 组件钩子），同一套命令经现有 sshd 远程可用，供
> 自动化截图与回归复用。
>
> 代号 CUA = Command-line User Action。"CUA" 只在本规格与本模块注释里出现；
> 交付物与用户可见文案统一叫「命令行注入」。

## 0. 一句话边界

| 事项 | 归属 | 本模块的做法 |
| ---- | ---- | ------------ |
| 几何（窗口位置/尺寸/层级） | `layout.c` | 只读 `block.x/y/w/h/z`，从不自己算坐标、不直接写 x/y |
| 置脏 | `compose.c` | 只调 `gui_mark_dirty` / `gui_mark_dirty_union` |
| 像素 | `cvchan.c` / `gfx24_getpx` | 注入不动像素；截图读回只走 `gfx24_getpx`（与 GUI 画笔同一通道） |
| 实例身份 | `registry.c` | 只读 `inst_iterate` / `inst_active`，不另存 active 副本 |
| 焦点切换 | `gui_focus_set`（唯一入口） | 只调它，不碰全局钩子 |
| 事件注入 | `input.c` 的 `gui_inject_*` | 直接复用，不另起一套模拟命中 |

禁用词表（本模块代码与规格除外）：`window` / `win_id` / `wm_` / `winstack`。
本模块只使用「实例 / 根块 / 桌面 / 层」这些既有词。

**CE ABI 与 blk_kind 一律 append-only**：本文档与 cua.c 不新增 CE 槽位、不新增块种类。

## 1. 命令表

`gui` 原先是「无参进桌面 / `gui <应用名>` 进桌面并开窗 / `gui <探针名>` 跑探针」。
v1 在此之上加一层动词分派：**首词命中下表即刻按 CUA 处理，否则原样交给
`gui_shell_cmd()`，旧行为一字不改**（`gui notepad`、`gui shot-notepad` 等探针不受影响）。

| 命令 | 参数 | 语义 | 几何/副作用 |
| ---- | ---- | ---- | ----------- |
| `gui open <名> [路径]` | 名见 §2 | 打开或前置一个应用窗 | 走组件自己的 open；布局由 layout.c 重算 |
| `gui close [名]` | 省略 = 当前焦点 | 关窗 | 组件自拆根块 + registry 注销 |
| `gui click <x> <y>` | 屏幕绝对坐标 | press + release | 走 `gui_inject_press` / `gui_inject_release_at` → input.c 命中链 |
| `gui rclick <x> <y>` | 同上 | 右键 | `gui_inject_rpress` |
| `gui move <x> <y>` | 同上 | 指针悬停 | `gui_inject_hover`（含 hover 切换补脏） |
| `gui drag <x0> <y0> <x1> <y1>` | 四坐标 | 按下 → 移动 → 松开 | 复用拖拽/resize 手势解析 |
| `gui wheel <x> <y> <dz>` | dz>0 下滚 | 滚轮 | `gui_inject_wheel` |
| `gui key <k> [k2 ...]` | 键名见 §3，最多 8 个 | 逐个注入键码 | 走 `gui_inject_key` → 全局键钩子 |
| `gui type <文本>` | ASCII 可见字符 | 逐字符注入 | 等价于对每个字符 `gui key` |
| `gui dump [windows\|blocks\|frame]` | 默认 `windows` | 只读结构转储（§4） | 不改状态 |
| `gui hit <x> <y>` | 屏幕坐标 | 查命中块 | 只读 `gui_hit_test` |
| `gui shot [路径]` | 默认 `/screenshots/cua-<n>.bmp` | 整屏 24bpp BMP 落盘 | 读回走 `gfx24_getpx`；文件由 fs.c 写 |
| `gui status` | — | 桌面是否在跑 / 队列深度 / 分辨率 / 指针位置 | 只读 |
| `gui quit` | — | 请求桌面服务循环退出（等价 Esc） | `gui_request_exit()` |
| `gui help` | — | 打印本表 | — |

坐标系一律是**屏幕绝对像素**（左上原点，与 `blk_desc` / `hit_test` 同一口径），
不是窗口内相对坐标。桌面为 800×600（`DISP_W`/`DISP_H`），工作区高度扣除任务栏。

## 2. 应用名表（`gui open <名>`）

| 名 | 归口 | 调用 | 备注 |
| -- | ---- | ---- | ---- |
| `term` | 注册类 | `gui_term_open()` | 最多 4 实例，超限回一行提示 |
| `files` | 注册类 | `gui_filemgr_open(path)` | 无 path 用默认目录 |
| `browser` | 注册类 | `gui_browser_open(url)` | 无参走内嵌样本页 |
| `notepad` | 注册类 | `gui_notepad_open(path)` | |
| `image` / `images` | 注册类 | `gui_images_open(path)` | |
| `settings` | 注册类 | `gui_settings_open()` | 模态面板，不上任务栏 |
| `taskmgr` / `tm` | 注册类 | `gui_taskmgr_open(0)` | |
| `canvas` | 内置页 | `gui_canvas_demo()` | 非 registry 实例 |
| `calc` | 内置页 | `gui_calc_open()` | |
| `preview` / `ql` | 内置页 | `gui_preview_open(path)` | |
| `instwiz` | 内置页 | `gui_instwiz_open()` | |
| `blkgen` | 内置页 | `blkgen_build()` | 声明语法演示页 |

未知名字返回 `E_NAME`，**不做模糊匹配**（避免脚本拼错名却静默开错窗）。

## 3. 键名表（`gui key`）

| 键名 | 键码 | 说明 |
| ---- | ---- | ---- |
| 单个可见字符 `a`..`z` `0`..`9` `.` `-` 等 | ASCII | 直接注入 |
| `space` | 0x20 | |
| `enter` / `return` | 10 | |
| `esc` | 27 | 注意：只在组件钩子内有效；退出桌面用 `gui quit` |
| `tab` | 9 | **不是** `KB_TAB`(0x110)：`KB_TAB` 与 `KB_F1` 同值，v1 不做 tab 语义，只发 0x09 |
| `backspace` | 8 | |
| `del`/`insert`/`home`/`end`/`pgup`/`pgdn`/`up`/`down`/`left`/`right` | `KB_*` | 见 `include/keyboard.h` |
| `f1`..`f12` | `KB_F1`..`KB_F12` | |
| `ctrl+<字母>` | 字母 & 0x1F | 例 `ctrl+n`=14（终端新建）、`ctrl+s`=19（记事本保存） |
| `alt+<字母>` | 0x4000 | 交 `gui_menu_accel`，本版仅登记，不保证吃键 |

## 4. 返回格式

每条命令落一行机读前缀 `CUA:`，其余人类可读文本另起行：

```
CUA:ok  cmd=open name=term inst=3 root=41
CUA:ok  cmd=click x=200 y=300 hit=41 inst=3
CUA:ok  cmd=dump n=2
CUA:win idx=1 name=term inst=3 root=41 x=12 y=12 w=384 h=436 z=3 vis=1 min=0 focus=1
CUA:err cmd=open name=foo rc=3
```

- 一行一条，字段 `k=v` 空格分隔，名字里不含空格（应用名/键名都无空格）。
- `cmd` 必填；成功 `CUA:ok`，失败 `CUA:err` + `rc=` 数字（§5）。
- **返回值同时写进 shell 的 `$?`**，所以 `gui open term && gui click 200 300` 能串联。

## 5. 失败码

| 码 | 名 | 含义 |
| -- | -- | ---- |
| 0 | OK | 成功 |
| 1 | `E_USAGE` | 参数个数/格式不对，或未知动词 |
| 2 | `E_NAME` | 应用名未知 |
| 3 | `E_NODESK` | 没有桌面在跑，且该命令不能自行引导 |
| 4 | `E_TIMEOUT` | 已排队但桌面服务循环在 ~2 s 内没取走（桌面卡死/正被探针占用） |
| 5 | `E_FULL` | 注入队列满（8 槽） |
| 6 | `E_OPEN` | 开窗失败（组件明确拒绝，如块表/描述符耗尽） |
| 7 | `E_IO` | 截图落盘失败（空间/内存/路径） |
| 8 | `E_NOARG` | 缺少必需的坐标/名字参数 |

## 6. 执行模型（无桌面 / 有桌面）

`gui` 一进来判断桌面是否在跑（`cua_up` 由服务循环置位，不是靠猜）：

1. **无桌面**：`gui open <名>` 引导进桌面 —— `con_clear()` →
   `con_set_gui_mode(1)` → `con_request_mode(CON_MODE_VBE24)` → `gui_begin()` →
   `gui_demo_build()` → 开首个窗 → `gui_frame()` → 进入服务循环
   （`gui_idle_step()` + `task_sleep_ticks(1)`），直到 `gui quit` / Esc。
   与既有 `gui <应用名>` 同一条阻塞语义，不新起任务（不碰 task 栈 8 KiB 限制）。
   其余动词在无桌面时一律 `E_NODESK`（除了 `dump`/`status`/`hit` 的只读降级）。
2. **有桌面**：命令写进 8 槽环形队列，桌面服务循环每拍取一条执行，
   调用方以 `task_sleep_ticks` 有界等待（≤200 拍 ≈ 2 s）。
   于是第二个 SSH 会话 / 第二个 shell 任务可以给正在跑的桌面注入事件。

队列结构（固定小环，**不入 .bss 大数组**）：8 × 56 B ≈ 448 B，另有 512 B 回包缓冲。

```
submit:  irq_save 内 入队 + q_sub++（不睡眠，临界区不 yield）
service: cua_pump() 在 gui_idle_step() 里每拍调用一次，出队执行 + 回填 cua_resp + q_done++
wait:    调用方 while (q_done < seq && ticks--) task_sleep_ticks(1)
```

单核非抢占：临界区内不 yield 即原子，不需要 mutex；ISR 只看 `lock_irq_save`。

## 7. SSH 复用路径

sshd 的 exec/repl 通道都经 `shell_ssh_exec_line()` → `shell_exec_line()` →
`cmd_gui(arg)`，与本地控制台**同一条分发**，因此无需为 SSH 另写一套：

```
host --ssh--> sshd(exec "gui open term") --> shell_ssh_exec_line --> cmd_gui --> cua_cmd
```

`USERAUTH` 现状（直接 SUCCESS）不改，本规格不涉及认证加固。

注意两条硬限制（已在 ssh.c 落实，本规格只引用）：
- 单条 `s_exec_line` 上限 512 B（超长命令被截断，脚本侧要短命令 + 多次调用）；
- exec 输出经 `vga_set_tee` 捕获，上限 `SSH_CAP_BUF` 8192 B，`\n` 提升为 `\r\n`。

## 8. 串口打点（给门禁读）

| 键 | 时机 | 内容 |
| -- | ---- | ---- |
| `CUA:desktop up` | 引导完成、首帧提交后 | 分辨率 + 首窗名 |
| `CUA:desktop down` | 服务循环退出 | 退出原因（quit/esc） |
| `CUA:run <cmd>` | 每条命令出队执行前 | 动词 + 关键参数 |
| `CUA:rc <cmd> <rc>` | 执行后 | 返回码 |
| `CUA:queue full` | 入队失败 | 丢弃计数 |
| `CUA:cmd <rest> verb=<名>` | 每条命令入口（含未入队的） | 证明命令行真到了 cua.c |
| `CUA:desktop fail mode=<由>` | 桌面引导失败（如 vbe24） | 区分「命令没到」与「桌面起不来」 |

## 9. 宿主驱动 `tools/catos_cua.py`

两种后端，同一套命令：

| 后端 | 连接 | 用途 |
| ---- | ---- | ---- |
| `--serial /dev/pts/N` | QEMU `-serial pty` 直连文本控制台 | 无网回归、开机脚本 |
| `--ssh host:port` | 现有 sshd（23/22 端口按启动参数） | 远程自动化、跨会话注入 |

用法（脚本化，命令一行一条）：

```
python3 tools/catos_cua.py --serial /dev/pts/7 script - <<'EOF'
open term
wait 800
type echo hello
key enter
wait 400
dump windows
EOF
```

驱动只做四件事：连接、发一行、等 `CUA:` 行（或超时）、把 `CUA:` 行解析成 dict 返回。
不做图像比对——图像归 `tests/gui_pixel_assert.py` / `gui_pixel_regress.py`。

**输出契约（v1，被门禁依赖）**：stdout 是机读通道，成功失败都原样吐 `CUA:` 回包；
stderr 只放人读注解（`>>> gui ...` 回显、`FAILED (n): ...`），`--quiet` 只关 stderr 回显。
回包在内核侧另有一路串口镜像（`cua_run_queued` 里 `ser_write`），所以拿不到 SSH 时
仍可从串口取证。

**已知限制（实测）**：
- guest 的 sshd 是**单会话顺序 accept**（`ssh.c` 既有实现）。相邻两条 exec 挨得太紧时
  有概率卡在上一连接收尾，表现为传输层超时（`rc=9`）。自动化请把 `rc==9` 当传输抖动
  重试 1–2 次（`tests/cua_smoke.py` 就是这么做的），**功能断言不重试**。
- 不要用「只连 TCP 端口不握手」来探活：那样会把单会话 accept 循环卡死，之后所有 exec
  空回包。探活请直接发一条真命令。

## 10. 本切片范围（v1）与后续

**v1（本分支 feat/cua-1213 落地）**：`open` / `close` / `click` / `move` / `key` /
`type` / `dump` / `hit` / `status` / `quit` / `help`，加 `rclick`/`drag`/`wheel`/`shot`
的可用实现；宿主驱动串口 + SSH 双后端。

**后续（登记待办，不在本切片）**：
1. `gui open --bg <名>`：用 `task_spawn_r0` 把桌面放后台，让单条 SSH 命令不阻塞
   （要先验 8 KiB 内核栈跑桌面循环是否够；不够就抬高该任务的栈再开）。
2. `gui key` 支持按住/修饰键组合态（现在 `alt+` 只登记键码）。
3. `gui shot` 只截某实例根块矩形（现在是整屏 BMP，尺寸取运行时 `gfx24_info`）。
4. 双击 / 长按 / 惯性滚动等手势动词。
5. 命令队列从「单条回包」升级成「带 seq 的多条回包」以支持并发会话。
