# FM 取证数字台账 v2（2026-12-10 · 1024×768 组）

> 分辨率由 FM_DIMS/FM_ISO 指定；不得拿 1280 图改名冒充 1024。

## 结构刀落位口径

结构代码提交已存在：`fbf1cf7（Finder 重构结构）、4222b6f（align_cross 布局塌陷修复）、5c15741（fm2-rects 矩形探针）`。实机验证进行中，待本批 shotfiles-* 图复核；未验证前不记为「做完」。

## FM:open

| cwd | n |
|---|---|
| / | 18 |
| / | 18 |

## ATA 扫描

```
[btime] 110ms A10 1
[btime] 110ms A11 0
[btime] 110ms A12 0
[btime] 110ms A13 0
```

## corner 几何

```
[corner] id=7 x=152 y=144 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=152 y=144 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=152 y=144 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=152 y=144 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=152 y=144 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=152 y=144 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=152 y=144 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=152 y=144 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
```

## FM:rect 块几何

```
```

## POS:fm 几何行

```
POS:fm idx=0 x=0 y=0
POS:fm idx=0 x=0 y=0
```

## FM:nav 导航

```
```

## 关键路径操作序列（可复现，对应图名）

1. 打开 `/`：命令 `gui files /` → FM 根目录（条目 n=18）；全屏图 `fm-1024-root.png`。
2. 切列表视图：点列表钮；列表图 `fm-1024-list.png`（需可数 ≥2 行）。
3. 切图标视图：点图标钮；图标图 `fm-1024-icon.png`（96px 网格，≥1 行单元可见）。
4. 右键条目：上下文菜单见图 `fm-1024-menu.png`（菜单项可数）；属性卡见图 `fm-1024-props.png`（Name/Type/Modified 分行、不透底）。

---

## 03:16 监工复验：provenance + 函数级定位（静态核查，未造新 ISO）

### A. 留存帧对应镜像 provenance

留存有效帧（1024×768，根目录图标视图）：
- `fm-1024-shotfiles-v2.png`（03:01:49）、`fm-1024-icon-v2.png`（03:02:09），同源重复帧。
- 串口 `serial-1024-v2.log`：`GFX:mode=1024x768x32 src=bochs`；`FM:win sw=1024 sh=768 w=720 h=480`；`FM:open idx=0 cwd=/ view=icon n=18`；`[corner] id=7 x=152 y=144 w=720 h=480`。

| 项 | 值 |
|---|---|
| 拍摄所用镜像（推断） | `kernel_v25/catos-1024x768-probe.iso`，size 12,668,928 B，mtime 2026-12-10 02:57:34 |
| 构建命令（探针 1024） | `GFX_MODE=1024x768 FM_PROBE=1 sh build.sh iso`（`FM_PROBE=1` 注入 `-DCATOS_FM_PROBE`；`GFX_MODE=1024x768` → `-DCATOS_FORCE_W=1024 -DCATOS_FORCE_H=768`） |
| HEAD 全 hash | `77cf237ae596b23ab40e166cdc9a8f443068992c` |
| HEAD subject | `docs(fm): 1280 台账同步 03:05 定性校正（盘脚本 gui 阻塞，非回归）` |
| HEAD 提交时间 | 2026-12-10 03:05:45 +0800 |

**是否含 `7832f6b`（D2 属性卡 + D4 状态栏 ASCII 提交）**：**含**。
- `7832f6be877d6b6f847c2ac91fb11bde8571011e` 提交时间 2026-12-10 01:20:24 +0800；
- 探针 1024 ISO 构建时间 02:57:34，晚于该提交 1h37m；D4 的 ASCII 修复已编入此 ISO。
- 因此图上状态栏计数前的残字**不能**用"`7832f6b` 还没编进去"解释；见 C 节，根因是未初始化栈缓冲前缀。

> 证据缺口：现存串口未回显 ISO 文件名，上表"所用镜像"由帧时间(03:01)晚于 probe ISO(02:57:34)、且非探针 1024 ISO(02:49:14)推断。下一轮重建探针镜像后，需在串口首行回显 ISO 路径固化 provenance。

### B. D1–D5 函数名 + 行号映射（当前工作树，HEAD 77cf237 后本轮改动）

源文件：`kernel_v25/src/gui/filemgr.c`（除注明外）；图标表：`kernel_v25/src/gui/icons.c`。

| 缺陷 | 常量/函数 | 行号 | 说明 |
|---|---|---|---|
| D1 列头叠首行 | `FM_HEAD_H` 定义 / `FM_HEAD_GAP` 定义 | 51 / 52 | 列头独立高度 32、头下间距 8 |
| D1 | `fm_content_render` 列表分支 | 1044（列头底条填充）、1047（头下分隔线）、1054（首行 `ry = c->y + FM_HEAD_H + FM_HEAD_GAP + r*FM_ROW_H`） | 首行起点已=列头底+8 |
| D2 属性卡叠字/截断 | `fm_content_render` info_mode 面板 | 1095 起；1103 不透明底填充；1104 圆角卡；1097 `maxw = c->w - 32`；1098 `w = 360; if (w > maxw) w = maxw`；行距 `ry += 26`（1114/1119/1126/1133）；按宽省略 `fm_ell(line, textw, …)`（1112/1117/1124/1131/1136） | 面板画在列表行之后，pad 16 |
| D3 图标标签挤压 | `FM_GRID_H` / `FM_GRID_W` / `FM_GRID_GAP` | 53 / 54 / 55 | 单元 96×104，格间距 8 |
| D3 | 纵向真分配常量（本轮新增） | 56 `FM_GRID_ICON_ZONE 64`、57 `FM_GRID_NAME_ROW 18`、58 `FM_GRID_TYPE_ROW 14` | 64+8+18+14=104 |
| D3 | `fm_content_render` 图标网格 | 1001 `icon_y`、1005 `name_y`、1011 `type_y`（旧值 icon gy+12 / name gy+60 / type gy+82，本轮改为真分配） | 单元内 y：`icon_y=gy+(64-32)/2=gy+16`；`name_y=gy+64+8=gy+72`；`type_y=name_y+18=gy+90`；探针行 `FM:cell y0=… icon_y=… name_y=… type_y=…`（`#ifdef CATOS_FM_PROBE`，默认零插桩） |
| D4 状态栏残字 `?` | `fm_status_render` | 1247 起；首段 1255 计算 `y`、1270 清空 `s`、1271 `fm_dec_cat`、1272 `xcat " items"`、1273 `fm_draw`；其余段 1276 起 | 见 C 节根因 |
| D5-a 侧栏缩进 | `FM_SB_PAD` 定义 / 使用 | 46；使用 886（标题前卡）、894（活动条目卡）、895（目录图标） | 侧栏标题/条目统一左缩进 8 |
| D5-b 导航箭头字形 | `icons.c` `ICON_GLYPH[12][16]` | 表 16；下标 10 back（67–71）、下标 11 fwd（72–76）；消费点 filemgr.c 754（back）、758（fwd） | 左/右箭头内置字形 |
| D5-c 窗口尺寸/居中 | `fm_win_size` | 75–82；调用点 `fm_open` 1535 附近 `FM:win sw=… sh=… w=… h=…` | 1200 宽以上 1000×700，否则 720×480；死守 <320/240 或过小回退 720×480；窗口居中由 corner 几何佐证（见 E） |

### C. D4 前置残字定位（三路径排查，定论前 D4 记「未通过」）

放大留存帧状态栏首段（`/tmp/status_left.png`，7×）：`18` 前确为**两个 `?` 占位字形**。

排查：
1. **render 之前是否另画图标/字形**：已核 `fm_status_render`（1247–1288），首段前只有背景/填充，无 `icon_glyph_run` 之类；**排除**前置图标落 `?`。
2. **块边框/圆角遮罩把首字符切半**：状态栏块 `fm_card`/圆角只裁外沿，切半只会丢像素不会产 `?` 字形；且放大图是完整 `?` 轮廓；**排除**遮罩切字。
3. **`f->status` 另一条路径被绘制**：`fm_update_status`（418–425）写 `f->status`，但全库检索**未见任何渲染 `f->status` 的点**，属死串；**排除**。

**根因（代码复核坐实）**：`fm_status_render` 首段 `char s[120]` 是**未初始化栈缓冲**；`fm_dec_cat` → `xcat` 经 `xlen(d)` 读缓冲长度，未清缓冲区尾是垃圾字节，数字被追加到垃圾串之后，垃圾 UTF-8 字节在 8px 档回落成 `?` 前缀（对应辅助函数 `xlen` 152、`xcat` 158、`fm_dec_cat` 163、`fm_u8` 非 ASCII 回落 `?`）。**不是格式串问题，也不是缺字表未更新。**
- 修复：首段绘制前先 `xcopy(s, sizeof(s), "")` 清空（1270 行）；其余三段各自以 `xcopy`/`xcat "Free "` 起头，无此问题。
- **D4 结论：未通过**（代码已修，待下一轮探针镜像实机复核：状态栏应为 `18 items`，无前置 `?`）。

### D. D3 行距复核

留存帧标签紧贴图标底座（视觉 2–3px）。旧代码：图标 `gy+12`（32px 高，底约 gy+44）、名称 `gy+60`、类型 `gy+82`；图标区与名称行间距未按 64/8/18/14 真分配。
- 本轮改为常量真分配：图标区 64（图标居中 `gy+16`）、间距 8、名称行 18（`gy+72`）、类型行 14（`gy+90`），单元总高 104。
- 下一轮探针镜像串口应出 `FM:cell y0=… icon_y=… name_y=… type_y=…`，按此核对图标底与名称基线间距；**D3 结论：未通过（代码已修，待实机复核）**。

### E. 面包crumb 与窗口边界像素复核

**面包crumb**：`fm_toolbar_render` breadcrumb 分支 788–804 确实执行。根目录 `cwd=/`，`crumbs[0]="/"`；放大工具栏（`/tmp/toolbar_zoom.png`）左 back`<` / fwd`>` 后那个独立斜杠就是根目录 crumb `/`，**路径分支未被顶掉**；根目录本就只有 `/`，不存在"路径文字缺失"。

**窗口居中（像素实测，非串口推断）**：PIL 扫留存帧（1024×768，y 100–700 排除任务栏），窗口内容边界：
- x：152 … 871（宽 720）；y：144 … 623（高 480）。
- 理论居中：`(1024-720)/2 = 152`、`(768-480)/2 = 144`，与实测一致；侧边上/下扫描 152/871、144/623 因圆角内缩，首/末行内容为 160…863，属正常圆角裁切。
- **结论：这张 1024 帧是 720×480 居中**，不是 715×475 贴左上。若台账里出现"贴左上 715×475"结论，对应另一张 1280 图，不得套到本帧；下一轮须在 RESULT 里逐图对齐"哪张图对应哪条结论"。

### F. exit 143 记录状态

现存 artifacts（`serial-1024*.log`、`serial-1280.log`、`serial-diag.log`、`window-run.log`）**均未检索到 `exit 143` / SIGTERM 原文片段**；该次出口码记录未留档，无法在本轮复述原文。待下一轮从 harness 出口码复核：若确属 VM 重启连坐，之后统一"构建一次 + `--no-build` 复用"，避免每次重构建。

### G. 本轮未闭环 / 下一轮待复核

- 1024 列表视图帧、属性卡帧；1280 四张；`POS:fm` 探针恒返 0,0（真实位置以 corner 为准）。
- 状态栏首段计数前缀、导航 `‹/›` 字形、列表 ≥2 行、属性卡 Name/Type/Modified 分行，均待实机复核。
- `/bin` 37 条目枚举、≥60 字符 LFN 长名样本；`g_disp_w/h` 1280 分支回写（1024 下 `FM:win sw=1024 sh=768` 正常，未出现 800×600）。
- 探针 ISO 已在 03:20 用当前源码重建（见 H 节）；旧 `catos-1024x768.iso`（02:49，插桩撤回前）作废，勿再取证。
- 纪律：本轮按监工指令只构建探针镜像各一次；不 push、不直连 monitor、不 pkill、不改门禁判据。


### H. 03:20 探针镜像构建 + 镜像指纹（宿主侧，未起 VM）

**构建命令**（各一次，未重复造版）：
- 1024 探针：`GFX_MODE=1024x768 CATOS_FM_PROBE=1 BUILD_TAG="1024-probe-0320" sh build.sh iso`，日志 `build-1024.log`，RC=0。
- 1280 探针：`GFX_MODE=1280x1024 CATOS_FM_PROBE=1 BUILD_TAG="1280-probe-0320" sh build.sh iso`，日志 `build-1280.log`，RC=0。

**门禁 strict**（`python3 tools/check_link_layout.py build/kernel.pe --strict`）：1024 RC=0、1280 RC=0；日志内 `[link] layout OK: syscall-path tables are below the arena window.`。

**产物清单**（size 均 12,668,928 B）：

| ISO | mtime | md5 | 指纹 tag（串口 `ISO:`） | 说明 |
|---|---|---|---|---|
| `catos-1024x768-probe.iso` | 2026-12-10 03:20:45 | `faa5c618d264926f734a6d4b5cab6a35` | `1024-probe-0320` | 1024 探针，下一轮 1024 取证用 |
| `catos-probe.iso` | 2026-12-10 03:21:39 | `585f29fa364b5fc77c8cd2787c0fd7d2` | `1280-probe-0320` | 1280 探针，下一轮 1280 取证用 |
| `catos.iso` | 2026-12-10 03:21:36 | `585f29fa…`（同 1280 探针） | `1280-probe-0320` | 与 `catos-probe.iso` 同副本 |
| `catos-1024x768.iso` | 2026-12-10 02:49:14 | `c2423792a7baf45d831ef9ad3e291dd7` | 无（`iso-unknown`） | 旧非探针，插桩撤回前，作废勿取证 |

**指纹机制**：`build.sh` 把 `BUILD_TAG` 编成 `-DCATOS_BUILD_TAG="…"`；`kernel.c` 在 `K0` 后 `ser_write("ISO:")` + tag + `\n`。默认分支不带标签时回退 `iso-unknown`，行为与主线一致。两个探针 tag 已在 ISO 二进制内 `strings` 校验各命中 1 次、互不串。

**构建日志末屏摘录**：

`build-1024.log`：
```
OK -> build/kernel.bin
[link] _bss_end = 0x01a21238  arena window = [0x02000000, 0x02800000)
[link] layout OK: syscall-path tables are below the arena window.
== building catos.iso ==
using patch_work_iso.py (proven GRUB template)
kernel.bin;1 1901728 bytes, 929 sectors, will be at LBA 5237
OK -> /home/user/work/catos-ui/kernel_v25/catos.iso (12668928 bytes)
OK -> catos.iso
```

`build-1280.log`：
```
OK -> build/kernel.bin
[link] _bss_end = 0x01a21238  arena window = [0x02000000, 0x02800000)
[link] layout OK: syscall-path tables are below the arena window.
== building catos.iso ==
using patch_work_iso.py (proven GRUB template)
kernel.bin;1 1901728 bytes, 929 sectors, will be at LBA 5237
OK -> /home/user/work/catos-ui/kernel_v25/catos.iso (12668928 bytes)
OK -> catos.iso
```

**进程清查**：构建后 `pgrep qemu-system` 空、`pgrep -f drive_fm` 空；残留 `/tmp/catos-qemu.lock` 已清。待命，待放行后一次跑完 1024 四张 + 1280 四张（含 list/props）。

**D4/D3 状态**：代码已修、待实机复核，**未记通过**；`T-1210-08`（盘脚本 gui 阻塞，非回归）、`T-1210-09`（D5-c disp_w 时序）继续挂账。
