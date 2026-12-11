# T-2026-12-04-04 复验结论：1024×768 指针钳位 —— **PASS**

复验日期：2026-12-12 ｜ 分支：`feat/integrate-1212`（已合入 `feat/ui-shell-1211`）
原修复：commit `d8291fc`（`mouse.c` 上限改运行期 `m_max_x/m_max_y`，`mouse_clamp()` 同步上限并回拉落点，`assemble_packet()` 按运行期上限钳位）。

## 复现步骤
1. `GFX_MODE=1024x768 sh build.sh iso` 单独构建（默认 1280×1024 不能验 768 上限）。
2. 探针 `tests/mouse_clamp_v283_probe.py --expect 1024x768`（端口 4745）：HMP `mouse_move` 推到右下极限，读 `_abs_x/_abs_y` 落点与 `_m_max_x/_m_max_y` 上限；`mouse` 诊断读文本模式钳位。
3. 验完已重建回默认 1280×1024，`kernel.bin` sha256 回到基线 `f3ac6f80…cc9abbdea`，确定性构建自检通过。

## 合并后实测（串口 `serial-1024x768.log`）
```
GFX:mode=1024x768x32 src=svga
MCLAMP symbols: _abs_x=0x11c1474 _abs_y=0x11c1470 _m_max_x=0x11c147c _m_max_y=0x11c1478
MCLAMP boot  pos=(400,300) expect_surface=1024x768
MCLAMP corner pos=(1023,767) ceiling=(1023,767) expect=(1023,767)
MCLAMP mouse-diag text-mode: 639 399 0 0 40
MCLAMP surface=1024x768 fails=0
MCLAMP result=0
```
- 右下极限落点 **(1023, 767)**，上限 `ceiling=(1023,767)`，未再停在 799/599。
- 文本模式（640×400）钳位 **(639, 399)** 界内，无越界。
- 帧图 `corner-1024x768.png`：1024×768 表面，指针箭头落在右下角区域。

## 判据对照
| 原判据 | 本轮实测 | 结论 |
| --- | --- | --- |
| 1024×768 极限落点 (1023,767) | (1023,767) | ✅ |
| 上限随运行期表面宽高同步 | ceiling (1023,767) | ✅ |
| 文本 640×400 钳 (639,399) | (639,399) | ✅ |

## 备注
- 本探针会话为 bare-shell（无盘），桌面未摆图标；「点最右列图标成功」的帧沿用历史 `artifacts/v283/mouse-clamp/` 证据，本轮钳位边界以 kdata 落点 + 上限符号为据。
- 代码路径复核：`render.c:732` `mouse_clamp(be->pixel_w, be->pixel_h)`；`mouse.c:390` 用 `px_w-1/px_h-1` 重发布上限并 `cli` 防 IRQ12 撕裂，均留存未被合并覆盖。
