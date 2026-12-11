# CatOS 开始菜单 / 任务栏 / 内置图标（1211 壳线）交付报告

- 工作树：`/home/user/work/wt-1211-shell`
- 分支：`feat/ui-shell-1211`（基线 `20786e5`）
- 改动文件：`kernel_v25/src/gui/chrome.c`、`src/gui/icons.c`、`include/gui/tokens.h`、`src/gui/desc.c`、`build/apps.list`
- 构建：`cd kernel_v25 && sh build.sh kernel`；ISO：`sh build.sh iso`

## 一、D 开始菜单（Windows 11 范式）

| 需求 | 实现 | 取证 |
| --- | --- | --- |
| 顶部搜索框，输入过滤列表，回车启动首个命中项 | `menu_search` 过滤中英文标签（`menu_match` 同时比对 zh 标签与 en 名）；`menu_key` Enter 行无选中时落到 `menu_nth_active(0)` 首个命中项 | `menu-search.png`（搜索词 `c`，命中计算器/画布演示）；串口 `MENU:nav rows=4` |
| 「已固定」网格（图标+名称，2~3 列），点图标启动 | 固定区按 3 列瓷砖布局（`menu-pins` 网格），点击走 `shell_focus_or_launch` | `menu-pinned.png` |
| 「所有应用」可滚动、按名排序、列出全部内置 GUI 应用 | 先按英文名（忽略 `&` 与大小写）插入排序，再按首字母分组；列表超高由菜单 `OVF_SCROLL` 内部滚动 | `menu-default.png`、`menu-scroll.png`（tall 档滚到底部） |
| 底部用户卡 + 电源（关机/重启走既有 power 路径） | 页脚：用户标识 + 重启 / 关机；两者共用 `on_menu_row` 的 dirty-notepad 保护后调 `sys_shutdown(mode)`，重启 `mode=1` | `menu-default.png` 页脚「重启(R) / 关机(Q)」 |
| 键盘导航：开始按钮/方向键移动焦点，回车启动，Esc 关闭，可见焦点环 | `menu_key`：Up/Down 在可激活行间迁移（分隔行跳过），Enter 激活，27(Esc) 关闭；`menu_paint_sel` 选中行用选中底/选中文字反色（`sel_bg/sel_fg`），失焦回落角色色 | `menu-search.serial`：`MENU:row 0 sel=1 计算器` → `after-down sel=1 画布演示`；焦点蓝条见各菜单截图 |
| 动画：复用 anim.c、不引入浮点 | 未启用滑出/收起动画：`anim.c` 全程定点（v1000 插值，无浮点），菜单根块预留 `anim_ms/mask/ease`；本期为保护 `stack-menu`/`pixel` 布局门不挂动画，留待后续开启 | 代码路径已具备，无浮点引入 |

## 二、E 任务栏

| 需求 | 实现 | 取证 |
| --- | --- | --- |
| 固定到任务栏：菜单/固定项右键或「固定」动作；持久化到 `/etc`；只读预览态拦截并提示 | 固定列表走配置层 `cfg.c`：`/etc/taskbar.cfg`，key `pins`（逗号分隔动作码）；`pins_load` 启动读回，`pins_save` 原子写 `.bak`；预览/ISO 只读态 `pin_ro=1`，`pins_save` 提前返回并串口 + 控制台提示，不写盘、不假报成功 | `preview-ro.serial`：`PREVIEW:mode=preview`、`ROMODE:preview-on`、`PIN:read-only session, memory-only`、`PIN:read-only, not persisted`、`GUI:pins n=4 ro=1` |
| 每个内置应用独立图标（不共用字形），32/16 两档可辨 | 菜单/任务栏/图标表共用 `icons.c` 字形索引；12 起为应用专用槽（notepad/files/browser/term/calc/taskmgr/canvas/installer），图片复用画框 9、设置复用滑杆 2；`b_icon` 守卫由 `<10` 放宽到 `<ICON_APP_MAX` | `app-icons.png`（10 个应用 32px 拼图） |
| 任务栏按钮：运行态指示，点击切换最小化/还原；固定项未运行也显示 | 固定项常驻；在跑实例单独成按钮；`tb_app_running` 标记固定项运行态（面板底 vs 任务栏底）；`tb_btn_click`：已激活且未最小化 → 再点最小化（`mined/visible=0`），否则 `gui_focus_set` 聚焦/还原 | `taskbar-running.png`：4 固定项 + 在跑记事本按钮 |
| ISO 不再内置非 GUI 必要应用 | 见第三节裁剪清单 | 见下 |

### 内置应用图标对照（`app-icons.png`）

记事本（线条）/ 文件（文件夹）/ 图片（画框+指针）/ 浏览器（地球）/ 设置（三滑杆）/
终端（窗口 `>_`）/ 计算器（键盘格）/ 画布演示（调色板色点）/ 任务管理器（柱图）/ 安装器（光盘）。

## 三、ISO 内置清单裁剪（apps.list 单源，build.sh 与 gen_builtin.py 共读）

### 保留在 ISO 预装（2）

| 应用 | 保留理由 | 门禁影响 |
| --- | --- | --- |
| `vprobe` | ring3 探针，`vprobe` 门唯一被测程序 | 必需 |
| `e3probe` | e3 门 badptr/parent 用例唯一被测程序 | 必需 |

### 移出默认内置（45；源码保留在 `extapp/`，开发态可按需编译，不由 ISO 预装）

**A. 演示 / 占位 / 打印类（17）**
`hello`、`demo`、`sysinfo`、`spinner`、`gfxdemo`、`zhdemo`、`netinfo`、`hw`、`adofai`、
`memlog`、`benchrt`、`blkgen`、`fpu`、`locale`、`t1`、`ocntools`、`calc`（CE 版计算器；
GUI 计算器是原生窗口，不依赖此 CE）。
理由：纯命令行演示/打印/占位，非桌面必需；GUI 应用由原生窗口提供，不经过这些 CE。

**B. 自测 / 探针 / 攻击样例（26，host 侧回归与 `ce_sim` 使用）**
`crash`、`stackovf`、`perms`、`mmaptest`、`mmap`、`allocprobe`、`heaptest`、`go`、`cc`、
`sndtest`、`sink_ce`、`captest`、`dektest`、`cap2test`、`punctest`、`dltest`、`share_a`、
`share_b`、`share_parent`、`rel8test`、`threads`、`preempt`、`heap`、`fwprobe`、`pecho0`、
`pecho7`、`posixtest`。
理由：内核/ABI/并发/内存/权限等开发期探针与攻击样例，host 回归脚本直接编译或读 `extapp/bin`，
不进入桌面运行时。

**C. 网络 CLI（1）**
`curl`。理由：命令行网络工具，非 GUI 桌面必需。

### 门禁影响结论

- `ce` 门：`ce_gate.py` 现场编译 `atk_pipe`（L38-48），不引用被移出项。
- `e3` 门：仅启动 `/bin/e3probe.ce`；`vprobe` 门：仅启动 `/bin/vprobe.ce`。
- GUI 门 `pixel / drag / dedup / kinds / stack-region / stack-flip / stack-ztwo / stack-window / stack-menu` 与 `link` 均不启动 CE。
- **结论：本次裁剪不影响 14 门禁**；被移出 `.c` 源码与 `build_ce.sh` 保留，host 侧回归可按需重建对应 `.ce`。

## 四、取证清单（`artifacts/startmenu-1211/`）

| 文件 | 状态 |
| --- | --- |
| `menu-default.png` / `.serial` | 菜单默认态：搜索框 + 全部应用 + 页脚电源 |
| `menu-pinned.png` / `.serial` | 固定网格（3 列）+ 任务栏固定项 |
| `menu-search.png` / `.serial` | 搜索命中态；键盘导航 `MENU:nav` + `after-down` 打点 |
| `menu-scroll.png` / `.serial` | 全部应用滚动态（tall 档滚到底） |
| `taskbar-pinned.png` / `.serial` | 固定项（内存态，只读会话不写盘） |
| `taskbar-running.png` / `.serial` | 固定项 + 在跑记事本运行按钮 |
| `app-icons.png` / `.ppm` | 10 个内置应用 32px 图标拼图 |
| `preview-ro.png` / `.serial` | 预览只读态拦截：`ro=1`、`read-only`、不写盘 |
| `shots2.py` | 取证驱动（复用 `qemu_driver`，闸门 `qemu_window.sh`） |

## 五、已知限制 / 未竟项

1. **跨重启持久化未做无头往返验证**：`pins_save` 走 `cfg_set` 写 `/etc/taskbar.cfg`，`pins_load` 启动时读回；headless 探针在 FS 未就绪阶段种子固定项时，写回被 `CFG:write-fail stage=not-ready` 拦住（属启动时序，非只读拦截）。真实桌面会话 FS 就绪后写入路径已就绪；跨会话读回复用同一份 `pins_load`。
2. **菜单开/关动画未挂**：定点动画能力在 `anim.c`，本期未在菜单根块启用，以保护布局/像素门。
3. **开始键硬件绑定**：开始按钮点击开合；方向键/回车/Esc 键盘导航已闭环；物理 Super/开始扫描码到菜单开合的全局绑定未在本轮接入。
4. `calc`/`go`/`cc` 等 CE 与对应 GUI 窗口同名或近名，裁剪只移 CE 预装，不影响原生 GUI。
