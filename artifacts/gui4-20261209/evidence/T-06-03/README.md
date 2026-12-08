# T-2026-12-06-03 images 视口：负余量收缩 + im-vp-shrink

改法：
- `layout.c:layout_column` 新增 `slack < 0` 分支——grow 子块按权重**收缩**，**只收缩 `min_h > 0` 的块**且不超过 `(h - min_h)`；未声明 min_h 的块保持旧行为（仍由 `clamp_child` 裁）。爆炸半径：当前只有 images 的 vp 声明了 min_h。
- `images.c`：`vp.min_h = IM_VP_MIN_H (120)`。窗口压到自然高（480）以下时，视口让位，状态行（`ANC_B`）不再被视口内容覆盖。

判据 `im-vp-shrink`（读 `GUI:imgeom root .. vp .. st ..` + 像素哨兵）：
1. `root.h < 480`（探针真把窗口收矮了，否则不许判绿）；
2. `vp.h >= 120`（没被压穿下限）；
3. `vp.y + vp.h <= st.y - 4`（视口底不越过状态行顶，留 4 px）；
4. 状态行带内不得出现视口主色像素（>4 即判红），vp/status 同色时该项自动跳过并注明。

宿主 dry-run（合成串口，无 QEMU）：
- 改后（vp 300 / 底 396 / status 顶 400）→ **PASS**
- 改前（vp 400 / 底 496 / status 顶 400）→ **FAIL：vp 底越过 status 顶**
