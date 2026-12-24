# Handoff — CatOS v2.92.6 设置页液态玻璃审美整改（r5 反馈一轮）

> 交接时点：预算将尽，门禁/压测/实拍未闭环。下一位直接从「下一步」续跑，勿重做源码整改。

## 基线（已核验）
- 仓库 `/home/user/Doubao/chats/38453665424926722/CatOs`，交接前 HEAD `5d723256`（含 v2.92.5 实现 `19a37f8c` + 验证 `8bc6340e` + 文档回填 `5d723256`）。
- 本轮产品源码改动**仅 2 文件**：
  - `kernel_v25/include/catos_version.h`：`2.92.5` → `2.92.6`。
  - `kernel_v25/src/gui/settings.c`：+101/-21 行（见下「已落地整改」）。
- 本轮产物 ISO：`artifacts/delivery/catos-v2.92.6.iso`
  - 大小 12,855,296 B；sha256 `04f8c878079e72a124c572b555f210f63d0f96237e92a5306ff56a94c2b3f43b`。
  - 载荷 `kernel_v25/build/kernel.bin`：2,088,948 B；sha256 `a9535f308e3542466fbd019639eaec83815241ac53a095d18cb95a23ca53291b`，offset 10,725,376，`verify_iso_payload.py` **RESULT=MATCH**（已两次复核）。
- 构建口径：`cd kernel_v25 && export PATH=/home/user/bin:$PATH && sh build.sh iso`；CFLAGS 未加 `-fstack-protector-all`。编译 settings.c 无新 error（仅既有 misleading-indentation / unused-function 告警，位于未改动函数 1430/1652/1676 行）。

## 已落地整改（对照 aesthetic-r5.md / 验收 R3）
1. **P0-1 卡片玻璃层次**（`st_glass_card_render`）：classic 卡面 `mix(panel,white,28)`（≈65,65,74，与深底 panel 2A2A34 拉开明度差）；fresh 卡面 `mix(panel,white,12)`；upstream 保持白纸面。顶缘高光 1px → 2px 由亮到暗窄带（hi0 62 / hi1 28），底缘内阴影 1px → 2px 加深一档（sh0 34 / sh1 16）。未加外部投影（低预算/脏区安全）。
2. **P0-2 fresh 卡片边界消失**：fresh 描边由 `mix(body,white,30)`（近白，对比 1.65）改为固定 teal `0x63A99B`；classic 描边 `mix(body,border,70)`；upstream 保黑边。
3. **P1-1 classic 行条层级倒置**（`st_row`）：行条 `role_bg=ROLE_NONE / bg=0` 透明，不再铺 panel 底色（旧 classic 行条 42,42,52 深于卡面 65,65,74）。
4. **P1-2 三主题开关形态统一**：新增本地 `st_pill()`（freestanding 无 libm，行半宽圆弧查表，半径 ≤11）。`tg_render` 对 `tok->flat_geom`（上游）改走 `st_pill` 自绘胶囊轨道 + 圆形 knob；classic/fresh 仍走既有 `gui_fill_round_rect`（AA 不变）。
5. **P1-3 classic 说明行对比度**（`st_row` 子行）：classic 显式字色 `0xADAFBC`（实测 on 卡面 65,65,74 对比 4.63 ≥4.5）；fresh/upstream 沿用 `ROLE_LINE`。
6. **R3 槽位泄漏**（`st_rebuild_content` 入口）：补 `tg_n = 0;`，避免会话内反复重建累积占满 24 槽致开关 usr 绑定失效。

## 未完成 / 待续（优先级从高到低）
- **门禁 g23 未闭环**：`tools/run_g23.sh`（由 run_g22 派生，OUT `artifacts/gate/g23`，ISO v2.92.6 / 载荷 a9535f30…）。首轮被环境重置打断（/tmp 与外层日志被清，runner 被杀），已断点续跑一次。截至交接：ce 分片 `ce_single_source_gate RESULT=PASS`、`crash_attack` A11 OK / A16 OK（2 attacks 0 not-OK，219.5s），fsck 段启动后中断；**无 `.ok-*` 标记，未出 SUMMARY，其余 9 分片 + install-boot 未跑**。续跑：`sh tools/run_g23.sh`（`.ok-*` 断点续跑）。若某片 RED，先判产品回归，不改判据放水。
- **#243 PF 压测未跑**：3 轮 `tests/pf_repro_mouse.py --group terminal --trajectory hscan --step 24 --interval 0.25 --duration 30 --out artifacts/review/v2926/pf`（-net none，setsid nohup python3 -u，短轮询；判定以 summary.json verdict，不看 rc）。
- **三主题 9 张实拍未跑**：`tests/v2926_ui_shots.py`（已由 v2925 派生，输出 `artifacts/review/v2926/ui/`，OWNER v2926-shot，端口 4841）；另需 glass-on / glass-off 对照（off 可种子盘 `/etc/style glass=off`，或沿用 v2925 交互脚本点开关；真实指针落点欠交付为已知 caveat）。
- **文档回填未做**：`artifacts/review/v2926/REPORT.md`、`artifacts/delivery/INDEX.md` 顶部 v2.92.6 条目、`CatOS-内核问题清单.md`、`history.md`、`experience.md`、`docs/developer/90-待办/全局待办总表.md`；shots 打包 `artifacts/delivery/catos-v2.92.6-shots.zip`；备份压缩归档。
- **commit / push 未做**：门禁未 GREEN 前**不要**把 unverified 构建推 main。续跑 GREEN 后再定向 add（禁 add 清单见下）。
- 审美 r6 复审、独立功能验收终审：均待门禁/实拍后再发起。

## 禁 add 清单（定向 commit 时务必排除，勿 `git add -A`）
- `artifacts/lock-1212/serial-locktest.txt`、`artifacts/net-proof-1214/GATES.md`、`artifacts/nightshift/r17/*.png`、`artifacts/play-wav/capture.wav`、所有 untracked `artifacts/pf-repro-*/`。
- 本轮可入仓候选：`kernel_v25/include/catos_version.h`、`kernel_v25/src/gui/settings.c`、`tools/run_g23.sh`、`tests/v2926_ui_shots.py`、`artifacts/review/v2926/`、`artifacts/delivery/catos-v2.92.6.iso`、`artifacts/delivery/catos-v2.92.6-shots.zip`、回填后的 INDEX/问题清单/history/experience/待办。

## 关键事实 / 口径
- QEMU 二进制 `/home/user/qemu-root/usr/bin/qemu-system-i386`；租约 `sh tools/qemu_lease.sh status|acquire <owner> <mins>|release <owner>`；各探针脚本自管租约，外层勿长期占租。
- 门禁 gate_all.sh 自验 ISO↔kernel.bin MATCH 并把载荷 sha  stamped 进日志；`--no-build` 不重编。
- Windows `D:\CatOs` 同步由 MainAgent 负责，勿碰。
