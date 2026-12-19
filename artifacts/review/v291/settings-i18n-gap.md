# CatOS v2.91.1 — Settings 选项真实接入 & 界面汉化残留 缺口评审（只读分析）

- 评审日期：2026-12-19
- 范围：`kernel_v25/src/gui/{settings, taskmgr, notepad, filemgr, instwiz, chrome, bootui, textlayout}.c`，`kernel_v25/src/{user, power, initstate, bootscan, ro_mode, cdeconf, install}.c`
- 方法：静态阅读 + 全树 `grep` 持久化键/变量名，核对运行时消费点；**未改动任何源码/二进制，未 build、未启动 QEMU**。
- 背景反馈：① Settings 中「图标大小」等设置项点击后界面无变化；② 中文汉化不完全（Settings、任务管理器、记事本、文件管理器、登录/安装向导仍残留英文）。

> 行号基于当前工作区源码；`settings.c` 共 1324 行，`chrome.c` 共 7841 行。

---

## 1. Settings 全部设置项接入清单（逐项核实）

持久化口径：`/etc/style`（`ST_PATH`，settings.c:42）与 `/etc/cde.conf`（`ST_CDE_PATH`，settings.c:43）；落盘走 `st_save_kv()`（settings.c:194-211），只读会话拦截为内存态。

图例：✅ 已接入运行时；⚠️ 半接入/有缺陷；❌ 摆设（写入与回读都在 settings.c 内，无外部消费者）。

| # | 页面 / 卡片 | 控件 | 变量（static） | 持久化键 | apply 回调 / 运行时消费点 | 状态 |
|---|---|---|---|---|---|---|
| 1 | 通用 · 外观 | 主题 下拉（Auto/Light/Dark） | `theme_mode`（settings.c:132） | `/etc/cde.conf` `theme` | `st_apply_theme()` settings.c:294-298 → `gui_theme_set()`；开机由 `cdeconf.c:118` load_cb 解析 `theme` → `pal_apply_scheme()` | ✅ |
| 2 | 通用 · 外观 | 强调色 4 色板 | `accent_idx`（settings.c:146） | `/etc/cde.conf` `accent` | `st_apply_accent()` settings.c:308-317 → `pal_set_rgb()` / `gui_token_set_accent()` / `cdeconf_save_accent()`；开机 `cdeconf.c:124` 解析 | ✅ |
| 3 | 通用 · 外观 | 侧边栏图标大小 下拉（Small/Medium/Large） | `iconsize`（settings.c:133） | `/etc/style` `iconsize` | **无任何外部消费者**。grep 全树仅命中 settings.c:133/243/251-252/519/932 | ❌ 摆设 |
| 4 | 通用 · 外观 | 墙纸染色 开关 | `tint_on`（settings.c:134） | `/etc/style` `tint` | **无消费者**。grep `"tint"` 全树（除 settings.c）零命中；`/etc/style` 读取仅 `gui_style_load()`（settings.c:217-222，只认 `style` 键） | ❌ 摆设 |
| 5 | 通用 · 语言与区域 | 显示语言 下拉（English/中文） | `lang_pref`（settings.c:137） | 不落 cfg；走 lang 层持久化 | `st_combo_click()` settings.c:538-543：`lang_set()` → `gui_lang_sync()`（chrome.c:1765 起）；v2.91.1 已接通 | ✅ |
| 6 | 高级 · 实验性功能 | 开关 | `experimental`（settings.c:144） | `/etc/cde.conf` `experimental` | **无消费者**。grep 全树仅 settings.c | ❌ 摆设 |
| 7 | 高级 · 开发者模式 | 开关 | `devmode`（settings.c:144） | `/etc/cde.conf` `devmode` | **无消费者**（shell.c / builtin_apps.c 均未读） | ❌ 摆设 |
| 8 | 高级 · 启动日志 | 开关 | `startlog`（settings.c:144） | `/etc/cde.conf` `startlog` | **无消费者** | ❌ 摆设 |
| 9 | 高级 · 动画 | 开关 | `g_anim_on`（settings.c:136） | `/etc/cde.conf` `anim` | `anim_reduced()`（anim.c:275；声明 gui_int.h:174）；开机/登录由 `gui_anim_pref_on()`（settings.c:227-232，声明 gui_int.h:228）读取，消费点：bootui.c:561/1109/1111/1209/1210 | ✅ |
| 10 | 高级 · 字号 下拉（Small/Default/Large） | 下拉 | `g_fontsize`（settings.c:135） | `/etc/cde.conf` `fontsize` | **无运行时消费者**。grep 仅命中 settings.c:135/244/261-262/517/932/1200/1223-1224；`cdeconf.c:136-139` 解析该键但注释明确 `reserved: no runtime font-size state; validated but not applied` | ❌ 摆设 |
| 11 | 高级 · 重置所有设置 | 按钮 | — | — | `st_reset_click()` settings.c:929-940：仅把内存态复位，且只回写 `theme`/`anim` 两键；**未清空** iconsize/tint/fontsize/notif/banner/sound/telemetry/personalize/experimental/devmode/startlog 已落盘值；也未对 live UI 重新 `gui_theme_set()`/强调色应用 | ⚠️ 有缺陷 |
| 12 | 通知 · 允许通知 | 主开关 | `notif_on`（settings.c:140） | `/etc/cde.conf` `notif` | **无通知子系统消费**；仅 `st_notif_master_click()`（settings.c:942-962）联动禁用横幅/声音两行的 `inert`。全树无 toast/banner 渲染路径读此键 | ❌ 摆设 |
| 13 | 通知 · 横幅通知 | 开关（主关时禁用） | `banner_on` | `/etc/cde.conf` `banner` | **无消费者** | ❌ 摆设 |
| 14 | 通知 · 提示音 | 开关（主关时禁用） | `sound_on` | `/etc/cde.conf` `sound` | **无消费者**（hda.c / netstack.c 不读此键） | ❌ 摆设 |
| 15 | 隐私 · 使用数据改善 | 开关 | `telemetry` | `/etc/cde.conf` `telemetry` | **无消费者** | ❌ 摆设 |
| 16 | 隐私 · 个性化推荐 | 开关 | `personalize` | `/etc/cde.conf` `personalize` | **无消费者** | ❌ 摆设 |
| 17 | 关于 · 隐私政策 / 服务条款 | 两行（点击） | — | — | `st_policy_click()` settings.c:887-919 弹出**内置占位查看器**；无真实文档内容、无外链 | ⚠️ 占位 |

### 1.1 核实补充结论

- **`iconsize` 确认是纯摆设**：除 settings.c 外无任何模块引用（grep 证据：本清单第 3 项）。桌面图标绘制/命中全部在 chrome.c `build_desktop_icons()`（chrome.c:1288-1361），图标块尺寸硬编码在该函数内。
- **`g_fontsize` 确认是纯摆设**：除 settings.c 外仅 `cdeconf.c:136` 做格式校验后丢弃；字号槽位体系在 `textlayout.c`（SLOT 表 textlayout.c:27-33），每块 `block.font_size` 逐块解析（layout.c:38/65/68），不存在全局字号偏好读取点。
- **附加发现（不在反馈内，记录备查）**：
  - `style_calm`（calm/app 风格档）有导出 `gui_style_calm()`（settings.c:213）与 `gui_style_set()`（settings.c:234），但当前 Settings UI 未暴露对应控件；`gui_style_load()`（settings.c:217）开机读取。
  - `cdeconf.c` load_cb 对白名单外的键会 `cde_reject_unknown()` 大声拒绝；通知/隐私/高级这些摆设项写入 `cde.conf` 的键，下次开机解析时会被拒绝并打串口告警（键值不进运行态）。
  - 重置按钮不重置持久化键（见 #11），与「恢复默认值」文案不符。

---

## 2. 未接入项的最小可落地补丁方案

### 2.1 图标大小（`iconsize`，0=小 / 1=中 / 2=大）

**落点（现状硬编码位置，chrome.c `build_desktop_icons()`）**

| 元素 | 现状位置 | 现状值 |
|---|---|---|
| 条目块尺寸 `DESK_ITEM_W / DESK_ITEM_H` | chrome.c:939-940 | 96 × 52 |
| 图标块尺寸（`b_icon`） | chrome.c:1340 | 32 × 32 |
| 标签块高度 | chrome.c:1352 | 16 |
| 纵向 pitch（兜底列） | chrome.c:1307 | `DESK_ITEM_H + 8` |
| 兜底列 X 起点 | chrome.c:1305 | `disp_w() - 64 - DESK_ITEM_W` |
| 命中测试 | 块边界（`desk_item_index()` chrome.c 内），点击回调 `desk_icon_click()` chrome.c:1182 | 无需改动：命中区随块几何自动跟随 |

**最小补丁步骤**

1. `gui/gui_int.h` 导出只读入口（仿 `gui_style_calm()` gui_int.h:332）：
   ```c
   int gui_pref_iconsize(void);   /* 0=小 1=中 2=大，缺省 1 */
   ```
2. `settings.c` 增加 getter：直接返回 static `iconsize`（与 `gui_anim_pref_on()` settings.c:227 同口径；缺省档 1 与现状一致）。
3. `chrome.c` `build_desktop_icons()` 内把硬编码尺寸改为档位映射表，建议：
   - 小(0)：图标 24×24，条目 76×44；
   - 中(1)：图标 32×32，条目 96×52（=现状，**默认档像素零变化**）；
   - 大(2)：图标 40×40，条目 112×60。
   - 图标块 `ic` 的 `req_w/req_h`（chrome.c:1340）、条目块 `spec_panel`（chrome.c:1318）、pitch（chrome.c:1307）三处按表取值；标签宽度截断上限 `desk_label()`（chrome.c:1269-1281）的 9 单位常量可随条目宽同步放宽。
4. 语言切换/设置窗重建路径已走 `build_desktop_icons()` 重建（chrome.c:5854/5916/6330）；切换图标大小后在 `def_size` 的 combo 回调里触发一次桌面重建即可（参考 `st_combo_click()` settings.c:531-551 已有的 `gui_mark_dirty(root)` + `gui_force_next_frame()`）。

**pixel 门禁风险评估**

- **低**：缺省档（中=1）映射值与现状逐像素一致，门禁参考截图不回归；只有用户选「小/大」才偏移几何。
- 风险点：条目变宽/变高后，持久化拖拽坐标（`/etc/desktop.layout`，chrome.c:949 起）与兜底列可能出屏；命中测试按块边界，无悬停热区缩小问题。
- 门禁探针 `st_layout_rects` / `st_probe_rects`（settings.c:1135-1169）只读设置窗自身几何，不受桌面图标尺寸影响。

### 2.2 字号（`g_fontsize`，0=小 / 1=默认 / 2=大）

**现状机制**

- 字号槽位表 `SLOT[5]`（textlayout.c:27-33）：`font_size` 0/1/2/3/4 → 16/8/16/24/32 px；`slot_idx()` textlayout.c:35-43 做归一化。
- 测量/绘制逐块读 `block.font_size`：宽高测量 layout.c:38、65、68；绘制 `txt_measure_w/txt_font_h/txt_wrapped_h`（textlayout.c:275-308）。**没有全局字号偏好读取点**。

**最小补丁步骤（推荐 A 方案，作用域收敛）**

1. `gui_int.h` 导出：
   ```c
   int gui_pref_fontsize(void);   /* 0=小 1=默认 2=大，缺省 1 */
   ```
2. `settings.c` 增加 getter 返回 `g_fontsize`。
3. 在字号解析唯一收口处加「档位偏置」：`textlayout.c` `slot_idx()` 之前，把有效字号按偏好映射一档：
   - 偏好 1（默认）：不偏移，现状槽位不变；
   - 偏好 0（小）：能降一档则降（8px 槽不再降）；
   - 偏好 2（大）：能升一档则升（32px 槽不再升）。
   - 落点示例：`layout.c` 传参前或 `textlayout.c` 内部封装一个 `eff_slot(fs)`；不要改 `SLOT` 常量本身。
4. 先作用域收敛到桌面标签 + 设置窗 + 文件管理器状态栏；任务栏/窗口标题等固定高度行保持现状，避免换行溢出。

**备选 B（不推荐本批）**：全局统一缩放系数进 `line_height()` / `txt_font_h()`（textlayout.c:271-277），影响面大，固定高行（16px 状态条、24px 按钮）易出现裁字/换行，门禁像素回归风险高。

**pixel 门禁风险评估**

- **中低**：默认档（偏好 1）偏置为 0，门禁参考像素不变；风险集中在「大」档：16→24px 后固定宽行可能截断、标签换行增高。
- 注意 `textlayout.c:7-8` 注释：wrap=0 且 16px 档时像素口径与旧版逐像素一致——偏置只允许作用于非默认档，默认档必须走原槽位。

### 2.3 其余摆设项的处置建议（本批不一定要接）

| 摆设项 | 建议处置 |
|---|---|
| `tint_on` 墙纸染色 | 若本批不做壁纸染色能力，建议先在 UI 上隐藏该开关（或标注「暂未生效」），避免用户误解；要接入则落点为桌面背景绘制（chrome.c:4713 起 `/samples/desktop.bmp` 路径）叠加强调色 alpha。 |
| `experimental / devmode / startlog` | 同为未接线功能开关。`devmode`/`experimental` 若要生效，消费点应在 shell 命令门控（shell.c）与调试面板；`startlog` 消费点在 bootui 启动日志显示路径。本批建议保留开关但标注未生效，或下线。 |
| `notif_on / banner_on / sound_on` | 当前内核 GUI 无 toast/横幅子系统；建议本批先下线这三个开关（或灰显 + 文案「通知功能尚未提供」），避免「点了没反应」。 |
| `telemetry / personalize` | 纯隐私勾选，无后台采集链路；建议本批下线或仅作本地记录占位。 |
| 重置按钮（#11） | 补丁：`st_reset_click()` 内对全部 13 个持久化键逐个 `st_save_kv(..., default)`，并调用 `st_apply_theme()` 与强调色复位，最后 `anim_reduced(0)`；修掉「只回写 theme/anim」的缺陷。 |

---

## 3. 汉化缺口扫描（未包 `trs("en","zh")` 的用户可见串）

> 口径：`trs()` 原型在 `include/lang.h` / `src/lang.c:389`；已正确包裹的串不再列出。专有名词、命令名、度量单位保留原文。按**用户日常可见频率**排序：P1 高频 → P2 中频 → P3 控制台/探针。

### 3.1 P1 — 任务管理器（`gui/taskmgr.c`）

| 位置 | 现状英文 | 建议中文 | 备注 |
|---|---|---|---|
| taskmgr.c:162 | `"CPU"`（水位条标签） | 保留 `CPU` | 技术缩写 |
| taskmgr.c:163 | `"MEM"` | `内存` | 水位条标签 |
| taskmgr.c:164 | `"DSK"` | `磁盘` | 水位条标签 |
| taskmgr.c:159 | `"MB"`（容量单位） | 保留 `MB` | 度量单位 |
| taskmgr.c:177 | `"PID"`（列名） | 保留 `PID` | 技术缩写 |
| taskmgr.c:178 | `"NAME"` | `名称` | 进程名列 |
| taskmgr.c:179 | `"STATE"` | `状态` | 状态列 |
| taskmgr.c:180 | `"CPU%"`（列名） | 保留 `CPU%` | 技术缩写 |
| taskmgr.c:181 | `"MEM(K)"` | `内存(K)` | 内存列 |
| taskmgr.c:48-51 | `state_names[]`：UNUSED / READY / RUN / SLEEP / WAITKB / WAITCH / WAITPIPE / ZOMBIE / STOPPED | 未使用 / 就绪 / 运行 / 睡眠 / 等待键盘 / 等待通道 / 等待管道 / 僵尸 / 已停止 | 状态机标识词；低优先，可保留英文枚举 |

已包 `trs` 的部分（核实通过）：标题 taskmgr.c:323/363、结束进程按钮 :350、状态提示 :356、选中/结束/失败消息 :217/242/249/254。

### 3.2 P1 — 文件管理器（`gui/filemgr.c`）

| 位置 | 现状英文 | 建议中文 | 备注 |
|---|---|---|---|
| filemgr.c:1377 | `" selected"`（选中后缀） | ` 项已选中` | 状态栏中段 |
| filemgr.c:1385 / 1405 | `"Icon view"` / `"List view"` | `图标视图` / `列表视图` | 状态栏右侧视图模式 |
| filemgr.c:1393 | `"Free "` | `可用空间 ` | 状态栏剩余容量前缀 |
| filemgr.c:1399-1401 | `"Size"` / `"Modified"` / `"Name"` | `大小` / `修改时间` / `名称` | 状态栏排序依据 |
| filemgr.c:609-610 | `"Installer needs reboot: pick \"Install CatOS\""` / `"Installer runs from the install boot entry"` | `安装器需重启：在引导菜单选择「安装 CatOS」` / `安装器从安装引导条目运行` | **注意约束**：`f->notice` 状态栏只支持 8px ASCII 字形，中文会渲染成 `'?'`（filemgr.c:1382-1384 注释）；要显示中文须先补 8px CJK 字模，本批可先维持英文 notice |
| filemgr.c:647 | `"Package install needs the installed system"` | `应用包安装需在已安装系统中进行` | 同上 ASCII 约束 |
| filemgr.c:659 | `"Cannot open this file type"` | `无法打开此类型文件` | 同上 ASCII 约束 |

已包 `trs` 的部分（核实通过）：右键菜单 filemgr.c:783-786（渲染 :806）、侧边栏位置名 :953-960（渲染 :991）、类型标签 :272-291、标题 :1658、状态计数 :431-432、预览只读提示 :693-695、不支持类型 :660。

### 3.3 P2 — 安装向导（`gui/instwiz.c`）

| 位置 | 现状英文 | 建议中文 | 备注 |
|---|---|---|---|
| instwiz.c:179 | `"Install failed: "` 前缀 | `安装失败：` | 结果页失败行；当前 zh 侧写成 `安装失败：code=`，建议统一 |
| install.c:132-148 | `install_strerror()` 全部英文串：`ok` / `no writable hard disk attached` / `target device is read-only or empty` / `FAT32 format failed` / `seeding built-in files failed` / `stage1/stage2 boot sector write/verify failed` / `kernel image write/verify failed` / `post-write verification mismatch` / `unknown install error` | 对应翻译：`成功` / `未挂载可写硬盘` / `目标设备只读或为空` / `FAT32 格式化失败` / `内置文件写入失败` / `stage1/stage2 引导扇区写入/校验失败` / `内核镜像写入/校验失败` / `写入后校验不一致` / `未知安装错误` | 经 instwiz.c:183 直接上屏；建议 `install_strerror` 内走 `trs()` 包裹，或在向导侧映射 |
| instwiz.c:100-105 | `"ATA"` / `"MiB"` 磁盘型号与容量单位 | 保留 `ATA` / `MiB` | 技术单位 |
| instwiz.c:116 | `"中文（简体）"` / `"English"` 语言名 | 保留 | 语言自标识 |

已包 `trs`（核实通过）：确认取消浮层 :129-135、语言/磁盘/确认/结果各标题 :140/147/160/170、安装完成 :176、底部按钮 :299-315、向导标题 :416。

### 3.4 P2 — 登录 / 启动界面（`gui/bootui.c`）

| 位置 | 现状英文 | 建议中文 | 备注 |
|---|---|---|---|
| bootui.c:905 | 用户名占位默认 `"root"` | 占位可保留 `root`；应改为读取当前登录用户名（参照 settings.c:839-843 取 `user_by_uid(gui_session_uid())`） | 登录卡片大字号用户名 |
| bootui.c:858 | 品牌 `"CatOS"` | 保留 | 品牌名 |

已包 `trs`（核实通过）：口令占位 :695、登录框提示 :754-755、登录按钮 :932、底部快捷键提示 :939、口令错误 :1024。

### 3.5 P2 — 设置窗（`gui/settings.c`）

| 位置 | 现状英文 | 建议中文 | 备注 |
|---|---|---|---|
| settings.c:839 | 用户名回落串 `"User"` | `用户` | 侧栏用户卡，未登录时显示 |
| settings.c:846 | 品牌 `"CatOS"` | 保留 | 用户卡副标 |

其余设置窗串（导航名、卡片标题、行标题/说明、下拉选项、占位查看器文案、按钮）均已包 `trs`，核实通过：settings.c:148-149、438-467、503-514、597-689、822、867、909-917、1005、1071、1123。

### 3.6 P3 — 启动选择控制台（`bootscan.c`）

| 位置 | 现状英文 | 建议中文 | 备注 |
|---|---|---|---|
| bootscan.c:83 | `"CatOS boot -- select installed system\n\n"` | `CatOS 启动 — 选择已安装系统\n\n` | VGA 文本菜单 |
| bootscan.c:89 | `"Up/Down: select   Enter: boot   Esc: default\n"` | `上下：选择  回车：启动  Esc：默认\n` | 快捷键提示 |

**时序 caveat**：`bootscan_menu()` 在引导早期运行，需核实此时 `lang` 层是否已初始化、`trs()` 是否可安全调用；若不可用，本项维持英文，不强行包裹。`user.c` / `power.c` / `initstate.c` 经扫描无用户可见英文 UI 串（power.c:239-327 仅串口日志；user.c 角色名为内部标识）。

### 3.7 P3 — 开始菜单 / 桌面（`gui/chrome.c`）

- 开始按钮 `"Start"`（chrome.c:1653）、菜单应用名（chrome.c:217-225，经 `app_label()` chrome.c 末尾 → `trs()`）、`"Pinned"`/`"All apps"`（:2316/:2345）、`"Places"`（:983）均已包裹，核实通过。
- 残留英文集中在**演示/探针块**（非正式用户界面）：chrome.c:365 `"Sidebar"`、:373 `"Adaptive center"`、:452 `"Button"`、:656 `"Stroked"`、:661 `"Plain"`、:687 `"Title"`、:845 `"Item"`；低优先，可不动。

### 3.8 记事本（`gui/notepad.c`）结论

- 标题 :663/:712、保存弹窗 :493/:509-513、状态行 :272-283 均已包 `trs`，核实通过。
- 残留：notepad.c:785 `ro_mode_block("保存文档 / save document")` 为双语入参，本身已含中文；无 P1 缺口。探针串 notepad.c:627 不上屏。

---

## 4. 建议优先落地的 5 个最小改动

1. **接通「图标大小」设置项**（对应反馈①）：`gui_int.h` 导出 `gui_pref_iconsize()`，settings.c 补 getter；chrome.c `build_desktop_icons()` 按 0/1/2 档映射图标块（32/24/40）、条目尺寸与 pitch。默认档=现状像素，门禁零回归；切换后触发桌面重建。
2. **接通「字号」设置项**（对应反馈①）：导出 `gui_pref_fontsize()`；在 textlayout.c 字号解析收口处加档位偏置（默认档不偏移，小/大各挪一档），先作用于桌面标签、设置窗、文件管理器状态栏。
3. **任务管理器文案汉化**：taskmgr.c:159-181 列名/条标签（MEM→内存、DSK→磁盘、NAME→名称、STATE→状态、MEM(K)→内存(K) 等）补 `trs()` 包裹；状态枚举串 :48-51 低优先。
4. **文件管理器状态栏文案汉化**：filemgr.c:1377/1385/1393/1399-1401/1405 补 `trs()`；同步核实 `f->notice` ASCII 约束（中文渲染 `'?'`），在补 8px CJK 字模前 notice 维持英文。
5. **修重置按钮 + 安装错误文案**：`st_reset_click()`（settings.c:929-940）改为清空全部持久化键并重新应用主题/强调色；`install_strerror()`（install.c:132-148）错误串走 `trs()` 或中文映射，修掉向导结果页英文报错。

---

## 附录：核实方法与未决项

- **grep 证据**：`iconsize`/`fontsize`/`tint`/`experimental`/`devmode`/`startlog`/`notif`/`banner`/`sound`/`telemetry`/`personalize` 逐键全树检索，除 settings.c 外无消费者；`fontsize` 例外被 `cdeconf.c:136` 校验后丢弃（reserved）。
- **未决 / 本批未深入**：
  - `trs()` 在 bootscan 早期阶段的可用性与时序，需结合 lang 初始化链路确认（3.4/3.6 caveat）。
  - 8px 字模下 CJK 字形回落路径（filemgr notice / 任务管理器状态列）的字模缺口，属字体层工作，不在本报告补丁范围内。
  - 通知/隐私/高级三个未接线功能组，是否下线或补真实消费链路，需产品决策。
- **约束遵守**：本次只读分析；未修改 `kernel_v25/catos.iso`、未执行 build、未启动 QEMU 门禁。
