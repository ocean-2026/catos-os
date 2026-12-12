# H15 块（03:00→03:20）A.3 遮挡方向修正 / 9 绿门复跑 / glwhite 复测

> 口径：只 commit 不 push、不出交付 ISO；未验证项标 NOT RUN/NOT DONE；不改断言迁就红灯。

## ① A.3 遮挡方向修正（产品缺陷，已修）

### 改前问题
`compose.c` 遮挡表 `occ[]` 在 bottom→top 遍历里先入表下层窗，再用下层矩形去判定上层窗是否被覆盖——方向反了。glwhite 场景里 B(180×140) 几何上完全落在 W(360×260) 矩形内，被误判"全遮"跳过其玻璃 capture/composite（H14 串口 `GL:occ id=2`）。

### 改法（`compose.c`）
- 删掉旧的 `occ[]/occ_add/occ_covers` 累积表。
- 新增 `later_opaque_covers(r, roots, rn)`：只在 **z 更高、本体不透明、声明了底色** 的后续窗里找完全覆盖体；`paint_before(q,r)` 为真（q 在 r 之下）即跳过；半透明（alpha<255）与透明底（NO_FILL/无 role_bg）不做覆盖体。
- 当前根若为半透明/玻璃（alpha<255），不参与遮挡跳过。

### 9 绿门复跑（`artifacts/gate/H15-occl/`）
| 门 | 结果 |
|---|---|
| drag | SUMMARY 2/2 PASS |
| dedup | RESULT=PASS |
| kinds | RESULT=PASS |
| stack-stack | STACK_BUTTON=GREEN |
| stack-region | REGION_CLOSE=GREEN |
| stack-flip | RAISE_FLIP=GREEN |
| stack-ztwo | ZORDER_TERM=GREEN |
| stack-window | WINDOW_INK=GREEN |
| stack-menu | MENU_SEL_ROW=GREEN |

> 首轮 stack-window / stack-menu 报 ERROR（boot/prompt 类探针异常，非断言 RED），单复 + 补跑均 GREEN，无遮挡回归。link 门 = strict RC=0。

## ② glwhite 复测（遮挡修后）

串口（`artifacts/render-1212/glwhite/glwhite-serial.log`）：
```
GL:tgt id=2 w_id=1 matched=1
GL:scope root=2 w=180 h=140 keep_center=0 cap=180x140
GL:sample x=90 y=70 c0=0xFFFFFF c1=0xD2D2D3 lum0=255 lum1=210 diff=45
GL:blur  raw0=0xFFFFFF blur0=0xFFFFFF raw1=0xD2D2D3 blur1=0xD2D2D3
GL:hl-in bg=0xFFFFFF ndotl=64 band=1 base=0x909090
GL:hl-in2 bg=0xD2D2D3 ndotl=64 band=1 base=0x808080
```
- **sample 接通**：`matched=1 cap=180x140`，c0=0xFFFFFF（W 白底真实采样到），c1=0xD2D2D3（W 移开后深底），`diff=45 ≥20` ✓。
- **blur 仍 raw==blur**：采样点 (90,70) 落在纯白/纯灰平填面上，盒式模糊在均匀色上结果必然等于原值，无法在此点区分模糊管线是否生效（c 缓冲非零）。要验 blur 必须在有明暗对比的边缘采样；当前探针场景是纯色平涂，判据受限。
- **hl-in bg**：bg0=白、bg1=深灰，已随背景翻转；base/band 差异弱。
- 帧 `artifacts/render-1212/glwhite/glwhite.png`：B 面板已混入 20% 背景（`blend(body,back,8,2)`，f0=0xA6A6A6），玻璃混合路径在跑；非完全不透明。

**结论：玻璃采样/背景混合已接通；blur 与高光判据在纯色场景下无法取值区分，NOT DONE。** 下块：探针在 B 内靠近边缘处加采样点验证 blur 与 hl，或换带纹理/对比的背景。

## ③ dots-hc —— 仍 FAIL（NOT DONE，定位收窄）

复验 `--group dots-hc` 0/1，三圆心 `(255,255,0)`。HC 环白边已描出，问题在**整条标题条本体铺成 accent 黄**。
- 已核：`tok_hc.bar=0x202020` 存在；`gui_tbar_build` 设 `role_bg=ROLE_BAR`；`apply_spec` 对有 role_bg 的块清 `st.bg=0`，`resolve_color` 走 role_token ROLE_BAR→tok->bar。
- 待查（下块）：标题条 body 到底走了哪条填色路径把 bar 解析成 accent；需在 shot-notepad hc 场景运行时打点 bar 块的 role_bg / 解析出的 bg / 是否 focused 反色。

## ④ dark 夹具 —— NOT DONE
帧仍停在 Installer 向导未退桌面（H14 结论）；改夹具：探针起手先退向导到桌面 idle 再抓 body/任务栏（复用 H9 分支感知序列）。产品 surface 路径本轮无证据支持要改。

## ⑤ review.md 观感清单 —— NOT DONE
两分辨率改前/改后帧、字母头不裁字清单未出。

## ⑥ `--finalize` 15/15 —— NOT RUN
已验 GREEN 仍为 10/15（本轮 9 门复跑保持绿，未新增过门）；ce RED、pixel 中 dark/dots-hc FAIL；e3/vprobe/locktest 未复验。

## 构建 / 布局
- `build.sh iso` OK；strict RC=0；`_bss_end=0x01a2dc68`，未越 arena `[0x02000000,0x02800000)`。
- guest 单实例，跑完已清；未 push、未出 ISO。
