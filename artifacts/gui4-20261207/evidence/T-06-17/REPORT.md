# T-2026-12-06-17 自动复测：最小化 → 还原（main@3cb54cf，交付 ISO 052b0815）

- 时间：2026-12-07 19:18–19:20（QEMU 窗口 `closeout-1207`，两次 boot，共 ≈2 min）
- 探针：`tests/np_min_restore_probe.py`（新增；boot/落帧写法复用 `np_save_loop.py`，内核侧夹具 `gui np-min [hold]`，`chrome.c:5871` / hold 早退 `chrome.c:5554`）
- 被测：`main@3cb54cf`，ISO sha256 `052b0815…` / payload `61785292…`（14/14 GREEN 同源件）

## 判据与结果（ALL PASS）

| # | 判据 | 实测 | 结论 |
|---|---|---|---|
| 1 | 最小化前窗口可见 | `GUI:min before rect 140,64,520,328 vis=1` | PASS |
| 2 | 点黄点后两帧不可见 | `f1 vis=0`、`f2 vis=0` | PASS |
| 3 | 再点一次还原且回原位 | `restore vis=1 … same=1` | PASS |
| 4 | MINIMIZED 帧窗口区应为空 | 非底色像素 28/170560 = **0.02%** | PASS |
| 5 | RESTORED 帧窗口区应有内容 | 非底色像素 170560/170560 = **100%** | PASS |

原始串口与帧：`MINIMIZED-serial.log`、`RESTORED-serial.log`、`MINIMIZED.png`、`RESTORED.png`（矩形 (140,64,520,328) 取串口 `before rect`，两趟一致）。

## 两点如实说明

1. **28 px 残留**：MINIMIZED 帧里窗口矩形内仍有 28 个非桌面底色像素（0.02%，未逐点定位；量级上等于光标/投影边缘，不足以构成"窗口还在"）。判据取 `<5%` 是宽口径，若要"绝对 0"，需要新的逐点定位与阈值取舍，记为观察项而非通过项。
2. **BEFORE 帧的口径**：自动路径里最小化发生在应用打开的同帧内，截不到"最小化前一帧"；本报告用 **RESTORED 帧代表 BEFORE**（记事本内容静态、rect 相同、串口 `same=1` 锚定）。要真正的 BEFORE，需要内核侧在 minimize 之前停一帧（未做，记为缺口）。

## 关闭条件（未闭合部分）

自动部分通过**不等于** T-06-17 关闭：还需**用户在真机上点一次黄点**（最小化→任务栏/再点还原），人眼确认窗口确实收起与回位——这是本轮自动化替代不了的那一步。
