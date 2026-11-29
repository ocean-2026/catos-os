# 微批次 M2 取证报告（任务栏实例按钮 + 浏览器多实例池）

- 仓库 HEAD：`dbcb71c41af66e5978ccf65b7cbbdf19c4a7ff1d`（main，树干净，`kernel_v25/src/` 无改动）
- ISO：`kernel_v25/catos.iso`（12,355,584 B，Nov 29 00:37）
- 驱动脚本：`artifacts/final5/m2_probe.py`；运行日志：`artifacts/final5/m2_run.log`
- 口径：每例独立起 QEMU（`-m 256 -smp 1 -cpu qemu32 -vga std -net none -display none`），`force_text(settle=10)` → `wait_for_prompt` → 主机先送 `gfx gfx24` → `gui <探针>` → 轮询串口摘要行 → `screendump` 转 PNG。杀进程仅 `pkill -9 -x qemu-system-i386`。
- 约束遵守：未改 `kernel_v25/src/**`，未 `rm -rf build`，未碰 `/home/user/work/catos-iso-build`。

## 探针存在性核对（源码核实）

| 探针 | 源码位置 | 实际行为 |
| --- | --- | --- |
| `gui mw tb` | chrome.c:3432 | 开终端 + 文件管理器，`tb_poll()`/`tb_dump()`，串口 `TB:entry` |
| `gui mw tbactive` | chrome.c:3438 | 两终端，聚焦 idx=1，`tb_dump()` |
| `gui mw tbclose` | chrome.c:3445 | 开终端 + FM，关终端实例 0，`tb_dump()` |
| `gui brcase edit` | chrome.c:3042 | 样本页起手后 `gui_br_type(0,"example.com/x")`，打 `BR:edit` |
| `gui brcase hist` | chrome.c:3050 | 导航 page2 → back → fwd，打 `BR:hist/back/fwd` |
| `gui brcase error` | chrome.c:3062 | 提交 `http://127.0.0.1:9/nope`，打 `BR:error` |
| `gui brcase two` | chrome.c:3070 | 开第二实例 page2，逐实例打 `BROWSER:inst` |

七个探针均存在并被正确分派；串口打点与任务描述一致。

## 逐图复核

### 1. `artifacts/final5/taskbar/taskbar-two-instances.png`（800×600，gfx24 GUI 帧）

串口原文（`serial-two-instances.log`）：

```
TB:entry kind=term idx=0 label=Terminal 1 active=1
TB:entry kind=files idx=0 label=Files 1 active=1
```

判断：
- 帧为 gfx24 GUI 帧（非 0xB8000 文本控制台）；两窗口在跑：Files 1 前置（标题 `Files 1`，含 Refresh/`..`/`/`，`read failed` 属无盘样本既有现象），Terminal 1 后置（状态栏 `Terminal 1/1 ↑1/1 /`）。
- **不符项**：任务栏 Start 与时钟之间只见一个空描边容器框，**实例按钮不可见**——无按钮底色/反色、无 `Terminal 1` / `Files 1` 标签文字。注册表口径串口正确，视觉渲染未落地。
- 附注：两条 `TB:entry` 的 `active` 均为 1，与“单活动项”预期不符（`tb_is_active` 口径疑点，待内核侧核查）。

### 2. `artifacts/final5/taskbar/taskbar-active-highlight.png`（800×600，gfx24 GUI 帧）

串口原文（`serial-active-highlight.log`）：

```
FOCUS:kind=term idx=1
TB:entry kind=term idx=0 label=Terminal 1 active=0
TB:entry kind=term idx=1 label=Terminal 2 active=1
```

判断：
- 两终端窗口体完整、文字可读（`Terminal 1` / `Terminal 2`，内置命令行横幅清晰）。
- 活动口径**串口正确**：idx0 active=0、idx1 active=1，并有 `FOCUS:kind=term idx=1`。
- **不符项**：任务栏按钮同样不可见（空容器框），高亮反色无法从帧上目检；活动状态仅由串口 active 位佐证。

### 3. `artifacts/final5/taskbar/taskbar-closed-removed.png`（800×600，gfx24 GUI 帧）

串口原文（`serial-closed-removed.log`）：

```
TB:entry kind=files idx=0 label=Files 1 active=1
```

判断：
- 帧上仅 Files 1 窗口在屏；终端实例已关。串口只剩一条 FM 条目，**移除逻辑注册表口径成立**。
- **不符项**：任务栏按钮仍不可见（空容器框，宽度较两按钮态窄）；移除结果只能由串口条目数佐证，帧上看不到按钮消失过程。

### 4. `artifacts/final5/browser/browser-url-edit.png`（800×600，gfx24 GUI 帧）

串口原文（`serial-url-edit.log`）：

```
BROWSER:nav idx=0 url=sample://local
BROWSER:hist idx=0 len=1
GUI:br bytes=300 nodes=12 blocks=12 ms=0 status=0 active=1 result=1
BROWSER:open idx=0
BROWSER:focus idx=0
FOCUS:kind=browser idx=0
BR:edit addr=sample://localexample.com/x len=27 active=1
```

判断：
- 工具栏 `Back Fwd Refresh Stop` 可读；地址栏有蓝色光标（ caret 在尾部），栏内文本 `sample://localexample.com/x`。
- **偏差**：地址栏未清空旧 URL，探针键入的 `example.com/x` 是**追加**到 `sample://local` 之后（`gui_br_type` 直接 `br_addr_insert`，未先清行）；与“编辑到一半的新地址”观感不同。
- **缺陷**：正文区空白——样本页 h1/段落/列表均未渲染（串口 nodes=12 blocks=12，块已计数但未上屏）；左上角有 shell 提示符 `root@catos :/#` 穿透到 GUI 帧（与 scroll 基线截图同款既有现象，非本批新增）。

### 5. `artifacts/final5/browser/browser-back-forward.png`（800×600，gfx24 GUI 帧）

串口原文（`serial-back-forward.log`，乱码字节已用 `cat -v` 原样保留）：

```
BROWSER:nav idx=0 url=sample://local
BROWSER:hist idx=0 len=1
GUI:br bytes=300 nodes=12 blocks=12 ms=0 status=0 active=1 result=1
BROWSER:open idx=0
BROWSER:focus idx=0
FOCUS:kind=browser idx=0
BROWSER:focus idx=0
FOCUS:kind=browser idx=0
BROWSER:nav idx=0 url=s ^Y^A^GampK ^Y^AM-ZC^A^A2le:^G//l[ ^Y^AM-ZC^A^Aocal^PM-Hs^XamplM-EM^H^A0e://page2
BROWSER:hist idx=0 len=2
br: fetch rc=1 status=0
BR:hist after-nav len=2 url=<同上损坏串>
BROWSER:focus idx=0
FOCUS:kind=browser idx=0
BROWSER:nav idx=0 url=sample://local
BROWSER:hist idx=0 len=2
GUI:br bytes=300 nodes=12 blocks=12 ms=0 status=0 active=1 result=1
BR:back url=sample://local hist=2
BROWSER:focus idx=0
FOCUS:kind=browser idx=0
BROWSER:nav idx=0 url=<同上损坏串>
BROWSER:hist idx=0 len=2
br: fetch rc=1 status=0
BR:fwd url=<同上损坏串> hist=2
```

判断：
- 历史栈 len=2；`BR:back url=sample://local hist=2` 佐证 back 回到上一页；`BR:fwd` 佐证前进。
- **不符项 1（帧态）**：探针 back 之后又执行 fwd，中间 back 停留态不落 LFB（探针仅结尾 `gui_frame()` 一次），终帧是 fwd 之后的 page2 尝试态；**截不到“back 停在上一页”的帧**。
- **缺陷**：第二次导航的 URL 在内存中即损坏（控制字符混入，串内两串文本叠印），`br_is_sample_url` 判定失败 → 走 `br_fetch` → `rc=1`；地址栏/状态栏文字叠印乱码；正文空白。

### 6. `artifacts/final5/browser/browser-error-page.png`（800×600，gfx24 GUI 帧）

串口原文（`serial-error-page.log`）：

```
BROWSER:nav idx=0 url=sample://local
BROWSER:hist idx=0 len=1
GUI:br bytes=300 nodes=12 blocks=12 ms=0 status=0 active=1 result=1
BROWSER:open idx=0
BROWSER:focus idx=0
FOCUS:kind=browser idx=0
BROWSER:focus idx=0
FOCUS:kind=browser idx=0
BROWSER:nav idx=0 url=s ^Y^A^GampK ^Y^AM-ZC^A^A2le:^G//l[ ^Y^AM-ZC^A^Aocal^PM-Hh^Xttp:M-EM^H^A0//127.0.0.1:9/nope
BROWSER:hist idx=0 len=2
br: fetch rc=1 status=0
BR:error active=1 url=<同上损坏串> hist=2
```

判断：
- 进入了失败路径（`fetch rc=1`，`BR:error active=1`），不是黑屏；左上可见 Back 按钮形状。
- **不符项**：错误页文字不可读——地址栏与正文区均为两串 URL 叠印乱码，**看不到清晰的 `Navigation failed` / 失败原因 / URL 文本**，Back 按钮文案也无法辨认。
- 注意：本例坏地址是先经地址栏键入路径，URL 缓冲在键入/规范化阶段已损坏，并非“正常合法坏地址”的错误页路径；干净坏地址（直接 `br_open_instance` 非法 URL）未在探针覆盖范围内。

### 7. `artifacts/final5/browser/browser-two-instances.png`（800×600，gfx24 GUI 帧）

串口原文（`serial-two-instances.log`）：

```
BROWSER:nav idx=0 url=sample://local
BROWSER:hist idx=0 len=1
GUI:br bytes=300 nodes=12 blocks=12 ms=0 status=0 active=1 result=1
BROWSER:open idx=0
BROWSER:nav idx=1 url=sample://page2
BROWSER:hist idx=1 len=1
GUI:br bytes=156 nodes=6 blocks=6 ms=0 status=0 active=1 result=1
BROWSER:open idx=1
BROWSER:inst idx=0 url=sample://local hist=1 active=0
BROWSER:inst idx=1 url=sample://page2 hist=1 active=1
```

判断：
- 两实例注册成功，**历史互不影响**：idx0 hist=1、idx1 hist=1，串口佐证成立；活动实例 idx=1。
- **不符项**：帧上只看到前置的 idx=1 窗口（`sample://page2`），**idx=0 窗口不可见**（未见并排或叠放的第二窗口）；两实例正文均空白。

## 对照实验（排除探针上下文因素）

`artifacts/final5/browser/control-desktop-browser.png` + `.log`：不走 brcase 探针，走真实桌面主流程 `gui shot-browser`（主流程 3746 行 `con_request_mode(VBE24)` + `gui_demo_build()` + idle loop）打开样本页。

结果：正文区同样空白（仅工具栏 + 状态栏，样本 h1/段落/列表未上屏），任务栏中部同样是不可见按钮的空容器框。**结论：浏览器正文块渲染丢失与任务栏按钮不可见不是 brcase/mw 探针上下文造成，在批次 C 合入后的正常桌面路径下可复现。**

## 未达标项汇总

| # | 要求 | 实际 |
| --- | --- | --- |
| 1 | 任务栏可见 Terminal 1 / Files 1 两个按钮 | 注册表有两条目，帧上按钮渲染缺失（空容器框） |
| 2 | 活动项高亮可见、另一项不高亮 | 串口 active 口径正确，帧上按钮不可见，高亮无法目检 |
| 3 | 关掉后按钮消失、另一个还在 | 串口条目移除成立，帧上按钮原本就不可见 |
| 4 | 地址栏光标 + 编辑到一半的文本 | 光标在；文本为旧 URL 追加（非替换）；正文空白 |
| 5 | back 回到上一页的帧 | 串口 back/fwd 均有打点；终帧为 fwd 后态，back 停留态无法截取；二次导航 URL 内存损坏 |
| 6 | 坏地址错误页（文字 + 返回入口，不黑屏） | 未黑屏、有 Back 按钮形状；错误页文字叠印乱码不可读；损坏发生在地址键入/规范化阶段 |
| 7 | 两个浏览器实例各自地址栏/历史互不影响 | 串口历史独立成立；帧上仅见前置实例，第二窗口不可见；正文均空白 |

## 待内核侧核查的疑点（仅取证结论，未改动源码）

1. 任务栏按钮 `b_button` 规格宽度传 0（chrome.c:1259），其余在用按钮均给显式宽度（如 120/160）；疑似按钮收缩到零宽、标签被裁剪。
2. 浏览器内容视口块已计数（blocks=12/6）但不上屏；对照旧版 `artifacts/overnight-20261124/shots/browser-bmp.png` 正文曾正常渲染，疑为批次 C 实例化重构后正文块布局/绘制路径回归。
3. 地址栏键入后 URL 缓冲损坏（控制字符叠印），样本 URL 判定失效误入 fetch；`br_addr_insert` / 规范化（`br_normalize`）原位覆盖或缓冲长度口径需查。
4. `mw tb` 探针两实例 `active` 均报 1（任务栏三态高亮口径）。
