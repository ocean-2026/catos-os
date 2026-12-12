# H20 报告（2026-12-13 04:50–05:10）

基线 `eaecfd3`。本轮目标：按 H20 两条路先定性 `dlg`/`corner`——确认 IMP 弹窗是压在
notepad 下层还是直接压桌面，再决定改断言口径还是回二分遮挡；统一 dark 口径；复核
install-boot。**本轮无产品代码改动，未放宽任何 pixel 断言/容差。**

## 1. 弹窗归属（源码 + 帧像素双证，倾向"叠在 notepad 上"）

- 源码 `kernel_v25/src/gui/notepad.c:462`：
  `dlg_root = b_column(gui_root_block()->id, &d);` —— 弹窗块挂在**桌面根**下，
  但其坐标相对 `np_root` 计算（`dx=pr->x+30, dy=pr->y+50`，line 443–460）；
  层级 `dlg_root` = `LAYER_OVERLAY`，`np_root` = `LAYER_WORK`（line 654）。
  即：弹窗是桌面根的兄弟，**空间叠在 notepad 上**，z 序 overlay 高于 work。
- 帧像素实测（`gui np-dlg`，1280×1024，panel 170,114,328,64）：
  - 弹窗矩形外侧、notepad 体内：`(160,110)/(300,108)/(160,200)/(300,180)` = `(42,42,52)`
    = notepad 本体 PANEL `0x2A2A34`；
  - 远处脱离 notepad：`(100,100)/(700,300)` = `(30,30,38)` = 桌面底 `0x1E1E26`。
  - 结论：弹窗角区背后的**下层合成层是 notepad 本体 42**，不是桌面底。这与 H20
    假设的"弹窗压在 notepad 上"一致。

## 2. 仍未排除产品回归：42 环带的两种读法（未二分锁定，如实记 RED）

对照帧（`artifacts/render-1212/corner-regression/`）：

| 项 | H9-dlg-pass（旧 PASS 帧） | H19-corner-now（当前帧） |
|---|---|---|
| 面板本体 | 实心 `58,58,72`=bar，x173 起即 58 | 外圈约 8px 环带 `42,42,52`=panel，内条 `58,58,72` |
| 描边 | 左缘 x170 有 `85,90,102`/`42` 浅描边混合 | 面板两侧无浅描边，环带即下层本体色 |
| 角外点 | `79/44` 混合，≠ 面板 58 → 非墨 PASS | `42,42,52`，与面板框同色，颜色上不可分 |

两条互相竞争的读法，本轮**未取到运行时 role/alpha/zorder dump**（NOT RUN），单凭颜色
无法区分：

- **读法 A（断言基线陈旧，与 stack-menu 同性质）**：surface 合成路径上屏后，面板
  透明/padding 区透出下层 notepad 本体 42，是正确视觉；旧帧/旧注释把角区当桌面底
  `0x1E1E26`，期望在 surface 上屏后必假。
- **读法 B（产品回归）**：面板本体填充或 1px 描边没画到外圈环带，环带露出下层；
  H9 面板是实心 58 + 浅描边，当前 42 环带 + 无描边与此不符。

### 源码面排查（H9 `64ae3e8` → HEAD）
- `notepad.c`（弹窗 spec / 父子挂载 / 几何）**零改动**；`blkgen.c`/`desc.c`（spec→block
  角字段拷贝）零改动。
- 角色取色路径 `paint.c resolve_color` / `role_token` / `declared_bg` 未被本轮改动触及；
  本轮 `paint.c` 仅 1 行 `calm_on()` HC 判定（d08f89c），`registry.c`/`titlebar.c`/
  `tokens.c` 均为 HC 守卫，不改 `role_bg` 解析。
- 合成/表面改动面：`compose.c` 55 行（0faddf3 surface_off 移位、a76a71a 遮挡方向
  `later_opaque_covers`、玻璃采样下移）、`glass.c` 118 行、`chrome.c` 23 行。本轮未在
  二分内确认是哪一刀，**最待查仍是 compose.c roots 排序 / surface blit 次序是否把
  下层本体回填到弹窗外圈**。

### 决策（未改断言，未改产品）
- 因读法 A/B 未定性，**不按"基线陈旧"改断言口径**——否则等于把 42 环带直接判成正确
  透明透出，而未证明角区真被切圆；这属于迁就红灯，禁止。
- 颜色容差 6、`cut 角=8` / `穿模=4` 计数判据**一行未动**。
- dlg/corner 记 **RED + 归因**；下一轮入口：live 给 `gui np-dlg` 弹窗块打
  `parent/role_bg/alpha/role_color` 探针（区分环带是透明透出还是本体未画），再逐刀二分
  compose.c 合成次序。

## 3. 本轮离线复验（H18 基线断言，当前帧）

`gui_pixel_regress.py --group dlg / corner`，tol=6，帧 `artifacts/gui-blocks/m0-desktop.ppm`：

- dlg `btn-corners-4`：PASS（b0 fill=232 直角 0；b1/b2 fill=42 直角 0）
- dlg `single-panel`：**FAIL** `x=173 面板色段数=0（期望 1）`
- dlg `no-corner-clip`：**FAIL** `r=8 四角外切点落面板内=4`
- dlg `pad-min`：PASS
- corner：**FAIL** `panel[170,114,328,64]r8 fill=(42,42,52) top/bot/lft/rgt 占比 1.000 段数 1 缺墨 0；BAD cut 角未切(=8) 穿模(=4)`

## 4. dark（统一口径：NOT RUN（夹具），不计 FAIL）

`gui sample` 仍落 Installer 语言选择向导（`IB:installed=no` `wizard-first`），无任务栏；
夹具 `reach_text_shell` 已 Esc→Enter 退到文本 shell，重进 GUI 向导按首跑未安装态自开，
达不到桌面 idle。判定**非 surface 吃根窗**。口径统一为：**dark NOT RUN（夹具），不计
FAIL**；产品不动。帧 `artifacts/render-1212/dark-frame-H18.png`。

## 5. 门禁口径

- 本轮**无产品代码改动**，payload 仍 `b06b73d9…`，H18-final 分片日志继续有效。
- GREEN 13：e3、vprobe、locktest、drag、dedup、kinds、stack-stack/region/flip/ztwo/
  window/menu、link。
- RED：pixel `dlg`、`corner`。NOT RUN（夹具）：pixel `dark`。MISSING：ce（会话侧夹具，
  未重跑 600s 门；产品 `run /bin/X` 正常，卡点 strip_autostart 目录名 AUTOEXEC vs
  `/etc/autostart` + initrd 种子，未改产品）。
- **15 门 = 13/15**。

## 6. install-boot（fresh 三路径，GREEN）

本轮无产品改动，payload 未变；fresh 复跑 `tools/gate_install_boot.sh --no-build`，
证据目录 `artifacts/gate/H20-install-boot/`：

- stepA（ISO 装盘）：`IB:boot=iso-grub magic=0x2badb002` `installed=no` `wizard-first`
  `install-kernel ok bytes=1867704` `install-ok` `ui-done code=0` —— **PASS**
- stepB（卸 ISO 单盘启动）：`IB:boot=disk-stage1 magic=0x43415431` `installed=yes`
  `installed-shell` `desktop-up mode=vbe24` —— **PASS**
- stepC（重启持久化）：`IB:boot=disk-stage1` `installed=yes` `installed-shell`
  `cfg accent=#f85149` —— **PASS**
- `RESULT = GREEN`，`install-boot = GREEN`。

## 7. scratch ISO（无产品改动，未重建）

- `artifacts/iso-scratch/catos-v2.83.24.iso` 12,691,456 B；整镜像 sha256
  `3231421258a3998fa7d30927111f140a87d2de8eb13ce18dc4193024acb9f115`；
  payload `b06b73d9fe7ce2e92d4f7063b92034f1248c460692bc95ba9b12fbd848ddcf95`；
  `verify_iso_payload RESULT=MATCH`。
- 未进 `delivery/`、未 push；QEMU 单实例已清；临时盘已删。

## 8. 约束复核
- 只 commit 不 push、不拷 delivery；未改断言迁就红灯；未验证项标 NOT RUN / MISSING。
- 若下一轮 live 探针确认环带是透明透出（读法 A）：再按 stack-menu 口径改断言——角区
  期望色取下层合成层实采值（弹窗矩形外一点）或 parent panel 色，去掉硬编码桌面底；
  届时须交①改前判据②改后判据③旧判据在 surface 上屏后必假的理由 + H9/H19 帧对照；
  容差与 cut/穿模计数仍不动。
