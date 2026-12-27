# AGENTS.md —— CatOS 项目代理总则

> 本文件对**所有**参与 CatOS 的代理生效：父代理、organizer、子代理、审美/功能审代理、巡检代理。
> 开工第一件事读本文件；接手一个陌生子系统，再读 `docs/developer/README.md` 的路由表。
> 本文件是把散落在 `docs/developer/09`、`docs/developer/92-经验与判例/history.md`、`docs/developer/92-经验与判例/experience.md`、问题清单与历次交付教训里的"必须遵守"收敛成一份入口，**不是替代它们**。

## 0. 效力与优先级

冲突时按此顺序取上：

1. 用户**当轮**明确指令（覆盖一切，但不得违反安全红线）
2. 本文件（AGENTS.md）
3. `docs/developer/09-conventions.md`（红线原文与展开）
4. `docs/developer/11-roadmap.md`（批次与撞墙项真相源）
5. `docs/developer/14-gap-closure-strategy.md`（策略层建议稿；与 11 冲突以 11 为准）
6. 其余 `docs/`（规格、报告、变更说明，历史材料）

发现本文件与仓库事实不符：**先按仓库事实执行，当轮顺手修本文件**，不要沿用过期口径。

## 0.1 任务登记与待办纪律（2026-12-01 用户新规，强制）

1. **非 bug 需求**：用户提出的功能、优化、调研、文档、交付、流程变更，先登记到 `docs/developer/90-待办/全局待办总表.md` 的对应线（A–J）或 §16“近轮承诺回填”；不能只留在聊天里。
2. **bug 需求**：写入同一文件的 §17“临时待办（bug，2 天 SLA）”，必须带 `发现日期`、`截止日期 = 发现日期 + 2 天`、复现条件、影响面、状态。可复现且无外部阻塞的 bug **不允许超过 2 天未修**；到期未修必须升级给用户并说明原因。
3. **设备特定/外部阻塞**：只有特定 emulator、芯片、固件或需用户开机才能复现的，标 `【设备特定·模型/固件】` 或 `【blocked·需用户开机】`，不纳入 2 天 SLA，但必须写清“为什么不能一般化、需要什么证据才能关闭”。
4. **每轮收尾**：不管有没有代码改动，都把本轮遗留问题、新发现、用户新要求写进 `docs/developer/90-待办/全局待办总表.md`；完成项勾选并写 commit/证据，未完成项不许静默消失。
5. **规则落盘**：用户口头定的长期规则，必须当轮写进本文件（AGENTS.md）并 commit，不能只靠会话记忆；本文件与仓库事实冲突时按 §0 处理。
6. **上游学习**：可学技术先写进 `docs/developer/90-待办/全局待办总表.md` 线 J，再决定是否进入 E/D/F 线；学习结论必须带上游 sha、文件:行号、我们现状、代价与验收，禁止只写“上游有 X”。
7. **双仓库关注**：始终关注两个 GitHub 仓库——我们自己的 `ocean-2026/catos-os`（原仓库，main + 活跃 feature）和官方上游 `Nothing-Left2024/CatOS-Next`（master）。每轮开工/收尾至少 `git ls-remote` 或 `fetch` 一次；发现新提交记 sha/日期/主题，判断是否影响当前批次。官方新能力进线 J，**不直接 merge/cherry-pick**；没有变化就记“无变化”，不打扰用户。

## 1. 项目是什么，我们和官方版是什么关系

CatOS 是自研 32 位 IA32 内核（GRUB Multiboot 1 引导，无 long mode）+ **内核态块化 GUI 桌面**（没有"窗口系统"，只有 block 树：几何、层叠、命中、脏位、实例注册都由内核契约统一）。

**两个仓库，两个身份：**

| | 仓库 | 定位 |
|---|---|---|
| 我们 | `ocean-2026/catos-os`（云主机 `CatOs/`，Windows `D:\CatOs`） | **发行版**：桌面、CE 应用集、21 道门禁、交付包、开发者文档体系都在这里 |
| 官方 | <https://github.com/Nothing-Left2024/CatOS-Next>（分支 `master`） | **官方版本 / 上游**：常更新，是我们学习能力与工程笔记的来源，**不是我们的基线** |

> **口径（对用户与对外文档统一这么说）**：`Nothing-Left2024/CatOS-Next` 是**官方版本（上游）**，本项目 `ocean-2026/catos-os` 是它的**发行版（distribution）**——同一代 32 位 i386 + GRUB Multiboot 1 内核，发行版在官方内核之上加了块化 GUI、CE 应用集、门禁体系、安装/设置与交付流程。
> 兼容目标与差距台账见 `docs/developer/93-设计规格/kernel/官方版兼容层.md`。

和上游的关系是"读、学、试、记"，不是"合"：

- **禁止**把上游当远端直接 merge / 盲目 cherry-pick。两边架构不同（上游以行为模型与命令行能力见长；我们的核心资产是块化 GUI 契约与门禁体系），直接合并会把两套不变量搅在一起。
- 允许的是**能力级借鉴**：读懂上游某个机制的实现与笔记 → 用我们的契约重写 → 独立 commit → 全套门禁 → 记进 `docs/developer/91-上游学习/upstream-notes.md`（新建时用它；已有则以该文件为准）。
- 上游代码带 **Apache-2.0**（`LICENSE`）；我们自己的红线仍是**不引入 GPL/AGPL**——**唯一例外**是 §2.1 批准的 GRUB/Super Grub2 Disk 引导层（独立程序，不链接进内核，交付必须带 GPL 声明与对应源码获取方式）。抄一行代码前先确认许可，宁可照着思路重写。

**上游学习协议（每轮收尾前 10 分钟，或用户点名时）：**

```sh
git ls-remote https://github.com/Nothing-Left2024/CatOS-Next          # 记下 master sha
git clone --depth 1 https://github.com/Nothing-Left2024/CatOS-Next /tmp/CatOS-Next
# 读 README.md 的能力表 + 下列笔记；重点是"他们解决了什么问题、用什么代价"
```

上游笔记清单（等价于我们的 history/experience，写得比代码还值钱）：
`MODERN_OS_ROADMAP.md`、`ROADMAP.md`、`LIMITS_AND_EXEC_NOTES.md`、`GCC_CRASH_FIX_NOTES.md`、`SATA_SMP_NOTES.md`、`FAT32_BPB_NOTES.md`、`HDD_BOOT_NOTES.md`、`MOUSE_API_CEVER_NOTES.md`、`PCNET_FIX_NOTES.md`、`CDE_NOTES.md`、`DESKTOP_SHELL_NOTES.md`。

学到的东西写进 `docs/developer/91-上游学习/upstream-notes.md`，一条一行：`[上游 sha][机制]他们怎么做 / 我们的对应或缺口 / 值得试还是撞墙`。**不要**只写“上游有 X”，要写“我们能不能用、代价是什么”。

**2026-12-01 全量清单（上游 `fe617f2`；三轮增量到 `a97096b`）**：详细报告在 `docs/developer/91-上游学习/CatOS-上游Next-全部可学清单-2026-12-01.md`，声卡/驱动专项在 `docs/developer/91-上游学习/CatOS-官方版Next-声卡与驱动模型-2026-12-01.md`。读上游时先读这两份，再按需回源码；`docs/developer/91-上游学习/upstream-notes.md` 保留逐条代码级笔记（含 `a97096b` Phase 18 安装分流/双 ISO 增量）。任何“设备特定”结论必须按 §0.1 第 3 条标注，不得写成通用内核结论。

## 2.1 2026-12-03 用户决策（v2.82 冻结后）

1. **v2.82 冻结**：不再改 v2.82 内核与交付 ISO；新功能进 v2.83，版本号变更单独提交。
2. **I1 引导路径选 B（内嵌 GRUB）**，且做**可替换引导层封装**并预留 A 接口。用户已批准**仅引导层**的 GPL 例外：GRUB/Super Grub2 Disk 只作为独立引导程序分发，不链接进内核；每个交付 ISO 根目录必须带 `GRUB-GPLv3-NOTICE.TXT`、`GRUB-SOURCE-OFFER.TXT`、`GPL-3.0.TXT`，构建缺一即失败。细则见 `docs/developer/93-设计规格/kernel/I1-GRUB许可例外与交付-2026-12-03.md`。
3. **D2b 立项**：完整 RSA PKCS#1 / X.509 链 / 主机名 / 可信时间；拆四小批，独立门禁。
4. **C 线只做调研与初步兼容**：允许安装上游 CDE，但不改内核块化 GUI、像素出口与驱动模型。
5. **根目录 ISO 先不动**：不移动、不删除、不改名 `D:\CatOs` 根目录现有 ISO。
6. **跨夜监工只在用户提出跨夜任务时续期**；不常驻、不空转。
7. **PAT 暂不轮换**；仍只限 push/clone/pull，任何输出脱敏。
8. **不拆"应用仓 + 系统仓"**（2026-12-26 决议存档）：应用源码 4.8 MB 只占仓库 1.3%，拆开等于把 52 个探针与内核 ABI 分离。若将来要拆，切在 **SDK** 上，触发条件三条任一成立再议：① 外部贡献者提交 CE 应用；② 同一 ABI 需同时支撑 32 位与 64 位两条内核线；③ 需要不重编译内核就替换 app。

## 2. 仓库事实（不要凭记忆，改前先核）

- 版本号**唯一源** `kernel_v25/include/catos_version.h` 的 `CATOS_VERSION`（当前 `"2.97.0"`，2026-12-26）。未经用户批准不改版本号；v2.82 的冻结只作历史记录。
- 内核代码在 `kernel_v25/`；构建产物 `kernel_v25/build/`；ISO 默认 `kernel_v25/catos-v2.97.0.iso`（或 `catos.iso`，以 build.sh 实际产出为准）。
- CE ABI 槽位：**107 槽（索引 0..106）**，v2.81 时为 72 槽，72..106 在此后逐版追加（逐槽归属见 `ce_abi.h` 头部沿革）。ABI 表**append-only**。
- 块 kind 枚举 `include/gui/block.h` 的 `blk_kind`，同样 append-only。
- 实例注册 `src/gui/registry.c`：`GUI_REG_CAP` 槽位、`k_inst_kinds[]` 单表、`inst_register` 拒收未登记 kind。
- 几何唯一写者 `src/gui/layout.c`；合成唯一写者 `src/gui/compose.c` 的 `mark_subtree_paint` / `paint_before` / `sort_paint`；像素出口只有画布通道。
- 门禁入口 `tools/gate_all.sh`；门禁清单由脚本内 `GATES=` 一行定义（当前 **21 项**：`ce e3 vprobe locktest pixel drag dedup kinds stack-stack stack-region stack-flip stack-ztwo stack-window stack-menu link playwav playedge smp netproof animcontent bootlogin`）。`install-boot` **单列、不进这套清单**（用户 2026-12-13 拍板）；按总数计它是第 22 门。
- 证据目录 `artifacts/gate/<YYYYmmdd-HHMMSS>/`（入库）；ISO/bin/pe/o/ce **不入库**。
- 文档：`docs/developer/` **20 篇顶层 `.md`** 是入口（含子目录共 149 篇）；`docs/developer/11-roadmap.md` 是批次真相源；`docs/developer/90-待办/全局待办总表.md` 线 I 是 install/Settings/组件三项的记档（**该表停在 v2.82，当前执行入口是仓库根 `全部待办.md`**）；`docs/developer/92-经验与判例/CatOS-内核问题清单.md` 是缺陷与判例编号库；`docs/developer/92-经验与判例/history.md` / `docs/developer/92-经验与判例/experience.md` 是易错点与经验。

## 3. 硬红线（违反的代价通常不是编译错误，而是几小时后才显形的错位/残影/假绿）

**命名**

- 禁止 `window / win_id / wm_ / winstack` 一类窗口系统词汇出现在标识符、字段、注释里。系统里只有块；要说应用容器就说 `BLK_STACK` 子树。
- 组件实例统一 `xxx_inst_t` + `xxx_reg_slot()` + `xxx_close_inst()`；实例状态不进全局单例。

**ABI 与协议**

- CE API 表 append-only：只加槽，不重排、不删除、不改语义。
- `blk_kind` append-only。内核与用户程序共享的 typedef 只允许在 `kernel_v25/include/ce_rec_gen.h` 一处定义（`ce` 门禁会查）。
- 新增 kind 必须同步 `k_inst_kinds[]` 元数据表；designated initializer 漏项**编译不报错**，所以必须配运行时自检 + 门禁断言项数。

**内存**

- 内核栈 **8 KiB 硬限**：禁止递归；禁止栈上开几 KB 的临时数组。大缓冲走 `kvmalloc` 或帧分配，失败路径成对 `kvmfree`。
- `.bss` 不允许放大数组：静态大对象会挤占空间，还可能落进用户竞技场窗口，切 CR3 后解引用即崩。描述符表、行环、条目表、图片缓冲一律走堆。
- 分配器只有 `kvheap`（连续、页背书）与帧分配（4 KiB 页）两个正规出口，不自造静态 pool。
- `kvmalloc` 复用空闲 extent **不清零**：拿帧缓冲必须先显式种子拷贝/填底色。
- 依赖"是否已释放/是否会被覆盖"的判断，加自检，不要靠注释承诺。
- 低 64 MiB 有 PSE 身份映射：**NULL 解引用不崩**，不能用"没崩"证明空指针守卫有效（问题清单 #230）。

**几何与绘制**

- 只有 `layout.c` 写 `block.x/y/w/h`；事件与组件只经 `gui_set_pos` / `gui_set_geom` 写声明属性（`pos_x/pos_y/req_w/req_h`）并标脏，绝不落绝对几何。
- 只有 `compose.c` 的 `mark_subtree_paint` 负责子树置脏；别处只准置单块位。
- 层叠用 `layer`/`z` 显式表达，不靠创建顺序。父子同层时靠先序"父底先、子内容后"。
- 组件不直画帧缓冲；像素出口只有画布通道（`cvchan.c`）。app 不得自绘按钮/滚动条（组件批会加门禁）。

**UI 设计稿硬约束（2026-12-03 起，下不为例）**

设计稿/原型树（含 `browser.json` 这类外部来稿）落到块树前，必须先过这几条；违反即返工，不接受"看着像就行"：

1. `surface` 是**叶子块**（`layout.c:296-317` 落 `default: break`），**不能当卡片容器**；多子块会全部叠在父内容原点，卡片一律 `column`。全仓库除 `desc.c:145` 定义外无组件把它当容器。
2. 图标只有 9 个槽位（`icons.c:16`）：0 menu / 1 search / 2 settings / 3 file / 4 folder / 5 warn / 6 info / 7 close / 8 catos。**按语义选，不许按编号占位**。
3. 字形只有 8×16 ASCII(0x20..0x7E) + 汉字（`render_font.c`）。`‹ › ⟳ ★ ⋯ × − □` 之类一律渲染成 `?`，设计稿里出现符号必须换 ASCII 或内置图标。
4. `radius` 会被 `cap2_bucket` 量化到 `{4,8,12,16,24,32,48,64}`（`paint.c:604`）；写 4/8/12/16/24 这类桶内值，不写 6、10、14。
5. 字号只有 8/16/24/32 四档；`pad/gap` 只在 `style_calm==1` 时被 `grid_snap` 归到 {4,8,12,16,24}，紧凑 chrome 要为该档留余量。
6. 尺寸按**现状常量**（如 `browser.c` 的 `BR_VP_W=560` / `BR_VP_H=300`，整窗 560×358），不按设计稿的 640×480 假设。
7. 现状不具备的能力（标签页、视口滚动、`div/span`、页面 `border-radius`）**不许画进"现状"稿**，要单独立项。

落地检查：原型工坊（`docs/临时废弃/CatOS-UI原型工坊-2026-12-02.html`）的校验条已内置上述 1/2/3/4 四类检查；完整表见 `docs/developer/93-设计规格/gui/CatOS-UI原型工坊-使用指南.md` §8。

**许可与依赖**

- 不引入 GPL/AGPL。**唯一例外**：I1-B 的 GRUB/Super Grub2 Disk 引导层，按 §2.1 第 2 条与 `I1-GRUB许可例外与交付-2026-12-03.md` 执行；只允许独立分发，不允许链接进内核或把 GPL 代码抄进 `src/`。第三方源码放 `src/third_party/`，文件头注明来源与许可。
- 引导层交付硬门：`legal/GRUB-GPLv3-NOTICE.txt`、`legal/GRUB-SOURCE-OFFER.txt`、`legal/GPL-3.0.txt` 必须存在；`kernel_v25/build/patch_work_iso.py` 会把三者写到 ISO 根目录，缺失/空文件直接构建失败。
- 不抄 zlib/miniz 的 inflate 做 PNG；按自己的契约重写（已有先例 `feat/png-decode`）。

**仓库卫生**

- 每批结束不留脏树：`git status --short` 除本批改动应为空。
- ISO / bin / pe / o / ce **不入库**；证据目录入库。
- 证据禁止手写 stamp、禁止把被中断的门禁目录改名成通过；`ABORTED`/`PARTIAL` 永不构成通过结论。
- 一项改变落一个独立 commit，commit message 写清"改了什么契约/为什么"；可回滚优先于"一把梭"。

## 4. 构建（宿主 Linux；Windows 侧只做同步，不构建）

```sh
export PATH=/home/user/bin:$PATH
cd kernel_v25
sh build.sh iso        # 内核 + 内置应用 + 打 ISO（唯一可信的"出 ISO"入口）
```

- 只 `build.sh kernel` 出 `kernel.bin` **不会**更新 ISO：QEMU 仍引导旧 ISO，会得出"改了没生效"的假结论。
- `kernel_v25/build/` **不是纯产物目录**：`apps.list`、`pkg.list`、`mkdisk.py`、`gen_builtin.py`、`symtab.inc` 都被跟踪。`rm -rf build` 会删掉它们（恢复 `git checkout -- kernel_v25/build`）；只删 `*.o *.pe *.bin`。
- 清产物后的首轮构建可能报 `undefined reference to _ce_api`，**再跑一次**同命令即过；不要改链接脚本。
- 并行构建会截断 `extapp/build/*.o` 成 0 字节 → `ld: cannot find entry symbol _ce_main`（假红）。判据：`ls -l extapp/build/*.o` 有 0 字节就先 `rm -f extapp/build/*.o *.exe *.bin *.nobss.exe extapp/bin/demo.ce` 再建。
- 构建失败信息可能是 `undefined reference`（不含 "error"）：过滤构建日志要 `error|undefined`，并核对产物 mtime。
- 每次改动确认"产物真的新"：`kernel.bin` / `catos-v2.82.iso` 时间戳必须晚于最后一次 `.c` 改动。

## 5. 门禁与证据（证明"没改坏"的唯一合法方式）

```sh
setsid nohup sh tools/gate_all.sh --out artifacts/gate/<ts> > /tmp/gate.log 2>&1 < /dev/null &
# 每 60s 轮询 tail，不许在同一次工具调用里 wait / 长 sleep
```

- **必须脱离工具调用生命周期**：前台跑 6–10 分钟必被收尸（exit 143，脚本 `trap EXIT` 自写 `ABORTED`）。指纹：寿命 6–7 分钟 + 自写 ABORTED = 收尸；寿命 ~10 分钟且目录缺文件 = 整机重启。
- 整机 **间歇性重启**（本 VM 实测一天多次，间隔不固定）：长门禁跑不完时用 `--subset` 分片（单片 ≤4 门、≤4 分钟），跨片**复用同一个 `--out`**，最后 `--finalize` 做三方一致断言。
- `--finalize` 只做核对、不构建；对 `--no-build` 产物跑 finalize 会因缺 `build.log` 出新假红 `RESULT = RED: missing:build`。要么该片带构建，要么别用 no-build 做 finalize。
- 份数不许写死：`EXPECT` 由 `GATES` 列表长度推出；`build.log` 不进这个计数、单独判 `[ -s ]`。门禁名要"点名字"，不是数个数。
- 内容校验不是数文件：`tools/gate_logcheck.py` 必须扫**全部** `RESULT=` 行并点名失败组（pixel 按 `--- pixel group=` 逐段判），校验器自身要有反向自测 `tests/gate_logcheck_selftest.py`（中间 FAIL/末尾 PASS 必须判红）。
- 证据目录跑一次就可能改写已入库的四份文件：用 `tests/evid.py` 分流，不要覆盖历史证据。
- 通过口径是**三方一致**：15 份日志首行 sha == 镜像载荷 == `verify_iso_payload` 的 `ISO_BLOB_SHA256`。收尾必须自己手算一次 ISO 内嵌 blob 与 `build/kernel.bin` 的 sha，不要转述子代理的数字。
- 链接布局护栏：`python3 kernel_v25/tools/check_link_layout.py <pe> --strict` RC=0（arena-window 警告属已知）。

## 6. QEMU 与实机探针（口径固定）

```sh
/home/user/bin/qemu-system-i386 -smp 1 -cpu qemu32 -vga vmware ...
pkill -9 -x qemu-system-i386     # 只按名精确杀；禁止 pkill -f qemu（会匹配自身 bash -c 自杀）
```

- 探针默认 800×600×24（`GFX24_W/H`）。截图用 HMP `screendump` 后转 PNG；`screendump` 偶发不产文件，脚本要重试并先删旧文件。
- 镜像必须落 `/tmp`（工作区 `hpvs_fs` 不支持 QEMU 的 OFD 写锁，会 `Failed to get write lock`）；并发分片各用**私有**舞台目录，别共用 basename。
- `-m 4096` 会 OOM（主机 cgroup ≈4 GiB，实测上限 ~3840 MiB）；大内存验证按 256/1024/3840 降档。
- 键盘注入不可靠：QEMU 新实例 PS/2 常全丢；有 USB 键盘时 sendkey 只走 USB。开机后先丢弃性输入一次或等 1–2 s，避免幽灵按键污染第一条命令。
- 每次 boot 只跑一个场景（GUI 探针进 `gui_idle_loop` 后不退回 shell，同一次 boot 连敲第二条会被吞）。
- 探针造块不会自己上屏：出帧前 `mark_subtree_paint(gui_root_block())`；同 tick 两次 `gui_frame()` 会被双提交门控早退，要插 `gui_force_next_frame()`。
- 内存/线程类结论用串口 `-serial file:` 取证，文件在 guest 退出后再读；`ser_dec` 负数按无符号回绕，主机会话要按 int32 还原。
- 跑完套件清 `/tmp/catos_qemu_stage_*`（每份 ~65 MB，几百次能挤满根盘）。

### 6.1 QEMU 是共享资源，不是禁区（2026-12-06 用户新规）

用户明确：**QEMU 没有禁止使用**，禁止的是"抢跑/裸跑/互相踩"。父代理负责调度，子代理负责按窗口干活，不需要为等窗口停摆。

- **唯一闸门**：任何线跑 QEMU 必须 `sh tools/qemu_window.sh run <线名> <预估分钟> -- <命令...>`，由 `flock` 串行化并在 `artifacts/gate/QUEUE.md` 留进出时间。禁止直接调 `qemu-system-*`、禁止 `pkill -f qemu`。
- **时隙上限 15 分钟**：门禁一轮超过 15 分钟必须分片（`--subset` + 同一条 `sha.txt`），不许一条线把窗口焊死；整轮 ≥11 分钟会被 VM 周期重启连坐清掉，分片是默认姿势。
- **排班优先级**：用户报的 GUI 缺陷 > 门禁验证（把已改的代码判绿）> 自举链 G 格 > 探针补证 > 数据采集。同一时刻只有一条线在跑。
- **无需 QEMU 的活不许占窗口**：写用例、宿主层测试、lint、读码、文档一律平行推进；父代理每轮都要有零 QEMU 的线在跑，避免窗口空转。
- **交接**：释放时在 `QUEUE.md` 末尾写结果（PASS/FAIL/证据路径），下一条线据此前置判断，不重复构建。

## 7. 批次与代理协作

**批次切分**

- 每批 **≤20 分钟微批次**：一批只做一件事、一个 commit、一套门禁。长任务拆片，不要一口气跑 2 小时。
- **大幅或耗时改动开工前先设定时任务**（cron/巡检），防止单轮时长耗尽后无交接；任务完成即删，不留下无效定时器。
- 每刀完成即 commit、留可回滚点；**门禁按下面「批次门禁节奏」集中跑，不在开发中途逐刀触发 QEMU 全量门禁**。

**批次门禁节奏（2026-12-27 用户拍板，长期生效）**

- **开发期快验**：各线在分支/工作树上改代码，本地只跑宿主侧秒级检查——cc conformance、bootstrap CC2==CC3、Tier-0、编译 clean 无新增警告；**不触发 QEMU 门禁**。
- **批次验收**：凑齐一批（多条线/多个内容点）后合到一条集成分支，派**一个**子代理统一跑：宿主回归 → 子集/全量 QEMU 门禁 → 独立只读审查。门禁不在每个实现子代理里重复跑。
- **全量门禁频次**：QEMU 全量 `gate_all.sh` + install-boot 只在批次合 main 前跑一次；中途用 `gate_all.sh --subset <names>` 子集门（按改动相关门选）替代。
- 两条及以上在途线分别定稿后，再合并到同一集成分支（冲突先隔离处理）；无问题才 `--no-ff` 合 main、extraHeader 补推。
- 某刀长期停在同一处：换代理或父代理亲自接手；不要"再试一次"式空转。

**父子代理**

- **重大工程交子代理执行，主代理只当监工**：审核子代理的请求、盯进度与磁盘事实，不亲自下场抢活；交付前另派一个只读子代理**专查 bug**（不是原实现代理自审）。
- 子代理只做被指派的刀，不改范围外的文件；父代理负责复核数字（sha/帧数/门禁份数），**不转述子代理的结论当事实**。
- 给子代理的指令必须含：目标、边界（不许碰什么）、验收口径（哪几道门、什么算绿）、交付物路径。
- 子代理卡死判定：连续 30 分钟无新产出（无 commit / 无新 png / 无新日志）计一次；连续两次用 `send_message` 问阻塞点；同一代理连续三次卡死就 `kill_agent`，新派时把已产出文件路径与结论一并交接。
- 用子代理的批次必须同时挂**每小时巡检 cron**；巡检只读观察（peek 进度 + 磁盘事实），不改代码、不重跑构建。批次完成即删 cron。
- 巡检判"真产出还是空转"用磁盘事实：`git log -1`、`git status --short -- kernel_v25/src kernel_v25/include`、`artifacts/**` 最新 png/日志时间戳、ISO/bin mtime。progress 百分比会虚报，不作依据。

**常设并行线：自举线（2026-12-05 用户定，长期规则）**

- **每次任务开始，都同时唤醒「自举线」子代理**并让它起跑，不等主线派活；它承接 `全局待办总表` §18 的 **B1–B5**（B1 堆 1 MiB + cc2/cc3、B2 固定点脚本、B3 语言面、**B4/L3 内核与整系统自举**、B5 freestanding C89 合规完全实现）。
- 起跑前先 `pgrep -af qemu-system`：主线在跑门禁/探针时，本轮只派宿主层刀（脚本、用例、头文件、设计文档）；无 QEMU 占用才派 QEMU 刀。起跑记录回填到总表 §18.5。
- 目的是**不让系统层被编译器长任务拖停**：两条线并行，互不等待。
- **QEMU 单实例互斥是硬约束**：谁跑 14 门/探针谁独占机器；另一条线此时只做读码、宿主层测试（`tests/host_shim.c`，不起 QEMU）、写用例与脚本。自举线**不得插队起虚拟机**破坏门禁基线。
- 代理形态：与主线 organizer 平级的独立 OrganizerAgent，常驻可唤醒，不每轮新建；连续 30 min 无产出按下面"子代理卡死判定"处理。
- **停即续（2026-12-05 用户定）**：这条线是**长期任务**，目标只有一个——`§18` B5「freestanding C89 合规完全实现」达成 `§18.3` 五条。每刀交付后只要 B5 未 PASS，父代理必须**立刻唤醒它继续下一刀**，不等用户催、不改派别人。允许停的只有三种：B5 判 PASS、用户明确叫停、连续两刀无产出且已换代理。
- 详细约定（分支、起点、回报格式、验收）见 `docs/developer/90-待办/全局待办总表.md` §18.4。

**双审闭环（项目级强制）**

1. **功能审**：独立代理，只审不改，全量查正确性；之后每进若干整改 commit，**由同一代理做增量复核**（只审 diff），不要每次全量重来。
2. **审美审**：对比同类系统（Haiku/SerenityOS/KolibriOS/9front 一类）评视觉与交互；**每两轮换新代理**，同一代理最多连续两轮；上一轮已用过的代理不得在本轮复用。
3. 两侧 PASS 才算收口；审出的阻塞项当轮修、当轮重跑门禁；非阻塞项登记编号，不夹带进其它刀。
4. 审美审只对"有新增视觉面"的批次需要；纯内核/协议刀走功能审即可，但要在交付里说明为何不适用。

## 7.5 GUI 视觉规则（2026-12-07 用户拍板，长期约束，禁止回退）

1. **取消圆角合并**：相邻/贴边的组件**一律不再合并、不再互削圆角**。删掉"靠近就把相邻角改直角 / 拼成一个圆"的判定（`paint.c:corner_ri()` 的 flush 分支、`corner_ris()` 的父角继承）；**每个控件四角永远按自己的半径画完整圆角**。
2. **默认内边距 + 外边距**：全局默认 `GUI_PAD_IN = 8`、`GUI_MARGIN_OUT = 8`（`block.h`，按控件角色可覆写）。子元素位置 = 父边框 + 父 padding + 自身 margin + 自身尺寸。
3. **硬约束（防穿模）**：任何子控件到父容器边框的距离 **≥ 父容器圆角半径**（`pad + margin ≥ r`）。这条是排版约束，不是肉眼调参：不满足就该改半径或改 padding，不许让子元素画进圆角切除区。
4. **结构上只有一层背景**：对话框/卡片只画**一层**圆角面板；标题是**纯文本**（不带自身面板底色、圆角、边框）；按钮是这一层里的一行子控件，各自完整圆角 + 互相 margin。**"两层面板"是结构错，不是圆角参数错。**
5. **门禁**：pixel 门 `dlg` 组四条 —— `btn-corners-4`（三按钮四角都是圆角）、`dlg-single-panel`（垂直扫描面板色只有 1 段）、`no-corner-clip`（四角内切圆外必须是背景色）、`pad-min`（子控件到面板边 ≥8，读串口 `GUI:dlggeom`，不吃肉眼）。改圆角/padding 后必须全绿才可出件。

## 8. 交付规范

- **每轮测试完必须发运行截图 + 说明**（用户硬要求）。截图要与当轮 payload 对应，陈帧不许充数。
- 成品 ISO 命名 `catos-vX.YY.Z.iso`（三段式，**末段 Z 是修订号，从 1 递增到 99，满 99 进次段**；如 `catos-v2.83.1.iso`、`catos-v2.83.99.iso` → `catos-v2.84.1.iso`）。**禁止日期/时间后缀**（`catos-v2.83-prev-20261025-1212.iso` 这类一律不再使用，2026-12-07 用户新规）。构建完成后：
  - 推送 `origin/main`（口径 `git push origin refs/heads/main:refs/heads/main`）；
  - Windows 端 `D:\CatOs` 快进：`git -C 'D:\CatOs' fetch origin main; git -C 'D:\CatOs' merge --ff-only origin/main`（PowerShell 语法，别用 Bash）；
  - 新 ISO 放 `D:\CatOs\` 根目录，上一版按修订号递补保留（如本次 `catos-v2.83.1.iso`，上一版改叫 `catos-v2.83.0.iso`），**不要直接删用户的旧文件**。
- **每次工作完成后同步本地 `D:\CatOs`（含内核）**：代码、文档、内核改动一并推送；有内核改动的批次必须 `build.sh iso` 产出 `catos-vX.YY.Z.iso`，并复制到本地 `D:\CatOs\` 根目录（ISO 不入库）；Windows 端 fetch + `merge --ff-only`，不许只留云主机或只留本地。
- **GitHub 凭证只允许 push/clone/pull**，禁止拿 PAT 调 API、建 release、改权限或做其它操作；任何输出含 PAT 必须 `sed 's/ghp_[A-Za-z0-9]*/<redacted>/g'` 脱敏。
- 大项目交 bundle zip：清单用 `git ls-files` + 点名补充证据目录，**逐项跳过** `.iso/.img/.pe/.exe/.o/.ppm` 与大文件；禁止 `os.walk(repo)` 把 `artifacts/` 整卷进去（曾膨胀到 6.7 GB）。
- 交付索引 `artifacts/delivery/INDEX.md` 必须写：ISO 名/字节数/sha256、内嵌 payload sha/offset/size、门禁目录与份数、双审结论、帧清单、版本号、未做项。
- **换版必须先归档 prev（硬规则，2026-12-08 起，`T-2026-12-07-05`）**：任何一次出件，**在把新 ISO 写到仓库根之前**，必须先跑 `tools/iso_archive.sh --target catos-vX.YY.Z.iso`，确认上一版已按**修订号命名**复制进 `artifacts/delivery/prev/` 并在 `INDEX.md` 的「归档（prev）」段留下 `字节数 + sha256 + 归档时间`。禁止以下三种做法：①同名件被新件直接覆盖（旧件当场不可回溯）；②用日期后缀冒充归档；③只改根目录文件名而不进 `prev/`、不记 sha。脚本 `--dry-run` 必须 RC=0 才算流程通；归档失败（RC≠0）不许继续出件。历史教训：`catos-v2.83.0.iso` 曾被 2.83.1 直接覆盖且无 prev，导致 `T-07-02` 的旧件对照复跑做不了。
- 推 GitHub 失败就停下报错，不反复重试、不改用别的通道。

## 9. 文档纪律

- **四类结构（2026-12-01 起）**：`docs/developer/`（开发者文档，含 90 待办 / 91 上游学习 / 92 经验判例 / 93 设计规格）、`docs/用户手册/`、`docs/历史版本变更/`、`docs/临时废弃/`。总入口 `docs/README.md`。
- **新文档先入 `docs/临时废弃/`**：文件名带日期；用完把精华提炼到 developer/history/经验判例，原稿留档或删除，不两头维护。`docs/` 根不再新增 Markdown。
- `docs/developer/` 是唯一开发入口，新增子系统文档要挂进它的路由表或 `93-设计规格/README.md`，不要只丢在 `docs/` 根。
- `docs/developer/11-roadmap.md` 是批次顺序与撞墙项的真相源；`14-gap-closure-strategy.md` 是策略层建议稿，冲突以 11 为准并回改 14。
- 每遇新缺陷/新限制：更新 `docs/developer/92-经验与判例/CatOS-内核问题清单.md`（续号，带根因与判据），不只写在 commit message 里。
- 易错点写 `docs/developer/92-经验与判例/history.md`，格式 `所属项目[易错点]内容`；经验写 `docs/developer/92-经验与判例/experience.md`，格式 `[所属项目][经验]内容`。判定准则：管理不当或细心就能避免的意外算易错点；可复用的方法/算法算经验。
- 旧版本说明进 `docs/历史版本变更/`；过时文档只取精华，分别并入历史版本与经验判例，不把旧全文复制到新文档。
- 改 ABI、命令表、应用集、门禁清单，必须**同轮**同步对应文档（API 文档、`apps.list`、门禁表），否则下一轮会照旧文档重复排查。
- **回复要点必须落盘（2026-12-05 用户新规，强制）**：用户可能不看详细回复就直接发新需求，因此**每次回复都要把要点写入 `artifacts/nightshift/回复要点/要点-YYYY-MM-DD.md`**（追加式；每条含时间、主题、结论、下一步/待确认）。未确认前**不得删除或精简**；只有两种情况可清理该条目：① 用户明确说「我已阅读回复要点」；② 从用户新需求可判定其已了解该要点。清理时保留一行「已确认 YYYY-MM-DD HH:MM」，不删文件。
- **发现 bug 不用请示，直接修到底（2026-12-06 用户新规，强制）**：开发过程中发现的任何缺陷，**不再向用户请示**，一律即刻派子代理回去修；未办完的事同理，直接让子代理做完，**务必有始有终，不许做一半留一点**。仅当确实必须用户拍板（语义取舍、破坏性变更、需用户现场操作）时才停下，并**同时**登记到 `docs/developer/90-待办/全局待办总表.md` 与 `artifacts/nightshift/回复要点/`，让用户自己读；不得因等待回复而停工其它线。
- **失败允许重试一遍（2026-12-06 用户新规）**：构建、门禁、探针、推送任何一步失败，**允许原样重试一次**；第二次仍失败即按既定策略回退或改判据，**不许反复盲试**（禁止重试循环，也禁止把重试成功当成新证据）。
- 本文件（AGENTS.md）随新判例增补；增补要 commit，不要只在会话里说。

## 10. 判例速查（症状 → 根因 → 处置）

| 症状 | 根因 | 处置 |
|---|---|---|
| 改了代码但行为没变 | ISO 没重打 / cwd 在旧工作树 / `.o` 0 字节 | 核对产物 mtime；显式 `cd kernel_v25`；清 0 字节 `.o` 重建 |
| `cannot find entry symbol _ce_main` | 并发构建截断 `extapp/build/*.o` | 清 `extapp/build` 非空校验后重建（`build_ce.sh` 已有断言） |
| 门禁 6–7 分钟死掉、SUMMARY 写 ABORTED | 前台被工具调用收尸 | `setsid nohup … &` + 60 s 轮询 |
| 门禁目录缺文件、寿命 ~10 分钟 | 整机间歇重启 | `--subset` 分片 + 同 `--out` + `--finalize` |
| `RESULT = RED: missing:build` | `--no-build` 跑 finalize | 该片带构建，或别做 finalize |
| 门禁绿但 ISO 未被验证 | 门禁跑在等价构建 | 三方一致断言（日志首行 sha / 载荷 / verify_iso_payload） |
| 窗口只剩桌面底色 | 脏位没标 `mark_subtree_paint` / vmware 陈旧帧 | 先标脏；再换 `-vga std` 对照 |
| 子块被父底色盖掉 | 父 z 大于子 z | 父子同 z、先序父底先子后；或用 `block_is_ancestor`+`paint_before` |
| 状态行被底边裁切 | 根高预算算错（标题条/状态行未计入） | 逐块列根高预算并写死注释，别累加"大概" |
| 多开窗口看着像没多开 | 级联步长 24px 小于窗宽 | 横排瓦片：x += body_w + gap；根高超 avail 会回卷 |
| 点击后窗却聚焦前窗 | 取点落在前窗体内 | 点后窗未遮挡的可见边缘条 |
| 探针里新块全对但屏幕空 | 未标脏 / 双提交门控 | `mark_subtree_paint` + `gui_force_next_frame()` |
| 截图整屏空但串口正常 | `-vga vmware` screendump 取到陈旧前台缓冲 | 换 `-vga std` 重截 |
| `Failed to get write lock` | 镜像放在工作区 fs（不支持 flock） | 镜像先拷到 `/tmp` |
| 回归假 FAIL 一大片 | 分页器 `-- more` 吞键 / 整屏抓名滚出可见区 | 先 `drain()`；存在性用 `ls -l 单条目` |
| 同一秒内随机值不变 | 熵源只取 RTC 秒 | 混入 `timer_ticks` 与单调序列 |
| `static declaration follows non-static` | 新函数调用文件后面的 static helper | 补前置声明，或自带解析 |
| 结构体字段整体错位 | 二进制格式头字段少写（如 PE 段头 Name 8 字节） | 按磁盘布局逐字段对齐，objdump + Python 双验 |
| 目录项写入跨簇误报 | EOC 被当成断链 | 先判 run 最后一项，只有后面仍有条目才取下一簇 |
| 中文行右边框错位 | 按字节数算宽度 | `disp_width()` 按 lead 字节算 1/2 列宽 |
| 编译"成功"但产物是旧的 | `gcc … | head` 吞错误、`$?` 取到 head 的 | 不用管道、用 `; echo $?` 或 `&&`，再核产物 |
| `gui drag` 无 `GUI:` 结果行、串口只剩 `PF:MC2` 帧行 | CUA 注入动词表把探针名 `drag`/`hit` 当动词劫持 | 整行只有一个词按探针、带参才走 CUA（`cua_is_verb` 撞名豁免） |

## 11. 上游能力对照（学到什么、我们缺什么——**动手前先 grep 核实现状，不要凭本表断言欠缺**）

> **2026-12-01 结论（上游 `fe617f2`）**：先做三件——用户态线程模型、AHCI 块层、FAT 全卷 fsck + 落盘 undo journal；次做 TCP 重传/连接表、GPT/bootselect/devfs、HDA 内核后端与用户驱动 ABI。明确不学：固定 4 MiB/单 PDE 的 COW、全局 fd 与 IRQ 里直接调用户信号 handler、AP 只跑 idle 的 SMP、无 capability 的用户驱动、CDE 320×200 桌面。下表是能力对照，逐条细节以 `docs/developer/91-上游学习/CatOS-上游Next-全部可学清单-2026-12-01.md` 为准。

| 上游机制 | 上游做法要点 | 对我们的意义 |
|---|---|---|
| AHCI/SATA 块层 | 多控制器（芯片组+扩展卡）、每端口一盘、48 位 LBA、4 MiB PRD、COMRESET 冷盘唤醒、`disk rescan` 热插拔、命令出错软复位重试、连续 4 次失败短路 | **2026-12-01 更新**：`feat/upstream-p0` 已完成只读 IDENTIFY 探测（QEMU ich9/VMware SATA，型号+容量通过），但**块层读写未接**，启动盘仍 ATA PIO。下一步是 `block` 抽象 + AHCI 后端，切换前必须写后回读验哈希 |
| fork + COW | 父子共享只读页，#PF 复制私有副本，引用计数保证退出一致 | 我们是 spawn/wait 模型；**P2**，先做线程模型与 fd/信号统一。上游 COW 只遍历一个 PDE（4 MiB 窗口），我们不能照搬 |
| 用户态线程 | 线程与进程共用 `proc_t`，`tgid` 标组；同页目录、独立内核栈/用户栈；线程栈顶留 64B 给 syscall 取参 | **P0**，对齐当前多线程任务。学“进程=地址空间+资源，线程=执行流+栈+TLS”，但槽位要独立，不能把线程和进程混在一张 16 槽表 |
| 同步原语 + 内核线程 | spinlock/mutex/semaphore/waitqueue + `kthread_create` 统一调度 + lockdep 报 AB-BA | 我们无 SMP、无通用锁抽象。**P1** 先做 waitqueue+mutex；上游 `mutex_lock/sem_wait` 有“入队后、睡眠前被唤醒”的丢失唤醒窗口，必须改成同临界区复查或 wake 序号 |
| fd 表 + pipe + 信号 | 每进程 8 fd、文件缓冲池、`dup2`、`ipc_pipe` 环、`kill`/`signal` | 我们的管道是任务级重定向；fd 抽象可作下一轮通用化参考。**不要抄**其 pipe close 同时减 readers/writers、文件 fd 无 offset、PIT 里直接调用户 handler 这三处 |
| 扇区级 undo journal + fsck | 写 FAT/目录项前保存旧扇区到保留区，挂载回滚未提交事务；`fsck` 全卷位图查 lost/cross-link/loop，`-r` 回收；`/var/log/state` 脏标志 | **P0/P1**：我们有内存态 FAT 条目日志与目录树 fsck，但**没有全卷 lost-cluster 回收、没有落盘回滚**。先做只读全卷 fsck，再做 journal；journal 只包元数据，22 槽会分批，不是整操作原子 |
| 崩溃可观测性 | 内核日志环 + `/var/log/klog`，`dmesg` 看本次/上次，含上次 fault 记录 | **已落地**：`dmesg` + `/BOOTLOG.BIN` 上次崩溃落盘（P0 `d535b4a`）；设备特定/VMware 场景仍按 G 线真机复测 |
| live / installed 双模式 | 无盘时自动 16 MiB RAM 盘 + 装 `/bin`；有已装盘则扫描分区进入并提示版本升级 | 与 I1 install 直接相关：上游“扫描已安装分区 + 版本比较”可作 install 完成后的自检口径 |
| 磁盘安装与首启 | 空盘自动建卷（仅无 0x55AA 的真空白盘）、`format` 逐写校验并回读、失败原因明说 | I1 仍缺**磁盘引导路径**；上游 `bootselect/install/vol` 可借形态，但不要直接搬其自写两段式 bootloader，除非确定只做 BIOS-only |
| GPT / 多分区 | 保护性 MBR 0xEE → GPT 头/备份头，EFI 系统分区映射 FAT 候选，Windows 基本数据 0x07；`part_scan_disk()` 返回分区数量不是 0/-1 | **P1 只读 GPT 解析**：先列分区、能挂 FAT32 ESP，写路径不动；注意 LBA 32 位上限，>2 TiB 要显式报错 |
| `/dev` 虚拟设备 | `/dev` 是真 FAT 目录，节点由内核虚拟；shell/CDE/CE 共用 `cat/save/ls`；磁盘/分区/驱动通道节点 | **P1 最小 devfs**：null/zero/random/console/version/uptime/meminfo；所有文本输出必须有边界（上游 `ls /dev` 曾因无界 append 踩栈） |
| 错误文案与边界 | 挂载失败写明 NTFS/FAT16/exFAT/无引导记录；`/dev` 输出全程带边界 | 我们的 mount 报错可逐条对照，把“沉默失败”改成“说清原因” |
| 启动页与进度 | 文本启动画面 + 块字母 logo + 逐阶段百分比（刻意放慢便于观察） | 品牌批之后可做；不得牺牲启动耗时指标 |
| PS/2 鼠标 | IRQ12 中断采集 + 轮询兜底，键鼠共享 8042 不互饿；软件光标最上层合成 | 我们已有软件光标与离屏缓冲；【设备特定】QEMU/VMware 的 8042 行为不同，注入失败先查宿主/设备，不要直接判内核 |
| 工程笔记体系 | 每个坑一篇 notes（GCC 崩溃、SATA/SMP、FAT32 BPB、HDD 引导、limits/exec、鼠标 CE 版本、PCNET） | 与我们 `docs/developer/92-经验与判例/history.md`/问题清单同构；借他们的“现象→根因→修法→验收”结构，补我们缺的“为什么这样修” |

### 11.1 设备特定结论（不得一般化）

以下结论只在特定 emulator/芯片/固件成立，必须原样带标签，禁止写成“硬件普遍如此”：

- **【设备特定·VMware ES1371】** VMware 的 ES1371 模型会丢弃 PCI bus-master 位，导致不能 DMA；QEMU 的 ES1370 模型没有这个行为。不能据此断言真实 ES1371 硬件不支持 DMA。
- **【设备特定·VMware AK4531】** ES1371 在 VMware 下不出声的根因是 AK4531 codec 未解静音；QEMU 没有 AK4531 模型，无法复现。必须 VMware 真机/示波器验证。
- **【设备特定·QEMU ich9-ahci】** 端口启动前 `PxSIG` 可能是 `0xFFFFFFFF`，选端口要允许 `SSTS.DET==3` 兜底；真实 HBA 上电即填 SIG，不能把 QEMU 行为当规范。
- **【设备特定·VMware SATA `15ad:07e0`】** VMware 会先清 `PxCI` 再写状态 FIS，驱动在 CI 清零瞬间读 `PxTFD` 可能得到 `0xC0` 中间态；必须等 BSY 落下再看 ERR/DF。QEMU 不暴露这个时序。
- **【设备特定·QEMU HDA】** QEMU HDA codec 用 stream tag 0；真实 codec/VMware 常用 tag 1。HDA 路由必须走 `pin → connection list → converter`，不能假设固定 tag。
- **【设备特定·QEMU/VMware PCnet】** 16 位模式下 RAP 在 `+0x12` 不是 `+0x14`；其他 PCnet 兼容芯片要按数据手册复核。
- **【设备特定·BIOS INT13h/INT15h】** `INT13h AH=42h` 单次最多 127 扇区（实战用 120）；`INT15h AH=87h` 的 `CX` 是字数不是字节；GDT 0x20/0x28 必须是有效 flat 描述符。只在 BIOS/CSM 环境成立，纯 UEFI 不适用。

### 11.2 交付形态红线（2026-12-10 用户定，长期）

- **ISO 只作安装介质**：ISO 的唯一正式用途是"装到硬盘"。它允许进入**预览模式**（能看界面、能点、能跑只读演示），
  但预览模式**不等于**完整系统。
- **完整功能只在硬盘上的 CatOS**：持久化（配置、用户、应用、文档）、多应用长驻、需要写盘的能力，只有从硬盘引导的
  系统才提供；预览模式不得假装拥有它们。
- 因此任何"这个功能在 ISO 里能用"的结论都不构成验收；验收一律以**硬盘安装后的运行态**为准。
- 当前事实（2026-12-10 核查）：ISO 走 GRUB El Torito 直接载内核进桌面；`catos_disk.img` 的 MBR **只有分区表**、
  没有引导代码，硬盘自身还不可独立引导，也没有安装器。即"ISO 只作安装用"目前**尚未具备落地条件**，
  属在建项（见待办 T-2026-12-10-30..33）。

## 12. 长期记忆口径（用户既定、跨会话有效，务必照做）

这些是用户长期设定，不随任务变化；与当轮口头指令冲突时以当轮为准。

1. **修完 bug 直接出件**：确认修复后直接重编译、注入、交付，不再请示是否动手。
2. **每轮推送后同步两端**：`origin/main` 推完，Windows `D:\CatOs` 立即 `fetch + merge --ff-only`；新内核以 `catos-vX.YY.Z.iso` 放 `D:\CatOs` 根目录。
3. **项目级双审闭环**：先派只读功能审代理全量查正确性（后续整改做增量复核），通过后再派审美审代理对比同类系统；审美代理**每两轮换新**；两侧 PASS 才算收口。允许子代理再派子子代理。
4. **测试完必发截图 + 说明**：虚拟机跑通的运行截图要随交付发给用户，帧必须对应当轮 payload。
5. **一版彻底完成即 commit + push**：每个迭代版本收口后提交并推 GitHub；创建/推送失败就停止，不反复重试。
6. **内核问题清单持续维护**：每遇到新的内核限制/bug，当轮扩写 `docs/developer/92-经验与判例/CatOS-内核问题清单.md`。
7. **父代理盯子代理**：定期看进度，卡住立即干预（杀卡重派或亲自接手），不无限等待；子代理每批 ≤20 分钟。
8. **备份一律压缩归档**：zip/tar.gz 留存，不留未压缩的备份目录。
9. **双仓库例行关注**：`ocean-2026/catos-os`（我方发行版）与 `Nothing-Left2024/CatOS-Next`（官方上游）每轮至少 `ls-remote` 一次；上游新能力只学不并，写进 `docs/developer/91-上游学习/upstream-notes.md`。
10. **ISO 只作安装介质**：任何"在 ISO 里能用"都不构成验收，验收以硬盘安装后的运行态为准（详见 §11.2）。

## 12.1 教训索引（本文件之外的三本台账，写新判例前先查重）

| 台账 | 内容 | 何时写 |
|---|---|---|
| `docs/developer/92-经验与判例/history.md` | 易错点（管理/细心可避免的意外），格式 `CatOS[易错点]…` | 每次踩坑并解决后 |
| `docs/developer/92-经验与判例/experience.md` | 可复用方法/算法，格式 `[CatOS][经验]…` | 学到新方法后 |
| `docs/developer/92-经验与判例/CatOS-内核问题清单.md` | 内核限制/bug 编号库（带根因与判据） | 每发现一个内核级缺陷 |

本文件只收"开工前必须知道"的收敛结论；细节留在上述三本台账，避免两处维护。

## 13. 本文件的维护

- 新增一条"必须遵守"或一个高频判例 → 当轮加进对应小节，并 commit（message 用 `docs(agents): …`）。
- 每轮对话收尾 → 对照 §0.1 更新 `docs/developer/90-待办/全局待办总表.md`；本轮新增规则同步写进本文件，不能只留在聊天。
- 设备特定结论 → 必须进 §11.1 并带 `【设备特定·模型/固件】` 标签；只在一台机器成立的，禁止升级成通用红线。
- 每完成一个大批次（六刀、install、组件契约），回头删掉已经内化成代码约束的条目，保持本文件"读了就能开工"的密度，不变成第二本问题清单。
- 本文件不记录一次性的任务进度、sha、帧数（那些属于 `artifacts/delivery/INDEX.md` 与会话记录）。
