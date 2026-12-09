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
