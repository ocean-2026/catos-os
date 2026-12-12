# H9 复跑判定表（ce + pixel，分支感知改桩后）

时间：2026-12-13 00:30→01:05 ｜ 工作树 `feat/shell-1212b` ｜ payload sha `f55eba8a77f38d617fcaa252902302263f97565ccd2c458ba12b72d4fea58fd7` ｜ ISO sha `d3301912bfa4e732…`
只 commit 未 push；未改 `instwiz` 判据（H2 结论保留：已安装盘不弹向导）；未改产品断言迁就红灯。

## 桩改动（`tests/qemu_driver.py`，host 侧，不进镜像）
`reach_text_shell()` 改成分支感知 + 串口就绪兜底：
1. 串口见 `IB:installed=yes` / `IB:boot-branch=installed-shell` → 不等 `IB:ui-open`、不发 Esc/Enter 取消键，直接等 shell。
2. `IB:boot-branch=wizard-first` → 仅当串口真的出现 `IB:ui-open` 才 Esc→Enter→Enter 取消向导；未自开则不盲发取消键。
3. 就绪判据：屏上提示符 **或** 串口 `shell prompt ready` 任一即视为 shell 可交互（gfx24 后端不镜像 0xB8000，屏上提示符要等 `force_text` 切文本后端才可读，鸡生蛋问题用串口打点兜底）。

## 逐门结论

### ce（证据 `artifacts/gate/H9-ce-0035/ce.log`、`ce-j8/`）
| 攻击 | 判定 | 一句结论 | 证据 |
|---|---|---|---|
| A11 pipe-abuse | **C5（其他：夹具/CE 装载失败，非探针退向导、非 surface/clip 回归）** | 探针已退到 shell：提示符落屏、`faultinfo` 跑通、shell 仍应答；攻击 CE `run /bin/ATKPIPE.CE` 被 loader 拒 `cannot load (err -2)`，无 ATK-DONE/任务死亡横幅。`atk_pipe.ce` 在 `kernel_v25/extapp/bin/` 存在，但注入后 /bin 取不到，属夹具注入落点/CE 装载问题，下轮核对 `inject_any.py` 与 FAT /bin 目录项。 | `ce-j8/A11-pipe-abuse.txt`（run: cannot load '/bin/ATKPIPE.CE' err -2；faultinfo no fault recorded）、`ce-j8/A11-serial.txt` 末 `[CE] spawn fail=-2 /bin/ATKPIPE.CE` |
| A16 bad headers | **未回判定行（其他：坏头拒绝路径 + 装载 fail=-2；上轮 #PF 本轮未复现）** | 本轮未复现上轮 `#PF` ring0 BSOD；7 个 BAD 头全部 `[CE] spawn fail=-2` 被拒，`A16-ce-loader.txt` 为空，crash_attack 在拒绝后等待超时，ce.log 未回 A16 判定行。上轮 #PF（`eip=2612200c cr2=2612200c`）单次出现，需下轮单跑复核是否为多窗叠加/特定坐标路径。 | `ce-j8/A16-serial.txt` 末 7 行 `spawn fail=-2 /bin/BAD1..7.CE`；上轮 `artifacts/gate/H9-ce-0007/ce-j8/A16-serial.txt`（#PF） |

> ce 门红：A11 C5 + A16 未回判定行。**不是**退向导序列不匹配（A11 已到 shell 并应答）；**不是** H3/H4/T-03 的 surface/clip 回归（CE 装载属文件系统/exec 路径，与 GUI surface 无关）。

### pixel（证据 `artifacts/gate/H9-pixel-0035/pixel.log`，1280×1024）
| 组 | 结果 | 一句结论 | 证据 |
|---|---|---|---|
| dark | **FAIL（渲染残留，非探针序列）** | 探针已到 shell、帧落屏：check1 `(150,70)=58,58,72`、check2 `(200,120)=76,141,255` 已非背景；残留 body 左上 `(65,65)` 与底部任务栏 `(640,1009)`/`(20,1009)` 仍是背景 `(30,30,38)`。较 H5（6 点全背景）改善。归因待定位：窗口 body 区域/任务栏直画路径未落屏，可能 surface/clip 边界问题。 | pixel.log `group=dark` FAIL[0]/[4]/[5] |
| dots | **PASS** | 圆点直径/圆心距/三色落点几何断言通过。 | `group=dots` RESULT=PASS |
| dots-hc | **FAIL（HC 主题样式未生效，非探针序列）** | 探针已到 shell；HC 下三圆点被实心黄填充（中心不空），方/菱/圆外角判定错。较 H5（描边像素=0 全空）改善为已上色；空心描边/形状外角样式未走 HC 分支。 | `group=dots-hc` FAIL[0] |
| dots-term | **PASS** | 终端标题条圆点几何通过。 | `group=dots-term` RESULT=PASS |
| tbar-keys | **PASS** | 标题条按键圆点几何通过。 | `group=tbar-keys` RESULT=PASS |
| dlg | **PASS** | 双面板填充/直角/四角外切/按钮布局 4 项全过。 | `group=dlg` RESULT=PASS |
| corner | **PASS** | 面板+三按钮圆角 r8 四边落色断言通过（首轮挂起，已补跑）。 | `group=corner` RESULT=PASS |
| st-grow | **PASS** | 设置窗 body/侧栏宽/高度自适应通过。 | `group=st-grow` RESULT=PASS |
| im-grow | **PASS** | 图片窗视口/状态行不越界通过。 | `group=im-grow` RESULT=PASS |
| br-grow | **PASS** | 浏览窗视口/状态行底边对齐通过。 | `group=br-grow` RESULT=PASS |

> pixel 门红：dark、dots-hc 两组；探针序列问题已排除（8 组 PASS 均经同一 reach 路径）。剩余两组为渲染/主题残留，留 H10/H12 定位，不在本块顺手改产品。

## 备注
- pixel 首轮 gate 在 `corner` 组挂起被 120s 超时截断，corner/st-grow/im-grow/br-grow 已按同驱动手动补跑，结果并入同一 `pixel.log`。
- ce A11/A16 的 `spawn fail=-2` 需下轮核对：CE 二进制是否被注入到 attack 盘 FAT /bin 根目录、8.3 文件名映射是否与 loader 一致。
- 本块未跑 e3/vprobe/locktest/drag/dedup/kinds/stack×6/link；H10 分片补跑。

---

## 追加：H10 ce `spawn fail=-2` 岔口判定（01:10 看板插队，优先于 pixel/九门/观感）

### errno 语义（file:line）
- **-2 = ENOENT（路径解析/目录项找不到）**，不是 ELF/PE 校验拒：
  - spawn 路径：`kernel_v25/src/task.c:3837-3841` — `if (!path || fs_resolve_file(path, &clus, &size) != 0) { ...; return -2; }`（TRACE 行 `[SPAWN] ret -2 resolve`）。
  - PE 加载路径：`kernel_v25/src/task.c:3366-3367` — `fs_resolve_file(pe_path, ...) != 0` → `pe_ce_err(...,"source file not found"); return -2;`。
- PE/头/段/符号校验拒绝返回 **-5**（`task.c:3370 not a PE32 file`；`:2905/:2923/:2926/:2936/:2937` 段/符号）；读盘错 -4；任务态错 -3。**fail=-2 与“坏头被拒”不是一回事**。

### 判据执行（同一张 gate 准备的攻击盘，手动起机对照）
1. 复现 gate 准备流程：`crash_attack.prepare_disk(A11)` 拷贝 `kernel_v25/catos_disk.img` → `strip_autostart` → 注入 `ATKPIPE.CE`（源 `kernel_v25/extapp/bin/atk_pipe.ce`，1912B）。
   - 盘上 FAT `/BIN` 条目实测存在：`ATKPIPE.CE sz=1912 cl=650`，内置 `CC.CE sz=60740 cl=42`（读取脚本与盘见 `artifacts/gate/H10-ce-fork/`）。
2. 手动起机（`artifacts/gate/H10-ce-fork/fork_probe.py`，ISO 同 `bc4e3189…`）：
   - 内置 `run /bin/CC.CE` → **跑通**：打印 cc 用法、`[task 1 'CC' exit(1)]`（用法退出，属正常）。
   - 注入 `run /bin/ATKPIPE.CE` → **跑通**：`STEP 4/5`、`storm ok`、`ATK-DONE`、`[task 1 'ATKPIPE' exit(0)]`。
   - 屏幕记录：`artifacts/gate/H10-ce-fork/fork-screen.txt`；串口：`fork-serial.log`。

### 岔口结论：**(a) 夹具/起机会话侧，非产品 loader/exec/FAT 回归**
- 内置 CE 与注入 CE 在 gate 准备的同一张盘上都能被 `fs_resolve_file` 解析并加载 ⇒ 产品 loader/exec/FAT 路径无回归，**不做 `.23` 对照与 git bisect**（`d72aa49`/`62c07a1`/`403a024`/`0faddf3` 暂不回滚）。
- 注入落点与 8.3 名在镜像侧正确（readback match，目录项 cl=650），**不是**名字被截成 `ATKPIP~1.CE`。
- gate 内 A11 仍 `fail=-2`、手动起机却通过，差异落在 **起机会话**：gate 串口显示 GUI 自启跑了 1471 帧后 `IB:ui-cancel to=shell`（`S8 autostart done 89780ms`），而手动直 shell；下轮核对 ① `strip_autostart` 是否真正摘除 `/ETC/AUTOSTAR`（GUI 仍自启）；② 退向导/退 GUI 后根卷与 cwd 是否仍指向攻击盘而非 cdrom。
- A16 本轮 **OK**（10 个坏头全被拒，`H10-ce-fork/ce.log`）；上轮 `#PF` 本轮未复现。A11 仍 C5，留作夹具/时序项，不在本块改产品。

### H10-2 dots-hc 单组定位（一句话 + 证据，不改 golden）
- 现象：HC 下三圆点被实心黄填充（中心不空）、方/菱/圆外角错。
- 判定：**不是 surface 前后画布尺寸差**。HC 空心分支判据是 `gui_active_style()==gui_token_style(TOK_HIGH_CONTRAST)`（`titlebar.c:146-148` `tbar_hc_lights()`；命中走 `:200-204` 空心描边环，未命中走 `:206` 实心、且形状恒为圆）。探针 `shot-hc` 在 `chrome.c:7255` 置 `shot_tok=TOK_HIGH_CONTRAST`，`:7391` 调 `gui_theme_set(shot_tok)`。
- 疑点：画圆点时活动令牌仍是默认主题——疑似标题栏圆点块在切主题前已创建、或干净窗持久 buf 沿用旧主题配色（与 T-03 干净窗复用 buf 同源）；留 H12 主题切换/重画复核，本块不改产品、不改 golden。

---

## 追加：H10 九门分片结果（同一 `--out` `artifacts/gate/H10-out/`，payload `1b4ed5f6…`）

| 门 | 结果 | 一句结论 | 证据 |
|---|---|---|---|
| drag | GREEN | 拖拽 deny/drag 2/2 PASS，budget_ok=0（无分配失败）。 | `drag.log` SUMMARY 2/2 PASS |
| dedup | GREEN | 任务栏去重 PASS。 | `dedup.log` RESULT=PASS |
| kinds | GREEN | 图标种类 n=7 新 schema PASS。 | `kinds.log` RESULT=PASS |
| stack-stack | GREEN | STACK_BUTTON 层叠组 GREEN。 | `stack-stack.log` SUMMARY |
| stack-region | GREEN | REGION_CLOSE 区域组 GREEN。 | `stack-region.log` SUMMARY |
| stack-flip | GREEN | RAISE_FLIP 翻转组 GREEN。 | `stack-flip.log` SUMMARY |
| stack-ztwo | GREEN | ZORDER_TERM 双终端叠序 GREEN（t1 z>t0，later on top）。 | `stack-ztwo.log` SUMMARY |
| stack-window | GREEN | WINDOW_INK 窗口墨色 GREEN。 | `stack-window.log` SUMMARY |
| stack-menu | **RED** | MENU_SEL_ROW 「行序 first above last」失败：first `(16,451,56,28)` y=451 在 last `(127,328,252,24)` y=328 之下。系 H7 两栏菜单（左窄栏 + 右主列）把行分到两栏，探针仍按单列 y 序断言；非 surface/clip 回归。断言口径需随两栏更新，不在本块改断言迁就。 | `stack-menu.log` FAIL :: row order first above last |
| link | GREEN | strict layout OK，`_bss_end=0x01a2dca8`，BSS 未增。 | `link.log` |

- finalize：**logs verified = 10/15**；缺 `ce e3 vprobe locktest pixel`（分片未在本 out，H13 收口并入）；`install-boot = NOT_RUN`。
- 已评 10 门中 9 GREEN、1 RED（stack-menu，H7 两栏结构所致）。
