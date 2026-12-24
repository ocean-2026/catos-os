# Handoff — CatOS v2.92.7 VMware 显卡适配 / GUI 失败诊断（交下一阶段门禁收尾）

> 交接时点：源码修复 + 构建 + QEMU 矩阵实测 + g23 部分分片完成；**全量门禁未闭环 / 压测 / 实拍 / 审美复审未做**。需求变更：HTTPS curl + VMware 声卡 + sndtest 报错合并为 **v2.92.8**；v2.92.7 不再追完全部门禁。下一阶段直接从「下一步第一条命令」续跑，勿回退本轮源码改动。

## 基线（已核验）
- 仓库 `/home/user/Doubao/chats/38453665424926722/CatOs`，本轮开始前 HEAD `5d723256`（v2.92.5 已验证；工作树含 v2.92.6 未提交改动，已保留）。
- 本轮产品源码改动：
  - `kernel_v25/include/catos_version.h`：`2.92.6` → `2.92.7`。
  - `kernel_v25/src/svga.c` + `include/svga.h`：SVGA 失败原因标签 + max W/H 通告读数 + `svga_last_fail()` / `SVGA_INFO_MAX_WIDTH/HEIGHT`。
  - `kernel_v25/src/be_vbe24.c` + `include/gfx24.h`：回退链补 800×600×32 / 640×480×32 SVGA 档；`vbe24_last_diag()` 汇总失败原因；每档 `GFX:try` 串口轨迹。
  - `kernel_v25/src/gui/chrome.c`：desktop 失败分支打印具体原因（控制台 + 串口 `why=`）。
- **未改** `kernel_v25/src/gui/settings.c` 的 v2.92.6 液态玻璃整改（完整继承，见 REPORT §6）。
- 交付 ISO：`artifacts/delivery/catos-v2.92.7.iso`，12,861,440 B，sha256 `79100810d6364645ced33000709a15d95ec83b22cafa2f20e16786cf06b38e49`。
- 载荷 `kernel_v25/build/kernel.bin`：2,093,296 B，sha256 `d6f03aa0f816ac7506001a742e4a31f8567710ed40b0b4a47b2434813a6cc0bf`，offset 10,725,376；`verify_iso_payload.py` **RESULT=MATCH**。
- 构建口径：`cd kernel_v25 && export PATH=/home/user/bin:$PATH && sh build.sh iso`（CFLAGS 无 `-fstack-protector-all`）。

### 二轮（登录/动画回落，用户补充症状）
- `gui/bootui.c gui_boot_login_flow()`：bootanim 阶段 `rc<0` / `gui_should_exit()` 不再直接 `return 0`；记 `GUI:login bootanim-skip rc/exit-flag` 后 `gui_input_reset()` 清退出标志继续进桌面；新增 `gui_boot_flow_reason()` 记录各退出分支原因。
- `shell.c gui_session_login()`：兜底链 请求名→system→root→guest；全缺落内置兜底会话（UID_ROOT/CAP_ALL），串口 `GUI:login fallback session`；正常成功仍返回 0。
- `gui/chrome.c`：登录流程退出分支屏幕 `gui: 登录流程退出: <why>` + 串口 `IB:boot-flow-fail why=<why>`，不再静默。
- 首轮 VBE 诊断/回退（svga.c/be_vbe24.c/gfx24.h/svga.h）保留。

## 已完成（本阶段）
- 根因定位：desktop 入口 `con_request_mode(VBE24)` 失败旧路径静默回 shell；真实 VMware 无 Bochs dispi 端口，24bpp 兜底在真机无效；旧链缺 800×600/640×480 的 32bpp SVGA 低档；svga 不读 max W/H、失败无标签。
- 修复：见上；回退链 8 档（1280×1024×32/24 → 1024×768×32/24 → 800×600×32/24 → 640×480×32/24）。
- QEMU 矩阵（v2.92.7 ISO，`-m 256 -net none`）：
  - `-vga vmware`（16MB）✅ desktop，1280×1024×32 svga。
  - `-vga vmware -global vmware-svga.vgamem_mb=4` ✅ desktop，落到 1280×1024×24 dispi。
  - `-vga std` ✅ desktop，1280×1024×32 bochs。
  - `-vga cirrus` ❌ 预期失败，诊断 `no SVGA II PCI device and no Bochs dispi ID port`。
  - 盲打 `desktop` 复核：vmware / std 各两次 `IB:desktop-up`（Esc 回 shell → 盲打 desktop → 再进桌面）。
- 证据：`artifacts/review/v2927/ui/*.png`（6 张）+ `artifacts/review/v2927/serial/*.txt`；报告 `artifacts/review/v2927/REPORT.md`。
- 探针脚本：`tests/v2927_vga_probe.py`、`tests/v2927_desktop_reenter.py`。
- **g23 部分门禁（2026-12-24，需求变更后停止）**：8 分片 `rc=0` / `.ok-*` 齐备 —— ce；pixel-a/b/c（10 个 pixel 组全 PASS）；e3-vprobe；small1（locktest/drag/dedup/kinds）；stack1（stack-stack/region/flip/ztwo）；stack2（stack-window/menu/link/smp）。**未触发**：netproof/playwav/playedge（audio-net）、animcontent/bootlogin（anim-login）、install-boot。未生成 SUMMARY，不作 GREEN 结论；详见 REPORT §9.1。

## 未完成 / 待续（优先级从高到低）

> v2.92.7 收尾按需求变更终止；以下项顺延 **v2.92.8**（HTTPS curl + VMware 声卡 ES1371/SB16 适配 + sndtest 报错修复），合并后先重跑门禁再下结论。

- **门禁 g23 未闭环**：剩余 5 门 + install-boot 未跑（netproof/playwav/playedge/animcontent/bootlogin）。v2.92.8 合并后 `sh tools/run_g23.sh` 断点续跑（`.ok-*` 可复用已绿 8 片，`--no-build`）；若某片 RED 先判产品回归，不改判据放水。门禁自验 ISO↔kernel.bin MATCH 并把载荷 sha  stamped 进日志。
- **#243 PF 压测 3 轮未跑**：`tests/pf_repro_mouse.py --group terminal --trajectory hscan --step 24 --interval 0.25 --duration 30 --out artifacts/review/v2927/pf`（-net none，setsid nohup python3 -u，短轮询；判定 summary.json verdict，不看 rc）。
- **三主题实拍未跑**：`tests/v2926_ui_shots.py`（输出 `artifacts/review/v2927/ui/`），另补 glass-on / glass-off 对照。
- **真机复核**：MainAgent 在 Windows `D:\CatOs` 新建/重建 VM（参数见 REPORT §8），挂 v2.92.7/v2.92.8 ISO 实测；真机串口若出现 `IB:desktop-fail mode=vbe24 why=...`，回填 why 值定位。本环境不可碰 Windows / 旧 VM 删除重建。
- **待发起**：审美 r6 复审、独立功能验收终审（门禁/实拍闭环后再发起）。
- 兜底会话 / bootanim-skip 分支运行时触发未验证；cross-reboot `glass=` 持久化、真实指针点击端到端实拍为既有 caveat。
- 文档/交付：v2.92.8 闭环后回填 `artifacts/delivery/INDEX.md`、`docs/developer/92-经验与判例/{history.md,experience.md}`、`docs/developer/90-待办/全局待办总表.md`；shots 打包 zip；备份压缩归档。
- **commit / push**：本轮已定向提交 v2.92.7 源码 + 既有证据（见下）；门禁 GREEN 结论留待 v2.92.8。

## 下一步第一条命令（v2.92.8 合并后）
```
cd /home/user/Doubao/chats/38453665424926722/CatOs && sh tools/run_g23.sh
```

## 禁 add 清单（定向 commit 时排除，勿 `git add -A`）
- `artifacts/lock-1212/serial-locktest.txt`、`artifacts/net-proof-1214/GATES.md`、`artifacts/nightshift/r17/*.png`、`artifacts/play-wav/capture.wav`、所有 untracked `artifacts/pf-repro-*/`。
- 本轮入仓：上述源码 + 探针 + 报告/截图/串口日志 + `history.md`、`CatOS-内核问题清单.md`、本交接与 v2926/v2927 报告。ISO（`artifacts/delivery/catos-v2.92.7.iso`，sha `79100810…`）按 `.gitignore` `*.iso` 不入库，沿用 v2.92.5/2.92.6 先例，由 MainAgent 同步 `D:\CatOs`。

## 关键事实 / 口径
- QEMU 二进制 `/home/user/qemu-root/usr/bin/qemu-system-i386`（6.2.0）；PATH 需含 `/home/user/bin`（wrapper 注入 LD_LIBRARY_PATH / QEMU_MODULE_DIR / BIOS）。
- 租约 `sh tools/qemu_lease.sh status|acquire <owner> <mins>|release <owner>`；探针自管租约，外层勿长期占租；短轮询避免长 sleep。
- 门禁 gate_all 自验 ISO↔kernel.bin MATCH；`--no-build` 不重编。
- Windows `D:\CatOs` 同步、旧 VM 删建新 VM 由 MainAgent 负责，勿碰。
