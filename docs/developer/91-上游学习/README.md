# 开发者文档 · 上游学习

> 官方上游：`Nothing-Left2024/CatOS-Next`（`master`，Apache-2.0）。只读、学、试、记；**禁止直接 merge/cherry-pick**。
> 我们自己的仓库：`ocean-2026/catos-os`。两个仓库都要关注，规则见 `AGENTS.md §0.1` 第 7 条。

## 读法

1. 先读 [全部可学清单（fe617f2 基线）](CatOS-上游Next-全部可学清单-2026-12-01.md) §0/§1，拿总判断；再读最新增量 [上游增量 c55c84b（2026-12-05）](上游增量-c55c84b-2026-12-05.md)——字体/TTF 与 32bpp 两线，其中只有 shell 链式执行、bpp 双变量分离现在值得动。
2. 再看 [上游笔记](upstream-notes.md) 的逐条代码级笔记（AHCI/线程/fsck/journal/TCP/GPT/驱动）。
3. 声卡/驱动模型单独看 [声卡与驱动模型](CatOS-官方版Next-声卡与驱动模型-2026-12-01.md)。
4. 旧版全面学习已归档到 `../../临时废弃/CatOS-官方版Next-全面学习-2026-12-01.md`，只作追溯。

## 硬规则

- 每条结论带上游 sha + 文件:行号；只写“上游有 X”不算学习。
- 设备特定结论必须带 `【设备特定·型号/固件】`（VMware ES1371/AK4531、VMware SATA、QEMU ich9/HDA、BIOS INT13/15）。
- 可学技术先登记到 `../90-待办/全局待办总表.md` 线 J，再决定是否升到 E/D/F 线。
- 明确不学：固定 4 MiB/单 PDE COW、全局 fd + IRQ 里直接调用户 handler、AP 只跑 idle 的 SMP、无 capability 的用户驱动、CDE 320×200 桌面。
