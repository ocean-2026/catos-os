# CatOS GUI 观感评审清单（review.md，H16）

> 口径：只出清单与建议，**不改全局样式**；每条给「现状 + 建议 + 影响面」。未实测项标 NOT RUN，不下结论。
> 分辨率：1280×1024（VBE24）；第二分辨率（640×480 / 1024×768）改前/改后帧 **NOT RUN**，待补。

## 一、间距（Spacing）
1. **标题栏三点钮间距**
   - 现状：`TBAR_DOT_GAP` 固定间距，三钮在 HC/普通主题下间距一致（dots / dots-term 门 PASS）。
   - 建议：复核小窗宽高比下钮组是否挤压标题文字；当前无证据越界。
   - 影响面：`titlebar.c` `TBAR_DOT_GAP` / `gui_tbar_dots`。
2. **窗口内边距 / 控件间隙**
   - 现状：notepad root `NP_PAD` 统一四周与 gap；body/status 分层靠 gap。
   - 建议：对齐 settings/files 等窗口的统一边距档，避免逐窗口硬编码。
   - 影响面：`notepad.c:657-659`；其余窗口 NOT RUN。
3. **任务栏与桌面边距** —— NOT RUN：dark 帧仍在向导，任务栏未落屏，间距无法评。

## 二、对齐（Alignment）
1. **标题文字 vs 钮组纵向居中**
   - 现状：`ALN_SPACE_BETWEEN` + `XALN_CENTER`，钮组右贴边（`titlebar.c:288-289`）。
   - 建议：复核标题文字基线与钮圆心是否同一水平中线；dots 门锚点 ink≥20 守卫通过。
   - 影响面：`titlebar.c gui_tbar_build`。
2. **菜单两栏列对齐**
   - 现状：stack-menu 门按同列 x 区间相交才比 y，跨列 N/A，锚点 ink 守卫通过。
   - 建议：补一栏标题与条目左缘对齐核查（NOT RUN）。
   - 影响面：开始菜单两栏骨架（H7）。

## 三、字号层级（Type Scale）
1. **标题 / 正文 / 状态行字号**
   - 现状：`tok_hc.font_title=24 / font_body=16 / font_small=8 / line_h=18`；其余主题同档。
   - 建议：第二分辨率下小字号（8px）可读性核查；字母头是否裁字 **NOT RUN**，需抓两行文本帧核对上下沿不被裁。
   - 影响面：`tokens.c` 各 style 字号字段；`paint.c` 文本排版。
2. **HC 主题反色对比**
   - 现状：HC fg=白 / bg=黑 / accent=黄；正文对比足够。
   - 建议：标题条底色应为 bar 深灰。**H18 已修**：HC 下聚焦标题条不再用 accent 填充，
     保持 bar `0x202020`；dots-hc 门 PASS。

## 四、控件边框 / 形态（Border / Shape）
1. **圆角一致性**
   - 现状：HC 强制 `radius_hc_zero=1` 直角；普通主题 16px 圆角（`g_desk.corner_radius=16`）。
   - 建议：复核外框 / 面板 / 按钮圆角是否同档；角形态由 `radius4` 四向独立。
   - 影响面：`tokens.c radius4/radius_hc_zero`；`paint.c` 角形态解析。
2. **描边宽度**
   - 现状：`border_w_hc=2`；普通主题令牌 border。
   - 建议：高对比下描边与底色分离度核查（NOT RUN 像素级）。

## 五、图标一致性（Icon）
1. **三态图标色角色**
   - 现状：HC `icon_dir=黄 / icon_file=白 / icon_image=青`；普通主题跟随令牌。
   - 建议：目录 / 文件 / 图片三类图标字形与尺寸一致性复核（NOT RUN 帧）。
   - 影响面：`tokens.c` icon_*；`svg.c` / `icon_draw`。
2. **标题栏圆点形状区分**
   - 现状：min=方 / full=菱 / close=圆，HC 描边环；H18 dots-hc 环形状 + 空心断言 PASS。
   - 影响面：`titlebar.c tbar_dot_spans`。

## 六、已知待修观感问题（挂门禁，非本清单新改）
- **BUG dots-hc（H18 已修）**：HC 聚焦标题条被 accent 黄填充盖住圆点内芯；根因
  `registry.c reg_title_accent` 在 HC 下跳过 ROLE_BAR→ROLE_ACCENT 改写。夹具 base
  采样点校正到 bar 中部。dots-hc 门 PASS。
- **dlg / corner（H18 仍红）**：对话框 `r=8` 四角外切点落在面板内=4、角未切/穿模=4；
  面板色段数=0。与"组件各保四角、子元素留内/外边距防穿模"口径相关，待下一轮核圆角合并与间距。
- **dark 帧**：`gui sample` 仍落 Installer 向导，桌面 body/任务栏未评（夹具场景，NOT RUN）。

## 待补证据（NOT RUN）
- [ ] 1280×1024 与 1024×768（或 640×480）两分辨率改前/改后对照帧。
- [ ] 多行文本字母头上下沿不裁字截图。
- [ ] 任务栏、设置窗、文件管理器、浏览器各一帧观感采样。
