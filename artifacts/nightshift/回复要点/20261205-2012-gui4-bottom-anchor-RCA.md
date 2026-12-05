# 回复要点 — gui4 缺陷1 底部元素不贴底 RCA（2026-12-05 20:08→20:12）

- 交付：`artifacts/gui4-20261205/A-bottom-anchor/RCA.md`（只读分析，未改源码、未跑 QEMU/门禁/构建）。
- 根因：业务窗根容器全是 `b_column`，子块 `req_h` 写死；COLUMN 顶对齐顺排，多余高度在 ALN_START 下不留子块；`ANC_B` 只在 BLK_FREE 路径消费（layout.c:271），COLUMN 不读 anchor。
  - 记事本：notepad.c:519（root column）、526/532/538（三块固定高）；layout.c:162-184（顺排）、121-126（req_h 锁死）、271（ANC_B 仅 FREE）；input.c:444（set_geom 只改根尺寸）。
- 受影响：notepad / filemgr / settings / images / browser / term / canvas 共 7 窗，状态行与中部内容区均无 anchor/pct_h/stretch-vertical；表见 RCA 第 2 节。
- 方案：A 局部（root 改 b_free + 状态行 ANC_B，推荐先做）；B 通用（COLUMN 增 flex + 主轴 ANC_B 消费，显式声明才生效，回归面含 cap2 text/interact/pixel 样本与 e3/vprobe/pixel/drag/stack/dedup/link 门）；止血备选 align_main=ALN_SPACE_BETWEEN。
- 复现：注入 gui_set_geom(root,w,h+Δ) 优先；或底边 6px 带鼠标拖拽（input.c:173-179）。断言 A1 状态行底距 ≤ pad_b、A2 y 位移 ≈ Δ、A3 body 长高、A4 无残影、A5 横向回归。
- 待实机确认：像素阈值、shell 开窗命令、resize 约束、自绘回调变高后滚动行为、缩叠方向、两提交源码 diff、COLUMN 全量调用清单、门禁基线常量。
- 版本注记：工作树 HEAD=561e5d7（父 de0a617），shell.c 有未提交 M，与本缺陷无关。
