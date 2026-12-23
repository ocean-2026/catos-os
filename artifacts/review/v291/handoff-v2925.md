# Handoff — CatOS v2.92.5 液态玻璃设置页（预算耗尽前交接）

## 已完成
- 版本号递增：`kernel_v25/include/catos_version.h` → `2.92.5`。
- 评估结论（透明/半透明适配性）见 `artifacts/review/v2925/REPORT.md` 第 1 节。
- 实现（`kernel_v25/src/gui/settings.c`）：
  - 新增 `st_glass_on`，持久化到 `/etc/style` 键 `glass`（on/off，默认开）。
  - 卡片渲染 `st_glass_card_render`：磨砂面色（classic/fresh 向白提亮 20%，upstream 向边框靠 24%）、顶部镜面高光条、底部内阴影、细描边；低内存/全局玻璃关闭时只留磨砂面与细边。
  - 侧栏渲染 `st_glass_side_render`：顶缘细亮线（upstream 3D 钢蓝底跳过）。
  - 个性化页「外观微调」卡新增「Liquid glass / 液态玻璃」开关行，点击落盘并重建当前页。
  - 复用既有 `glass.c` 窗口级背景捕获/盒式模糊/折射/边缘高光流水线；未改全局算法与既有像素基线。
- 编译：`sh build.sh kernel` 通过（仅既有无关 warning）。
- ISO：`artifacts/delivery/catos-v2.92.5.iso`，`verify_iso_payload.py` RESULT=MATCH，
  sha256 `de26d6e0c88fea8e2118c65a78ee266518a7015d719feacfc31db5cd3005a752`，大小 12855296 字节。

## 未完成（下一步按序执行）
1. 派生门禁脚本：`tools/run_g22.sh`（由 `tools/run_g21.sh` 复制），
   - `OUT=artifacts/gate/g22`；ISO 复制为 `artifacts/delivery/catos-v2.92.5.iso`；
   - `gate_all.sh --finalize --out "$OUT"` 对齐新 ISO sha（`688633d9a3fea1e6a26a605c6b8af99f5f16b6e1bcfd05d69f73eae8aca6cea0` 为载荷 sha，ISO sha 见上）。
2. 全量门禁：`sh tools/run_g22.sh`，确认 GREEN（ce / pixel-a/b/c / e3-vprobe / small1 / stack1 / stack2 / audio-net / anim-login / install-boot）。
3. 2–3 轮 #243 压测：`tests/pf_repro_mouse.py -net none`（setsid nohup python3 -u，不要长 sleep Bash；退出码按 verdict 判 no-crash），输出到 `artifacts/pf-repro-2026122x-*/`（勿 add 这些目录）。
4. QEMU 实拍三主题（classic/fresh/upstream）设置主页 + ≥2 子页 PNG + 交互（切页/拖滑块/开关）截图；交互流畅度复用 `tests/v2924_interact.py` 口径，写 `artifacts/review/v2925/`。
5. 文档回填：`artifacts/review/v2925/REPORT.md`（实拍/性能前后/内存建议）、`CatOS-内核问题清单.md`、`docs/developer/92-经验与判例/{history.md,experience.md}`、`docs/developer/90-待办/全局待办总表.md`、`artifacts/delivery/INDEX.md`；截图 zip 到 `artifacts/delivery/catos-v2.92.5-shots.zip`。
6. 备份压缩归档；只 add 相关文件（勿 add：`artifacts/lock-1212/serial-locktest.txt`、`artifacts/net-proof-1214/GATES.md`、`artifacts/nightshift/r17/*.png`、`artifacts/play-wav/capture.wav`、untracked `artifacts/pf-repro-*/`）。
7. `git add` 上述相关文件 → commit（v2.92.5 液态玻璃设置页）→ `push origin/main`。Windows `D:\CatOs` 同步由 MainAgent 做，勿碰。

## 下一步第一条命令
```
cd /home/user/Doubao/chats/38453665424926722/CatOs && cp tools/run_g21.sh tools/run_g22.sh && sed -i 's/run_g21/run_g22/g; s#artifacts/gate/g21#artifacts/gate/g22#g; s/catos-v2.92.4.iso/catos-v2.92.5.iso/g' tools/run_g22.sh && sh tools/run_g22.sh
```

## 关键约束（勿踩）
- CFLAGS 不得加 `-fstack-protector-all`（#UD 0x000a0001）。
- 构建：`cd kernel_v25 && export PATH=/home/user/bin:$PATH && sh build.sh iso`。
- QEMU：`/home/user/qemu-root/usr/bin/qemu-system-i386`；租约 `tools/qemu_lease.sh status|acquire <owner> <mins>|release <owner>`，用完 release。
- 未改全局 glass 算法与既有像素断言；设置页颜色改动不影响 `st-grow`（几何断言，非像素色）。
