# B1 heap 上限 —— 论证与补丁准备材料（2026-12-14 00:1x，未改常量、未起构建）

> 本轮口径：只做论证与补丁准备，**不改 `USER_HEAP_MAX`、不重建 ISO、不起构建**。结论留档备查；是否动手由后续下单决定。

## 现状（kernel_v25/include/paging.h:92–113）

- `USER_HEAP_BASE = 0x2100000u`；`USER_HEAP_MAX = 0x200000u`（2 MiB，B1 2026-12-11）；heap VMA 末端 `0x2300000`。
- 栈：`USER_STACK_SZ 0x20000u`（128 KiB），栈区 `0x2330000 – 0x2350000`；heap end → 栈 floor 留 **192 KiB** 保护间隙；栈顶 `0x2350000` 低于 `USER_ARENA_END 0x2400000`。
- PDE 8 覆盖 `0x2000000 – 0x2400000`；`USER_EXT_BASE 0x2400000`（匿名 mmap / PIE 镜像另占 3 MiB）。
- cc 侧九个工作集（cc.c:45–60 注释）：OB_MAX 139,264、SRC_MAX 172,032、g_pp scratch 172,032、TOK_HEAP 780,000（32,500×24）、DATA_MAX 131,072、SYM_MAX 86,016（1,024×84）…… 实测自宿主 code 135,060 / data 89,551。

## 自编译 code 池现状（R39 d44 基线）

- code 135,060 / OB_MAX 139,264，**code slack 4,204 B**；data 89,551 / DATA_MAX 131,072。
- 两轮超预算留档：R40 sizeof 全变体 +1,089 / 瘦 +970 / 257 单段 +877；R41 iso646 瘦 +544 / 全 +680。缺口集中在**自宿主 code 池**，不是 heap 工作集不足。

## 若后续要抬 heap 上限，必须先复核的点（未执行）

1. **VMA 布局**：heap 末端 `0x2300000` 与栈 floor `0x2330000` 的 192 KiB 间隙；抬 heap 须保证 heap end 不越过栈 floor，栈顶仍低于 `USER_ARENA_END 0x2400000`，必要时上移栈与护页。
2. **页表映射**：PDE 8（0x2000000–0x2400000）能否覆盖新 heap 范围；越界需 PDE 9 或扩 PDE8 映射项。
3. **对齐/护页**：`USER_STACK_GUARD` 护页与 heap 尾部分配对齐；`atk_heap.c` 下溢路径不能被新边界绕过。
4. **落地门禁**：改常量后须 `cd kernel_v25 && sh build.sh iso` 重建；`verify_iso_payload.py` 核对 payload；`check_link_layout.py --strict`；差分 72 yes/0 NO；conformance 285/15 零回退；客态固定点三件齐绿后才准记 B5 PASS。
5. **code 池与 heap 是两个池**：R40/R41 的超线是 code 池紧张，抬 heap 不释放 code 余量；不要用 heap 扩容来解 code 池预算。

## 结论

- 当前 heap 2 MiB 满足九个工作集；**未观察到 heap 耗尽证据**。本轮不改动。
- 真正瓶颈是自宿主 code 池 slack 4,204 B 偏薄，新刀（类型关键字/别名/尺寸通道）单段普遍 +544 ~ +877，先收 code 冗余或随 typedef 刀顺带带出，比抬 heap 更对症。
