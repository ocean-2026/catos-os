# 追加：canvas 演示 + 关闭弹窗（2026-12-05 21:20）

## 用户纠正后的判据（已采纳，旧的"点鼠标才刷"作废）
- **不动** = 缺动画帧驱动（bug）：无人周期性标脏，方块 x 由 `stat_frames()` 算但只有重绘才重算。
- **进出窗口才动** = 借 hover 脏区（不是设计）：`input.c:505-531` 对 old_hov 全祖先 `gui_mark_dirty` → 整窗重绘 → 方块才重算一次。**反证整窗重绘路径是通的**。
- **背景消失** = 局部 blit 覆盖（bug）：`paint.c:1146-1161` 的 BLK_CANVAS 分支只按 `cv_dirty_rect` 并集 blit；`cv_pixel()` 只标 1×1 → 并集就是那 16×16。200×160 的底色/棋盘/渐变**从未被 blit 过**；且整窗重绘时 damage 预填窗口底色把画布区刷掉，再只 blit 回 16×16。另：blit 在 `b->render` 之前（1230 行才调 render），先天差一帧。

## 这四条是 bug 吗
是，四条都是 bug，且都有代码依据：canvas 两条（缺帧驱动 / 子矩形 blit）、弹窗两条（无立即合成请求 / 宽度预算溢出 280>276 + 无 clamp）。

## 补丁（7 个，顺序 = 应用顺序）
1 `01-C-enter-steal` · 2 `02-D-save-handle` · 3 `03-A-column-anchor-grow` · 4 `04-B-digest-probe` · 5 `05-canvas-full-dirty` · 6 `06-dlg-geometry-frame` · 7 `05b-canvas-blit-probe`

全部在干净 561e5d7 副本上顺序 `git apply` 通过，结果树与补丁分支 `ec03989` 一致。

## 弹窗（06）
- 宽度预算：336 宽 / pad10 → 内容 316；按钮 100×3 + gap 8×2 = 316 严格相等（原 276 配 280，溢出 4px，第三颗被 clamp 84、Cancel 贴边）。
- 文字留白：最宽标签 80px 在 100px 内左右各 10px；字形仍由 block 裁剪链兜底。
- 位置：先夹进父窗矩形、再夹进屏幕、负坐标回 0（原写死 父+30/+50，靠边即整块出屏被裁）。
- 延迟：`dlg_build()` 末尾 `gui_force_next_frame() + gui_frame()`，不再等空闲环 3-tick 门控/下一次外部事件。

## 窗口到手验证顺序
C → D → A → 05（canvas 修复）→ 06（弹窗）→ 05b（插桩取证）。截图：拉高贴底、移出文字正常、回车内容保留、两次保存内容都在、方块移动背景完好（棋盘+渐变在）、弹窗完整不溢出且无延迟。22:00 后只 commit 不 push。
