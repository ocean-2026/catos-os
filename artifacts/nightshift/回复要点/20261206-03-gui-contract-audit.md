# 2026-12-06 GUI 契约审计回复要点（待确认，勿清理）

- 产物：artifacts/browser-20261206/03-gui-contract-audit.md
- 17 种 BLK_*（block.h:23-42）；容器仅 COLUMN/ROW/STACK/FREE(+ROOT)，layout.c:101-102,310-317,320-332
- BLK_SURFACE 是叶子不是容器（layout.c:41-43,83-85；paint.c:1240-1247），当卡片无底色/描边、子块堆左上角
- div 可不改契约映射 COLUMN/ROW；span 必须改契约（无 inline 混排，textlayout.c:57-67,465-466）
- border-radius 字段现成，8 档量化 CAP2_RADII paint.c:807-808,928；不改契约
- 页内滚动机制现成 OVF_SCROLL+sb.c+paint 平移栈；浏览器视口 browser.c:984 未接线
- PNG/ inflate 已编译进内核 build.sh:170,188；浏览器 v1 未接 png_decode（browser.c:679-682）
- 图片上限 800x600、alpha 丢弃、无 JPEG/缩放；缓冲峰值 w*h*3，浏览器 400 页≈1.6MB
- 无 grow/shrink/flex；min/max 仅 FREE 消费（layout.c:256-259）；align_self 死字段（desc.c:34）
- 门禁冲突：kinds 白名单 decl.c:180,230-235；damage 16 矩形上限 compose.c:5；内联像素指针拒绝 decl.c:186-187
