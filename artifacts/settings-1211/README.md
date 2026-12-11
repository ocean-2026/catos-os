# CatOS 设置窗 v2.83（1211 线）交付备忘

工作树 `/home/user/work/wt-1211-settings`，分支 `feat/ui-settings-1211`。

## 已完成并验证

### C2 OVF_SCROLL 滚动条不上屏（根因已取证并修复）
- 假设核实：帧合成第二遍走 `compose.c` 的 `paint_node_body_clipped()`（只画 body、不递归、不画 sb），
  而滚动条只在 `paint_node_r()` 的 `sb_paint` 路径画 → 合成路径永远到不了那一行，故屏上无条。
- 修复：在 `paint_node_body_clipped()` 合成路径补 `sb_paint(b)`（平移栈/裁剪口沿用 `clip_chain`，
  滚动条不被自身内容平移带走）；两条路径共用同一 `sb_paint`。
- 串口证据（设置视口，通用页展开高级、有溢出）：
  - `ST:sb path=body_clipped vis=1 needx=0 needy=1 axis=0 vp=572x568 content=572x774 sy=108`
  - `ST:sb-move before=0 wheel=108 drag=108`：滚轮两格 scroll_y 0→108，thumb 随滚轮移动。
- 滚轮/拖 thumb/内容裁切/audit-over 沿用既有 `sb_wheel`/`sb_mouse`/`sb_state_reset`，
  既有 sb-wheel / sb-drag 门禁用例覆盖。

### C1 设置界面重做（Windows 11 / macOS 范式，块化契约、无浮点）
- 左侧 NavigationView：通用 / 通知 / 隐私 / 关于 四页，选中高亮，键盘上下键循环切换。
- 右侧分组标题 + 卡片容器；行类型：开关行（label+副标题+开关）、三选一（主题 combo）、
  强调色色板（4 色即时生效）、可展开「高级」区（6 项折叠）。
- 通知：主开关 + 依赖子开关（主关置灰不可点）；隐私默认全关；关于：只读版本卡
  （版本号取自 `catos_version.h` 的 `CATOS_VERSION`，截图 `CatOS v2.83`）+ 法律信息卡。
- 220px 侧栏、顶部搜索框、用户卡、分隔线、卡片圆角/内边距；保留 I2 联动（accent 即时生效、
  `SETTINGS:inst=` 登记）。

### 截图（artifacts/settings-1211/）
- `general.png` 通用页（滚动条可见，右缘轨道+thumb）
- `notif.png` 通知页 / `privacy.png` 隐私页（默认全关）/ `about.png` 关于页（版本 v2.83）
- `search.png` 旧版遗留（搜索过滤页，可忽略）

### 门禁结果（gate_all.sh --no-build --subset "pixel drag stack-window stack-menu"）
- drag：SUMMARY 2/2 PASS（GREEN）
- stack-window：WINDOW_INK GREEN；stack-menu：MENU_SEL_ROW GREEN
- pixel：st-grow / im-grow / br-grow / dlg / corner / dots-term / tbar-keys 均 PASS；
  **dark / dots / dots-hc 三组未出帧**——排查为监控端口 4481 被另一线（wt-1211-inst）
  像素探针持续占用、boot 抢占失败，非本线代码回归；需在端口空闲后重跑 `--subset pixel` 复核。

## 待办 / 未闭环
1. 端口空闲后重跑：`sh tools/gate_all.sh --no-build --subset pixel`，确认 dark/dots/dots-hc 转绿。
2. `python3 tests/settings_1211_probe.py kernel_v25/catos.iso` 已 rc=0（四页 inst=1、sb=1）。
3. 未在自己分支 commit（按铁律只在分支提交、不 push；待父代理验收后统一提交）。
4. 临时取证脚本已删；`tests/settings_1211_probe.py` 为本线新增探针（走持久桌面 `gui shot-settings`）。
