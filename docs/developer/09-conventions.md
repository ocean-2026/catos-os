# 编码规范与红线

这些不是风格偏好，是**踩出来的硬约束**。违反其中任何一条，代价通常不是编译错误，而是几小时后才显形的错位、残影、崩溃或“不可解释的假绿”。

## 命名

- **禁止 `window / win_id / wm_ / winstack` 一类传统窗口命名的标识符、结构字段、注释词。** 系统里只有块，叫窗口会让后来者按窗口系统的直觉写代码，然后和块模型的层叠/几何/命中规则打架。真需要指“应用容器”，说 `BLK_STACK` 子树。
- 组件实例统一 `xxx_inst_t` + `xxx_reg_slot()` + `xxx_close_inst()`，实例状态不进全局单例。
- 门禁/探针命令统一 `gui <case>` / `desk-<case>` 形式，便于从 shell 复现。

## ABI

- **CE API 表 append-only**：只加槽，不重排、不删除、不改语义。任何“顺手整理一下槽顺序”的改动都会让存量二进制在错误的地址上调用。
- **块 kind 枚举 append-only**：新 kind 加末尾，旧值不动。
- 内核与用户程序共享的 typedef 只允许在 `ce_rec_gen.h` 一处定义（`ce` 门禁会查）。

## 内存

- **内核栈 8 KiB 硬限。** 禁止递归；禁止在栈上开大数组（几 KB 的临时缓冲也算大）。需要大缓冲就用 `kvmalloc` 或帧分配。
- **`.bss` 不允许放大数组。** 静态大对象会挤占空间，还可能落进用户竞技场窗口 `[0x2000000, 0x2800000)`，切 CR3 后解引用即崩。描述符表、行环、条目表、图片缓冲一律走堆。
- 分配器只有两个正规出口：`kvheap`（连续、页背书）与帧分配（4 KiB 页）。不要自造静态 pool。
- 涉及“是否已释放/是否会覆盖”的判断，宁可加自检（如 `paging_static_slot_guard_selftest`），不要靠注释承诺。

## 几何与绘制

- 只有 `layout.c` 写 `block.x/y/w/h`；绘制、命中、组件一律只读。
- 只有 `compose.c` 的 5 行 `mark_subtree_paint` 负责子树置脏；别处只准置单块位。
- 层叠用 `layer`/`z` 显式表达，不靠创建顺序。
- 组件不直画帧缓冲；像素出口只有画布通道（`cvchan.c`）。

## 许可与依赖

- **不引入 GPL/AGPL 代码。** vendored 库必须确认许可（tiny-AES 是 public domain，uECC 是 BSD 类）。
- **唯一例外：引导层。** I1-B 的 GRUB/Super Grub2 Disk 按用户 2026-12-03 批准的窄例外执行：只作为独立引导程序分发，不链接进内核、不抄进 `src/`；每个 ISO 根目录必须有 `GRUB-GPLv3-NOTICE.TXT`、`GRUB-SOURCE-OFFER.TXT`、`GPL-3.0.TXT`。细则见 `93-设计规格/kernel/I1-GRUB许可例外与交付-2026-12-03.md`。
- 不抄 zlib/miniz 的 inflate 实现做 PNG；按自己的契约重写（`p1_AQ...` 这条是有意为之，避免许可与风格污染）。
- 第三方源码放 `src/third_party/`，并在文件头注明来源与许可。

## 仓库卫生

- 每批结束不留脏树：`git status --short` 里除了本批改动应为空。
- ISO、bin、pe、.o、.ce **不入库**；证据目录（`artifacts/gate/<ts>`）入库。
- 中断/失败的证据目录改名 `-aborted`，不要留在正式序列里。
- 不手写门禁 stamp、不改证据目录名冒充时间戳。

## 门禁探针白名单

- `kernel_v25/build/apps.list` 是打进 ISO `/bin` 的 CE 应用唯一白名单（与 `gen_builtin.py` 共享）。瘦身裁剪时只能移示例/历史探针，不许移门禁在用的常驻探针。
- 常驻探针（2026-12-13 用户拍板，决策 `dbe58f32`）：`allocprobe` / `heaptest`（heap 回归 `tests/heap_regress.py` 从 `/bin` 拉起）、`hw`（ce 门 N5 fsck 两遍 uptime 时间戳 `tests/fsck_volume_regress.py` 读 `uptime.ms`）。
- user_regress 验收依赖（2026-12-14 用户批准，禁裁）：`hello` / `captest`（`tests/user_regress.py` 五次 spawn，缺件级联 11 项 FAIL）。白名单覆盖范围 = 15 门 + install-boot + user_regress/ot_regress 的 `/bin` 依赖。
- 把这三者移出白名单后，镜像未嵌内置 CE，guest `spawn fail=-2`（ENOENT），heap 回归与 ce 门 N5 会连带误红；如要再次裁剪，必须先改对应门禁的探针加载方式。
- **`allocprobe` / `heaptest` / `hw`（hw.ce）常驻 `kernel_v25/build/apps.list` 白名单**（2026-12-13 用户拍板）。以后任何白名单瘦身/裁剪都**不许再把这三个移出**；它们是 heap 回归、ce 门 fsck uptime 时间戳等门禁的内置依赖。被移出后镜像未嵌内置 CE，guest `spawn fail=-2`（ENOENT），ce 门会因瘦身连带误红。

## 提交

一次提交 = 一个可解释的完整改动，信息写清三层：

```
gui(P1-1): browser 根高 +78→+86（标题条顶掉 8px，状态行不再被底边裁切）
          gate 20261130-1923 带构建分片+finalize 14/14 GREEN payload 3ba5eb95
          gate_all 构建判定改回 DO_BUILD 条件
```

即：**改了什么（含位置）、为什么、怎么证明**（门禁编号 + payload sha）。修 bug 的提交带问题编号（`#226` 这类），方便回查 `docs/developer/92-经验与判例/CatOS-内核问题清单.md`。

## 版本号

单一来源是 `kernel_v25/include/catos_version.h` 的 `CATOS_VERSION "2.82"`。**不要在别处硬编码版本字符串**，也不要未经批准就改版本号（版本号变更要连带 ISO 命名、变更说明、交付索引）。

## 节奏

- 按 **≤20 分钟微批次**推进。一个批次里做完“改 + 构建 + 自拍 + 局部门禁 + 提交”，不要一次性铺开五个改动再统一验证——出问题时无法二分。
- 长任务拆片：构建/门禁用 `setsid nohup` + 分片 + `--finalize`，不要赌一次跑完。
- 每批落定就提交并推送，不要攒到最后一次推（云主机随时可能重启）。

## 文档

- 改契约就改契约文档，别只在代码注释里写。
- 新踩的坑进 `docs/developer/92-经验与判例/history.md`（易错点），新学的好做法进 `docs/developer/92-经验与判例/experience.md`（经验），格式 `所属项目[类别]内容`。
- 内核限制/未实现能力进 `docs/developer/92-经验与判例/CatOS-内核问题清单.md`，持续维护，不要另开一份新的“问题清单”。
