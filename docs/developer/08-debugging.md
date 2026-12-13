# 调试与排错

先给结论：CatOS 的故障里，**相当一部分不是代码坏了，而是环境/工具链把它做成了“看起来坏了”**。所以排查顺序永远是：先排除假红，再怀疑代码。

## 假红清单（按命中率排序）

1. **`ld: cannot find entry symbol _ce_main`** —— `extapp/build/*.o` 有 0 字节文件。先 `ls -l` 看大小，`rm -f extapp/build/*.o` 重来。并发构建、构建被中断都会留下这种半截产物。`build_ce.sh` 现在有非空断言，但断言出现之前的历史脏文件仍会踩。
2. **构建/门禁跑到一半被收尸** —— 前台调用有生命周期上限，跑到 6~7 分钟被掐，日志尾部是 `RESULT = ABORTED`。正解是 `setsid nohup sh ... > log 2>&1 &` 脱离，再独立轮询。`trap EXIT` 会诚实地把这次记成 ABORTED——它不是失败证据。
3. **机器间歇性重启** —— 云主机不是稳定长跑环境，重启间隔从十分钟到一小时都观测过。所以长任务必须可分片：`--out` 复用目录、`--subset` 分片、`--finalize` 收口。别设计“一次跑完否则重来”的流程。
4. **两处构建同时跑** —— 会互相截断 `.o`（见第 1 条）。同一个仓库同时只跑一个构建；要并行就在独立 clone 里跑。
5. **stale 帧当证据** —— 改了代码但没重拍，或者拍了但 payload 已变。看帧前先核它对应的 payload sha。
6. **PARTIAL 被当全绿** —— `--subset` 跑出的 `PARTIAL = GREEN(本片)` 只代表这一片，不代表 14 门。
7. **磁盘满** —— `/tmp` 是 overlay，跑 QEMU + 多份 ISO 时留意 `df -h /tmp`。出现过空间打满导致构建失败。
8. **残留 QEMU 进程** —— 上一轮没杀干净，占端口/占内存，探针连不上监视器。`pgrep -x qemu-system-i386`，必要时 `pkill -9 -x qemu-system-i386`。

## 内核侧诊断

| 手段 | 用法 |
|---|---|
| 串口日志 | `serial_log.c` 把关键事件写 COM1；QEMU 加 `-serial file:/tmp/com1.log` 或 `-serial stdio` |
| 全屏崩溃报告 | `bsod.c`：异常时打印寄存器/栈/故障地址，取代“静默 halt” |
| 诊断分发 | `diag.c`：ring0 故障与 ring3 任务死亡的统一上报路径 |
| 启动时间打点 | `btime_mark("K0 ...")` 系列，判断卡在哪个初始化阶段 |
| 自检 | `paging_static_slot_guard_selftest`、`kvheap_selftest`、`registry_selftest`、`kinds_selfcheck` |

崩溃分级（panic tiers）与报告字段见 `docs/developer/93-设计规格/kernel/panic-tiers.md`。

## QEMU 口径

文本：

```
qemu-system-i386 -kernel kernel_v25/build/kernel.bin -m 256
```

图形探针（门禁同款）：

```
qemu-system-i386 -smp 1 -cpu qemu32 -vga vmware -m 256 -cdrom kernel_v25/catos.iso
```

带网卡（PCnet）：

```
-netdev user,id=n0 -device pcnet,netdev=n0
```

带声音（QEMU ≥ 7.1 没有 `-soundhw`）：

```
-audiodev wav,id=snd0,path=snd.wav -device sb16,iobase=0x220,irq=5,dma=1,dma16=5,audiodev=snd0
```

截屏（HMP → PPM → PNG）：

```
-monitor unix:/tmp/qmon,server,nowait
printf 'screendump /tmp/shot.ppm\n' | socat - unix-connect:/tmp/qmon
```

## 排查顺序模板

碰到“门禁红了”，按这个顺序走，别一上来就改代码：

1. 看 RED 的那份日志首行 sha 和本次构建 sha 是否一致 → 不一致是证据错配。
2. 看目录有没有 `ABORTED` → 有就是没跑完。
3. 看是不是 `--subset` 的 PARTIAL → 是就不能下结论。
4. 看构建是否中途被掐/0 字节 `.o` → 重编一次。
5. 以上都排除，再读日志正文定位断言。

## GUI 特有的排查

- **画面错位**：先怀疑有人直写了 `x/y/w/h`（违反几何单一权威），再查 `dirty_layout` 有没有冒泡。
- **残影/闪烁**：查脏标记是否漏置（`dirty_paint`），或 damage 被合并成整帧。
- **点不中/点穿**：查 `inert`、`overflow=CLIP`、层叠键与命中顺序（命中与绘制顺序相反）。
- **标题条断裂**：标题条是一条 `ROLE_BAR`，中间的文本叶子不能自带底色、不能另起容器。第 1 轮审美审就是抓这个。
- **聚焦不生效**：查组件 kind 是否在 `k_inst_kinds[]` 登记过；没登记 `inst_register` 会拒收。
- **关不掉**：查关闭控件是不是 `b_button`（20×20 方形钮），文本块画的 `×` 没有钮面也没有正确命中区。

## 记录义务

修好一个坑之后，按仓库约定写进两处：

- `docs/developer/92-经验与判例/history.md`：`所属项目[易错点]内容`，写“在什么设备做什么操作会出问题 / 加什么参数能解决”。
- `docs/developer/92-经验与判例/experience.md`：同格式，写“学到了什么好做法/好算法”。

这两份是要跨项目复用的经验库，不是流水账。写的时候写“可复现的操作 + 判据”，不要写“今天修了个 bug”。


## 崩溃现场怎么读：BSOD 转储字段（2026-12-13 新增）

崩溃时 `bsod.c` 一次性往 COM1 打这几段，headless 也能直接定位：

```
[bsod] PANIC: CPU EXCEPTION vector=.. eip=.. err=.. cr2=.. esp=..
       draw=<最后绘制块 id> kind=<块 kind> rnd=<render 指针> txtph=<文本阶段>
 SP<24 字原始栈>   FR<最多 5 帧返回地址>
win=<窗口 id> + 最近 32 条路径事件
```

判读顺序（按能排除的量从大到小）：

1. `rnd != 0` → 崩在某个组件 `render` 回调内，直接查该块；`rnd = 0` → 不在回调内，往下看。
2. `txtph`：1=刚进 `txt_draw_block_lr`、2=折行完成、4=逐行绘制中、0=已退出。文本类崩溃看这个。
3. `draw/kind`：最后正常绘制的块。若崩溃点紧接其后，嫌疑在该块之后的绘制/命中链。
4. 栈：用 `nm kernel.pe | sort` 把返回地址换成函数名；`SP` 24 字可以反推无帧指针时的调用链。
5. `eip == cr2` 且 `err=0`、PDE 为空 → 取指目标本身没映射（野函数指针），不是栈溢出。
   本仓 PDE9 区 `[0x2400000, 0x2700000)` 是 mmap/PIE 懒映射区，落在这里的"地址"多半是数据被当成了函数指针。
6. 同一个用例"带插桩不崩、去掉就崩" = heisenbug，插桩本身改变时序；此时不要写"已修"，要写"未闭合 + 下一步探针"。

已知样本：`artifacts/gate/20261213-153458/p3c/serial-window.log`（`eip=cr2=0x2612300c`）。

## #PF 野指排查法：g_draw 打点的时序陷阱 + 三层判读 (i)(ii)(iii)（2026-12-13 新增）

### g_draw 打点的写入时机（别被"draw=6 kind=4"带偏）

`paint_node_r` 里块的默认绘制与打点顺序（`paint.c:1422-1427` 一带）：

1. 走块的默认绘制分支；`BLK_TEXT` 分支在**默认绘制里面**就调 `txt_draw_block()`。
2. 默认绘制返回后，才写 `g_draw_id / g_draw_kind / g_draw_render`。
3. `if (b->render) b->render(b->id);` 回调执行完，`g_draw_render` 复位为 0。

这几个存储是 `volatile`，编译器不会重排。由此得到两条硬判读：

- **`rnd != 0`** 才是崩在块 render 回调里；**`rnd = 0`** 就已经把"崩在 render 回调"排除掉。三次现场全 `rnd=0`，render 槽不是第一嫌疑，不要把间接调用断言优先排到 render 槽。
- BSOD 上的 `draw=6 kind=4(BLK_TEXT) rnd=0` 含义是：**第 6 块（TEXT）已经完整画完、render 槽也已复位**，崩溃发生在它之后，而不是"崩在第 6 块文本绘制里"。

### 三层判读：崩在第 6 块之后的哪一段

默认绘制之后、下一节点之前，可能的故障点分三层，探针位置要据此布：

- **(i) 第 6 块自己的尾巴**：`gui_hover_target()` / `gui_draw_border()`（默认绘制返回后的命中/边框）。
- **(ii) `paint_node_r` 返回后、进入下一节点之前**：祖先链裁剪求交 `clip_rect_t`、子块遍历、`CLIP_CHAIN_MAX` 那段。
- **(iii) 下一个节点的默认绘制**：`paint_halo()`、`sh_paint()`（elevation 九宫阴影）、`body_fill()`、`txt_draw_block()`、`gui_blit24*()` 等。它崩了，`g_draw_*` 还停在第 6 块，看起来像"文本块"，实际是下一节点。

区分手段：在 `paint_node_r` 入口打一条环形留档（`PF:NODE`，最近 8 条：id/kind/render/父 id），崩溃时最后一条 `PF:NODE` 就是"正在画的块"；再配合 `g_draw_*` 即可判 (i)(ii) 还是 (iii)。

### 两类 `eip==cr2` 机制，别只押 ret

`eip==cr2`、`err=0`、`cs=8` ring0、PDE/PTE 全空，只剩两种机制：

1. **未探过的间接 call/jmp**：hover、父链遍历、下一节点默认绘制里的槽。
2. **ret 到被写坏的返回地址**：文本链路最典型——字形/位图写进定长栈缓冲，写穿上一帧返回地址。

判 ret 的关键看野值在栈上的位置：野值落在 `esp-4`（刚弹出的返回地址槽）才是顶帧 ret 被写穿；落在 `esp+N` 的结构/栈局部槽，则更像经槽间接跳入。排查时 BSOD 转储要同时打 `esp-16..esp` 四字（`SP-`）和栈顶 24 字，并对 PDE9 区间 `[0x2400000,0x2700000)` 打标。

> **2026-12-13 trace 更正（对照 ISO `52ad9eea`/PE `ef90781d`，两窗 menu 均 #PF）**：上一条"`esp+N` 落槽 → 更像间接槽"的推断**不绝对**。ring0 协作切换 `cpu_switch_to`（`cpu.s:179-185`，PE `0x100024b`）的 `ret` 会从换入任务**协作帧**（低→高 `[edi][esi][ebx][ebp][retaddr]`，20B）弹出保存 eip；野值即使在 `esp+N`，也可能是 shell 深层协作帧返回槽被写穿，不是间接 call/jmp。本批两窗末 TB 链逐字一致：`gui_frame→sh_paint→gui_frame→gui_frame→reschedule`，末 TB jmp 进 `_schedule_to`，跳飞由 `cpu_switch_to.ret` 完成；33 条间接点寄存器值无一等于 `0x2612xxxx`。判读时先区分"协作帧 ret / ISR 帧 iret / 寄存器间接槽"三条路径，不要只凭野值相对 esp 的位置定机制。

### heisenbug 对照义务

插桩轮如果多跑一次都不崩，**不能写"没崩=干净"**。同一轮必须再跑一次「探针关 + 毒化关」对照（插桩前那版构建，毒化默认关），同组跑同一个用例，对比插桩开/关是否只是时序差异。若探针关崩同型（`eip==cr2`、`err=0`、`cs=8`、栈段/eax 形态一致），即确认探针掩蔽了 heisenbug，缺陷未闭合，下一步应扩 BSOD 打点或做受控故障注入，而不是宣布修复。

故障注入同型判据要严格：`eip==cr2==注入值`、`err=0`、`cs=8`，且 `esp` 与真实崩溃栈字形态一致（重点看 esp 是否落在既往 `011d????` 段）；`esp` 不同即判"不同型"。

> **2026-12-13 写点/watchpoint 时窗掩蔽记录（PF 线）**：GDB-RSP 写点/watchpoint 全线停为死路——无写点对照 w2 trace 崩 `2612520c`，diag 重建无写点 menu 2/2 崩（`2612110c`/`2612140c`）；带 4 个 watchpoint 的 w7/w8 却帧到 271+/1400+ 不崩。挂点改变调度时序与栈布局，属同类插桩掩蔽；"带写点不崩"不得作为排除依据，复现与取证必须在最少打点/无探针构建上做，崩溃现场用 #PF 入口只读转储（PF:CR）自抓，不依赖 GDB 挂点。

### 崩溃现场口径：QEMU 报的 `esp` 不是帧基址（2026-12-13 PF 线定稿）

**别拿 QEMU `-d int` 打印的 `esp` 去算帧**，它是 stub 压到一半的中间态。正确算法：

1. 从 `int_frame_t` 的 **`err` 槽**倒推：CPU 进 exception 时从故障栈指针 `E` 往下压 `eflags / cs / eip / err`，压完 `esp = E − 0x10`，`err` 落在 `E − 0x10`。**所以 `E = &f->err + 0x10`，`E` 才是故障前 esp。**
2. 帧基址 = `eip 槽地址 − 0x38`（`int_frame_t` 里 `eip` 在 `+0x38`）。
3. QEMU 打印的 `esp` 通常等于 `基址 + 0x20`（stub 已压 `intno(4)` + 4 个段选择子 `0x10`，`pushal` 还没压）——它比 `&err` 低 `0x24`，**这是时序，不是帧错位**。

实测样本（diag2 `b183d72a`/`603f6a0c`，menu，#PF `eip=cr2=0x2612140c`）：

- eip 槽 `0x011dba2c` ⇒ **帧基址 `0x011db9f4`**；
- `err@ba28` ⇒ **故障前 `esp = E = 0x011dba38`**；
- QEMU 打印 `esp=0x011dba14 = b9f4 + 0x20`，与上面自洽；
- 同帧校验：`eax@ba10`、`ebx@ba04`、`ebp@b9fc` 与 QEMU 报的寄存器逐一吻合，整帧合法。

配套转储（只读、不改控制流）：`E = &f->err + 0x10`，打 `[E−0x60, E+0x40)` 一段逐字标地址，再打 `cur_task->ksp` 五字、`tss.esp0`、`cr3` 与 `cur_task->space.dir`。**不要自己估 `esp − 0x10` 当锚点**（本轮就因此把 16 字窗口锚歪了）。

## 探针跨上下文切换不可信（2026-12-14，ring0 #PF 排查）

**结论（硬纪律）**：挂在 `task_sleep_ticks / reschedule / schedule_to` 这类会经 `cpu_switch_to` 切走再切回的函数上的帧指针探针，**其返回槽/帧读数跨切换不可信**，不能作为"槽被谁写坏"的证据。

机理：
- 调用链 `task_sleep_ticks → task_block(尾跳) → reschedule(尾跳) → schedule_to`，尾跳不压 RA；切走再切回后，`__builtin_frame_address(0)` / `[ebp+4]` 所指的帧可能已经不是原帧（同任务重入或不同任务复用同栈区），此时读到的是别人的槽。
- `-O2` 下 `__builtin_return_address(0)` 还可能读寄存器/栈副本，而不是栈槽本身。

判定实验（14h，3 窗 f1/f2/f3）：在 `schedule_to` 的 `cpu_switch_to` / `cpu_switch_park_and_resume` **前后各读一次同一绝对槽**（不依赖 ebp 重算，直接按记录的绝对地址），打 `PF:SWAP slot= before= after= tid= esp=`，并打 `frame_ok`（ebp 是否落在 shell kstack `[011da8a0,011de8a0)`）。三窗 39×3 次切换 **before 全部等于 after**，停车期间该槽无人写入；但 `frame_ok` 约一半为 0（切到/切自 idle 栈时帧指针不在 shell kstack）。

**据此作废**：14c/14d 各窗 `PF:RAG-CORRUPT` 批次（`schedule_to`/`task_sleep_ticks` 自报的 saved/now 差异）按"帧指针假设可能读错"降级，**不作为写者证据**。后续若再监视栈槽，**只按绝对槽地址**读（开机/首次入帧时记录槽地址，全程不依赖 ebp 回溯），并在切换两侧对照 before/after；不要再用跨切换的 `[ebp+4]` 自读 RA 下结论。

**补充口径（2026-12-14 01:58 监工复核）**：读点法不能用于切换相关缺陷的定性；§2.10.3 及后续各表样本均为样本级事实，不代表结论，不得据其推断"野槽在哪一层帧/写者是谁"。减法隔离（只改配置/构建开关、不写读点）是下一轮手段。
