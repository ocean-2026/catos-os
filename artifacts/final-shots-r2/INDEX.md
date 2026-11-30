# 第 2 轮评审取证帧（成品 ISO 171264e2 / payload f70025c7）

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

评审前提：以上 12 帧均来自 `catos-v2.82.iso`（sha256 `171264e23059cc9a3e03da42368ff71bc4abca4f71704ed4ee628d933b28afae`，payload `f70025c7…`），对应门禁 `artifacts/gate/20261130-140059` 14/14 GREEN、commit `340c39f`。
