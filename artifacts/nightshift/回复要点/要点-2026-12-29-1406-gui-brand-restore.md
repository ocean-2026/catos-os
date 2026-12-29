# GUI 品牌归位 dev 线 — 回传报告（批次5 前置，未跑全量门禁）

## 一、分支与落点
- 主仓：`/home/user/wt/main-merge`，base HEAD `5a12da99`（与 origin 一致，工作树未改动）。
- 独立工作树：`/home/user/wt/gui-brand`
- 分支：`feat/v298-gui-brand-restore`
- 分支 HEAD：`eb9e90c3f5a7b13dce2b01146c66ce5dd3c7f433`
- 提交：1 个，`1 file changed, 2 insertions(+), 17 deletions(-)`；未 push、未合 main、未动 main-merge 工作树。

## 二、改动文件清单与 diff 摘要
仅 `kernel_v25/src/gui/chrome.c`（2 处净删）：

1. **前向声明删除**（原 132 行）
   - 删 `static void up_start_logo_render(block_id id);`

2. **上游档开始按钮覆盖移除**（`gui_demo_build`，原 1705-1714）
   - 删 `start.icon = 0;`（三条杠覆盖）
   - 删 `start.render = up_start_logo_render;`（四色窗徽回调覆盖）
   - 删上游专用几何 `start.pad_l = 28; start.pad_r = 6;`（窗徽左位让位尺寸；回归按钮默认 pad_l=4，图标/文本布局与其它档一致）
   - **保留**上游质感复刻：`start.req_w = 84;`、`start.role_bg = ROLE_BAR;`、`start.role_fg = ROLE_FG;`、`start.border_w = 1;`（灰面 3D 凸起边框 + 黑字）
   - 全主题档统一走 `start.icon = 8`（CatOS 猫头，`icon_glyph_run` 绘制；icons.c 第 8 档猫头字形完好，tokens.h `ICON_APP_MAX` 上限内）
   - classic / fresh / 高对比度档分支代码未动。

3. **死函数删除**（原 1880-1889）
   - 删 `up_start_logo_render` 定义（红 `0xB91C1C` / 绿 `0x0B6E4F` / 蓝 `0x1E3A8A` / 黄 `0xFDE68A` 四格上游窗徽）。
   - 注：上述四个色值在 settings.c / tokens.c 另有使用，未形成孤立常量。

## 三、`up_start_logo_render` 零残留引用证据
提交后在工作树全仓源码（`.c/.h/.rs`，排除 `_archive`）grep：

```
$ grep -rn "up_start_logo_render" --include=*.c --include=*.h --include=*.rs .
（无输出，grep exit=1）
```

- 源码内三处引用（132 声明 / 1714 赋值 / 1881 定义）已全部移除。
- 仓库文档/台账/夜记中仍有历史文字提及（`artifacts/nightshift/回复要点/要点-2026-12-28-19.md`、`要点-2026-12-29-13.md`、`全部待办.md`），属历史记录，非代码引用，未改动。

## 四、desk.cfg / skin 默认值与探针写入排查结论
**结论：默认启动即 classic(0)；未发现测试/探针把 upstream 误写进落盘配置；未改任何配置默认值。**

链路与文件:行号：
- `kernel_v25/src/cdeconf.c:157` `cdeconf_load()` 内 `g_skin = 0;`（0 = classic 原本），为默认起点。
- `kernel_v25/src/cdeconf.c:206-210` `desk_cfg_load()` 仅在 `/etc/desk.cfg` 存在合法 `skin=classic|fresh|upstream|highcontrast` 时覆盖 `g_skin`；非法值走 `cde_reject_value`，不改默认。
- `kernel_v25/src/cdeconf.c:24-25` `DESK_PATH = "/etc/desk.cfg"`；仓内无随附 `desk.cfg`/`cde.conf`（`find` 无结果），无 `skin=` 预置字面量 → 全新启动为 classic。
- 探针覆盖（内存态，不落盘）：
  - `kernel_v25/include/gui/tokens.h:116` extern `gui_probe_skin_override`；`kernel_v25/src/gui/tokens.c:227` 初值 `-1`。
  - `kernel_v25/src/gui/chrome.c:8172-8175` `gui shot-xxx fresh|upstream|classic|highcontrast` 仅置内存 `gui_probe_skin_override`；`chrome.c:1827` `theme_cfg_skin()` 探针优先读内存值。
  - `kernel_v25/src/gui/chrome.c:1880` `gui_skin_apply()` 落盘守卫：`persist && gui_probe_skin_override < 0` 才调 `cdeconf_save_skin`；探针覆盖态不落盘。
  - `kernel_v25/src/gui/chrome.c:7739` 探针初始化复位 `gui_probe_skin_override = -1`；`chrome.c:8030` 注释明确探针"不落盘"。
- 落盘写路径（仅用户/显式动作）：
  - `kernel_v25/src/shell.c:1738` `skin <name>` 命令显式 `cdeconf_save_skin(f)`；`shell.c:1731` 先经 `gui_flavor_from_name` 校验。
  - `kernel_v25/src/gui/settings.c:1408` 设置页"重置"回写 `FLAVOR_CLASSIC`（非 upstream）。
  - `kernel_v25/src/gui/chrome.c:1880` 设置窗主题卡片 `gui_skin_apply(skin, persist=1)`（非探针态）。
- 探针脚本 `tests/skin_292_probe.py:22-36` 各场景发 `gui shot-empty upstream` 等内存探针命令；`skin_292_probe.py:60` QEMU `disk=None`，每场景独立起停，无持久盘。`tests/gui_round_probe.py` 仅持久化 shape/snap，不写 skin。
- 未发现任何测试/探针/启动路径自动 `skin=upstream` 落盘；按要求未改默认值。

## 五、fast_check 四项结果（仓根 cwd，`sh tools/fast_check.sh`）
证据目录：`/home/user/wt/gui-brand/artifacts/review/v298-efficiency/fast_check/20261229-140509/`

| 项 | 结果 | 证据 |
|---|---|---|
| 1. conformance | **GREEN**，445/445 PASS，FAIL 0 | `conformance.log`；`tests/cc_conformance/results.md`（用例总数 445 / PASS 445 / FAIL 0） |
| 2. bootstrap --host | **GREEN**，CC2==CC3 字节级一致 | `bootstrap.log`：`PASS: CC2 == CC3（大小 / md5 / sha256 / 字节级全一致）`；CC2/CC3 md5 `e6745cd748ff5c24d465a86872b67a15`，size 283305；`bootstrap/host-fixedpoint.txt` |
| 3. Tier-0 | **GREEN**，内部 rc=91 | `tier0.log`：`[ce_sim] steps=3987 rc=91`、`TIER0 PASS: rc=91` |
| 4. 内核+extapp 编译 clean | **GREEN**，新增警告 0 | `build.log`；`warnings-new.txt` 为空（0 条新增）；`warnings-current.txt` 47 条既有签名，基线 50 行（归一化去重后比对） |

汇总：`== 汇总: GREEN=4  RED=0 ==`，`RESULT = GREEN（四项全过）`。

## 六、约束遵守自查
- 未改 CE ABI 头 / 系统调用槽位 / MAX / 栈；未引 libc / 递归 / 运行时浮点 / SSE / x87；未新增失控静态大数组；未引入 GPL/新三方。
- 生成物（`tier0.ce`、`results.md` 时间戳/路径、`.ce/.log/.iso/.bin`）已还原或在 gitignore 内，未入库；提交仅含 `chrome.c` 源码。
- 未启动 QEMU、未跑 21 门全量门禁；pixel/drag/kinds 三档猫头截图取证留到批次5 统一门禁。

## 七、遗留 / 未做
- 上游档开始按钮猫头像素级目视、三档（classic/fresh/upstream）截图取证：批次5 统一门禁阶段补。
- 《全部待办.md》P1 条本次为代码落地，台账回填随批次5 合并前处理。
- 起止时间：2026-12-29 约 14:00 → 14:06（fast_check 含内核/extapp 编译）；无特殊异常。

## D:\CatOs 同步（待 Windows 回在线）
- 主树已推进至 `70de0672`（docs-only：台账 + 要点）；D:\CatOs 停在 `5a12da99`，下次回在线 ff-only 拉取即可。v2.98.2 ISO/bundle 已在 5a12da99 档同步并核 sha，无需重拷。
