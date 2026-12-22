# CatOS v2.92.1 独立功能验收终审报告（只读审阅）

- 审阅日期：2026-12-22（UTC+8，凌晨）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`
- 本轮交付候选：`artifacts/delivery/catos-v2.91.3.iso`
- 审阅性质：**只读终审**。未修改 `kernel_v25/**`，未 `git add/commit/push`，未起 QEMU（证据已齐）。
- 审阅口径：门禁 g18 绿 + #243 压测 6 轮 no-crash + E 项闭环 r2 + 审美复审 r1/r2 + 载荷一致性复核；上一轮独立验收报告（`independent-acceptance.md`）未闭合项逐条比对进展。

---

## 0. 结论

**VERDICT：ACCEPT-WITH-NOTES**

门禁 g18 全绿（21/21 日志核验、log content OK、10 个 pixel 组全 PASS、11 分片 rc=0、install-boot stepA/B/C GREEN）；交付 ISO 内嵌载荷与门禁 boot 载荷 sha256 完全一致（`verify_iso_payload.py` = MATCH）；#243 压测 b44（即交付载荷）6/6 轮 no-crash、无 CRASH/PANIC/守卫标记；E 项 4 PASS / 2 部分；审美两轮均 PASS-WITH-MINOR，P1-2 已闭合、P1-1 大部分闭合（残留 1 处源码级 P1）。

附带遗留（不阻塞本轮交付）：1 次 b43 VK 守卫自切换误报；1 处残留审美 P1（菜单右栏 root / 关机标签硬编码 bold）；E1/E10 部分通过（像素证据受帧缓冲限制，非功能报错）；7 项 P2 未改；上一轮 TLS 信任锚 / 若干汉化 / 持久盘复测等旧遗留本轮未见进展。

---

## 1. 逐域判据表

| 域 | 判据 | 证据 | 判定 |
|---|---|---|---|
| 门禁 g18 | SUMMARY：booted payload sha256 = `6598c9d1…`；logs verified 21/21；log content OK；pixel groups all PASS；RESULT=GREEN | `artifacts/gate/g18/SUMMARY.txt` | **PASS** |
| 门禁 g18 | 11 个分片 `rc=0`：ce / pixel-a / pixel-b / pixel-c / e3-vprobe / small1 / stack1 / stack2 / audio-net / anim-login / install-boot | `artifacts/gate/g18/runner.log`、各 `shard-*.log` | **PASS** |
| 门禁 g18 | install-boot stepA（向导 lang→disk→confirm、install-seed/stage1/stage2/kernel ok）/ stepB（已装盘冷启 desktop-up）/ stepC（accent `#f85149` 持久化）全 PASS，`RESULT = GREEN`、`install-boot = GREEN` | `artifacts/gate/g18/install-boot/install-boot.log`、`shard-install-boot.log` | **PASS** |
| 门禁 g18 | 构建日志一致性：`g18/build.log` 与 `review/v291/build-b44-aes.log` 字节级相同（sha256 `f25fe0a4…`）；构建产物 `catos.iso` 12,847,104 B | `artifacts/gate/g18/build.log`、`artifacts/review/v291/build-b44-aes.log` | **PASS** |
| 门禁 g18 | logcheck 自检 5/5 OK；pixel 10 组（dark / dots / dots-hc / dots-term / tbar-keys / dlg / corner / st-grow / im-grow / br-grow）全部 RESULT=PASS | `logcheck-selftest.log`、`pixel.log` | **PASS** |
| #243 压测 | b44（交付载荷）6 轮 `result.json`：`crashed=false valid=true reason=done`，frames = 5821 / 5881 / 5881 / 5851 / 5881 / 5881 | 6 个 `artifacts/pf-repro-20261221-225254|231050|20261222-001904|002243/run-0x/result.json` | **PASS** |
| #243 压测 | 6 份 `serial.log` 无 CRASH / PANIC / TRIPLE / PF:KS / BLINK-BAD / ARM-SW / CSW:BADRA / BAD-BE 标记（计数均为 0） | 同上各 `serial.log` | **PASS** |
| #243 压测 | 已知瑕疵：b43 VK 守卫自切换误报 1 次（详见 §2.1）；守卫回滚后该轮跑完 5881 帧，非崩溃 | `pf-repro-20261221-225254/run-03/serial.log:7738` | **NOTES（已记录）** |
| #243 压测 | 历史对照：无探针 clean 2 轮 6001 / 6031 帧；b43 2 轮 5791×2；无探针构建累计 10 轮连续 no-crash | `review/v291/pf-repro-clean1.log`、`pf-repro-clean2.log`、`pf-repro-b43.log` | **PASS（对照成立）** |
| E 项 | E3 断电重演 PASS（三冷启串口链 + 宿主 FAT 回读）；E9 开机动画 6 轮 ×84 帧 PASS；E8 向导 2× 大字号三步实拍 PASS；E2 字号边界/夹紧 PASS | `review/v291/e-closure-r2.md`、`review/v291/e-r2/` | **PASS（4 项）** |
| E 项 | E1 图标/字号切档：部分通过（字号写入/回读通过；图标运行时重建、字号像素前后对比帧未取到）；E10 caret 相位：部分通过（卡片+caret 渲染通过；亮/灭交替像素帧未采到）。两处均卡在探针上下文帧缓冲不实时刷新，**非被测功能报错** | `e-closure-r2.md` §E1/E10 | **PARTIAL（2 项）** |
| 审美 | r1：PASS-WITH-MINOR，2 个 P1（P1-1 上游伪粗位图字残缺；P1-2 卡片描述对比度 fresh 1.44 / classic 2.06） | `review/v291/aesthetic-review-v292-r1.md` | **PASS-WITH-MINOR** |
| 审美 | r2：PASS-WITH-MINOR；P1-2 闭合（fresh 4.60 / classic 5.11 / upstream 7.56，均达 AA）；P1-1 大部分闭合（时钟 `00:32:04` 逐位可辨、终端/记事本标题条不再伪粗）；**残留 1 处源码级 P1**（详见 §2.2） | `review/v291/aesthetic-review-v292-r2.md` | **PASS-WITH-MINOR（残留 P1）** |
| 载荷一致性 | 交付 ISO sha256 `f98405ff…`，12,847,104 B；`kernel.bin` sha256 `6598c9d1…`；`verify_iso_payload.py`：`ISO_BLOB_SHA256=6598c9d1… OFFSET=10725376 SIZE=2080520 RESULT=MATCH`（rc=0）；与门禁 SUMMARY boot 载荷一致 | `artifacts/delivery/catos-v2.91.3.iso`、`kernel_v25/build/kernel.bin`、`tools/verify_iso_payload.py`、`g18/sha.txt` | **PASS（MATCH）** |
| 源码改动 | 工作树未提交改动与任务口径一致，共 6 个文件（+25 / -67）：`task.c`（删 b41/b35 探针与 `task_stack_watch`；加 b43 VK 守卫）、`intr.c`（删 4 处 `task_stack_watch` 调用）、`settings.c`（描述行 ROLE_LINE→ROLE_MUTED）、`tokens.c`（`.bold_title=1→0`）、`tokens.h` + `paint.c`（新增 ROLE_MUTED）；`kernel_v25/` 内已无 `task_stack_watch` 残留引用 | `git diff kernel_v25/`、`grep -rn task_stack_watch kernel_v25/` | **PASS（改动核对一致）** |

### 1.1 门禁口径补充说明

- **install-boot 在 SUMMARY 记 `NOT_RUN`**：这是第 15 门的既有展示口径（默认不计入 21/21，连续两轮稳定绿后再议并入）；独立 `install-boot/install-boot.log` 实测 stepA/B/C 全 PASS、`RESULT = GREEN`，`.ok-install-boot` 标记存在。
- **runner.log 末尾曾出现一次 `RED: missing:build / finalize rc=1`**：01:12:57 首次 finalize 时 `build.log` 尚未落盘；01:16 构建完成后 SUMMARY 重新生成，结论为 GREEN。该 RED 为构建时序导致的临时状态，非门禁失败。
- **logcheck 自检**：5/5 样本判定正确（含 mid-FAIL、all-PASS、pixel 绿但 drag FAIL、缺 pixel.log、stack SUMMARY=ERROR 五个回归样本）。

---

## 2. 已知遗留与风险清单

### 2.1 b43 VK 守卫自切换误报（已知瑕疵，已记录）

- **现象**：`pf-repro-20261221-225254/run-03/serial.log` 第 7738 行唯一 1 次：
  `VK:BAD next=00000000  prev=00000000  nk=0128cecc  ra=00000001  st=00000002  rf=00000000  cur=00000000`
- **定性**：`prev == next == tasks[0]` 自切换路径上，ksp 槽是被自身栈改写的旧帧槽，守卫据此误判；**非崩溃**。守卫回滚（`next->state=T_READY`、`prev` 恢复 running 并 return）后该轮继续跑完 5881 帧，`result.json` 仍 `crashed=false valid=true`。
- **下轮建议**：`if (next == prev) 跳过 VK 校验`；其余路径（`ra` 不在 `[0x01000000, 0x011f0000)` 代码段区间）维持留证 + 拒绝切换。

### 2.2 残留审美 P1（下一轮修复）

- **位置**：`kernel_v25/src/gui/chrome.c:2624`（菜单右栏 `root` 标签）与 `chrome.c:2667`（右栏底部「关机」标签）。
- **现象**：两处均在令牌之外**硬编码** `font_bold = 1`，绕过 `tok_upstream .bold_title=0` 的回退；伪粗 8×8 源模右移 1px 叠加 + 行复制撑 16 行，ASCII `root` / 「关机」膨胀粘连，实机帧中糊成白横条（证据 `review/v291/audit-crops-r2/up-avatar.png`、`up-shutdown.png`）。
- **下轮建议**：改走 `gui_active_style()->bold_title` 闸门，与 `titlebar.c:459`、`term.c:448` 同写法；改后复拍菜单帧确认两标签可读。

### 2.3 E1 / E10 部分通过（非功能报错）

- **E1**：字号三档写入 + 串口回读通过；图标尺寸运行时重建路径本轮未触发，字号前后对比帧未采到（探针窗口在 screendump 前已回到文本态）。
- **E10**：登录卡片与字段 caret 渲染链路通过；全局相位亮/灭交替的像素证据未采到（hold 驻留期 gfx24 帧缓冲未随相位翻转刷新，screendump 反复读到同一静态帧）；检测器按经典主题强调色 `#F85149` 匹配，实测登录卡片落蓝调主题（强调色 `#4C8DFF`）。
- **后续**：在能实时回读 gfx24 帧缓冲的探针上下文补测；E10 检测器改按实测主题强调色匹配。

### 2.4 P2 未改项（r1 七项，r2 复核均未动）

| 编号 | 事项 | 现状 |
|---|---|---|
| P2-1 | 非 classic 主题下「明暗模式 / 强调色」控件未置灰，仍呈可操作态 | 未改（`settings.c:926-935`） |
| P2-2 | 菜单首列 16×16 位图图标 1x 缩小后轮廓含糊 | 未改（`icons.c:18-119`、`chrome.c:2411-2413`） |
| P2-3 | 强调色板仍是经典三蓝一红，与 fresh/upstream 色板不协调 | 未改（`settings.c:330-332`） |
| P2-4 | 状态栏中英混排 / 文件名与 intro 行裁切（既有问题） | 未改 |
| P2-5 | upstream 向日葵头像像素粗糙 | 未改（`chrome.c:2442-2459`） |
| P2-6 | 标题 / 正文字号层级偏弱 | 未改（`settings.c:910-913`） |
| P2-7 | 桌面空态与壁纸样例不足 | 未改（探针环境桌面为空目录） |

> **v2.92.3 处置回写（2026-12-22）**：P2-1/P2-2/P2-3/P2-4/P2-5 已修并附三主题实拍与像素证据（`artifacts/review/v2923/REPORT.md` §4、`artifacts/review/v2923/ui/`）；P2-6（标题/正文字号层级）与 P2-7（桌面空态与壁纸样例）明确不改，理由见同报告 §4（伪粗回退风险/像素基线约束、v2.83 需求 7 禁空态提示且三主题壁纸已具备）。

### 2.5 上一轮独立验收未闭合项 · 本轮进展比对

| 上轮编号 | 事项 | 本轮进展 |
|---|---|---|
| R-1 / #243 | b33 6/6 CRASH，同签名 #PF，根因未闭环 | **有实质进展**：交付载荷摘除热路径无条件诊断探针（b40/b35/b41），b44 压测 6/6 no-crash；b43 / clean 另 4 轮 no-crash；b43 VK 守卫兜底。根因未形式化闭合，但触发源已移除；残留 1 次守卫误报（§2.1） |
| R-2 | `tls.c:10` 头注释与现行链/主机名校验代码不符 | **未见进展**（本轮 diff 未触及 tls.c） |
| R-3 | 无内置根 CA / 信任锚，链路信任不完整 | **未见进展** |
| R-4 | HTTP 偶发 `rc=-5`（slirp 收包超时），重试恢复 | 观察项，**未变** |
| R-5 | filemgr 一处未汉化硬编码英文 | **未见进展** |
| R-7 | 只读/夹具会话下配置写失败 `stage=not-ready`，产品盘持久化待复测 | **未见进展** |
| R-8 | 门禁载荷与实测载荷口径不一致（g10 旧载荷 vs b33 载荷） | **本轮闭合**：g18 boot 载荷 sha256 = 交付 ISO 内嵌载荷 `6598c9d1…`，`verify_iso_payload.py` MATCH |
| R-9 | ES1371 / VMware 真机声卡路径未验（QEMU 无 ES1371 模型） | **未见进展** |
| R-10 | bootscan 启动菜单纯英文 VGA ASCII，未接中文 | **未见进展** |
| R-11 | `PF:MC2` 入口观测探针在网络/GUI 会话持续刷屏 | **已处理**：探针现置于 `#ifdef CATOS_PF_MC2_TRACE`（`render.c:1722-1730`），编译开关默认关闭 |
| E3 | 断电重演缺实测证据 | **本轮闭合**：e-r2 三冷启 + 宿主回读 PASS |
| E8 | 向导大字号长句未逐串复核 | **本轮闭合**：e-r2 三步实拍逐串 PASS |
| E1 / E10 | 图标字号切档、caret 相位缺独立实测 | **仍部分通过**（§2.3） |

### 2.6 其他记录事项

- `CATOS_VERSION` 仍为 `2.91.1`（`kernel_v25/include/catos_version.h:10`），按既有口径未获批准不改。
- 工作树 DIRTY（SUMMARY 记 71 个未提交条目）：6 个 `kernel_v25/` 源码改动 + 本轮评审/测试证据产物；本轮未做任何提交或推送。
- E9 压测基于旧 ISO `catos-v2.91.2.iso`（内嵌 BLOB `fc0ac3f5…`）；E3/E8/E10/E1/E2 在新候选载荷上跑通。

---

## 3. 证据路径索引

### 3.1 门禁 g18

- 汇总：`artifacts/gate/g18/SUMMARY.txt`
- 分片调度：`artifacts/gate/g18/runner.log`
- 分片日志：`artifacts/gate/g18/shard-{ce,pixel-a,pixel-b,pixel-c,e3-vprobe,small1,stack1,stack2,audio-net,anim-login,install-boot}.log`
- install-boot：`artifacts/gate/g18/install-boot/install-boot.log`（+ `stepA-install.log` / `stepB-disk.log` / `stepC-reboot.log`、`disk.img` / `readback-disk.img`、`frames/`）
- 构建日志：`artifacts/gate/g18/build.log`（= `artifacts/review/v291/build-b44-aes.log`）
- 载荷哈希：`artifacts/gate/g18/sha.txt`
- 像素组：`artifacts/gate/g18/pixel.log`；logcheck 自检：`artifacts/gate/g18/logcheck-selftest.log`

### 3.2 #243 压测（b44 = 交付载荷）

| 轮次 | 证据目录 | frames |
|---|---|---|
| 225254/run-01 | `artifacts/pf-repro-20261221-225254/run-01/` | 5821 |
| 225254/run-02 | `artifacts/pf-repro-20261221-225254/run-02/` | 5881 |
| 225254/run-03（VK:BAD 误报） | `artifacts/pf-repro-20261221-225254/run-03/` | 5881 |
| 231050/run-01 | `artifacts/pf-repro-20261221-231050/run-01/` | 5851 |
| 001904/run-01 | `artifacts/pf-repro-20261222-001904/run-01/` | 5881 |
| 002243/run-01 | `artifacts/pf-repro-20261222-002243/run-01/` | 5881 |

- 历史对照日志：`artifacts/review/v291/pf-repro-clean1.log`（6001）、`pf-repro-clean2.log`（6031）、`pf-repro-b43.log`（5791×2）、`pf-repro-b44.log`
- 探针脚本：`tests/v292_e9_anim_stress.py` 等；压测驱动：`tests/pf_repro_mouse.py`（terminal / hscan / step 24 / interval 0.25s / duration 30s）

### 3.3 E 项闭环

- 报告：`artifacts/review/v291/e-closure-r2.md`
- 证据目录：`artifacts/review/v291/e-r2/`（E3 三冷启 serial + readback；E8 三步 PNG + wizard serial；E9 压测 serial + report；E1/E2 prefs serial + 三档 PNG + report；E10 六帧 PNG + caret serial + report）
- 探针：`tests/v292_e3_powercycle.py`、`tests/v292_e8_wizard.py`、`tests/v292_e10_caret.py`、`tests/v292_e1e2_prefs.py`、`tests/v292_e9_anim_stress.py`

### 3.4 审美复审

- r1：`artifacts/review/v291/aesthetic-review-v292-r1.md`（裁剪 `artifacts/review/v291/audit-crops/`）
- r2：`artifacts/review/v291/aesthetic-review-v292-r2.md`（裁剪 `artifacts/review/v291/audit-crops-r2/`）
- 实机帧：`artifacts/skin-292-r4/`（8 场景）；r1 帧：`artifacts/skin-292-r2/`、`skin-292-r3/`、`skin-292-click/`
- 残留 P1 源码定位：`kernel_v25/src/gui/chrome.c:2624`、`chrome.c:2667`

### 3.5 载荷与索引

- 交付 ISO：`artifacts/delivery/catos-v2.91.3.iso`（12,847,104 B，sha256 `f98405ffb25fb6b999922c3b307d7875303d30d4267bb1e5937a55f285056222`）
- 内嵌 kernel.bin：`kernel_v25/build/kernel.bin`（sha256 `6598c9d1cbe13513e84a90027176d9b0810ea04655ec88ce125b1c8583e6e7b3`）
- 校验脚本：`tools/verify_iso_payload.py`（`ISO_BLOB_OFFSET=10725376 SIZE=2080520 RESULT=MATCH`）
- 交付索引：`artifacts/delivery/INDEX.md`（v2.91.3 条目）
- 上一轮独立验收：`artifacts/review/v291/independent-acceptance.md`

---

## 4. 终审签署

- 门禁：GREEN（21/21 日志、10 pixel 组、11 分片、install-boot GREEN）
- #243：6/6 no-crash，无崩溃标记；1 次 VK 误报已记录
- E 项：4 PASS / 2 部分
- 审美：两轮 PASS-WITH-MINOR；P1-2 闭合，P1-1 残留 1 处源码级 P1
- 载荷一致性：MATCH

**结论：ACCEPT-WITH-NOTES** —— 候选可交付；遗留项按 §2 清单进入下一轮迭代。
