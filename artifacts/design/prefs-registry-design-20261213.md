# CatOS 设置项注册表化 + 首选项（一页设计表 · 待审）

> 状态：**设计待审，未动代码**。审过才进入实现。日期 2026-12-13。

## 1. 现状（三套并存、彼此断开）

| 面 | 位置 | 形态 | 问题 |
|---|---|---|---|
| 设置 GUI | `settings.c` → `cfg_get/cfg_set` | 文本 KV | 键散落 `/etc/style`、`/etc/cde.conf`；语言另走 `/etc/lang` |
| 命令行 | `lang` / `theme` / `accent` 各自成命令 | 直接改各自模块 | 与 GUI 的键不是同一份事实 |
| 注册表 | `hive`（二进制 `/etc/hive`）已有 `ls/get/set/del` | 树形 KV | 设置窗与 CLI 都没接它 |

结论：同一件事有两条写路径、三份默认值，无法保证「改设置 = 改注册表」。

## 2. 目标与不变量

- 统一根：`HKLM\System\Preferences\<Key>`（简写 `/System/Preferences/<Key>`），全部设置项一个不落。
- 单一写入口：`pref_set(key,val)`；GUI 与 CLI 都只调它，热生效在 `pref_set` 内分发。
- 首启迁移：旧文本键一次性搬进注册表，打 `PREF:migrate n= from=`；旧文件保留不删（回退依据）。
- 只读会话：GUI 与 CLI 写操作一律拦截并提示（沿用 `ro_mode_block`），内存态不落盘、不假成功。
- 不引入进程/IPC；仍是单内核内薄层。

## 3. 设计表 A：注册表键（16 项，迁移自现有设置）

| # | Key（/System/Preferences/） | 类型 | 默认 | 热生效方式 | 命令行形式 | 迁移来源 |
|---|---|---|---|---|---|---|
| 1 | `Language` | sz | `en` | `lang_set` + `gui_lang_sync()`（全树文案刷新） | `set Language=zh`；`lang zh` | `/etc/lang`、`HKLM\System\Language` |
| 2 | `Theme` | sz | `auto` | `gui_theme_set(TOK_LIGHT/DARK)` + 全量重绘 | `set Theme=dark`；`theme dark` | `/etc/cde.conf theme` |
| 3 | `Accent` | sz | `#4c8dff` | `pal_set_rgb(PAL_ACCENT)` + `gui_token_set_accent` | `set Accent=#1e90ff`；`accent #1e90ff` | `/etc/cde.conf accent` |
| 4 | `FontSize` | sz | `default` | **待接**：当前只存值不生效，接入 GUI 字号档后热生效 | `set FontSize=large` | `/etc/cde.conf fontsize` |
| 5 | `Style` | sz | `app` | `gui_style_set(calm)` | `set Style=calm` | `/etc/style style` |
| 6 | `IconSize` | sz | `medium` | 桌面图标栅格重建 | `set IconSize=large` | `/etc/style iconsize` |
| 7 | `Tint` | sz | `on` | 壁纸染色重算 | `set Tint=off` | `/etc/style tint` |
| 8 | `Animation` | sz | `on` | `anim_reduced(!on)` | `set Animation=off` | `/etc/cde.conf anim` |
| 9 | `Notifications` | sz | `on` | 下一事件起生效 | `set Notifications=off` | `/etc/cde.conf notif` |
| 10 | `Banner` | sz | `on` | 下一事件起生效 | `set Banner=off` | `/etc/cde.conf banner` |
| 11 | `Sound` | sz | `on` | 下一事件起生效 | `set Sound=off` | `/etc/cde.conf sound` |
| 12 | `Telemetry` | sz | `off` | 下一上报周期 | `set Telemetry=on` | `/etc/cde.conf telemetry` |
| 13 | `Personalize` | sz | `off` | 下一会话/下次重算 | `set Personalize=on` | `/etc/cde.conf personalize` |
| 14 | `Experimental` | sz | `off` | 立即（下次开窗） | `set Experimental=on` | `/etc/cde.conf experimental` |
| 15 | `DevMode` | sz | `off` | 立即 | `set DevMode=on` | `/etc/cde.conf devmode` |
| 16 | `StartLog` | sz | `off` | 立即 | `set StartLog=on` | `/etc/cde.conf startlog` |

取值一律小写字符串（`on/off`、`small/default/large`、`en/zh`、`#rrggbb`），注册表内不存数字枚举，便于 `hive get` 直接读。

## 4. 设计表 B：首选项页（置顶）

导航顺序改为：**首选项** / 通用 / 通知 / 隐私 / 关于。首选项页四行：

| 行 | 控件 | 键 | 选中即写 |
|---|---|---|---|
| 语言 | 二选一（English / 中文） | `Language` | 立即＋全树刷新 |
| 主题 | 三选一（跟随系统 / 浅色 / 深色） | `Theme` | 立即重绘 |
| 强调色 | 四色板（#4c8dff / #1e90ff / #3b82f6 / #f85149） | `Accent` | 立即重绘 |
| 字体大小 | 三选一（小 / 默认 / 大） | `FontSize` | 接入后热生效（当前先如实标注"重启生效"） |

- 语言从「通用 → 语言与区域」**移入首选项并从原位置删除**，避免双入口。
- 每行右侧显示当前注册表值；只读会话点击弹既有横幅「仅本次会话生效」。

## 5. CLI 呼应

- 新增顶层 `set <Key>=<Value>`，语义**等价** `hive set HKLM\System\Preferences\<Key> <Value>`，同样走 `pref_set` 热生效。
- `hive get/set/ls/del` 保持原样；`hive ls HKLM\System\Preferences` 即设置总表。
- 旧命令 `lang` / `theme` / `accent` 保留为薄包装（转 `pref_set`），脚本不破。
- 示例：`set Theme=dark`、`set Language=zh`、`set Accent=#1e90ff`。

## 6. 代码落点（实现时）

- 新增 `src/pref.c` / `include/pref.h`：`pref_get/pref_set/pref_bool/pref_migrate_once`，全部转发 hive；热生效 switch 集中在此。
- `settings.c`：`st_load/st_save_kv` 全改走 `pref_*`；语言项挪页。
- `shell.c`：加 `set` 命令解析（注意与 `colors set` 不冲突，后者是子命令）。
- 首启：`pref_migrate_once()` 读旧三文件 + 现有 hive `System\Language`，缺失才写，打 `PREF:migrate n=16 from=style+cde+lang`。
- 只读：`pref_set` 首行判 `ro_mode_active()`，与 GUI 同口径。

## 7. 验收判据（实现后逐条可执行）

1. 首启串口出现 `PREF:migrate n=16`，`hive ls HKLM\System\Preferences` 16 项齐全。
2. GUI 改语言 → `hive get ...\Language` 立即变；串口有 `PREF:set Language=zh hot=1`。
3. `set Theme=dark` → 下一帧 token 变深色，GUI 主题行同步显示"深色"。
4. 只读会话 GUI/CLI 写均被拦截，注册表值不变。
5. 旧文件仍在；删掉 `/etc/hive` 后重启能从旧文件重建（迁移幂等）。

## 8. 本批不做

- 不做设置项权限分级（管理员/用户）、不做每键 schema 校验表、不做导入导出 UI。
- `FontSize` 的真实字号接入单独排期（当前先如实呈现"重启生效/未接入"）。

## 9. 顺手登记（仅登记，不改判绿）

| 编号 | 现象 | 状态 |
|---|---|---|
| T-2026-12-13-08 | 设置窗正文行重叠：主题副标题撞强调色行 | 待修 |
| T-2026-12-13-09 | 安装后桌面开始按钮显示英文 `Start`，与「开始」不一致 | 待修 |
| T-2026-12-13-10 | 开始菜单分组字母头渲染成 `?` | 待修 |
| T-2026-12-13-07 | 标题栏圆点位置（已修，commit 25b978b2，gap_r=8） | 已修 |
