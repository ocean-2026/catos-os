# skin-292-r2 三主题 13 场景实机取证（catos-v2.91.2 前身，2026-12-21 14:45 构建）

每场景独立起停 QEMU（`tests/skin_292_probe.py kernel_v25/catos.iso artifacts/skin-292-r2`），
命令 `gui shot-* classic|fresh|upstream`，settle 后 HMP screendump 转 PNG；串口全 `bad=-`。

- classic-desktop / classic-settings-p：原主题桌面 + 设置→个性化页（三张预览卡 + 外观微调）
- fresh-desktop / fresh-menu / fresh-settings-p / fresh-notepad / fresh-files：小清新（薄荷渐变壁纸+波点/云/星、圆角、渐变标题条、奶油纸面）
- upstream-desktop / upstream-menu / upstream-settings-p / upstream-notepad / upstream-files / upstream-term：上游主题（深蓝渐变桌面、蓝标题条白粗字、方块窗控、3D 边框、白纸面、蓝任务栏+Start 瓦片、两栏开始菜单）

> 注意：本目录 `upstream-menu.png` 是该构建首版（玻璃 keep 修复前）：左栏/右栏被液态玻璃按 8:2 压暗、右栏文字为深色。
> 终版修复后的开始菜单见 `artifacts/skin-292-r3/upstream-menu.png`（左栏纯白 #FFFFFF、右栏 #265786 + 白字、选中行 #CFE7FA）。
> 其余 12 场景终版渲染一致（r3 复核 upstream-settings-p / classic-settings-p 仅任务栏时钟位图差异）。
