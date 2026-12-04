# GM-2026-12-04-01 Settings 鼠标设置 — 验收证据

工作树：`/home/user/work/catos-gui-cfg`，分支 `fix/gui-cfg-1204`，基线 `9c43ea8`。
探针端口：4734。构建：`sh build.sh` RC=0；strict 门禁 `check_link_layout.py --strict` RC=0（0 条 RISK）。

## 实现落点

- 持久化层：`/etc/mouse.cfg`，键 `speed`（1..3，默认 1）、`style`（`default`/`white`，默认 default），
  走既有 `cfg_get/cfg_set` 原子写层。
- 速度倍率：`kernel_v25/src/mouse.c` `assemble_packet()` 在**既有绝对坐标钳位之前**对 dx/dy 乘 `m_speed`；
  `0..m_max_x/m_max_y` 钳位代码原样未动。`mouse_cfg_load()` 开机回读（缺文件/非法值回退默认并打串口），
  setter 写 cfg 并即时生效。
- 光标样式：`kernel_v25/src/be_vbe24.c` 按 `mouse_cfg_style()` 选 `MC_ARROW`（轮廓）或
  `MC_ARROW_W`（实心白），12×12 同 hotspot。
- GUI：`kernel_v25/src/gui/settings.c` 新增 Mouse 组（速度 1x/2x、样式 Default/Pure white），
  renderer 读驱动实时状态，click 调 setter + 标脏 + 强制下一帧，改完即时生效；
  无头钩子 `gui_probe_settings_mouse`，命令 `gui setpanel-mouse <speed> <style>`。

未改：CE ABI、块 kind、版本号（仍 2.83）、他人工作树与主仓库；未 push、未起定时任务。

## 验收结果（探针 `tests/mouse_cfg_1204_probe.py`，fails=0，result=0）

| 项 | 结果 | 证据 |
| --- | --- | --- |
| 改动前串口 | PASS `MOUSE:cfg speed=1 style=default` | `serial-boot1.log` 第 37 行 |
| 改动后串口 | PASS `MOUSE:cfg speed=2 style=white` | `serial-boot1.log` 第 127 行 |
| Settings 鼠标项截图（默认态） | PASS | `settings-default.png`（1x / Default 选中） |
| Settings 鼠标项截图（应用后） | PASS | `settings-mouse.png`（2x / Pure white 选中） |
| 默认轮廓箭头 | PASS | `cursor-default.png` / `cursor-default-zoom.png` |
| 纯白实心箭头 | PASS | `cursor-white.png` / `cursor-white-zoom.png` |
| 重启持久化（串口回读） | PASS `MOUSE:cfg speed=2 style=white` | `serial-boot2.log` |
| 重启后选中态截图 | PASS | `settings-persist.png`（2x / Pure white 仍选中） |
| 倍率实测 | PASS d1=200（speed=1），d2=400（speed=2），ratio=2.00 | `console.log` / `probe-run.log` |
| 1024×768 角落点 | PASS 落点 (1023,767)，上限 m_max=(1023,767) | `clamp-1024x768.png` |
| 800×600 角落点 | PASS 落点 (799,599)，上限 m_max=(799,599) | `clamp-800x600.png` |

串口字段格式：`MOUSE:cfg speed=N style=default|white`（行内含 speed 与 style）。

## 相关回归

- `tests/mouse_regress.py`（端口 4520）：baseline 诊断可读、+60/+40 累加、-30/-20 累加、
  左/中/右键位掩码均 PASS；默认速度档行为保持 legacy 1:1，无回归。
- 说明：旧基线探针 `mouse_clamp_v283_probe.py` 经 `qemu_driver.boot` 以 `-m 256` 启动，
  命中已知的 256MiB 下 1024×768 影子缓冲 extent 不足问题（基线限制，非本分支改动引入）。
  本批钳位结论以 512MiB 主探针为准，两档分辨率角落点与上限均已通过。

## 证据清单

- 串口：`serial-boot1.log`、`serial-boot2.log`、`serial-boot3-800.log`
- 截图：`settings-default.png`、`settings-mouse.png`、`settings-persist.png`、
  `cursor-default.png`(+zoom)、`cursor-white.png`(+zoom)、
  `clamp-1024x768.png`、`clamp-800x600.png`
- 汇总：`probe-run.log`（机器可读 PASS/FAIL）、`console.log`（控制台原文）
