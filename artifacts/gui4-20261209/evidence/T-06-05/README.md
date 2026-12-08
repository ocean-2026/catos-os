# T-2026-12-06-05 settings 双层嵌套：st-grow 断言（改前红 / 改后绿）

判据（读串口 `GUI:stgeom body .. cat .. opts .. last ..`，全部数值）：
- `st-row-grow`：`opts.w == body.w - 96 - 8`（左栏 96 + gap 8），右缘不得越过 body；
- `st-cross-stretch`：`cat.h == opts.h == body.h`；
- `st-anchor-bottom`：`last.y + last.h == body.y + body.h`。

宿主 dry-run（无 QEMU，用合成串口 + 既有帧）：
- `serial-after.log`（row 主轴 grow 生效）→ **3/3 PASS**：`body.w=484`、`opts.w=380`、三者同高 652、末行贴底差 0。
- `serial-before.log`（旧行为：`layout_row` 不分配 grow，opts 恒 160）→ **3/3 FAIL**：`opts.w=160`（右缘 412 vs body 右缘 632）、`opts.h=168 != body.h=652`、末行差 −460。

真机复跑（03:40 后 QEMU 窗口）：`python3 tests/gui_pixel_regress.py <iso> --group st-grow`，探针 `gui settings grow` 注入右下角拖动（+180/+300）后打点。
