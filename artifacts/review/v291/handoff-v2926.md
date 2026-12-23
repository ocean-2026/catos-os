# Handoff — CatOS v2.92.5 验证闭环与实拍取证（预算耗尽前交接）

## 基线（已核验，未改产品源码 / 未重打 ISO）
- 仓库根 `/home/user/Doubao/chats/38453665424926722/CatOs`，HEAD `19a37f8cd64c952bd870ea8e21ead7`。
- ISO `artifacts/delivery/catos-v2.92.5.iso` sha256
  `de26d6e0c88fea8e2118c65a78ee266518a7015d719feacfc31db5cd3005a752`，12855296 B。
- 载荷 `kernel_v25/build/kernel.bin` sha256
  `688633d9a3fea1e6a26a605c6b8af99f5f16b6e1bcfd05d69f73eae8aca6cea0`；`verify_iso_payload.py` RESULT=MATCH。
- 本轮验证**未改动** `kernel_v25/src/` 任何产品源码，ISO / 载荷 sha 与基线一致。

## 已完成
- **门禁 g22**：`tools/run_g22.sh`（由 run_g21 派生，OUT `artifacts/gate/g22`）。`logs verified=21/21`、`log content=OK`、
  `pixel groups=all groups PASS`、**RESULT=GREEN** rc=0；install-boot 单独 **GREEN**（stepA/B/C PASS，
  `IB:boot-branch=installed-shell`、`IB:desktop-up`）。10 分片 + install-boot 全部 rc=0；断点续跑按 `.ok-*`。
  明细本地在 `artifacts/gate/g22/`（gitignore，不入仓）。
- **#243 PF 压测**：`tests/pf_repro_mouse.py`，terminal hscan 30s × 3 轮，`-net none`，**0/3 no-crash**，481 帧/轮，
  串口无 VK:BAD/PANIC/TRIPLE/CRASH/PF:KS/PF:CR。产物 `artifacts/review/v2925/pf/summary.md|summary.json|run-01..03/`。
  注意退出码反直觉：以 verdict/summary.json 判，不看 rc。
- **三主题静态实拍**：9 张 1280×1024 PNG（classic/fresh/upstream × 通用/个性化/关于），在 `artifacts/review/v2925/ui/`。
- **液态玻璃 on/off 对照**：on `glass-on-personal.png`；off 用种子盘 `/etc/style glass=off` 出图 `glass-off-personal.png`，
  串口 `CFG:get key=glass val=off`，off 态卡片普通面板、开关灰轨白 knob 左置。
- **交互流畅度**（`tests/v2925_interact.py`，idle 5s / active 8s）：
  桌面 idle 23.95fps/18.74ms、active 29.68fps/18.28ms；设置页(玻璃 on) idle 17.92fps/22.20ms、active 22.26fps/19.89ms。
  JSON：`interact-desktop.json`、`interact-settings.json`。
- **报告回填**：`artifacts/review/v2925/REPORT.md` 第 3、4 节（门禁/压测/实拍/流畅度/内存/取证限制/交付物）。
- **截图包**：`artifacts/delivery/catos-v2.92.5-shots.zip`（11 张 PNG，flat）。

## 未完成 / 已知限制
1. **真实指针交互序列未取证**：探针 shell 路径下 HMP 相对鼠标移动在 guest 内落点欠交付（8×8 白方块、落点漂移），
   方向键钩子在探针打开设置页后未挂焦点；点击开关、方向键切页、滑块拖拽未能由真实输入路径直接出图。
   下一轮：先确保设置窗焦点挂上（`ST:path=open` / 焦点事件）后再注入方向键或相对指针；参考 `tests/gui_drag_probe.py`（绕过 screendump 时序/坐标漂移）。
2. **文档同步项可能未补**：`CatOS-内核问题清单.md`、`docs/developer/92-经验与判例/{history.md,experience.md}`、
   `docs/developer/90-待办/全局待办总表.md`、`artifacts/delivery/INDEX.md` 是否需要随 v2.92.5 更新，按惯例核对。
3. 门禁 g22 产物在 `artifacts/gate/g22/`（gitignore），如需入仓留档需单独评估体量（含 2×64M 磁盘镜像）。

## 禁 add 清单（定向 commit 时务必排除）
- `artifacts/lock-1212/serial-locktest.txt`、`artifacts/net-proof-1214/GATES.md`、
  `artifacts/nightshift/r17/*.png`、`artifacts/play-wav/capture.wav`、所有 untracked `artifacts/pf-repro-*/`。
- 已 modified 的上述文件不要 `git add -A`；serial.log 多被 gitignore。

## 下一步第一条命令
```
cd /home/user/Doubao/chats/38453665424926722/CatOs && git add tools/run_g22.sh tests/v2925_interact.py tests/v2925_ui_shots.py tests/v2925_ui_interact.py artifacts/review/v2925/REPORT.md artifacts/review/v2925/pf/summary.md artifacts/review/v2925/pf/summary.json artifacts/review/v2925/pf/run-01 artifacts/review/v2925/pf/run-02 artifacts/review/v2925/pf/run-03 artifacts/review/v2925/ui/*.png artifacts/review/v2925/interact-desktop.json artifacts/review/v2925/interact-settings.json artifacts/delivery/catos-v2.92.5-shots.zip && git status --short
```
随后 commit（消息含 v2.92.5 液态玻璃验证闭环），再 `git push origin refs/heads/main:refs/heads/main`；gnutls 偶发失败重试。
Windows `D:\CatOs` 同步由 MainAgent 做，勿碰。构建口径：`cd kernel_v25 && export PATH=/home/user/bin:$PATH && sh build.sh iso`；
CFLAGS 禁止加 `-fstack-protector-all`。
