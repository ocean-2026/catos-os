> **[R47 作废]** 本目录三件建在被否的 147,456（144 KiB）树上，池不合法，**不得沿用**。新三件见 `20261214-r47-iso/`。

# R46 N1 后树重建 ISO 三件取证（2026-12-14，`p58/1212`）

## 验的是哪棵树
- 树：**147,456 + N1**（code **137,870** / data **89,589** / image **227,483**）。
- 源码 HEAD：`22efd7fa`（R45 留档）；编译器源码 `kernel_v25/extapp/cc.c`。
- R43 pool 那笔客态（143,360）已被 147,456 覆盖、概念过期，**作废不凑两笔**；本轮只对 N1 后树跑一次完整客态三件。

## 新 ISO 三件（`sh build.sh iso` 重建，构建不占 QEMU 窗）
| 项 | 值 |
|---|---|
| catos.iso sha256 | `fad3eb67f286e74b1ae57f6741c81162eccaf999b5e8f3f4d2419bbbbc429ce9` |
| catos.iso mtime | 2026-12-14 01:58:18 (+0800) |
| catos.iso size | 12,691,456 B |
| ISO 内 `/bin/cc.ce` md5 | `9dfd8ac56cc949fc64da53c5a78d928f` |
| cc.ce size / iso 偏移 | 67,368 B / 12,129,088 |
| kernel.bin / ISO_BLOB sha256 | `907fca32316f3cc38e74ea0d738d98b60f95e6fb16e982aa465a025ba3803eac` |
| ISO_BLOB offset / size | 10,725,376 / 1,924,204 B |
| payload | `MATCH`（`tools/verify_iso_payload.py`） |

旧值（R44，已作废、未沿用）：iso `605e6f04…`；cc.ce md5 `3f7647a6…`；ISO_BLOB `d74c66df…`。

## 宿主门禁（fresh 复核）
- 布局 strict：rc=0，`_bss_end 0x01a2dbe8`，arena 窗口 `[0x02000000,0x02800000)`。
- 固定点：CC2==CC3（host-fixedpoint.txt）。
- 差分：72 yes / 0 NO（diff.log）。
- 套件：286 PASS / 14 FAIL（results.md）。

## stdalign scratch（不碰主树，未落地）
- 实现：`_Alignas`/`alignas` 说明符吞掉 + 局部/全局槽位对齐最小实现。
- 实测：Δcode **+236**，Δdata **+4**，Δimage **+240**；scratch 固定点 CC2==CC3 PASS（scratch-align-fixedpoint.txt）。
- 判档：**不转绿**（060 本就 PASS，FAIL 集内无 stdalign 例），按 18.43-a 归 **碎刀档**，不计入大刀均值对账。
- float 顶着 FP codegen，估贵，本轮未量。

## 客态三件（ENV-NOTRUN，待窗）
- 窗排在 #PF 三条减法隔离 + 清零线 stepA 之后；15 min 单隙。
- 跑完 RELEASED、`artifacts/gate/QUEUE.md` 留痕；证据须写明验的是 147,456 + N1 树。
- 待贴：judge rc / 客态 CC2==CC3 sha256 / payload MATCH。

## 余量
- code slack 9,586（147,456−137,870）；镜像 slack 34,661（262,144−227,483）；heap slack 547,520。
- 口径：**B5 不 PASS**；未收 typedef 149、float/stdalign/stdnoreturn、252/253。06:00 前只本地 commit 不 push。
