# H16 块（03:00→03:35）blur 边缘采样接通 / dots-hc 打点定位 / 三门复验 / 评审清单

> 口径：只 commit 不 push、不出交付 ISO；未验证项标 NOT RUN/NOT DONE；不改断言迁就红灯。

## ① blur 边缘采样 —— 模糊管线接通（补全 H15 结论）

### 探针改动（`chrome.c gui_probe_glwhite`）
- W 由 360×260 改 200×260，右缘落进 B 矩形内，使 B 内出现白/深对比边缘（纯色平填面上盒式模糊恒等于原值，验不了管线）。
- 新增边缘采样点 `ex = W 右缘 - B 左缘`（边缘带 4px 内），打 `GL:blur-edge x= raw= blur= diff=`。只动探针，未改模糊参数/半径。

### 串口原文（`artifacts/render-1212/glwhite/glwhite-serial.log`）
```
GL:tgt id=2 w_id=1 matched=1
GL:scope root=2 w=180 h=140 keep_center=0 cap=180x140
GL:sample x=90 y=70 c0=0xFFFFFF c1=0xD2D2D3 lum0=255 lum1=210 diff=45
GL:blur x=90 y=70 raw0=0xFFFFFF blur0=0xFFFFFF raw1=0xD2D2D3 blur1=0xD2D2D3
GL:blur-edge x=120 y=70 raw=0x1E1E26 blur=0x7E7E83 diff=96
```
- 中心点仍是纯色（raw==blur，符合预期，不能作判据）。
- **对比边缘点 raw=0x1E1E26（深底）/ blur=0x7E7E83（邻域白混入的中间灰），diff=96，raw!=blur ✓**；blur 值落在 raw(30) 与邻域白(255) 之间，盒式模糊管线确在跑。
- 结论：**玻璃背景采样 + 模糊混合接通**；sample diff=45、edge blur diff=96 均为真实像素。

### 改前/改后帧（`artifacts/render-1212/glwhite/before-after/`）
- `before-H14-missing-slot.png`：遮挡误跳过期，探针缺槽、背景未采样。
- `after-H16-connected.png`：遮挡修正 + 探针按 id 取槽 + 边缘模糊，背景/混合接通。

## ② dots-hc 标题条铺黄 —— 打点定位（NOT DONE，未改产品）

### 运行时打点（临时，`paint.c paint_node_body`，仅 HC 且黄底块触发）
```
HC:bar id=2 kind=2 role_bg=5 bg=00ffff00 accent=00ffff00 tok_bar=00202020 parent=1
```
- 枚举：role 0 NONE /1 FG /2 BG /3 PANEL /4 BAR /**5 ACCENT** /6 BORDER /7 LINE。
- 黄块 = `BLK_ROW` id=2、父 root=1（标题条行），**`role_bg=ROLE_ACCENT`** 而非 `ROLE_BAR`；`tok->bar=0x202020` 令牌正常，`bg` 解析成 accent 黄。
- 待下块：追该 row 的 role_bg 为何写成 ACCENT（`gui_tbar_build` 显式赋 `ROLE_BAR`，`apply_spec` 字段映射已核无误；需继续查是否有后覆写或 spec 复制串字段）。修好后单组复验 dots-hc + 改前/改后判据行。
- 现状复验仍 `RESULT=FAIL`：三圆心 `(255,255,0)`，环白边已描出。

## ③ dark 夹具 —— NOT DONE
`gui sample` 帧仍落 Installer 向导，桌面 body/任务栏未评（dark 组 3 点 FAIL）。下块按 H9 `reach_text_shell` 序列确认起手退到桌面 idle 再抓帧；产品 surface 路径本轮无证据支持要改。

## ④ review.md 观感清单 —— 已出初稿
`artifacts/render-1212/review.md`：按间距 / 对齐 / 字号层级 / 边框形态 / 图标一致性排序，每条「现状 + 建议 + 影响面 file:line」；两分辨率对照帧、字母头不裁字、任务栏/设置/文件/浏览器帧均标 NOT RUN。未改全局样式。

## ⑤ 门禁收口（`artifacts/gate/H15-occl/`）

本轮 payload 变更后复验：
| 门 | 结果 |
|---|---|
| e3 | PASS（conc steps=2 ok=2） |
| vprobe | PASS（steps=10 ok=10） |
| locktest | PASS（wq 1000/1000，isr 1000 lost=0） |
| pixel | **RED**：dark FAIL（向导未退）、dots-hc FAIL（标题条黄）；dots / dots-term / tbar-keys PASS |
| drag/dedup/kinds/stack-stack/region/flip/ztwo/window/menu/link | GREEN（H15 复跑保持） |
| ce | **RED / MISSING**：产品 `run /bin/X` 正常，卡点在 gate 会话侧（autostart 89.6s vs 探针 6.0s，退向导后 fs/目录项陈旧）；夹具待办：起手 `cd /` + 刷新目录项或核对 AUTOEXEC 真删。本轮未重跑 600s ce 门。 |

**门禁计数 12/15 GREEN**：e3 vprobe locktest drag dedup kinds stack-stack stack-region stack-flip stack-ztwo stack-window stack-menu link；RED：ce、pixel。
`install-boot` 第 16 门单列 GREEN（H12 三路径），不计入 15。

## 构建 / 布局
- `build.sh iso` OK；strict RC=0；`_bss_end=0x01a2dc68`，未越 arena。
- guest 单实例跑完已清；未 push、未出 ISO。
