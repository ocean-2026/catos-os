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
| 13-images.png | 图片查看 | 21:10 |
| 14-browser.png | 浏览器（标题条 + 方形 ×） | 21:10 |
| 15-settings.png | 设置 | 21:11 |
| 16-drag.png | 拖拽 | 21:13 |
| start-closeup.png | Start 区域 6× 最近邻特写（裁 03-desktop） | 21:19 |

全部帧 mtime 晚于 `e6bedcd` 的最后源码改动（21:04 之前），取自上述 payload 的成品。

## 缺口声明（不含糊）

`17-light`、`18-hc`、`19-desk2` 三帧在本轮**未取得**：连拍脚本在 `17-light` 上被宿主侧工具调用收尸（`exit 143`），guest 串口 `S9 shell prompt ready` 正常，失败点不在镜像。`serial-17-light.log` 存在但无 png；`18-hc`/`19-desk2` 未启动。

影响判定：这三帧是 light / high-contrast 主题与第二桌面，**不包含**本轮整改面（浏览器标题条/关闭钮、Start 品牌字形）。第 4 轮评审只判这两项，缺这三帧不构成评审盲区；但**不得**把本目录当作"12 帧齐"的交付帧集。
