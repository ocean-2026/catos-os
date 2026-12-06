# 阶段 1 宿主原型侦察 —— 浏览器窗口块树 → PNG 帧可行性结论

- 日期：2026-12-06
- 仓库：`/home/user/work/catos-os`（worktree，分支 gui4-fix，工作树脏；未 checkout / commit / stash）
- 判据：**宿主可跑脚本 + 真实帧截图**，不是"看起来像"。本期不起 QEMU、不跑 `gate_all.sh` 14 门门禁、不 push。
- 硬约束遵守：未改 `kernel_v25/src` 下任何源码；未做任何 git 写操作；未起虚拟机。

## 1. 侦察结论（只读源码）

### 1.1 `tools/blkhtml` 工具链能力（纯 Python 3 标准库，零第三方依赖）

| 脚本 | 输入 | 输出 | 能力 |
|---|---|---|---|
| `html2blk.py` | 受控 HTML 子集（`<style>` class 规则 + 内联 style + `data-*` cap2/cap3 属性） | `.blk.json`（冻结块树，schema `catos.blk/1.0`） | HTML → 块树；命中白名单外属性/标签逐条 `UNSUPPORTED`，默认非 0 退出 |
| `validate.py` | `.blk.json` | 规则断言结果（任一 FAIL 退出 1） | 规则 ID `C1 C2 G1 G2 B1 B2 R1 S1 S2 D1 T1 L1 O1 P1`；`--spec-audit` 规范一致性审计；`--bin` 复核二进制记录 |
| `blk2bin.py` | `.blk.json` | `recs.bin` + `strings.bin`（+ `--emit-c`） | 块树 → 内核 CE 通道二进制；偏移回读校验 |
| `preview.py` | `.blk.json` | 单文件 HTML / 纯净 PNG / `--frames` 帧序列 | **离线确定性纯函数渲染**：ordered16 Bayer 抖动、elevation 9-slice 阴影、逐角/pill/auto 半径、arc/squircle 4×4 面积子采样、多行 wrap + ellipsis、四档字号、7 缓动、popover 锚定翻转、内置图标、scrollbar 比例。PNG 由 `zlib` + `struct` 手写编码，不装库 |

- 字段唯一契约：`schema.json`；已核实内核事实：`FROZEN.md`；语义口径：`docs/developer/93-设计规格/gui/HTML-块树-转换规范.md`。
- 既有离线样例：`samples/`（browser-toolbar / notepad / settings / startmenu / fullbleed）与 `samples/cap2/`（含已出图 `out/*-app.png` 与动画帧序列），证明该链路在宿主上本来就能出 PNG。

### 1.2 `tests/host_shim.c` 覆盖面

- 作用：在宿主 x86-64 上跑 `cc.c` 的 `ce_main`，提供一个假 `catos_api_t`，把文件 I/O 打到真实文件系统、`alloc/free` 走 `malloc/free`。
- **已桩接的 API**：`write / putc_ / print_int / print_hex / alloc / free_ / file_read / file_write`。
- **未桩接、且与 GUI 渲染相关的部分**：无 LFB/帧缓冲抽象、无 `gfx24`/`render_be` 后端、无 `paging`、无 `task`/调度、无 `serial_log`、无显示尺寸 `disp_w/disp_h`。它是给编译器（ce）用的宿主 shim，**不是 GUI 图形后端桩**。

### 1.3 现有"块树 → 像素/PPM/PNG"脚本

- `tools/blkhtml/preview.py`：唯一在**宿主侧**把块树直接画成 PNG 的渲染器（本次复用）。
- `tests/zoom_ppm.py`：读 P6 PPM 屏幕转储并放大/转 PNG；其 PPM 来源是 QEMU/模拟器帧转储，不是宿主直渲。
- `tests/gui_offscreen_shot.py`、`gui_shot_v283.py`、`gui_pixel_assert.py`、`final3_pixel_assert.py` 等：均围绕 QEMU 帧转储做像素断言，本期不可用。
- 未发现任何宿主 C 工程把 `kernel_v25/src/gui/layout.c` / `paint.c` 链到宿主 main（`grep` 无命中）。

### 1.4 宿主环境探测

- `python3` 3.12.11；`PIL 10.4.0` 已装；ImageMagick `convert` 已在 `/usr/bin/convert`。
- 本链路实际**不需要** PIL / ImageMagick：`preview.py` 自带手写 PNG 编码；本次产物即由该编码写出。

## 2. 三条候选路径对照

| 维度 | 路径 A：blkhtml 工具侧出块树 → 宿主渲染器出图 | 路径 B：宿主 main 直链内核 `gui/layout.c`/`paint.c`（配 host_shim 桩） | 路径 C：纯 python 复刻布局算法做视觉原型 |
|---|---|---|---|
| 做法 | 受控 HTML → `html2blk` → `validate` → `preview.py` 画 PNG | 写宿主 main，编译链接内核 C 的 layout/paint/tree/tokens 等，桩出图形后端，渲染到内存 framebuffer 再写 PPM/PNG | 不碰内核块树规范，用 python 自画矩形/文字/圆角做静态视觉稿 |
| 可行性 | **已跑通**（FAIL=0，出 800×600 PNG） | 理论可行，本期未打通 | 可行，但属另起炉灶 |
| 成本 | 低：复用现成工具链，仅写一份 HTML + 一个编排脚本 | 高：需新写一整套宿主图形后端桩（gfx24/render_be/paging/task/serial_log/kstring/svg/tokens），并解内核头文件与 i386 约定 | 最低：随手画 |
| 真实性 | 高：块树字段是冻结契约（`catos.blk/1.0`），与内核 CE 通道同源；preview 的圆角掩码/抖动/阴影口径复刻 `paint.c`/calm_masks | 最高：直接跑内核 C 布局/绘制代码；但当前被后端依赖面阻塞 | 最低：布局/度量/配色都与内核脱钩，仅外观参考 |
| 阻塞点 | app 口径下贴边侧圆角被 flush 规则归零（见 §4 失败记录 2）；文字仅 8×16 内置字模；preview 是参考复刻，需与内核 `layout.c` 保持同步 | `paint.c` 依赖 `gfx24.h / render_be.h / paging.h / serial_log.h / task.h / kstring.h / tokens.h / svg.h`；`layout.c` 依赖 `gfx24.h`、`txt_measure_w` 等；`host_shim.c` 未覆盖这些，需补桩；内核头文件/ABI 面向 i386 内核环境 | 与真机块树规范无对应关系，后续不能直接迁移到内核 |
| 结论 | **本期选用** | 留作阶段 2/3 的"内核 C 直渲"目标，本期不投入 | 仅作兜底视觉参考，不采用 |

**一句话结论**：路径 A 用仓库既有的冻结块树工具链在宿主确定性出帧，成本最低且真实性高，本期走通；路径 B 真实性最高但被内核图形后端桩依赖面阻塞，留待后续；路径 C 最轻但离真机最远，不采用。

## 3. 实际走通的路径（A）

### 3.1 产物清单（目录 `/home/user/work/catos-os/artifacts/browser-20261206/04/`）

| 文件 | 说明 |
|---|---|
| `browser-window.html` | 受控 HTML 子集源：窗口边框 + 标题条 + 标签条 + 工具条（3 导航按钮 + 长条地址栏 + 菜单按钮）+ 内容区（2 行文字 + 圆角卡片）+ 状态行 |
| `browser-window.blk.json` | `html2blk` 产出的冻结块树（23 块，深度 4，`validate` FAIL=0） |
| `browser-window-frame.png` | 证据帧，800×600，6565 字节，`validate` 全 PASS 后由 `preview.py` 离线渲染 |
| `render_browser_frame.py` | 可复现编排脚本：依次跑 `html2blk.py` → `validate.py` → `preview.py`，任一非 0 退出即失败 |
| `host-proto-recon.md` | 本报告 |

### 3.2 复现命令

```bash
cd /home/user/work/catos-os/artifacts/browser-20261206/04
python3 render_browser_frame.py
# 可选口径：--mode app|calm|design  --theme dark|light|hc
```

脚本内部等价于（`cwd=tools/blkhtml`，与 `tools/blkhtml/README.md` 一致）：

```bash
python3 html2blk.py  browser-window.html --out browser-window.blk.json \
    --title browser-host-proto --theme dark
python3 validate.py  browser-window.blk.json
python3 preview.py   browser-window.blk.json --png browser-window-frame.png \
    --mode app --theme dark
```

### 3.3 帧内容核对（对照需求逐项）

- 窗口边框：根 `panel` 容器，app 口径 1px 描边。
- 标题条：标题文字 `CatOS Browser host proto` + `Close` 按钮。
- 标签条：`Tab 1: Home`、`Tab 2: Docs` 两个标签按钮。
- 工具条：`Back` / `Fwd` / `Rel` 三个按钮 + 长条地址栏（`https://catos.local/docs`）+ `Menu` 按钮。
- 内容区：两行说明文字 + 一张 `panel` 卡片，逐角半径 16（`radius: tl/tr/br/bl = 16`，块树字段已保留）。
- 状态行：左侧 `Ready`，右侧等宽时间 `12:00:00`。

## 4. 失败记录与换路说明

未发生"整条路径跑不通而换路"；路径 A 一次选定，内部经两轮几何/规则迭代收敛。

### 迭代 1：`validate` FAIL=8

诊断：
- `[G1] FAIL id=4` Close 按钮 `rect y=4`；`[G1] FAIL id=21/22` 状态行文字 `y=580` —— 偏移 4 不是 8 的倍数（G1 要求坐标/尺寸为 8 的倍数）。
- `[B1] FAIL id=2→4` 标题条子块越出内容框；`[B1]/[B2] FAIL id=8→13` 菜单按钮越出父外框；`[B1] FAIL id=20→21/22` 状态行子块越出内容框。

根因：
1. 行容器按内容收缩宽度（未拉伸到 800），24px 高控件在 32/24px 工具条里垂直居中产生非 8 偏移（`(32-24)/2=4`），且控件高度超过父内容框（padding 8 后内容高 16）造成纵向越界。
2. 标题条/状态行的 `space-between` 在收缩宽度容器里未把末端按钮推到右缘。

修复：
- 标题条 / 标签条 / 工具条 / 状态行显式 `width:800px`；
- Close 按钮高度改 16（居中偏移 8，8 的倍数）；
- 状态条高度改 32、内容区高度改 464（保持总高 600），状态/标题子块高度 16。

结果：`validate` 几何/越界项清零。

### 迭代 2：卡片圆角被 flush 规则归零

诊断：第二轮 `validate` FAIL=0，但卡片节点 `radius` 四角全 0。

根因：`html2blk.apply_flush`（schema flush_rule）对子块与父内容矩形**完全贴边**的侧，把对应角半径归零。卡片最初宽度 784 = 内容内宽，左右两侧贴父内容边 → L/R 贴边 → 四角半径全部清零。

修复：
- 内容区 `align-items:center`，卡片宽度收为 720 水平居中（左右各留 40px 内缩，不贴边）；卡片标题/正文宽度相应收为 704。

结果：卡片节点 `radius = {tl:16, tr:16, br:16, bl:16}` 全部保留，`validate` FAIL=0，PNG 出帧。

### 备注（口径限制，非失败）

- app 口径为直角 + 1px 描边 + 无阴影；圆角在 app 下仅由 arc 掩码裁角，视觉上较克制。若需更明显的超椭圆圆角/双层阴影，可用 `--mode calm` 出对照帧（calm 口径按尺寸阶梯取圆角并由 `paint_halo` 层决定阴影）。
- 贴边侧圆角归零是规范行为（R1/flush_rule），不是工具 bug；后续做贴边面板时需按此口径设计。

## 5. 阶段 1 落地步骤（做出可交互原型：切标签、滚动、跳页）

按优先级 1 → 3 排序：

1. **交互事件层（命中测试 + 事件循环）**
   - 现状：`preview.py` 是离线纯函数，无事件循环、无命中测试。
   - 缺口：宿主侧一个 main 循环（python 或 C）接收鼠标/键盘事件；按块树 `rect` 做命中测试（口径对齐内核 `registry`/命中判定），把点击映射到块 id；实现标签切换（active 标签高亮/切换内容树）、地址栏聚焦、按钮按下态。
   - 交付：可点的标签条 + 可聚焦地址栏的宿主窗口原型。

2. **内容模型与路由（多标签页 + 滚动视口 + 跳页）**
   - 缺口：多标签数据结构（每标签一棵块树 + URL/状态）；地址栏跳页 → 重新装载/生成块树并刷新帧；可滚动内容模型（视口平移 + scrollbar 比例，preview 已有 scrollbar 口径可复用）；标签关闭/新建。
   - 交付：能在两页之间切换、内容超长时滚动、地址栏跳转到新页的原型。

3. **真机对齐与渲染回灌（向内核 C 收敛）**
   - 缺口：把宿主原型验证过的布局/视觉口径回灌 `kernel_v25/src/gui` 的 `layout.c`/`paint.c`（或经 `blk2bin` 产 CE 二进制）；补宿主侧 `gfx24/render_be` 等图形后端桩，使路径 B 能在宿主直链内核 C 渲染；字体/图标/主题与 `tokens.c` 对齐；补像素断言回归（沿用 `tests/test_cap2_samples.py` 口径）。
   - 交付：宿主原型与内核实现口径一致，帧可逐像素对照。

## 6. 约束与边界声明

- 未修改 `kernel_v25/src` 下任何源码；本次新增文件全部位于 `artifacts/browser-20261206/04/`，无内核源码副本需要标注。
- 未启动 QEMU、未运行 `gate_all.sh`、未执行任何 git push/写操作。
- 本报告引用的工具行为、字段、诊断 ID 均来自 `tools/blkhtml` 源码与 `schema.json` 实测；环境版本来自宿主探测。
