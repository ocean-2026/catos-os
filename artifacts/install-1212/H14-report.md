# H14 块（02:40→03:56）探针修对 / 玻璃卡点定位 / dots-hc 定位 / dark 定位

> 口径：只 commit 不 push、不出交付 ISO；未验证项标 NOT RUN/NOT DONE；不改断言迁就红灯。

## ① glwhite 探针修对（探针侧已改，玻璃仍 NOT DONE）

### 探针改动（`chrome.c` / `glass.c` / `gui_int.h`）
- 新增 `glass_probe_target(block_id)` + `glass_probe_target_matched()`：探针按目标窗 **block id** 明确取槽，未命中返回 0，不再拿最近一次捕获窗兜底。
- `gui_probe_glwhite` 在读采样前先 `glass_probe_target(Bid)`，串口打 `GL:tgt id=… w_id=… matched=…`。

### 复测串口（`artifacts/render-1212/glwhite/glwhite-serial.log`）
```
GL:tgt id=2 w_id=1 matched=0
GL:scope root=2 w=180 h=140 keep_center=0 cap=0x0
GL:sample x=90 y=70 c0=0x000000 c1=0xD2D2D3 lum0=0 lum1=210 diff=210
GL:blur  raw0=0x000000 blur0=0x000000 raw1=0xD2D2D3 blur1=0xD2D2D3
GL:hl-in bg=0xD9D9DA … GL:hl-in2 bg=0xD2D2D3 …
```
探针槽未再落到 W（cap=0x0 明确报缺槽，而非误读 360×260）。`c0=0` 是缺槽，不是白色背景；三判据仍不过。

### 根因定位（本轮关键进展，产品逻辑待下块修）
临时插桩（`GL:root` / `GL:occ`）按窗转储 z 序与遮挡命中，帧1 roots 顺序：id=1(W,360×260) → id=2(B,180×140)。
- B 在帧1 被 **A.3 遮挡跳过**：`GL:occ id=2 x=260,120 w=180,h=140`。
- 遮挡表 `occ[]` 在 bottom→top 遍历里把**先入表的下层 W** 当作可覆盖上层 B 的不透明矩形；B 几何上完全落在 W 矩形内 → 被判全遮，跳过其玻璃 capture/composite。
- 帧2 W 移开后，B 才进 capture（`ensure=1`），但探针已在帧1 读缺槽。

**下块修复方向**（未动手，NOT DONE）：遮挡判定不能用下层兄弟覆盖上层；玻璃/半透明窗即便几何落在下层矩形内也必须参与合成与背景采样。需核对 `occ_covers/occ_add` 的方向（应只被更高层不透明窗覆盖），或为 translucent/glass 根跳过 A.3。改完必须复跑 9 个已绿门（drag/dedup/kinds/stack-*/window/link）确认遮挡回归。

> 注：`GL:root/occ/cap` 生产期噪声插桩已在提交前移除；槽位按 id 取值的访问器保留。

## ② dots-hc（必要不充分，复验仍 FAIL）

复验 `--group dots-hc`：0/1，三圆心均 `px=(255,255,0)`。
帧 `artifacts/gui-blocks/m0-desktop.png`：HC 环已描出白边（□ ◇ ○），但**整条标题条本体铺成 accent 黄**，圆心/外角透出黄底，故采样不等于标题条底色。
- token-id 比较已生效（bg 黑、主题为 HC）；`tbar_dot_spans` 环心按 `rin>0` 挖空，环本身画出来了。
- 待查：ROLE_BAR 在 HC 下为何解析成 accent（`paint.c:355 ROLE_BAR→tok->bar=0x202020`），或 notepad 标题条 proto 用了 accent/role_accent；`tok_override` 副本是否丢了 `bar` 字段。下块先在标题条 body 打点解析出的 bg 与 role。

## ③ dark 桌面帧定位（结论：非 surface 直画问题，是场景仍在向导）

复验 `--group dark`：3/6，FAIL 点 `(65,65)`、`(640,1009)`、`(20,1009)` 均为 bg(30,30,38)。
帧 `artifacts/render-1212/dark-frame-H14.png`：屏上仍是 **CatOS Installer 语言选择向导**（标题条/列表/ Cancel·Next 按钮都正常落屏），**未取消向导、未进桌面 idle**，故无桌面 body 面板、无底部任务栏。
- 判定：**不是第①步 surface 吃掉根窗直画**——向导窗本体（标题条、列表、按钮）正常渲染。红灯来自夹具场景状态：`gui sample` 停在向导未退到桌面。
- 待办：核对 `gui sample` 场景是否应先取消向导再抓桌面 idle；产品 surface 路径本轮无证据支持要改。

## ④ review.md 观感清单 —— NOT DONE
两分辨率改前/改后帧、字母头不裁字清单尚未出（不动全局样式，只出清单）。

## ⑤ `--finalize` 15/15 —— NOT RUN
未用 `artifacts/gate/` 现有分片续跑。已验 GREEN 仍为 10/15；ce RED、pixel 中 dark/dots-hc FAIL；e3/vprobe/locktest 本轮未复验。

## 构建 / 布局
- `kernel_v25/build.sh iso` OK；strict `check_link_layout.py --strict` RC=0；`_bss_end=0x01a2dd88`（基线 `0x01a2dca8`，+224B，未越 arena `[0x02000000,0x02800000)`）。
- 临时 `tests/attack_disk.img` 未生成本轮；guest 单实例，跑完已清。

## 待办（下块）
1. 修 A.3 遮挡方向：下层不得覆盖上层；translucent/glass 根不被下层矩形遮；复跑 9 绿门。
2. dots-hc：查标题条 body 底色解析为何成 accent 黄（ROLE_BAR / override 副本）。
3. dark：核对 `gui sample` 是否先退向导到桌面 idle。
4. review.md 清单；`--finalize` 续跑补缺。
