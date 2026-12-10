# FM 取证数字台账（2026-12-10，1280×1024 组）

> 闸门：`tools/qemu_window.sh run ui 10 -- python3 .../drive_fm.py shots`；锁 `/tmp/catos-qemu.lock`。
> 窗口状态：ACQUIRED 00:30 → RELEASED 00:33，rc=0，单次 ≤11 分钟；未直连 qemu、未 pkill。

## 1. 磁盘完整性（原镜像只读基准，禁止污染）

| 对象 | size（B） | mtime（epoch） | 结论 |
|---|---|---|---|
| `kernel_v25/catos_disk.img` 跑前 | 67,108,864 | 1796825380 | 基准 |
| `kernel_v25/catos_disk.img` 跑后 | 67,108,864 | 1796825380 | **未变**（size/mtime 一致） |

- 取证挂载的是 scratch 副本：`/tmp/fm-20261210-scratch.img`（由原盘 `cp` 生成，rw；tour 探针在 `/Wdemo` 写夹具）。
- 注：scratch 副本必须落 `/tmp`（ext4）；hpvs_fs 上 QEMU 写锁 fcntl 取不到，`Failed to get "write" lock` 后立刻 rc=1（本轮首次失败即此因，已在 harness 注释与路径上修正）。

## 2. ATA 扫描（串口）

| 槽位 | 值 | 含义 |
|---|---|---|
| A10 | 1 | IDE slot 0 有盘（scratch 副本挂盘成功） |
| A11 | 0 | 空 |
| A12 | 0 | 空 |
| A13 | 0 | 空 |

`ahci: no AHCI controller (ATA PIO remains the disk path)`；`V1 FAT cache loaded`。

## 3. FM:open 枚举台账

| cwd | n | 次数 | 备注 |
|---|---|---|---|
| `/` | 18 | 4 | 根目录枚举 >0，P0-A 不再恒 0 |
| `/Wdemo` | 2 | 1 | tour 探针种植夹具后进入 |
| `/bin` | — | 0 | **未拍到**：`files /bin` 未导航到 /bin，无 `/bin` 枚举计数（预期 37） |

- 串口 `FM:open` 共 5 次；9 个案例中 4 次未拉起 FM（见 §5 判废）。
- tour 步骤：enter / back / openfile / list / sort / wheel 全部 seen。
- 未出现 `FM:viewmode` / `FM:search` 串口行（视图切换、搜索未被探针触发）。

## 4. 窗口几何（`[corner]` 日志）

- 主窗口 id=7：`x=8 y=8 w=720 h=480`（r=12，straight=696），P0-B 拉伸已消失。
- 级联第二实例 id=20：`x=8 y=500 w=720 h=480`（FM 多实例池 + 级联摆放正常）。
- 窗口实测几何与设计基准 720×480 一致；不再是旧取证的 720×896。

## 5. 逐图校验（IHDR + 判废）

| 截图 | IHDR | 颜色数 | 判定 | 观察 |
|---|---|---|---|---|
| `discarded/fm-1280-root-bin.png` | 1280×1024 | 6 | **判废** | 仅壁纸+任务栏+光标，无 FM 窗口（案例 `files /bin`） |
| `fm-1280-list.png` | 1280×1024 | 41 | 有效 | 列表视图；内容区仅可见 1 行（appdevel），状态栏 `18 items / 1 selected / Free 63.2 MB / Name ^` |
| `discarded/fm-1280-icon.png` | 1280×1024 | 6 | **判废** | 空白（壁纸+任务栏+光标） |
| `fm-1280-sort-size.png` | 1280×1024 | 41 | 有效 | 列表视图；可见 1 行（var）；状态栏排序键 `Size ↓` |
| `discarded/fm-1280-menu.png` | 1280×1024 | 6 | **判废** | 空白 |
| `fm-1280-props.png` | 1280×1024 | 45 | 有效（有缺陷） | Properties 弹层；Name/Type/Modified 文字叠行 |
| `fm-1280-sidebar-collapsed.png` | 1280×1024 | 45 | 有效（有缺陷） | 侧栏**未折叠**，仍叠 Properties 弹层；案例名与实际画面不符 |
| `discarded/fm-1280-empty.png` | 1280×1024 | 6 | **判废** | 空白；空态「此文件夹为空」未拍到，无法核对空态文字与内容区是否重叠 |
| `fm-1280-tour.png` | 1280×1024 | 47 | 有效 | 单选中图标单元（`appdeve...` / Folder） |

判废规则：壁纸/任务栏/光标无窗口的图不进证据链；6 色图即此类。判废图已移入 `discarded/` 子目录，不进文档引用。

## 6. 工具栏 / 侧栏 / 空态观察（有效图内）

- **工具栏三段**（面包屑 / 视图切换 / 搜索）：有效图中**仅见 ←/→ 导航箭头**；面包屑路径、视图切换按钮、搜索框均未在画面出现（代码 `fm_toolbar_render` 已绘制这三段，疑似块宽/坐标或裁剪渲染问题，待代码侧复核）。
- **侧栏**：可见 4 项 —— Root、Programs(/bin)、Config(/etc)、Home(/home)；Samples、Wtest 因目录不存在隐藏。折叠态未拍到（`sidebar-collapsed` 实际未折叠）。
- **空态**：未拍到（`fm-1280-empty.png` 判废），空态文案与压字与否无法判定。
- **内容区枚举渲染**：状态栏报 18 items，但内容区只渲染 1 行/1 个图标单元，其余条目不可见（疑似行布局/裁剪或滚动定位问题，待复核）。
- **弹层叠字**：Properties 弹层 Name/Type/Modified 三行相互叠压（`Type: appdevel / Folder` 双写、Modified 行重复）。

## 7. 缺口 / 未闭环项

1. `/bin` 枚举计数未取到（0 次导航）；需重跑补拍 `/bin` 列表。
2. 1024×768 整组未建（`GFX_MODE=1024x768` 构建 + 第二组截图）；`T-2026-12-10-01` 闭环条件是两组都真，1280 一组不算闭环。
3. 工具栏右段（搜索/视图切换/面包屑）未入图；内容区 18 条仅渲染 1 行；Properties 弹层叠字；侧栏折叠态/空态未拍到。
4. 4 张判废图需在 harness 焦点/时序问题修复后重跑（esc 关窗后下一次命令按键未落到命令栏，部分案例未拉起 FM）。
5. 样本种植（目录 / `.txt` / ≥60 字符 LFN 长名）尚未落 scratch 盘；LFN 创建写路径能力未核实。
