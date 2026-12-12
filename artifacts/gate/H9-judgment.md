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
