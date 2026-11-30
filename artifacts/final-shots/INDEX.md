# 最终 ISO 运行取证（catos-v2.82.iso）

| 文件 | 判据 / 说明 |
|---|---|
| `01-boot.png` | 冷启动进入文本控制台，提示符 `root@catos:/#` 正常（无 bsod/无 panic） |
| `02-ver.png` | `uname -a` → `CatOS i386 v2.82 (grub-multiboot, 5-pillar kernel)`，证明 `CATOS_VERSION` 仍为 2.82（红线） |
| `03-desktop.png` | `gui` 进入图形桌面：窗口标题条 `CatOS Sample`、内容区、右下角时钟、左下角 `Start`，即 P2/P3 层叠与合成路径的产品可见结果（#228 修复后窗口内容正常上屏，非整块平底） |
| `09-demo.png` | `gui demo` 场景重绘（同一帧基线，用于对比 03 是否稳定） |
| `04-taskbar.png` | `gui mw tbbr` 后任务栏（P4-c-3 browser 迁 registry 后的显示位） |
| `06-term.png` | `gui mw term` 终端窗口 |
| `07-home.png` | `gui home` 面板 |
| `08-bin.png` | `ls /bin` 在无盘启动下报 `no FAT32 volume`（预期：本 ISO 未带盘），证明无盘启动路径未崩 |
| `serial.log` | 同一次 boot 的串口原始日志（可回溯每条命令的 kernel 侧输出） |

说明：本目录取证的镜像是 `kernel_v25/catos-v2.82.iso`
（sha256 `5413bf3916215c50653f6f6d9783951f6c68908a608b98ec11c1bb7a6f388f1c`，12,382,208B，
payload sha256 `346355e54ec44d0167f161114b883cccf08633d9e7f6d28b9e6ddf2ae9812265`，
`ISO_BLOB_OFFSET=10725376 SIZE=1654992`），与 `artifacts/gate/20261130-124013` 的 14/14 全绿同源。
