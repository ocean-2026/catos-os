# 跨夜收尾 · 审阅子代理共享上下文（2026-12-21 夜）

## 仓库与当前状态
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`（分支 main；HEAD `293d9df9`）
- v2.92 三套主题（classic/fresh/upstream）已提交并推送：`f48ffd6d`（实现）→ `90677b57`（skin 命令行证据）→ `293d9df9`（g17 21/21 GREEN + install-boot + 设置窗鼠标点击切主题实测）
- 交付 ISO：`artifacts/delivery/catos-v2.91.2.iso`（sha256 `4f4e86b9c86b9d6801a348759e83a4765c4d2ee2d4573d152380979d501e5dc6`，内核载荷 sha256 `fc0ac3f5f4714fbaaf52a23e3f93133ae346bd1cb376e25be56b3bed90a1faa2`）
- 已知未闭合 P0：#243 偶发花屏/崩溃（`docs/developer/92-经验与判例/CatOS-内核问题清单.md` #243 小节）。审阅报告里按「已知未闭合，不在本轮功能验收范围」记录即可，不需要重复定位。
- 主代理（OrganizerAgent）此刻正在同一仓库里做 #243 定位与 E 项实测，**会重建 kernel_v25/catos.iso 并跑 QEMU**。请勿修改 `kernel_v25/src/**`、勿 git add/commit/push、勿动 `artifacts/gate/g17/`。只写自己的报告目录。

## QEMU 使用协议（必须遵守，单实例）
- 本机同一时刻只允许一台 QEMU。两把锁并存：
  1. `sh tools/qemu_lease.sh acquire <owner> <minutes>` / `sh tools/qemu_lease.sh release <owner>` / `status`（探针脚本 `tests/pf_repro_mouse.py` 等自动用这把）
  2. `sh tools/qemu_window.sh run <line> <mins> -- <cmd...>`（门禁脚本用这把 flock）
- 审阅期间跑 QEMU 的推荐写法（两把都拿，保证与主代理互斥）：
  `sh tools/qemu_lease.sh acquire <owner> <mins+2>` 成功后，再 `sh tools/qemu_window.sh run <owner>-<name> <mins> -- <真正的命令>`，结束立刻 `sh tools/qemu_lease.sh release <owner>`。
- 不要 kill 别人的 qemu 进程；不要去 force 别人的租约。
- 长任务用 `setsid nohup ... > <log> 2>&1 < /dev/null &` + 独立日志文件。
- 每个 QEMU 动作控制在 ≤15 分钟一片（门禁脚本有 --subset/分片）。

## 常用工具
- 构建（主代理在做，审阅者一般不需要）：`cd kernel_v25 && export PATH=/home/user/bin:$PATH && sh build.sh iso`
- 门禁全量：`sh tools/gate_all.sh --no-build --out <OUT>`（子集用 `--subset "<gates>"`）；`tools/run_g17.sh` 是 g17 的分片驱动（写 `artifacts/gate/g17/`，不要复用它，要跑就抄一份换 OUT 目录，例如 `artifacts/gate/g18/`）
- `tools/gate_logcheck.py`：扫 `<OUT>/*.log`，`RED ` 开头行或 `RESULT=FAIL` 判红；需要 `<OUT>/build.log`
- 安装/启动链门：`tools/gate_install_boot.sh`
- 现有探针：`tests/v291_acceptance_probe.py`、`tests/v291_bootscan_probe.py`、`tests/v291_setup_hide_probe.py`、`tests/v291_audio_rerun.py`、`tests/skin_292_probe.py`、`tests/skin_click_probe.py`、`tests/qemu_driver.py`
- 现有报告：`artifacts/review/v291/independent-acceptance.md`（b33/b34 轮）、`artifacts/review/v291/de-closure-checklist.md`、`artifacts/delivery/INDEX.md`、`docs/developer/90-待办/全局待办总表.md`
- 现有截图：`artifacts/skin-292-r3/*.png`（classic-desktop / classic-settings-p）、`artifacts/skin-292-click/*.png`（0-start-classic / 1-fresh / 2-upstream / 3-classic-again）、`artifacts/review/v291/shots/*.png`

## 交付
- 只产出「报告文件 + 证据文件（日志/截图）」，写到 `artifacts/review/v291/` 下指定文件名。
- 报告要求：结论先行（PASS/RED 清单），每条结论附**证据路径**（相对仓库根）与关键日志行摘录；未做的项如实写 UNVERIFIED 并说明原因，不能拿旧轮 b33/b34 的证据冒充本轮。