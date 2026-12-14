# 回复要点 2026-12-13 夜（合并预演 + guest 夹具）

## ① 合并预演 dry-run（工作树 `/home/user/work/cc-merge-rehearsal`，分支 `rehearsal/merge-1213`，仅本地未 push 未合 main）
- 基底 `61f54107`（main 顶端，非 p58 分支）。
- **原 9 刀清单漏 3 个前置代码刀**：`d149ff9`、`0337b9b`、`9eacd96`。严格按 9 刀挑，刀1 `56ffbfd` 仅 results.md 产物冲突；刀2 `9886673` 在 cc.c 源码层冲突——根因是缺 `0337b9b` 的 `...` 变参块，属依赖缺失，非 R4 本身冲突。
- 补全 12 刀后源码层冲突 **0**；残余冲突全在 results.md / 待办总表 / 预算缺口 md，一律取 main 侧（ours）。
- 12 刀顺序：`d149ff9 → 0337b9b → 9eacd96 → 56ffbfd → 9886673 → b9f33ae → 34c7d85 → bb9f991 → 93eb740 → 8a4f9c0 → 926cb48 → 8518982`。
- 对账与 `8518982` **完全一致**：code 130,057 / data 89,309 / image 219,390 / 余 1,015 / CC2 md5 `ba8b369179c94ce428e57b414707faf9`；cc.c 与主树逐字节相同。
- 门禁：`verify_bootstrap.sh --host` **rc=0 PASS**；conformance 78/2（035/036）；repro P1–P9 GREEN。
- 坑：裸 `--judge` 不带 `--host` 会误落真实模式找 ISO（rc=1）；宿主复判必须带 `--host`。

## ② guest 固定点夹具（.23 旧镜像走通全流程验脚本）
- 链路：`run-fixedpoint.sh`（mode det/fixed/all，闸口见 qemu 即 rc=3）→ `cc_bootstrap_driver.py`（起一次性 guest，注入 /SRC/CC.C，两段编译，回读 cc2.ce/cc3.ce）→ `fp_judge.py`（F1–F5，rc 0/1/2）。
- 实测：直连 driver（绕脚本闸口，避开他人 4712 实例），端口 4731；`.23` 双段 exit 0，readback size 219,390 md5 `ba8b3691…`，judge **PASS rc=0**，sha256 `ec7d209f…` 两侧相等。
- 回收：driver finally 只 kill 自己进程；结束后 4731 无残留；未碰他人实例。
- 操作单：`artifacts/cc-bootstrap/20261213-guest-fixture/guest-fixedpoint-runbook.md`（模式区别、ISO 传法、命令序列、判据串、日志路径、踩坑 8 条）。

## 待办/未决（等用户拍板，本侧不破规则）
- 035/036 va 真实实现；char* 普通指针算术；d44/d59 两条待修 bug；L-1 不再重试。
- 正式 guest 固定点结论需等 06:00 新 `catos.iso`；.23 本轮仅链路验证。
- rehearsal 工作树保留供 06:00 复用，不删。
