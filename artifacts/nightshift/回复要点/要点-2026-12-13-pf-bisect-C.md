# 2026-12-13 pf-bisect MC3 补样 + 旧源码对照要点（报告-A §2.3）

## 起止与用时
- 起点 16:54；落盘 17:06；本轮约 12 min（6 次窗口：menu3 + window2 + oldsrc1）。
- 工作树：`/home/user/work/wt-shell-1212b`，`feat/shell-1212b`；旧源码临时树 `/home/user/work/wt-pf-oldsrc`（detached `0c0831e3`，未提交）。
- 证据：`artifacts/gate/pf-bisect-20261213-1654-mc3/`（menu1/2/3、window1/2、oldsrc/menu、sha.txt、nm.txt）。
- 报告：`/home/user/Doubao/chats/38460170834745090/artifacts/pf/修复报告-A.md` §2.3。

## 镜像
- (a) 复用探针 PE `b10829c22d03…` / ISO `2e1fddf7d53e…`（df0aec57，未重编）。
- (b) 旧源码 `0c0831e3` 自构 PE `dd13eaec…` / ISO `c0402465…`。

## 矩阵
| 轮次 | 组 | PIN | #PF eip/cr2 | esp/eax | 末帧 MC2 |
|---|---|---|---|---|---|
| mc3-menu1 | menu | GREEN | 无 | — | cur=0101f370 own=1 |
| mc3-menu2 | menu | 几何 GREEN，断言后 #PF | 2612060c | 011dba14 / 013032ac | cur=0101f370 own=1，哨兵完好 |
| mc3-menu3 | menu | GREEN | 无 | — | cur=0101f370，cur 全集 {0,0101f370} |
| mc3-window1 | window | ERROR rc=2 | 2612310c | 011dba14 / 013032ac | cur=0101f370 own=1，哨兵完好 |
| mc3-window2 | window | GREEN | 无 | — | cur 全集 {0,0101f370} |
| oldsrc-menu | menu | ERROR rc=2 | 2612440c | 011d9a14 / 013012ac | 无探针（旧源码无 MC2） |

## 结论
- 关键问题答案：3 次 menu 里 `be->mouse_cursor(cur)` **没有一次落 PDE9(0x24/26/27)**；window 2 跑同样。cur 全集仅 0 或合法 .text `0101f370`；所有崩溃末帧 be/cur/哨兵全合法，BAD 0。野指不经观测到的 mouse_cursor 槽跳入。
- 旧源码 `0c0831e3` 也崩（同 PDE9 形态）→ 钉死：潜伏缺陷 + 构建链/布局变化暴露，非今日 25b978b2/4789a6bd 新造。样本 n=1，旧源码未复测 window/多轮。
- 根因写入源仍未定位；未新增探针、未改产品代码，本轮无 fix 提交。

## 特殊说明
- 未 push；未 merge/cherry-pick；旧源码树 detached 未提交。
- 残留 QEMU pid 14345（cua-smoke 别线，/tmp/cua-smoke-170600.log）未触碰；本轮 pf-bisect 窗口已全部 RELEASED。
- 全量 15 门未跑；未改 tests 阈值/ink 下限/QEMU_MEM 默认 256。
- 别线产物 `artifacts/gui-sweep/`、`要点-2026-12-13.md` 未纳入本线提交。
