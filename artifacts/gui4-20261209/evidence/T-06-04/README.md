# T-2026-12-06-04 browser content：低风险半（本轮只交这一半）

改法（`browser.c:br_build_ui`）：
- `view.grow = 1` + `align_cross = XALN_STRETCH`：窗口拉高/拉宽后 content 吃掉剩余（原来恒 560×300，余量全变底部死区）。
- `status.anchor = ANC_B` + `align_cross = XALN_STRETCH`：状态行贴根内容底，不再停在打开时的 y。

**未做（明确留给下一轮）**：页内百分比仍按 `BR_VP_W-16` / `BR_VP_H` 常量换算（`browser.c:629-632`），
牵涉分页与滚动条范围，断言也不冒充已覆盖。

判据（读 `GUI:brgeom root .. vp .. st ..`）：
- `br-content-fill`：`root.h > 386` 时 `vp.h == root.h - 16 - 20 - 22 - 16 - 12`、`vp.w == root.w - 16`；
- `br-status-bottom`：`st.y + st.h == root.y + root.h - 8`。

宿主 dry-run：改后（vp.h=600、status 底 726）**PASS**；改前（vp.h=300、status 差 −300）**FAIL**。
