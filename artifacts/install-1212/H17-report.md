# H17 报告（2026-12-13）

基线 `a76a71a` 续接。本轮主题：收 dots-hc 焦点黄底根因，复测玻璃口径，收口剩余红门。

## 1. dots-hc 根因定位与修复（产品缺陷，已落地）

### 打点结论（H16 临时打点，本轮已从 paint.c 删除）
`HC:bar id=2 kind=2(ROW) parent=1 role_bg=5(ACCENT) bg=ffff00 tok_bar=202020`
标题条行 `role_bg` 应为 `ROLE_BAR(4)`，被改成 `ROLE_ACCENT(5)`。

### 根因链
- `registry.c:reg_title_accent()`（P1-3 焦点指示）：聚焦时把实例根下第一个
  `role_bg==ROLE_BAR` 的直接子块换成 `ROLE_ACCENT`，失焦换回 `ROLE_BAR`。
- 普通主题 accent=蓝，聚焦标题条蓝；HC 主题 accent=黄，聚焦标题条整条铺黄，
  盖住空心描边圆点内芯。
- 调用点：`registry.c:237` 失焦换回、`:238` 聚焦置 accent。

### 修复（`kernel_v25/src/gui/registry.c`）
- `reg_title_accent()` 开头加 HC 守卫：`gui_active_token()==TOK_HIGH_CONTRAST`
  直接 return，标题条保持 bar 底色，不做 accent 焦点填充。
- `#include "gui/tokens.h"`。
- `paint.c` H16 临时 `HC:bar` 打点整块删除，恢复原状；`tok` 变量仍被
  `tok->border` 使用，未产生未用告警。

### 复验（dots-hc，端口 4712）
- 改前（H16）：三圆心 `(255,255,0)` 黄底。
- 改后：三圆心 `px=(32,32,32)` = `tok_hc.bar=0x202020`，**黄底已消除**，
  标题条恢复深灰，三圆点呈白色描边 □ ◇ ○。
- 结果：`RESULT=FAIL 0/1`，仍未过。剩余偏差（非黄底）：
  - 判据 base 取样点 `(654,80)` 实测 `(16,16,16)`=panel `0x101010`，而圆心
    `(32,32,32)`=bar `0x202020`；bar 右缘比断言 `bar=(144,68,512,24)` 窄
    约 2–4px，base 采样落进面板。
  - 形状外角断言：square `(c-5,c-5)` 应在形外/孔内；diamond/circle 外角
    "应为底（现为墨）"，环厚/半径几何与断言采样点存在细微偏差。
- 结论：**焦点黄底根因已修**；剩余 FAIL 是 base 采样点位置 + 环几何像素对齐，
  未动断言、未迁就红灯。下一轮对照 `tests/gui_pixel_assert.py:225-227`
  （centers 604/624/644,80；bar 右缘）核实际标题条宽度与环半径。

## 2. 玻璃四件套定性（沿用 H15/H16，未改参数）
- 采样接通：`c0=0xFFFFFF c1=0xD2D2D3 diff=45`（真实像素，非缺槽 0）。
- 模糊接通：对比边缘 `raw=0x1E1E26 blur=0x7E7E83 diff=96`，blur 落在深底
  30 与邻域白 255 之间。
- 高光 bg 随白/深底翻转。
- **折射位移未单独验证**，不夸大。纯色平填面 raw==blur 属正常，不作 blur 判据。

## 3. 未完成 / 缺口（诚实记录，未写 PASS）

### dark（夹具场景状态，产品不动）
- `gui sample` 帧仍落 Installer 语言选择向导；`capture()` 已先 `reach_text_shell`
  （Esc+Enter 退文本 shell）再 `force_text` 再发命令。向导是 `gui sample` 场景
  本身拉起，不是第①步 surface 吃根窗直画（向导窗本体标题条/列表/Cancel·Next
  正常落屏）。
- 待办：在夹具序列里命令发出后再退一次向导到桌面 idle 再抓帧，判 body `(65,65)`
  与任务栏 `(640,1009)`/`(20,1009)`；本轮预算耗尽未动。

### ce（会话侧夹具，记 MISSING/RED，未重跑 600s 门）
- 产品 `run /bin/X` 已证正常；卡点在 gate 会话进 GUI 自启、退向导后 fs/目录项陈旧。
- 本轮核对 `strip_autostart()`：
  - 它在拷贝盘 ETC 目录里找前缀 `AUTOEXEC` 的目录项；但 kernel 自启目录是
    `/etc/autostart`（shell.c:97/414，8.3 名 AUTOSTART），**目录名对不上**。
  - 进一步核对当前 `kernel_v25/catos_disk.img`：ETC 簇（clus 4）内只有 `.`/`..`，
    既无 AUTOEXEC 也无 AUTOSTART 目录项；自启 gui 行疑似由 ISO initrd 引导期注入，
    不在持久磁盘 ETC 里。
- 待办：核 ISO initrd 种子的自启条目；夹具起手 `cd /` + 强制刷新目录项
  （或核对 strip 是否真删到自启文件）；改完重跑 ce 整门取 `RESULT=PASS` 或写明卡点。
- 本轮未重跑 600s ce 门，**记 MISSING/RED，不算 PASS**。

## 4. 门禁口径（沿用 H15-occl 证据，本轮未重跑全部门）
- 本轮仅复跑 dots-hc（仍红，黄底已消）与普通 dots（预算耗尽被打断，未回读结果）。
- 未复跑：e3 / vprobe / locktest / 9 个 stack 等绿门；H15 复跑全 GREEN 的结论
  不被本轮代码改动影响（HC 守卫只在 HC 令牌下生效，普通主题路径零改动），但
  按铁律未复验项标 NOT RUN，不重复计绿。
- install-boot 第 16 门单列 GREEN（H12 三路径），不计入 15。

## 5. 待入库
- `artifacts/lock-1212/serial-locktest.txt`（H16 locktest 证据，本轮 `git add -f` 入库）。

## 6. 约束遵守
- 只 commit 不 push、未出交付 ISO；QEMU 单实例，跑完已杀；临时 `attack_disk.img` 已删。
- 未改断言迁就红灯；未改全局样式；review.md NOT RUN 项留待窗口够时补齐。
