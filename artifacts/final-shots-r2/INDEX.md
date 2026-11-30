# 评审取证帧（**当前成品**：payload bb3adf22 / ISO 33c7cb85 / gate 20261130-161858 14/14 GREEN）

单次 boot / 单场景，每帧同时留串口（`serial-<name>.log`，仅进 bundle，不入库）。

| 帧 | 命令 | 场景 |
|---|---|---|
| `03-desktop.png` | `gui demo` | 默认桌面 + 示例窗（1px 外框、标题条贯通、Start 按钮化） |
| `06-term.png` | `gui mw term` | 终端探针（窗口由探针态绘制） |
| `10-menu.png` | `gui shot-menu` | 开始菜单弹出态（popover 层） |
| `11-notepad.png` | `gui shot-notepad` | 记事本窗 |
| `12-files.png` | `gui shot-files` | 文件管理器窗 |
| `13-images.png` | `gui shot-images` | 图片查看器窗 |
| `14-browser.png` | `gui shot-browser` | 浏览器窗（工具条按钮 + 任务栏 `Browser 1` 钮） |
| `15-settings.png` | `gui shot-settings` | 设置面板 |
| `16-drag.png` | `gui shot-drag` | 拖拽中帧 |
| `17-light.png` | `gui shot-notepad light` | Light 主题（记事本 + 任务栏） |
| `18-hc.png` | `gui shot-notepad hc` | 高对比主题 |
| `19-desk2.png` | `gui shot-controls` | 控件集合页 |

评审前提：以上 12 帧均于 2026-11-30 15:20–15:27 重拍，来自 `kernel_v25/catos-v2.82.iso`（sha256 `e65ebca2b4fa4de7a0d1ce43f93fca7e532652430e2fb6dbe41d63cc7d7331b5`，payload `4acef0d6…`，`ISO_BLOB_OFFSET=10725376 SIZE=1654972`），源码 commit `cd858f8`。
旧帧（13:57 那版，对应 payload `f70025c7`）已作废，不得用于评审。
