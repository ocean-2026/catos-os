# CatOS v2.92.6 — 设置页液态玻璃审美整改（r5 反馈一轮）报告

> 状态：源码整改 + 编译 + ISO 载荷校验完成；门禁 / 压测 / 实拍 / 审美复审 / 终审**未闭环**（预算将尽，见 §4 未完成）。
> 基线 HEAD `5d723256`；对照评审 `artifacts/review/v2925/aesthetic-r5.md`（结论：不认可，需一轮迭代）。

## 1. 本轮整改（对应 aesthetic-r5 P0/P1 + 验收 R3）

| 编号 | 问题 | 落地改动（settings.c） |
| --- | --- | --- |
| P0-1 | 卡片玻璃层次不可感知，卡面与 body 明度差小、高光/阴影仅 1px | `st_glass_card_render`：classic 卡面 `mix(panel,white,28)`、fresh `mix(panel,white,12)`；顶缘高光扩为 2px 由亮到暗窄带（62→28 白混），底缘内阴影 2px 加深（34→16 黑混）；upstream 保直角黑边白纸面 |
| P0-2 | fresh 卡片边界消失（边框 9BD2C3 on FAFDFB 对比 1.65） | fresh 描边改固定 teal `0x63A99B`；classic 描边 `mix(body,border,70)`；upstream 黑边 |
| P1-1 | classic 行条底色深于卡面，层级倒置 | `st_row` 行条 `role_bg=ROLE_NONE / bg=0` 透明，透出卡面 |
| P1-2 | upstream 开关为方块复选式，与 classic/fresh 胶囊不一致 | 新增 `st_pill()`（无 libm，圆弧查表）；`tg_render` 上游 `flat_geom` 改走自绘胶囊轨道 + 圆 knob；classic/fresh 维持既有 AA round-rect |
| P1-3 | classic 说明行对比度 4.05 未达 AA 4.5 | classic 子行显式字色 `0xADAFBC`（实测 on 卡面 65,65,74 = 4.63）；fresh/upstream 沿用 ROLE_LINE |
| R3 | 重建内容不清零开关槽位，长会话累积占满 24 槽 | `st_rebuild_content()` 入口补 `tg_n = 0;` |

- 改动面：仅 `kernel_v25/include/catos_version.h`（2.92.5→2.92.6）与 `kernel_v25/src/gui/settings.c`；**未改**全局 glass.c / compose / chrome / 令牌主题 / 其他应用。未新增堆分配；未引入逐帧模糊。
- 对比度核算（python WCAG 亮度比）：classic sub `ADAFBC` on `(65,65,74)` = 4.63；fresh border `63A99B` on `(250,253,251)` = 2.51（容器轮廓，非正文 AA 口径）；classic border `6B7080` 档 on 卡面 = 2.05。

## 2. 构建与载荷
- 构建：`cd kernel_v25 && export PATH=/home/user/bin:$PATH && sh build.sh iso`（CFLAGS 无 `-fstack-protector-all`）。
- ISO：`artifacts/delivery/catos-v2.92.6.iso`，12,855,296 B，sha256 `04f8c878079e72a124c572b555f210f63d0f96237e92a5306ff56a94c2b3f43b`。
- 载荷 kernel.bin：2,088,948 B，sha256 `a9535f308e3542466fbd019639eaec83815241ac53a095d18cb95a23ca53291b`，offset 10,725,376；`verify_iso_payload.py` **RESULT=MATCH**。
- 编译：settings.c 无新 error；告警仅既有（1430 unused-function、1652/1676 misleading-indentation，均在未改动函数）。

## 3. 门禁 / 压测 / 实拍 / 流畅度
### 3.1 门禁 g23（未闭环）
- 脚本 `tools/run_g23.sh`（run_g22 派生，OUT `artifacts/gate/g23`，对齐 ISO v2.92.6 / 载荷 a9535f30…）。
- 已观察：ce 分片 `ce_single_source_gate RESULT=PASS`；`crash_attack` A11 pipe-abuse OK、A16 ce-loader OK（2 attacks 0 not-OK，219.5s，证据 `artifacts/gate/g23/ce-j8/summary.json`）。fsck 段启动后被环境重置打断。
- **未出 SUMMARY**：其余 9 分片（pixel-a/b/c、e3-vprobe、small1、stack1/2、audio-net、anim-login）+ install-boot 未跑；无 `.ok-*` 断点标记。续跑 `sh tools/run_g23.sh`。

### 3.2 #243 PF 压测（未跑）
- 计划 3 轮 `tests/pf_repro_mouse.py --group terminal --trajectory hscan --step 24 --interval 0.25 --duration 30 --out artifacts/review/v2926/pf`；预期 verdict=no-crash、串口无 VK:BAD/PANIC/TRIPLE/CRASH/PF:KS。

### 3.3 三主题实拍（未跑）
- 计划 `tests/v2926_ui_shots.py` → `artifacts/review/v2926/ui/`（classic/fresh/upstream × 通用/个性化/关于 9 张 1280×1024 PNG + 串口日志），另补 glass-on / glass-off 对照。

### 3.4 流畅度 / 内存
- 本轮未做新的帧耗时 / 帧率 / 内存采样。settings.c 卡片装饰仍为固定直线填充、随脏位增量重绘，未随鼠标重算模糊；st_pill 仅在开关状态变化时重绘。基线参考 v2.92.5：设置页 active 22.26 fps / 19.89 ms。

## 4. 未完成 / 风险
- 门禁 g23 全量 21 门 + install-boot GREEN 未证实；PF 3 轮 no-crash 未证实；三主题实拍与 on/off 对照未采集。
- 审美 r6 复审、独立功能验收终审未发起。
- 文档回填、shots zip、备份归档、commit/push 未做（门禁 GREEN 前不推 main）。
- 已知 caveat 沿用：真实指针点击/切页/拖滑块端到端实拍欠交付（落点漂移）；跨重启 `glass=` 持久化未端到端取证。

## 5. 交付物（当前）
- ISO：`artifacts/delivery/catos-v2.92.6.iso`（已 verify MATCH，未入仓未 push）。
- 源码：`kernel_v25/include/catos_version.h`、`kernel_v25/src/gui/settings.c`。
- 脚本：`tools/run_g23.sh`、`tests/v2926_ui_shots.py`。
- 交接：`artifacts/review/v291/handoff-v2927.md`。
