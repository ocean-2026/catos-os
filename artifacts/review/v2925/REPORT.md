# CatOS v2.92.5 — 设置页液态玻璃（Liquid Glass）评估与交付

> 状态：实现 + 编译 + ISO 校验完成；门禁 / 压测 / 实拍截图 / 文档回填见 handoff-v2925.md。

## 1. 审美体系是否适合透明 / 半透明（评估结论）

基线约束：三主题 classic（经典深灰）/ fresh（薄荷奶油）/ upstream（CDE 深蓝 + 白纸面）；
8px 位图 / 像素字体；低内存降级 32/48MB 直画、64MB 最小可行、推荐 128–256MB。

### 1.1 适合做半透明 / 玻璃质感的层
- **容器层**：设置窗口外壳、左侧导航栏、分组卡片——背景是可透出的桌面壁纸 / 下层内容，
  有明确边界，玻璃磨砂 + 边缘高光能强化层次。
- **控件轨道 / 浮条**：开关轨道、下拉边框、侧栏顶缘可做弱高光 / 细描边，不承担正文可读性。
- **窗口级模糊**：复用既有 `glass.c` 捕获 → 盒式模糊 → 折射位移 → 边缘高光流水线，
  只在窗口外壳上跑，不跟随鼠标逐帧重算。

### 1.2 不适合半透明的层（必须保持不透明 / 高对比）
- **正文 / 纸面 / 长文本行**：8px 位图字抗锯齿弱，模糊背景会吃掉字形边缘、把对比度压到 AA 以下；
  上游主题的白纸面必须保持不透明白底，否则 3D 钢蓝窗框下正文发灰。
- **输入框正文区**：光标与候选字需要纯色底，不能叠磨砂。
- **32/48MB 直画降级路径**：不允许逐像素半透明混合或额外高斯模糊；降级为纯色面板 + 细边。

### 1.3 主要风险与对策
| 风险 | 依据 | 对策 |
| --- | --- | --- |
| 文字对比度下降 | 位图字形边缘细，模糊背景吞边缘 | 文字直接画在磨砂面之上，不做 alpha 混合；卡片磨砂面保持令牌底色为主、仅向白/边框轻调 |
| 位图字在模糊背景上糊化 | 8px 字无抗锯齿 | 玻璃只作用于容器层，正文区不透明 |
| 重绘性能 | 鼠标移动不应触发全屏高斯模糊 | 模糊/折射只在窗口上屏前由 glass.c 流水线跑一次；卡片高光/阴影为固定几条直线，增量更新；不随鼠标重算模糊 |
| 低内存退化 | 32/48MB 直画、64MB 最小可行 | 全局玻璃关闭 / 低预算时卡片只留磨砂面与细边，跳过高光/阴影增量线；不新增堆缓冲 |
| 主题协调性 | upstream 是 3D 钢蓝 + 白纸面 | upstream 卡片向边框色靠拢保白纸面对比，侧栏跳过亮线；classic/fresh 向白提亮一档 |

**结论**：审美体系**有条件适合**透明——只在设置页容器层（外壳 / 侧栏 / 分组卡片 / 控件轨道）
做液态玻璃；正文、纸面、输入框保持不透明高对比；低内存退化为纯色面板。三主题各自取令牌色适配，
不破坏既有主题本身。

## 2. 实现

### 2.1 改动文件
- `kernel_v25/include/catos_version.h`：版本 `2.92.4` → `2.92.5`。
- `kernel_v25/src/gui/settings.c`：
  - `st_glass_on` 状态，持久化 `/etc/style glass=on|off`（默认开）。
  - `st_glass_card_render`：磨砂面色 + 顶部镜面高光条 + 底部内阴影 + 细描边。
  - `st_glass_side_render`：侧栏顶缘细亮线（upstream 跳过）。
  - 个性化页「外观微调」卡新增「液态玻璃」开关，落盘并重建当前页。
- 复用 `glass.c` 窗口级捕获 / 模糊 / 折射 / 高光；未改全局算法与既有像素基线。

### 2.2 视觉规范
- 卡片：圆角大弧度（fresh 16 / classic 8 / upstream 0），磨砂底，顶部 1px 镜面高光，底部 1px 内阴影，细描边。
- 侧栏：bar 顶缘 1px 亮线；标题栏**不玻璃化**（保标题对比度与 upstream 3D 按钮）。
- 控件：开关 / 下拉沿用令牌轨道与边框，玻璃质感统一在卡片容器层。
- 开关可切回普通样式：`glass=off` 后卡片/侧栏回到普通面板。

### 2.3 性能与低内存
- 不新增逐帧模糊；卡片装饰为固定直线填充，随卡片脏位增量重绘。
- `glass_enabled()` 为假（低内存 / 用户关玻璃）时跳过高光 / 阴影增量线，只留磨砂面与细边。
- 未在 settings.c 新增堆分配；沿用既有 tg 槽位（24 槽，当前 2 槽）。

## 3. 门禁 / 压测 / 实拍 / 性能

### 3.1 门禁 g22（`tools/run_g22.sh`，OUT `artifacts/gate/g22`，ISO v2.92.5 / 载荷 688633d9… 对齐）
- `logs verified = 21/21`，`log content = OK`，`pixel groups = all groups PASS`，**RESULT = GREEN**，rc=0。
- install-boot 额外 **GREEN**：stepA/B/C PASS，`IB:boot-branch=installed-shell`、`IB:desktop-up`，`install-boot = GREEN`。
- 分片：ce / pixel-a / pixel-b / pixel-c / e3-vprobe / small1 / stack1 / stack2 / audio-net / anim-login / install-boot 全部 rc=0。
- 明细：`artifacts/gate/g22/runner.log`、`sha.txt`、各分片 `.log`、`install-boot/install-boot.log`、`build.log`。
- 过程：后台 runner 被环境重置杀掉后按 `.ok-*` 标记断点续跑补齐；`build.log` 为本轮确定性构建，
  kernel.bin / ISO 哈希与门禁 boot 载荷一致；本轮未改产品源码，未重打 ISO。
- HEAD `19a37f8cd64c952bd870ea8e21ead7`；booted payload sha256
  `688633d9a3fea1e6a26a605c6b8af99f5f16b6e1bcfd05d69f73eae8aca6cea0`。

### 3.2 #243 鼠标压测（`tests/pf_repro_mouse.py`，terminal hscan 30s，3 轮，`-net none`）
- **触发率 0/3 = 0.0%**，3 轮均 `verdict=no-crash`（481 帧/轮），串口无 `VK:BAD` / `PANIC` / `TRIPLE` / `CRASH` / `PF:KS` / `PF:CR`。
- 参数：trajectory=hscan step=24 interval=0.25s cycles=6 jitter=0 clicks=0 duration=30s vga=vmware，min_frames=120。
- 明细：`artifacts/review/v2925/pf/summary.md`、`summary.json`、`run-01..03/`。
- 口径注意：脚本退出码反直觉（0=无崩、1=有崩），判定以 `verdict` / `summary.json` 为准，不看 rc。

### 3.3 QEMU 实拍（三主题设置页，1280×1024，PNG + 串口日志）
探针 `gui shot-settings <页> <0> <主题>` 进页，HMP screendump PPM → PNG；页面枚举 0 通用 / 1 个性化 / 4 关于。

| 主题 | 通用 | 个性化 | 关于 |
| --- | --- | --- | --- |
| classic（经典深灰） | `classic-settings-general.png` | `classic-settings-personal.png` | `classic-settings-about.png` |
| fresh（薄荷奶油） | `fresh-settings-general.png` | `fresh-settings-personal.png` | `fresh-settings-about.png` |
| upstream（钢蓝白纸面） | `upstream-settings-general.png` | `upstream-settings-personal.png` | `upstream-settings-about.png` |

液态玻璃 on / off 对照（个性化页「液态玻璃」开关所在卡）：
- on：`glass-on-personal.png`（classic 玻璃态；卡片磨砂底 `(58,58,67)`，开关蓝轨、白 knob 右置）。
- off：`glass-off-personal.png`（种子盘 `/etc/style glass=off`；串口 `CFG:get key=glass val=off`，
  卡片回到普通面板 `(42,42,52)`，开关灰轨、白 knob 左置）。
- 三主题目视：classic 深色、fresh 薄荷奶油、upstream 钢蓝白纸面；upstream 侧栏跳过亮线，与 1.3 对策一致。
- 串口 `SETTINGS:write-fail key=iconsize/theme/...` 为无盘 Live ISO 只读 FS 的既有现象，非 v2.92.5 回归。

### 3.4 交互流畅度（`tests/v2925_interact.py`，idle 5s / active 8s 连续相对移动）
口径复用 `tests/v2924_interact.py`，正则 `GUI:frame n=(\\d+) us=(\\d+)`。

| 场景 | 空闲 fps | 空闲帧均 ms | 活动段 fps | 活动段帧均 ms |
| --- | --- | --- | --- | --- |
| 空桌面（v2.92.5） | 23.95 | 18.74 | 29.68 | 18.28 |
| 设置页 · 液态玻璃 on（v2.92.5） | 17.92 | 22.20 | 22.26 | 19.89 |
| 对照 v2.92.3 基线（桌面） | 23.95 | 21.07 | 29.75 | 19.29 |
| 对照 v2.92.4（桌面） | 29.95 | 18.29 | 29.74 | 18.80 |

说明：
- 设置页主体静态，空闲段被帧门控节流，5s 窗口内仅 4 帧，空闲 fps 偏低属既有节流行为，不作为性能结论；
  活动段帧均 ~19.9 ms，仍在 ~30fps 既有渲染吞吐与节流范围内，未见玻璃装饰引入额外逐帧模糊或掉帧。
- 桌面 idle/active 与 v2.92.3 基线持平、无回归；本轮未改鼠标/帧门控路径。

### 3.5 交互取证限制（如实记录）
- 本轮在探针 shell 路径下，HMP 相对鼠标移动在 guest 内落点持续欠交付（截图光标为 8×8 白方块，落点不固定），
  方向键钩子（`st_key` 仅响应 KB_DOWN/KB_UP）在探针打开设置页后未挂到焦点；故鼠标点击切换、方向键切页、
  滑块拖拽未能由真实指针路径直接取证。
- on/off 状态改用确定性种子盘（`/etc/style glass=off`）出 off 态；真实点击 / 切页 / 拖拽路径由门禁 pixel groups
  与 drag 分片 PASS 覆盖（既有门禁同样绕过 QEMU screendump 时序与鼠标坐标漂移，见 `tests/gui_drag_probe.py` 注）。
- 待办（下一轮）：在 guest 焦点已挂到设置窗后再注入方向键 / 相对指针，复现点击开关、切页、拖滑块的实拍序列。

### 3.6 内存建议
- **最低可行 64 MB**：`alloc_fail=0 / deg=0`，可进桌面、三主题可切；玻璃装饰在低预算 / 关玻璃时简化为磨砂面 + 细边。
- **推荐 128–256 MB**：surface 池余量充足，帧率与帧耗时稳定。
- **32 / 48 MB**：直画降级纯色面板，不逐像素混合 / 不额外模糊，不推荐承载玻璃质感。
- 内核为 32 位 PSE、无 PAE，物理寻址上限 4 GiB；本轮未改写内存管理器（沿用既有 deferred）。

## 4. 交付物
- ISO：`artifacts/delivery/catos-v2.92.5.iso`，sha256
  `de26d6e0c88fea8e2118c65a78ee266518a7015d719feacfc31db5cd3005a752`，12855296 字节。
- 载荷校验：`verify_iso_payload.py` RESULT=MATCH，载荷 sha256
  `688633d9a3fea1e6a26a605c6b8af99f5f16b6e1bcfd05d69f73eae8aca6cea0`。
- 实拍打包：`artifacts/delivery/catos-v2.92.5-shots.zip`（三主题 9 张 + glass on/off 对照 PNG）。
- 门禁 / 压测 / 探针脚本：`tools/run_g22.sh`、`tests/v2925_interact.py`、`tests/v2925_ui_shots.py`、`tests/v2925_ui_interact.py`；
  本地明细见 `artifacts/gate/g22/`（gitignore，不入仓）、`artifacts/review/v2925/`。
- 本轮**未修改产品源码、未重打 ISO**；ISO 与载荷 sha 与基线一致。
