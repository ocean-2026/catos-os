# skin-292-r3 终版复核（catos-v2.91.2.iso，内核 2026-12-21 14:58 构建）

终版源码（含 glass keep 显式 bg 保留区 + 开始菜单右栏白字）重编 ISO 后复核关键场景：

| 场景 | 命令 | 结果 |
|---|---|---|
| upstream-menu | `gui shot-menu upstream` | 左栏纯白 #FFFFFF、选中行 #CFE7FA、右栏 #265786 + 白字、无玻璃压暗 |
| upstream-settings-p | `gui shot-settings 1 0 upstream` | 与 r2 仅任务栏时钟位图差异（d.getbbox=(7,995,1272,1024)） |
| classic-settings-p | `gui shot-settings 1 0 classic` | 与 r2 仅时钟位图差异（d.getbbox=(1216,1002,1271,1012)） |

完整 13 场景见 `artifacts/skin-292-r2/`（r2 与终版仅差上述两处：menu 压暗修复、右栏文字色；其余源码路径一致）。
`build-r3.log` 为终版 ISO 构建日志。

## 命令行 `skin` 实机（skin-cmd.png / skin-cmd.serial.log）
纯文本 shell 下依次输入 `skin` / `skin fresh` / `skin bogus` / `skin classic`：
- 无参 → 打印当前风格 + 已保存风格 + 用法；`skin fresh` → 应用成功（无持久盘时提示"仅本次会话，未持久化"）；
- `skin bogus` → 未知主题报错并列出可选值；`skin classic` 回切成功；全程无 PANIC/CRASH。
- 文本模式（VGA 80×25）下中文提示按既有约定回落为 `?` 并打印 note（与其它命令一致），图形界面内正常显示中文。
