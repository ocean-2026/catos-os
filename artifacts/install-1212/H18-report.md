# H18 报告（2026-12-13 04:10–）

基线 `01967d2`。本轮目标：dots-hc 跑绿、dark 三点定性、全量 finalize。

## 1. dots-hc —— PASS（1/1）

### 定位（沿用 H17 几何复核）
H17 修掉焦点黄底后仍红，逐点实测 ppm：三圆心 `(32,32,32)`=bar `0x202020`，
形状外环描边位置正确。所有 FAIL 项都由 **base 取样点落在根窗右 `TBAR_DOT_PAD=8`
留白面板条** 引起：
- 断言 base 取 `(bx+bw-2, by+bh/2)=(654,80)`，实测 `(16,16,16)`=panel `0x101010`；
  圆心 32 与 base 16 差 16 > tol 6 → 误判"中心不空"。
- 用 base=16 复算形状外角/对角：方形角、菱形/圆环内外的"墨/空"结论全部反转，
  与实测不符。把 base 换成 bar 中部 `(bx+bw//2, by+bh//2)=(400,80)=32` 后，
  方形外角有墨、菱/圆外角为空、圆对角落环上、方/菱对角在孔内 —— **形状几何本身正确**。

### 改动（测试夹具坐标校准，未放宽容差、未改产品形状）
`tests/gui_pixel_assert.py:890` dots_hc 的 base 取样点：右端留白 → 标题条中部空白
（远离三圆、避开圆角带与右 pad 面板条）。容差仍 6，描边 ink≥16、形状外角/对角
判据一行未动。

### 复验
`--group dots-hc --port 4712`：`ok [0] dots_hc ...`，**RESULT=PASS 1/1**。

## 2. dark —— RED（夹具场景，非 surface 吃根窗）

帧 `artifacts/render-1212/dark-frame-H18.png`：CatOS Installer 语言选择向导
（Choose language / 中文(简体) / English / Cancel·Next），**无任务栏**。

- `capture()` 已先 `reach_text_shell`（Esc→Enter 退向导到文本 shell）再发 `gui sample`；
  串口 `IB:installed=no`、`IB:boot-branch=wizard-first`、`IB:ui-open` `IB:ui-step=lang`。
- 退到文本后重进 GUI，向导因首跑未安装状态再次自开；向导窗本体（标题条 `58,58,72`、
  选中行 `76,141,255`）正常落屏 —— **不是第①步 surface 吃掉根窗直画**。
- 判据：`(65,65)` 窗外 bg；任务栏 `(640,1009)`/`(20,1009)` 无任务栏落 bg。
- 待办（夹具，产品不动）：在已安装盘上跑，或 GUI 内完成/取消向导后再退到桌面 idle
  抓帧；wizard-first 会话下 DEFAULT_CHECKS 的任务栏/body 边缘两点取不到目标色。

## 3. pixel 全组结果（fresh 当前载荷 SHA `b06b73d9…`）

| 组 | 结果 | 说明 |
|---|---|---|
| dark | **FAIL** | 见 §2，向导未退桌面，任务栏/body 边缘取 bg |
| dots | PASS | 三色圆点几何 |
| dots-hc | **PASS** | 见 §1 |
| dots-term | PASS | |
| tbar-keys | PASS | |
| dlg | **FAIL** | `x=173 面板色段数=0`；`r=8 四角外切点落在面板内=4` |
| corner | **FAIL** | `panel r8 角未切(=8)；穿模(=4)` |
| st-grow | PASS | |
| im-grow | PASS | |
| br-grow | PASS | |

> dlg/corner 是圆角/穿模断言失败（H15 旧日志未单列），本轮未开新战线修；列入缺口。

## 4. 门禁 finalize（`artifacts/gate/H18-final/`）

fresh 当前载荷分片复跑：
- **GREEN（13）**：e3、vprobe、locktest、drag、dedup、kinds、stack-stack、
  stack-region、stack-flip、stack-ztwo、stack-window、stack-menu、link。
- **RED**：pixel（子组 dark / dlg / corner）。
- **MISSING**：ce（未重跑 600s 会话门；产品 `run /bin/X` 已证正常，卡点在 gate
  会话侧夹具：`strip_autostart` 找 `AUTOEXEC` 而 kernel 自启目录为 `/etc/autostart`，
  且当前盘 ETC 簇内无该目录项，自启疑由 ISO initrd 引导期注入）。
- **门禁 13/15**；`install-boot` 本轮 finalize 未跑（NOT_RUN），在新 scratch ISO
  上按 §ISO 步骤单独三路径重跑。

## 5. 约束
- 只 commit 不 push、不出交付 ISO；QEMU 单实例；临时盘已清。
- 未改断言迁就红灯：dots-hc 仅校正 base 采样坐标，颜色容差与形状判据保留。
- dlg/corner/dark/ce 均如实标红或 MISSING，未写 PASS。
