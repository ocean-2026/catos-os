# T-06-13 / T-06-14 / T-06-16 的 14 门真实覆盖核对（2026-12-07，main@3cb54cf，14/14 GREEN）

核对口径：只看 `tools/gate_all.sh` 跑的 14 门里实际执行的断言，**不算**人工截图脚本与不在门禁链上的探针。
门禁日志：`artifacts/gate/MERGE2-20261207-184016/`（payload `61785292…`，`RESULT = GREEN`，`logs verified = 14/14`）。

## T-06-14 黄绿红顺序（左起 最小化/全屏/关闭）—— ✅ 已覆盖

- 断言：`tests/gui_pixel_assert.py:208-212` `DOTS_CHECKS` 的 `colors = [DOT_YEL, DOT_GRN, DOT_RED]`，按颜色找 blob 后 `:409-412` 断言 `cx[0] < cx[1] < cx[2]`（黄在左、绿在中、红在右）+ 直径 16±1 + 圆心距 20±1 + 最右圆右缘留白 8..10。
- 同判据覆盖 4 个窗：`DOTS_CHECKS`（记事本）、`DOTS_TERM_CHECKS`（终端）、`IMAGES_CHECKS` 追加项（图片）、`TBAR_KEYS_CHECKS`（标题条命中区）。
- 门禁执行：`tools/gate_all.sh:151` 循环 `dark dots dots-hc dots-term tbar-keys`；`pixel.log:13-18`（dots）、`:31-36`（tbar-keys）均 PASS。
- 顺带修正：`:411` 的失败文案原写"左右顺序不是 红/黄/绿"（12-07 前旧序），已改为"黄/绿/红"，**仅改提示文案不改判据**；改后单独复跑 `--group dots` = PASS（`artifacts/ot-1207/window-b.log` 末段）。

## T-06-16 两键窗 —— ✅ 已覆盖（可缩放窗范围）

- 断言：`tests/gui_pixel_assert.py:231-236` `TBAR_KEYS_CHECKS` 注释即"按颜色各 1 个（黄/绿/红），**任何窗退回两键都会红**"——三项颜色缺一即 `dot%d 命中像素仅 0`。
- 门禁执行：`pixel.log:31-36`（`group=tbar-keys`）PASS。
- 边界（不算漏洞）：settings 面板按设计只挂 2 个点、不带最小化（`kernel_v25/src/gui/titlebar.c:232` 注释"设置面板不挂任务栏，故不给最小化"），不在该断言范围。

## T-06-13 圆角凹矩形（07：圆角吃掉直边中段）—— ❌ 未覆盖

- 14 门里 pixel 只有 6 个点采样：`tests/gui_pixel_assert.py:51-61` `DEFAULT_CHECKS`（`ne_bg` @ (65,65)/(150,70)/(200,120)、`pair_diff`、(400,585)、(20,585)）+ dots 组；**没有任何"沿边逐像素扫描 / 缺墨计数"断言**。
- 现有"缺墨 0 px"判据只存在于人工截图流程：`artifacts/nightshift/20261206-screens/README.md:42-44`（对话框 (30,52)-(330,172) 四边逐像素扫描，缺墨 0 px），未纳入 `gate_all.sh`。
- 另一处更接近的自动化是 `tests/gui_batch_1204.py:114` 的 `corner` 模式，但它**不在 14 门**（`grep -n corner tools/gate_all.sh` 无命中），需要人工起窗口。
- 缺的断言：把"圆角窗四边逐像素扫描、缺墨 == 0（或 ≤N）"做成 pixel 门的 `corner` 组（含 24/16 两档半径与 calm/HC 主题），并给 golden 基线。
- 处置：转探针待办 **T-2026-12-07-04**（截止 2026-12-09），不改本关结论（本轮 14/14 绿是在"现有判据"下成立，不代表圆角已有门禁保护）。
