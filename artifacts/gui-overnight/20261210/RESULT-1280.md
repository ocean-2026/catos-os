# FM 取证数字台账（2026-12-10 · 1280×1024 组）

> 1024×768 组本夜取消（窗口让给应用线），本台账仅 1280 组；1024 组待下一窗口，不得拿 1280 改名冒充。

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
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=20 x=20 y=484 ri=-1,-1,-1,-1 r=8,8,8,8 mode=cap2 w=176 h=168 bw=0 straight=160
[corner] id=20 x=20 y=484 ri=-1,-1,-1,-1 r=8,8,8,8 mode=cap2 w=176 h=168 bw=1 straight=160
[corner] id=21 x=24 y=488 ri=-1,-1,-1,-1 r=8,8,8,8 mode=cap2 w=168 h=32 bw=0 straight=152
[corner] id=22 x=24 y=520 ri=-1,-1,-1,-1 r=8,8,8,8 mode=cap2 w=168 h=32 bw=0 straight=152
[corner] id=23 x=24 y=552 ri=-1,-1,-1,-1 r=8,8,8,8 mode=cap2 w=168 h=32 bw=0 straight=152
[corner] id=24 x=24 y=584 ri=-1,-1,-1,-1 r=8,8,8,8 mode=cap2 w=168 h=32 bw=0 straight=152
[corner] id=25 x=24 y=616 ri=-1,-1,-1,-1 r=8,8,8,8 mode=cap2 w=168 h=32 bw=0 straight=152
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=0 straight=696
[corner] id=7 x=8 y=8 ri=-1,-1,-1,-1 r=12,12,12,12 mode=cap2 w=720 h=480 bw=1 straight=696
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
FM:nav path=/appdevel hist=1
```

## 关键路径操作序列（可复现，对应图名）

1. 打开 `/`：命令 `gui files /` → FM 根目录（条目 n=18）；全屏图 `shotfiles-root.png`。
2. 切列表视图：点列表钮；列表图 `shotfiles-list.png`（需可数 ≥2 行）。
3. 切图标视图：点图标钮；图标图 `shotfiles-icon.png`（96px 网格，≥1 行单元可见）。
4. 右键条目：上下文菜单见图 `shotfiles-menu.png`（菜单项可数）；属性卡见图 `shotfiles-props.png`（Name/Type/Modified 分行、不透底）。

## 01:13 批次实机观察（复核基线，未通过项）

### 有效图
- `shotfiles-list.png`：列表视图，内容区多行可见（appdevel/bin/boot/desktop/dev/...）；**D1** 列头与首行仍有糊叠，**D4** 状态栏计数段首字符缺字占位（`?18 items`）。
- `shotfiles-menu.png`：右键上下文菜单，5 项 Open/Rename/Delete/New folder/Properties，卡片可读。

### 判废图（留档 `discarded/`，原因见 README）
- `shotfiles-root.png`：FM 未拉起（壁纸+任务栏+光标）。
- `shotfiles-icon.png`：FM 未拉起。
- `shotfiles-props.png`：属性卡未出，误开 Notepad 打开了选中文本条目（fm2-props 探针未停留在属性面板）。

### 观察到的缺陷（对应 D 清单，代码已修待复拍）
- **D1** 列表列头与首行重叠（"N??ified" 糊成一团）：列头需独立高度 + 8px 间距。
- **D2** 属性卡无底、文字与列表互叠、右边界截断；需不透明底 + pad/行距 + 宽自适应。
- **D3** 图标视图标签压图标、名称/类型挤一坨；需单元分行 + 省略号。
- **D4** 状态栏 `?18 items` 缺字占位；状态栏改 ASCII。
- **D5**（延后）：1280 窗口尺寸/导航按钮字形/侧栏缩进，本轮未动。

### 串口事实
- `FM:open / n=18`（2 次）；A10=1，A11/A12/A13=0；`FM:nav path=/appdevel hist=1`。
- 本批未触发 `fm2-rects`，`FM:rect` 行缺失；复拍序列需补矩形探针。
- 待下一次窗口：修复后重拍 `shotfiles-{root,list,icon,menu,props}-v2`，逐条对照本文件判据。
