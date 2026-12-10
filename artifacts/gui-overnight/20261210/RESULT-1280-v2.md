# FM 取证数字台账 v2（2026-12-10 · 1280×1024 组）

> 分辨率由 FM_DIMS/FM_ISO 指定；不得拿 1280 图改名冒充 1024。

## 结构刀落位口径

结构代码提交已存在：`fbf1cf7（Finder 重构结构）、4222b6f（align_cross 布局塌陷修复）、5c15741（fm2-rects 矩形探针）`。实机验证进行中，待本批 shotfiles-* 图复核；未验证前不记为「做完」。

## FM:open

| cwd | n |
|---|---|

## ATA 扫描

```
[btime] 110ms A10 1
[btime] 110ms A11 0
[btime] 110ms A12 0
[btime] 110ms A13 0
```

## corner 几何

```
```

## FM:rect 块几何

```
```

## POS:fm 几何行

```
```

## FM:nav 导航

```
```

## 关键路径操作序列（可复现，对应图名）

1. 打开 `/`：命令 `gui files /` → FM 根目录（条目 n=?）；全屏图 `fm-1280-root.png`。
2. 切列表视图：点列表钮；列表图 `fm-1280-list.png`（需可数 ≥2 行）。
3. 切图标视图：点图标钮；图标图 `fm-1280-icon.png`（96px 网格，≥1 行单元可见）。
4. 右键条目：上下文菜单见图 `fm-1280-menu.png`（菜单项可数）；属性卡见图 `fm-1280-props.png`（Name/Type/Modified 分行、不透底）。

## 本批判废（2026-12-10 02:05）

**未通过：FM 未拉起，本组 4 张图全部判废**，留档 `discarded/v2-boot-miss/`，不得计入证据链。

- 串口无任何 `FM:open` / `FM:rect` / `POS:fm` / `[corner]` 行；guest 停在桌面壁纸 + Start 任务栏 + 光标。
- 启动轨迹：`S7 pkg repo seeded` 之后未出现 `S8 autostart done` / `S9 shell prompt ready`（基线旧 ISO 在 130s 有 S8/S9）。判断为启动卡在 `boot_autostart()` 之前/之中，键盘注入未被 shell 接收，FM 探针命令未派发。
- 待下一窗口先排 shell/autostart 阻塞（非 FM 渲染缺陷）；FM 修复代码（D1/D2/D3/D4/D5-a/D5-b/D5-c）**尚未经实机复核**，不得记为已通过。
- 图名：`fm-1024-{shotfiles,list,icon,props}-v2.png` / `fm-1280-{shotfiles,list,icon,props}-v2.png`（判废副本同目录）。

## 归因更正（02:12，启动回归证据）

**正确归属：启动回归（T-2026-12-10-08），不是 FM 渲染缺陷。** 上一判废段若读作"FM 渲染不通过"应予更正。

串口原文（无 S8/S9）：

- 1024 `serial-1024.log`：L87 `[btime] 1070ms S7 pkg repo seeded`；L92 `GUI:frame first=1 ...`；L273 `GUI:frame n=5431 us=35`；**无** `S8 autostart done`、**无** `S9 shell prompt ready`。
- 1280 `serial-1280.log`：L114 `[btime] 700ms S7 pkg repo seeded`；L119 `GUI:frame first=1 ...`；L300 `GUI:frame n=5431 us=36`；**无** S8/S9。
- 对照旧 ISO `serial-fm.log`：130030ms 有 `S8 autostart done` / `S9 shell prompt ready`。

结论：guest 卡在 shell `boot_autostart()` 阶段，GUI 帧仍在出（内核未死）；键盘注入未被 shell 接收，FM 探针命令未派发。FM 侧 D1/D2/D3/D4/D5-a/b/c 修复**未经实机复核**，待 02:45 放行、S9 可达后重拍。

## 定性再校正（03:05）

主线核对：主线 ISO `6e980a6` S7 750ms→S8 790ms 正常，**autostart 内核代码无回归**。本批阻塞定位为盘内 `/etc/autostart` 的 `gui` 命令进桌面主循环永不返回，属**磁盘脚本状态差异**，非 FM 渲染、非 `0c27194` 回归。1280 组四张本窗口未拍，待下一轮用主线 scratch + 探针 ISO 复核。
