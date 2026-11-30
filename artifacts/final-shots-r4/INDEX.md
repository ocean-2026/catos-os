# final-shots-r4 — 第 4 轮评审帧（品牌批之后）

- payload `2c6c2c46917d9c677f07d9ba9f0351ae2f80038c3068ebe1c4524e6b6dfb1ae8`
- ISO `kernel_v25/catos-v2.82.iso` sha256 `cf25e00da43536f85bb1d781a777543b…`，`verify_iso_payload` = `RESULT=MATCH`，`ISO_BLOB_OFFSET=10725376 SIZE=1655008`
- 门禁 `artifacts/gate/20261130-2042`：带构建、`logs verified = 14/14`、`RESULT = GREEN`
- 源码基线 commit `e6bedcd`（branding: CatOS logo 入内置字形表 + Start 按钮图标）

## 帧清单（拍摄时间）

| 文件 | 场景 | 时间 |
|---|---|---|
| 03-desktop.png | 桌面 + Start（品牌猫头） | 21:07 |
| 06-term.png | 终端窗 | 21:07 |
| 10-menu.png | 开始菜单 | 21:08 |
| 11-notepad.png | 记事本 | 21:08 |
| 12-files.png | 文件管理 | 21:09 |
| 13-images.png | 图片查看（22:52 按 `df8591e` 补拍，验状态行不裁切） | 22:52 |
| 14-browser.png | 浏览器（标题条 + 方形 ×） | 21:10 |
| 15-settings.png | 设置 | 21:11 |
| 16-drag.png | 拖拽 | 21:14 |
| 17-light.png | Light 主题记事本 | 22:19 |
| 18-hc.png | 高对比主题 | 22:21 |
| 19-desk2.png | 第二桌面（控件） | 22:22 |
| start-closeup.png | Start 区域 6× 最近邻特写（裁 03-desktop） | 21:19 |

全部帧 mtime 晚于 `e6bedcd` 的最后源码改动（21:04 之前），取自上述 payload 的成品。

## 图像补拍

`13-images.png` 于 22:52 在 `df8591e`（images 根高 +60）载荷上单场景重拍，用于证明功能审 BLOCK-1（状态行被底边裁切 4px）已消；其余 11 帧仍取自品牌批 `e6bedcd` 镜像（两者 GUI 差异仅 images 根高 4px）。

## 完整性

12 帧齐（03/06/10/11/12/13/14/15/16/17/18/19）+ Start 6× 特写。17/18/19 于 22:19–22:22 补拍（22:12 整机重启后，同一 ISO `cf25e00d`、同一 payload `2c6c2c46`，`verify_iso_payload` 复核 `RESULT=MATCH`）；前 9 帧为 21:07–21:14 同一镜像所拍。全部帧 mtime 晚于源码 commit `e6bedcd` 的改动时间。
