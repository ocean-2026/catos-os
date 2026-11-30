# CatOS 增量复核 · 收口确认（fix `df8591e`）

- 日期：2026-11-30（UTC+8）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`
- 范围：仅对上一轮 BLOCK-1 修复提交 `df8591e` 做收口确认；**不重开全量**。
- 性质：只读静态核对 + 既有成品帧/门禁记录核对；未改源码、未 git 提交/推送、未起 QEMU。
- 前置报告：`artifacts/review/functional-review-incremental.md`（区间 `e213985..e6bedcd`，含 N1–N4 观察项）。

## VERDICT = **PASS**

- BLOCK-1（Images 状态行底边裁切 4px）已消除：算术闭合、成品帧留白恢复、带构建门禁 14/14 GREEN 且 payload/ISO 三方一致。
- 同构窗口（browser / notepad / term / filemgr / settings）根高预算逐项复核：无第二处漏补；仅 settings 存在一处历史既有、低危、不可见的 8px 预算偏差，记为 N5，不阻断交付。
- N1–N4 保持原记录，本轮不要求修复。

---

## 1. BLOCK-1 核销证据

### 1.1 改动核对（`df8591e`，`kernel_v25/src/gui/images.c`）

| 项 | 修复前 | 修复后 |
|---|---|---|
| 根高（`images.c:308`） | `VP_H + 56`（456） | `VP_H + 60`（460） |
| 注释（`images.c:306-307`） | 无预算说明 | 三行注释写明：标题 20 + 视口 VP_H + 状态 16 + 间隙 2×4 + padding 2×8 = VP_H+60 |

diff 中 `kernel_v25/` 仅此一行规格改动（注释随行），无其他源码夹带。

### 1.2 算术复核（VP_H=400，pad_t/b=8，gap=4，`images.c:309-310`）

| 项 | 高度（px） |
|---|---:|
| 根框 460 − 上下 padding 16 = 内容高 ch | 444 |
| 标题条（`images.c:318`） | 20 |
| 视口（`images.c:335`，`req_h=VP_H`） | 400 |
| 状态行（`images.c:345`） | 16 |
| 间隙 2×4 | 8 |
| 子块合计 + 间隙 | **444** |

需求 444 = 内容高 444，**恰好闭合，零溢出**；状态行完整落在根框内，8px 下 padding 恢复。

### 1.3 成品帧核对

- 修复后帧 `artifacts/final-shots-r4/13-images.png`：状态文字 `unsupported format` 位于窗口底边线上方，状态条底边与窗外框之间可见正常留白；对照修复前 `final-shots-r2/13-images.png` 贴底边、无下 padding。裁切现象已消失。

### 1.4 门禁记录（按给定事实引用，未重跑）

- `artifacts/gate/20261130-2232/`：`logs verified = 14/14`，`RESULT = GREEN`（分片跨片同一 `--out` + `--finalize` 三方一致）。
- payload sha256 `22a61bbd39e77652cbad8aa13b70a4ce0b48dd3e6ecc1f5cc873aacfe8ca87af`（`sha.txt` / 各门禁日志首行一致）。
- PE sha256 `4c446328de343ea4ca6dde06dd04144621761ea652164d3bb4a3d67dd63201db`（追溯用）。
- 整镜像 `catos-v2.82.iso` sha256 `818ff02a576f8a81ee5934028663d6b3880cf1f80617eaf052f206046e222a63`；`ISO_BLOB_OFFSET=10725376 SIZE=1655012`，`verify_iso_payload RESULT=MATCH`。

---

## 2. 同构窗口根高预算排查（防同类漏补）

逐窗按"子块高合计 + 间隙 + 上下 padding = 根高"核对当前 HEAD 源码：

| 窗口 | 子块高度 | 间隙 | padding | 根高表达式 | 判定 |
|---|---|---|---|---|---|
| browser | 标题 20 + 工具条 22 + 视口 300 + 状态 16 = 358 | 3×4=12 | 2×8=16 | `BR_VP_H+86`=386（`browser.c:927`） | ✅ 358+12+16=386 闭合 |
| images（修复后） | 标题 20 + 视口 400 + 状态 16 = 436 | 2×4=8 | 2×8=16 | `VP_H+60`=460（`images.c:308`） | ✅ 436+8+16=460 闭合 |
| notepad | 标题 24 + 体块 272 + 状态 16 = 312 | 2×4=8 | 2×4=8 | `24+272+16+NP_PAD*4`=328（`notepad.c:261-263`，NP_PAD=4） | ✅ 312+8+8=328 闭合 |
| term | 标题 24 + 体块 T_BODY_H + 状态 16 | 2×4=8 | 2×4=8 | `T_TITLE_H+T_BODY_H+T_STAT_H+T_PAD*4`（`term.c:396`，T_PAD=4） | ✅ 24+BODY+16+16=BODY+56 闭合 |
| filemgr | 标题 16 + 路径条 16 + 工具行 20 + 列表 FM_BODY_H + 状态 16 | 4×4=16 | 2×8=16 | 显式公式 `16+16+20+FM_BODY_H+16+8*2+4*4`（`filemgr.c:373`） | ✅ 逐项对应，BODY+84 闭合 |
| settings | 标题 24 + body 160 | 1×8=8 | 2×8=16 | `ST_PANEL_H`=200（`settings.c:162`；body 高 `200-24-16`=160，`188-189`） | ⚠️ 见 N5 |

### N5（非阻塞 · 历史既有）：Settings 根高预算差 8px，不可见

- 算术：内容高 ch = 200 − 16 = 184；需求 = 标题 24 + gap 8 + body 160 = 192，**溢出 8px**（body 高公式只减了标题与 padding，未减标题-body 间 gap 8）。
- 影响面：body 内仅"Appearance"行（24）与两个选项行（24+8+24=56）自顶部排列，body 底部为空白面板；被裁的 8px 是 body 底部空白，**不裁切任何可见文字/控件**。帧 `final-shots-r4/15-settings.png` 面板底部留白充足，选项行完整。
- 归因：该规格在 `e213985` 之前即已存在（`git show e213985:.../settings.c:162,188-189` 同值），**非本区间 diff 引入**；本轮 diff 对 settings 仅把关闭钮宽 56→20（横向），未动根高/标题高。
- 建议（低优先）：body 高改为 `ST_PANEL_H - ST_TITLE_H - ST_PAD*3`（152），或根高 +8；与 BLOCK-1 修复同型，留待下一轮。

---

## 3. 观察项留存状态

- N1 `gui_focus_set(0)` 未回退旧根 accent（`registry.c:200-207`）——保持记录，不阻断。
- N2 `b_icon()` 掩码仍为 `& 7`（`desc.c:150`）——保持记录。
- N3 `chrome.c:1235` 注释陈旧——保持记录。
- N4 `icon_glyph_run` 缺坐标下界显式钳制——保持记录。
- N5 Settings 历史 8px 预算偏差——本轮新增登记，非阻断。

## 4. 限制

- 本报告仅覆盖 `df8591e` 一行修复的核销与同构窗口预算排查；前序全量结论以 `functional-review.md` 与 `functional-review-incremental.md` 为准。
- 门禁哈希/绿跑结论按给定记录引用，未重新构建或启动镜像；未修改任何仓库源码，未执行 git 提交/推送。
