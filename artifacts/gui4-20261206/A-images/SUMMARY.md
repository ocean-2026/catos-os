# T-2026-12-06-03 images 窗：视口声明式 grow=1（A 贴底 · 第 4/7 窗）

## 改了什么
`kernel_v25/src/gui/images.c`
- 视口从"手算绝对坐标的 canvas"改成 **column 内 grow=1 + XALN_STRETCH 的 BLK_FREE 容器**；
  图片块挂在容器里按 `ANC_HCENTER|ANC_VCENTER` 居中，平移只写 `px_x/px_y` 声明偏移。
- 删掉 `b->x = 152 + off`、`b->y = 72 + off` 的绝对几何，以及 open 时 `pr->x=112` 的直接赋值
  （改走 `gui_set_pos`：直接写 x/y 会被下一次 BLK_ROOT 的 stack 布局按 pos_x=0 覆盖回左上角）。
- 标题条改 `XALN_STRETCH`（窗口拉宽后标题条铺满，右侧钮仍贴右）；状态行 `ANC_B + XALN_STRETCH`。
- 居中只由锚点算一次：原先再补 `(VP-im)/2` 会与锚点各算一次，图整体偏出半个余量（本轮实测发现并修）。
- 状态行偏移改有符号打印（原文按 uint32 打成 4294967176）。

`kernel_v25/src/gui/paint.c`
- `BLK_CANVAS` 增加 `!b->usr` 的整幅 blit 兜底：图片查看器的 canvas 缓冲来自组件自己的
  frame_alloc 页链，没有 cv_pool 记录，`cv_dirty_rect()` 永远返回 0 —— 旧实现**一像素都不画**，
  视口只剩面板底色。IMAGES 门只断言"非桌面底"，面板底同样满足，所以长期没被发现。

## 为什么这算修好（判据不是"门变绿"）
- 默认几何（560×400 视口）与拉高后（F11 → 工作区）都拍到真实图像内容：800×600 样本按 1:1 居中，
  超出部分由视口裁剪栈裁掉，`off=0,0` 与锚点居中一致。
- 拉高后正文区一直长到底、状态行压在最底部（y≈970/1024），与 notepad 同一套 grow+ANC_B 口径。

## 证据
- `evidence/A-images/images-default.png` / `images-grow.png`（同目录 .ppm 原始帧，不入库）
- 采集脚本 `evidence/images_grow.py`（`gui images` → 拍 → F11 → 拍，端口 4711，挂 gui-samples.img）
- 门禁：`gate-SUMMARY.txt` = **14/14 GREEN**，payload sha256
  `55da59c6cbbcd97dc21c263442cc22ec7b0e97e9dd850a58a2b3642139660065`，HEAD `1f86add`
