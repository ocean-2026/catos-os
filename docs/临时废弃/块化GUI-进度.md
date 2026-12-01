# 块化 GUI 进度表（通宵推进用）

> 每完成一轮（一次提交/一次探针）就在 §2 追加一行，别删历史。
> 规格见 `docs/developer/93-设计规格/gui/块化GUI-设计规格.md`；分支 `feat/gui-blocks`，工作树 `/home/user/work/gui-blocks`。
> 截止：2026-11-24 10:00（Asia/Shanghai）。09:30 之后只做汇总与报告，不再开新功能。

## 1. 里程碑状态

| 阶段 | 内容 | 状态 | 探针/证据 |
|---|---|---|---|
| M0 | 骨架：块树/btable/`gui_frame`/LFB 原语/`gui` 命令 | 代码完成，像素断言 PASS | artifacts/gui-blocks/m0-desktop.png（底色满屏/320×200 标题栏块/任务栏贴底满宽）；dark 分组 6/6 PASS；Esc 退回文本正常；`gui bounds` result=1 |
| M1 | 布局：COLUMN/ROW/STACK、padding/gap/对齐、diff 提交、脏位 | 探针通过，待 M4 全量回归 | `gui idem` 20/20 match=1、`GUI:idempotent=OK`；`gui dirty` measured=3/total=7、affected_subtree=3、untouched=3、result=1；`gui leak` leaked=0 |
| M2 | damage 合成、拖拽/resize、命中、焦点、层/z | 探针通过，待 M4 全量回归 | `gui drag` 两块互不干扰 b_same=1、measured=2/subtree=2、damage_rects=1、damage_area=9600（2.0% 屏）；`gui hit` 同层 z 高者命中；`gui rate` frames=33、double_commit=0；零异常 |
| M3 | 任务栏、开始菜单、Presence | 探针通过，待 M4 全量回归 | `gui menu` open=1、items=1、overlay=5、launched=2、result=1；`gui presence` base=11、added=12、leaving=1、live_after=11、leaked=0、result=1；`gui leak` 1000 次开关 live=0/tree=1/leaked=0；时钟秒级自刷只打自身脏位 |
| M4 | 令牌主题、`gui_reset` 重建、demo 块树、全量回归 | 完成，三门禁全绿；R11 加固轮收尾 | `gui theme` 三套令牌 bg/fg/accent 互异、result=1；`gui reset` nodes=15、hash 前后一致、orphan=0、match=1；light/hc 分组像素断言 6/6 PASS；vprobe 10/10、F11 9/9、E3 2/2；17 串口探针全 PASS；静态槽守卫自检 result=1（见 §3 R11） |
| 收口（08:15 后） | 汇总轮：提交列表/探针/像素断言/门禁/帧基线/截图/指纹/残留全部归档 | 完成并已推送 | `artifacts/gui-blocks/REPORT.md`（28.9 KB，§1–§9）；分支 tip `5660da3` 与 origin 一致；冻结 ISO sha256 `e80f5f5e…c890cbc`、11,960,320 B；三门禁 vprobe 10/10、E3 2/2、F11 9/9；残留 D5/D6、探针后端统一(11a)、PTE 取证、F11 驱动起机竞争见 REPORT §9 |
| 旧 desktop 退役 | `build/pkg.list` 摘掉 desktop 包，源文件保留作学习参考 | 已完成 | pkg.list 摘包；desktop.c 加 LEGACY 注释；gfxdesk.c 仍不打包 |
| 组件层 | 记事本 / 画布（BLK_CANVAS）/ 资源管理器 / 图片查看器 | 完成；探针 21/21、像素全组 PASS、三门禁全绿 | 提交 `6e0ab40`；探针 `gui note/cv/fm/img` 全 result/ok=1；像素 notepad 2/2、canvas 3/3、files 2/2、images 2/2；vprobe 10/10、E3 2/2、F11 9/9；组件层 ISO sha256 `7c04385f…bbf7dd2a16`、11,984,896 B、kernel.bin 1,258,892 B、`_bss_end=0x020c32e4` |

## 2. 推进日志（追加，倒序在最上面）

| 时间 | 轮次 | 做了什么 | 提交 | 探针结果 | 下一步 |
|---|---|---|---|---|---|
| 2026-11-25 | hosted 2C-3 | 全局只读 text 帧池：键=(cluster,block) 复用同一 PA，PTE RW=0；按 text_end 切段（text 共享、data/bss 私有、跨界页归私有）；库级 refcnt 首装建池、末次 dlclose 归零逐页释放并打 pages/refcnt；task_cleanup 双路径减引用 | `9795855` | dltest PASS、mmap PASS；双进程同帧 `pa02855000`、refcnt 2→1→0 | 2C-4 双进程取证 |
| 2026-11-25 | hosted 2C-4 | 双进程同帧取证（spawn+两根 pipe 屏障，A/B 同时驻留 libmath.so，同帧 `(shared)`，私有 .data 单独重定位 seed=7，三连调 12/2/35/gcd=12）；合成 rela 表触发 R_386_RELATIVE(8) 分支 `slot02710118` | `3558fe3` | vprobe 10/10、E3 2/2、F11 9/9；strict RC=0 `_bss_end=0x02115a00`；`gate-dynlink2-relative.log` | 3A 活线程 |
| 2026-11-25 19:10 | 阶段 2C 块② mkso rela+符号表 + 必须重定位库（`feat/hosted`，基线 `45e00cb`） | 裁决放行 `R_386_RELATIVE(8)`（基址平移 `*slot=base+槽内旧值`），支持表扩到 1/2/6/7/8，其余仍显式拒绝 -8 打点。导出条目由函数偏移扩成通用符号偏移（`dlsym` 统一 `base+sym_off`，CE 槽 ABI 未动）；rela `sym_idx` 改 1-based（0=空符号），修掉首号导出被误判空符号的根因。`init_array/fini_array` 接线：`dl_open` 重定位后按序调构造，`dl_close` 解映射前调析构，fnptr 越界校验+打点。`build_so.sh` 切 PIC `-fPIC` + `ld -m elf_i386 -shared`（vaddr 0）；`mkso.py` 用 `readelf -r` 文本解析 rela、`nm` 全 symtab 取导出偏移，`@版本` 后缀截断、`nm -D` 交叉校验；`__ce_api` 挂隐藏内部条目供 GLOB_DAT 解析。新 libmath：导出变量 `seed`(GLOB_DAT)、`combo` 经 PLT 调 `lib_add`(JMP_SLOT)、`g_fns[]` 只读函数指针表(R_32)；dltest 解析 combo/dispatch/seed 并断言 | 本次提交 | readelf -r 含 `R_386_GLOB_DAT`(seed/`__ce_api`) 与 `R_386_JUMP_SLOT`(lib_add)；串口打点 `type=1 add/sub`、`type=6 seed`、`type=7 add patched=0x27004b8`；dltest 实机 **PASS**：`seed=7 combo(5)=12 dispatch(0,7,5)=12 dispatch(1,7,5)=2 dispatch(2,7,5)=35`，PLT 间接调用返回正确；mmap 回归 **MMAP PASS**；strict RC=0，`_bss_end=0x02113000`；kernel.bin 1,377,600 B，ISO 12,103,680 B，sha256 `7f4240f7…1f95`；日志 `gate-dynlink2-block2-smoke.log`、`gate-dynlink2-block2-mmap.log`、`block2-serial.log`。未覆盖：本库链接器对本地指针选 R_32 未 emit type 8（引擎分支已实现未实机触发）；PC32 由库内直接相对调用覆盖 | 块③ 全局只读 text 帧池 + 引用计数（按首簇+块号键共享 RO 帧，data/bss 私有，末次 close 归零归还）；块④ 双进程同帧 + 引用归零探针；③④ 跑三门禁 `gate-{vprobe,e3,f11}-hosted-dynlink2.log` |
|---|---|---|---|---|---|
| 2026-11-25 18:36 | 阶段 2C 块① 内核 relocate 引擎（`feat/hosted`，基线 `a50dade`） | 共享重定位助手 `dl_reloc_apply()`（`dl.c`/`dl.h`）：实机支持 `R_386_32(1)`/`R_386_PC32(2)`/`R_386_GLOB_DAT(6)`/`R_386_JMP_SLOT(7)`，其余类型显式拒绝返 `DL_ERR_RELOC=-8`（ENOEXEC 语义）+ COM1 `dl reloc reject type=<hex>` 打点，不静默跳过。`dl_open` 拷镜像+注入 vsyscall 表后跑 CSO2 rela pass：读 rela 表、按导出表解析 sym、逐条过引擎，越界/拒绝对应回滚已映射页。`task.c:spawn_load_elf` 复用同一引擎：节头扫 `.rel.dyn/.rel.plt`(SHT_REL=9)/`.dynsym`(SHT_DYNSYM=11)，REL 8B 条目，`R_386_32` addend 从槽内现值读，拒绝返 -8；无动态节的既有镜像走 no-op 早返回。`init_array/fini_array` 调用接线留后续块 | 本次提交 | dltest 实机 **PASS**（`7+5=12 7-5=2 7*5=35 gcd=12`、`dlclose=0`、exit(0)，无 #PF）；mmap 实机 **MMAP PASS**；`check_link_layout.py --strict` RC=0，`_bss_end=0x02112000`；本块按口径只跑 smoke+strict（①② 不全门禁，③④ 统一跑全）；日志 `artifacts/gui-blocks/gate-dynlink2-block1-smoke.log`、`gate-dynlink2-block1-mmap.log` | 块②：mkso 用 readelf/objdump 文本解析从 `-shared` ELF 提 rela+内部符号表，真出必须重定位库（导出变量 + GOT 调导出函数，GLOB_DAT/JMP_SLOT 都用到），dltest 加走 GOT/PLT 间接调用；块③ 全局只读 text 帧池 + 引用计数；块④ 双进程同帧 + 引用归零探针 |
|---|---|---|---|---|---|
| 2026-11-25 18:20 | 阶段 2C-1 CSO2 容器格式（`feat/hosted`，基线 `a284f8e`） | 库封包 CSO1→CSO2（库格式升级，CE 槽 append-only 未动）。`include/dl.h` 头扩到 64B：`rela_off/rela_cnt`、`text_end`（RO 段界）、`data_end`、`init_array_off/cnt`、`fini_array_off/cnt`；12B rela 项 `{r_offset, r_info(type low16/sym high16), r_addend}`；R_386 类型码 1/2/6/7；模块描述符加 cluster/text_end/data_end/rela/数组/refcnt。`dl_open` 接受 magic CSO1/CSO2，读 v2 字段并做界内校验（rela/段界/数组 ≤64），v1 字段清零；字段存到模块，reloc 应用/init-fini 调用/共享帧池留后续提交。`mkso.py` 改出 CSO2（magic '2' ver2），rela/数组暂空、`data_end=image_size`；libmath 重建为 CSO2 | `b4b43fd` | dltest 实机 **PASS**：`handle=1`、`libmath 1.0 (CSO1 shared object)`、`hello`、`7+5=12 7-5=2 7*5=35 gcd=12`、`dlclose=0`、`[task exit(0)]`，无 #PF；`check_link_layout.py --strict` RC=0，`_bss_end=0x02111000`；ISO 12,099,584 B | 2C-2：内核 relocate 引擎（32/PC32/GLOB_DAT/JMP_SLOT，余者显式拒绝）+ init_array 调用/fini_array 末次 close 调；mkso 从 -shared ELF 提 `.rel.dyn/.rel.plt`，构造必须重定位最简库实测；2C-3 全局只读文本帧池 + 引用计数；2C-4 双进程同帧 + 引用归零探针；收口三门禁 `gate-*-hosted-dynlink2.log` |
| 2026-11-25 17:53 | 阶段 2B 收口（`feat/hosted`，基线 `1e95206`） | 探针由 `mmapfd.ce` 更名 `mmap.ce`（`extapp/mmap.c`），流程升级为 open→路径读参照→m1 逐字节比对→m2 触碰首页共享命中→munmap m2→m3 重映射仍命中→三条错误码。`fcache_mmap` 改为**惰性装入**：只登记 `VMA_MMAP` VMA + 映射描述符（首簇/大小/路径/属主 tid/只读），不在 mmap 时预钉帧；首访缺页由 `VMA_MMAP` 分支回调 `fcache_fault_page` 从只读缓存取帧并映射 RO PTE。`task_cleanup` 在 `task_space_destroy` 前调 `fcache_cleanup_task`：摘除本任务全部 file-mmap VMA、清共享帧 PTE、减缓存引用，并回收本任务 fd 表，不泄漏。容量拒绝实机拿到 `-4`（活跃映射描述符表 `MAX_FILE_MAPS=16` 占满，内核全局表）；缓存池满 `ENOMEM -12` 分支在本镜像不可达（内置最大文件 <87 KiB ≈22 页，凑不满 64 页预算），仅代码走查确认。`fd_write` 偏移写/读写打开、LRU 淘汰、跨任务只读物理页共享仍 deferred 至 2C | 本次提交 | `mmap.ce` 实机 **MMAP PASS**：`fd_open fd=3`、`file size=312`、路径读 312 B、m1/m2/m3 逐字节一致；`cache_hit=1 pages=1 refcnt=2`、重映射 `refcnt=2`；错误路径 `bad-fd=-22`、`prot-write=-13`、`capacity=-4`；`[task 1 'mmap' exit(0)]`，无 #PF/#GP；`check_link_layout.py --strict` RC=0，`_bss_end=0x0210fd80`；vprobe **10/10**（157.1s）、E3 **2/2**（80.3s）、F11 **9/9**（162.0s）；日志 `artifacts/gui-blocks/gate-{vprobe,e3,f11}-hosted-fdmmap.log`，smoke `gate-fdmmap-smoke-hosted.log`；ISO 12,095,488 B，sha256 `cd84b8a1…57c0805da`，kernel.bin 1,369,356 B | 2C：`.rela`（R_386_32/PC32/GLOB_DAT/JMP_SLOT）、GOT/PLT 惰性绑定、`init_array/fini_array`、库引用计数；`.text` 全局只读共享双进程同帧、`.data/.bss` 私有；双进程同帧 + dlclose 引用归零取证；全绿后版本号才走 v2.81，不动 v2.80 ISO/版本串 |
| 2026-11-25 17:23 | 阶段 2B 文件映射（`feat/hosted`，基线 `1e95206`） | 槽 77 `file_mmap(fd,len,prot,flags)` 由 `ENOSYS` 改为**真实只读文件映射**。新增 per-process fd 句柄表：槽 87 `fd_open(path,flags)` / 88 `fd_close(fd)` / 89 `fd_read(fd,buf,len)` / 90 `fd_write(fd,buf,len)` / 91 `fd_lseek(fd,off,whence)`；fd 从 `FD_FIRST=3` 起，0/1/2 保留 stdin/stdout/stderr，`MAX_OPEN_FILES=8`，`close` 回收槽位，非法 fd 返 `EBADF -22`；路径式 `file_read/file_write/file_delete`（39/40/41）字节级未改，老程序零改动。全局只读文件页缓存：`FCACHE_MAX_PAGES=64`（64×4 KiB=**256 KiB** 帧预算），键=（首簇,块号），引用计数，帧按需分配、归零释放；**硬上限、不做 LRU**，池满 miss 直接 `ENOMEM -12`。槽 78 `mprotect` 仅允许降权（RW→RO），升权 `EPERM -11`；槽 79 `munmap_shared` 减引用、归零释放；槽 92 `fcache_stat(what,arg)` 诊断（0=驻留页数 / 1=累计命中 / 2=某 VA 页引用计数）。新 VMA kind `VMA_MMAP`，复用 ext arena `0x2400000..0x2700000` 首配扫描、排除 CSO1 库区；`task_scrub_page` 只清 PTE 不释放共享帧，`task_cleanup` 先摘本任务文件 PTE 减引用；vsyscall thunk 前段 `0x000..0x7FF` 填满后，87 起新 thunk 落固定 API 表（`0x800` 常量不可挪）之后、ls thunk `0xC00` 之前间隙。`fd_write` 偏移写/读写打开、LRU 淘汰、超容量探针、多页大文件映射留 deferred | 本次提交 | `mmapfd.ce` 实机 **PASS**：`fd_open fd=3`、`file size=312`、路径读 312 B、mmap 与路径式读取逐字节一致、第二次并发映射共享缓存；`cache_hit=1 pages=1 refcnt=2`；错误路径 `bad-fd=-22`、`prot-write=-13`；`check_link_layout.py --strict` RC=0，`_bss_end=0x0210fd80`；vprobe **10/10**（157.2s）、E3 **2/2**（80.3s）、F11 **9/9**（161.9s）；日志 `artifacts/gui-blocks/gate-{vprobe,e3,f11}-hosted-fdmmap.log`，smoke `gate-fdmmap-smoke-hosted.log`；ISO 12,095,488 B，sha256 `18b9c90d…e894479`，kernel.bin 1,369,368 B | 2C：`.dynsym/.rela`、GOT/PLT、`init_array`、`.text` 跨任务只读共享 + 引用计数 + 卸载归零、双进程物理页共享探针；2B 残留：`fd_write` 偏移写/读写打开、LRU 淘汰、>64 页超容量触发路径（盘内文件均 <4 KiB，本轮仅代码走查）；全绿后版本号才走 v2.81，不动 v2.80 ISO/版本串 |
| 2026-11-25 15:26 | 阶段 3 多线程（`feat/hosted`，基线 `27d11cb`） | 时间盒内先落 3A 的 **ABI 表面**：槽位 append-only 预留 83 `thread_create(entry,arg)` / 84 `thread_exit(retval)` / 85 `thread_join(tid)` / 86 `thread_detach(tid)`，两处镜像（`ce_abi.h`/`ce.h`）与 `SYS_*` 枚举、`nargs[]`、vsyscall 表序同步；分发暂返 `ENOSYS -8`。既有进程路径（spawn/wait/pipe/console/heap/FPU）字节级未改，未抬基址、未新增大 .bss 数组。**3A 活路径**（进程/线程所有权拆分、共享页表/VMA、每线程用户栈与内核栈、join/detach 回收、4 线程隔离探针）**deferred**；**3B** netstack/ssh 静态 scratch 与 dl 句柄表归属迁 per-thread **deferred**；**3C** 内核态可抢占（定时器抢占点 + 关抢占区）**deferred**，当前内核态仍非抢占。设计/上限/受影响模块清单见 `docs/developer/93-设计规格/kernel/threading.md` | 本次提交 | 无活线程探针（路径未接线）；`check_link_layout.py --strict` RC=0，`_bss_end=0x021074e0`；vprobe **10/10**（157.1s）、E3 **2/2**（80.5s）、F11 **9/9**（162.0s）；日志 `artifacts/gui-blocks/gate-{vprobe,e3,f11}-hosted-mt.log`；ISO 12,087,296 B，sha256 前缀 `8afd81b677ca28b6` | 3A：`task_t` 加 `proc/is_thread/detached/tls_va/thr_stack/thread_ret`，线程 create/exit/join/detach 接线 + 线程栈 VMA 局部回收 + 4 线程隔离探针实机 PASS；3B：netstack/ssh/dl scratch per-thread；3C：内核态抢占点 + 关抢占区；四项全绿后版本号才走 v2.81，不动 v2.80 ISO/版本串 |
| 2026-11-25 15:00 | 阶段 2A 动态链接（`feat/hosted`，基线 `b8cbac8`） | CSO1 固定基址预链接共享库接线：库区划在 PDE9 顶部 `0x2700000..0x2780000`（512 KiB，≤4 库/单库 span≤128 KiB），匿名 mmap/PIE 首配扫描与卸载范围收至库区之下，未抬 `USER_IMAGE_BASE`/`CE_LOAD_BASE`；`dl.c` 入编译循环与两条链接行；槽位 append-only：77 `file_mmap`/78 `mprotect`/79 `munmap_shared`（2B 预留，分发 `ENOSYS -8`），80 `dlopen`/81 `dlsym`/82 `dlclose`；补回缺失封包器 `mkso.py`，`build_so.sh` 提取 bss/api 偏移；`task_cleanup` 回收库元数据帧；文件分块经按需分配、用完即释放的暂存帧读入，未新增大 .bss 数组（`dl_mods` 16 槽描述符表）；示例 `libmath.so` + 演示客户端 `dltest.ce` 内置到 `/bin`。**2B** 文件映射缺 fd 句柄表，**deferred**；**2C** `.dynsym/.rela`、GOT/PLT 惰性绑定、`init_array`、`.text` 跨任务只读共享 + 引用计数 + 卸载归零、双进程物理页共享探针，**deferred** | 本次提交 | `dltest.ce` 实机 PASS：`dlopen` handle=1，`version` 输出 `libmath 1.0 (CSO1 shared object)`，`hello` 经 `__ce_api->write` 回调输出，`add/sub/mul/gcd` = 12/2/35/12，`dlclose`=0，`[task 1 'dltest' exit(0)]`，无 #PF/#GP/#UD；`check_link_layout.py --strict` RC=0，`_bss_end=0x021074e0`；vprobe **10/10**（154.5s）、E3 **2/2**（80.3s）、F11 **9/9**（161.9s）；日志 `artifacts/gui-blocks/gate-{vprobe,e3,f11}-hosted-dynlink.log` | 2B：先补 fd 句柄表 → 文件页缓存（共享/私有、懒装入）→ `mprotect` 改 PTE → `munmap_shared` 引用计数卸载；2C：全局只读文本帧缓存 + 引用计数 + 双进程 text 物理页不重复装入取证探针；四项全绿后版本号才走 v2.81，不动 v2.80 ISO/版本串 |
| 2026-11-25 14:30 | H1 硬件浮点（`feat/hosted`，基线 `89584c4`） | per-task 512 B / 16 B 对齐 FXSAVE 区入 `task_t`（未新增独立大 .bss 数组）；懒切换：CR0.TS 置位 + `#NM`(vector 7) 保存前一 owner、恢复当前任务、`clts`；`fxsave/fxrstor` 与 `fnsave/frstor` 按 CPUID 档位选；CR4 `OSFXSR`(bit9)/`OSXMMEXCPT`(bit10) 仅在 SSE 支持时置位；CPUID 分档 x87/fxsr/sse/sse2（不假设 SSE2）；`#AC`(vector 17) ring3 终止报错、ring0 panic 带 CR2/EIP；内核 TU 保持软浮点（`-mno-sse/-mno-80387`）；shell `fpu` 诊断 + CE `fpu.ce` 探针。stb PNG/JPEG 仍缺 32 位 libgcc 软浮点助手（`__floatsisf/__divsf3/…`），本轮未接回 `blk_image_load`，标 deferred | 本次提交 | `fpu` roundtrip PASS（expect=out2 `0x40280000:0`）；`FPU CE PASS [task 1 'fpu' exit(0)]`，无 #NM/#GP/#UD；`check_link_layout.py --strict` RC=0；vprobe **10/10**（157.2s）、E3 **2/2**（80.3s）、F11 **9/9**（161.9s）；日志 `artifacts/gui-blocks/gate-{vprobe,e3,f11}-hosted-fpu.log` | 按序进阶段 2；四项全绿后版本号才走 v2.81，不动 v2.80 ISO/版本串；stb 待补软浮点助手或定点解码再接 74/75 |
| 2026-11-24 23:58 | R25 #33 收口 + ring3 dektest 上机 + stb 阻塞定性 | #33 补完：跨 pid damage 隔离（`subtree_owner_ok` 子树归属遍历，自检断言两棵子树各归其 pid、pid1 映射表不含 pid2 块）；跨应用焦点链 `decl_focus_set/next/clear`（Tab 循环已挂载应用、Esc 归还内核，FOCUS_IN/OUT 打点，KEY 改投焦点应用，无焦点回退最近活动）；per-pid 统计 `stat_frames/damage/events/toast_hints`，blkdbg 输出 frames/events/damage/toast；非法声明系统侧 TOAST 打点计数（不建应用层 TOAST 块）。ring3 探针 `extapp/dektest.c`（槽 72 提交 / 73 轮询 / 76 文本宽度 / 74 加载 / 75 释放），`ce_abi.h` 补登 72–76 成员与 `ce_blk_rec_t/ce_blk_event_t` 镜像；修槽 76 按 4095 字节整块拷短串跨页误判 -39 的分发 bug（改 255 字节有界缓冲）。stb 阻塞：本内核无 32 位 libgcc 软浮点运行时，stb JPEG/PNG 路径引用 `__floatsisf/__divsf3/__mulsf3/__addsf3/__subsf3/__fixunssfsi` 链接未定义；帧分配钩子适配器 TU 已写好（未入编译/链接清单，避免断主线），待补软浮点运行时或改定点解码后再接 74/75 | `5f36704` #33 强化；`d8de006` dektest+ABI 镜像；`2a2f170` 文本宽度分发修复；`acfdd5d` 巡检快照 | `gui decl`/`cvchan`/`sak` PASS，anomalies 0；dektest 上机 **PASS**：`DEKTEST commit=0 poll=0 tw=16 img=-38 result=1`（72/73/76 真机证据；74 因盘内无样图返 -38 E_DECL_RES，BMP/PPM 内核路径仍由 `gui img` 控制组覆盖）；vprobe 10/10（154.7s）、E3 2/2（80.5s）、F11 9/9（161.9s，独立目录 `/tmp/catos_f11_a` 端口 4496）；strict RC=0；lint 0 violation GREEN。stb 探针未跑（解码未接） | 等合并指令：v2 + desk 并入 `feat/gui-blocks`，枚举取并集、`con_gui_owned` 闸门与 hotfix 不丢；之后切版本串、打双 ISO。stb 续做前置：补 32 位软浮点助手或定点替代 |
| 2026-11-24 23:35 | R24 #33 桌面强化（检查点：事件实泵 / 帧节流 / blkdbg） | 事件实泵：CLICK 接入 `input.c` `on_press` 命中路径，只回投块内坐标、不带屏幕绝对坐标；补齐 KEY/FOCUS_IN/FOCUS_OUT/RESIZE/CLOSE 通用 `enqueue()` 与打点，探针合成点击/焦点/缩放/关闭入队并回读校验 local id 与坐标（点击 id=2 x=5 y=7，resize w=40 h=12）。提交节流：`DECL_COMMIT_FRAME_MAX=4`，单帧超出打 `GUI:decl throttle pid=` 并拒绝 -35；帧末随 `cvchan_frame_tick` 一并 `decl_frame_tick()` 重置计数。诊断：`gui blkdbg` 按 pid 循环 dump 块数/配额/最近拒绝码；`decl_pid_blocks(tid)` 提供 per-pid 块数。修复 `pid_meta.tid` 从未赋值导致落地块 `owner=0`、事件被归属守卫挡掉的 bug（`decl_commit`/`decl_test_commit` 补 `p->tid=tid`） | `b5c9a3c` | `gui decl` PASS：click/focus_in/resize/close 打点齐全，leaked=0；`gui cvchan`/`gui sak` 回归 PASS 零异常；`check_link_layout.py --strict` RC=0；lint 0 violation GREEN；vprobe 10/10（157.6s）、E3 2/2（80.5s）。F11 本次未复跑：`/tmp/catos_f11/f11_s1.img` 被 gui-v2 线残留 qemu（pid 812，monitor 4518）占用持锁，起机 `qemu exited rc=1`，属跨线环境冲突、非主线代码回归，待干净窗口重跑（基线 F11 9/9） | 续 #33：跨 pid damage 隔离断言、跨应用焦点链（Tab 循环 / Esc 归还 / FOCUS_OUT）、per-pid layout/frame 统计、非法声明 TOAST 提示、KEY 焦点归属接线；stb PNG/JPEG 接 74/75；写 ring3 `.ce` 测试应用调 72–76 |
| 2026-11-24 21:52 | R23 CE 声明式 ABI 槽 72–76（首落地） | 新模块 `src/gui/decl.c` + `include/gui/decl.h`；append-only 新槽：72 `blk_commit(recs,n,strings,slen)` 整批原子提交（先 `copy_from_user` 拷入、整批校验，非法整批拒绝、不碰旧子树）；73 `blk_event_poll(ev,timeout_ms)` 事件队列（CLICK/KEY/FOCUS_IN/OUT/RESIZE/CLOSE，只给块内坐标、不给绝对屏幕坐标与鼠标原始流）；74 `blk_image_load(path)` / 75 `blk_image_free(res)` 内核解码只读句柄（本期 BMP/PPM；PNG/JPEG stb 解码未接，留 #34/#38）；76 `blk_text_width(s)` 8×16 固定字号度量。记录为紧凑定长 `ce_blk_rec_t` + 独立字符串池，内核不保存用户指针；按 `(pid,local-id)` 隔离，`owner=tid`；配额 ≤256 块 / 深度 ≤16 / 单块文本 ≤4 KiB / 池 ≤32 KiB；非 WORK 层（CHROME/OVERLAY/TOAST）拒绝；退出/被杀 `decl_task_cleanup` 回收整棵子树。错误码 append：`E_DECL_QUOTA -35`、`E_DECL_LAYER -36`、`E_DECL_BADID -37`、`E_DECL_RES -38`、`E_DECL_BADREC -39`；打点 `GUI:decl commit n=.. ok=1 pid=..`、`GUI:decl reject code=.. pid=..`、`GUI:ev click id=.. x=.. y=..`、`GUI:decl leaked=0`。cvchan 补导出 `cvchan_owner(res,tid)` 供归属校验；探针子命令 `gui decl`（提交→回读 3 块→幂等哈希一致→越层拒绝 -36→深度超配额拒绝 -35→退出回收） | 本次提交 | `gui decl` PASS：result=1 leaked=0，commit n=3 ok=1 ×2，reject code=-36/-35 pid=1，anomalies 0；`gui cvchan`/`gui sak` 回归 PASS 零异常；`check_link_layout.py build/kernel.pe --strict` RC=0；lint 0 violation GREEN（92 advisory / 52 review）；三门禁 vprobe 10/10（157.0s）、E3 2/2（80.3s）、F11 9/9（162.1s）。排障：首版把 ps/imgs/scratch 大数组留静态 .bss，把 _bss_end 顶高导致 CE 应用挂起（vprobe 8 例 timeout）；改为帧分配后备缓冲、静态区只留小元数据后恢复全绿 | 接续 #33 桌面强化：`gui blkdbg` 按 pid dump、提交帧边界节流、跨 pid damage 隔离断言、焦点链跨应用、per-pid 统计、非法声明 TOAST 提示；#34 补接入规范文档与 stb PNG/JPEG |
| 2026-11-24 23:10 | R22 交付盘落 `/etc/autostart=gui` | 确认树干净、代码两提交已推后，`mkdisk.py` 增 `--seed-autostart` 种子路径：在既有交付盘上仅分配一个目录项 + 一个簇写入 `/etc/autostart`（内容 `gui\n`），既有冻结应用集逐字节保留，不整盘重建；FAT 双表镜像同步、FSInfo 口径不变。门禁 / 探针仍用各自 scratch 盘，不受交付盘影响 | 本次 `feat(disk)` 提交 | 宿主校验：目录项簇 118、size 4、内容 `gui\n`、FAT EOC、双 FAT 镜像一致；真机起机 3.5s 内自动进桌面（`GUI:frame first=1` 连续帧，PPM 800×600 检出任务栏条色 `(58,58,72)` 与示例块 / 文字像素），Esc 退回干净 prompt、无 shell 文本渗出；默认构建（无盘内文件）开机停 prompt，探针等 prompt 锚点通过。盘指纹：旧 `7a1b1aa5…02ecd10`（67,108,864 B）→ 新 `8ac9d54b…fa08a1`（67,108,864 B）；盘历史两版（基准 + 当前），不叠第三份 | 等待 v2 线与 gui-desk 线完成后再合并收口；v2.80 版本串与双 ISO 暂缓 |
| 2026-11-24 22:35 | R21 桌面自启动代码 | `build.sh` 增 `GUI_AUTOSTART=0\|1` 编译开关，默认 0（门禁/探针镜像停 prompt 行为不变）。`boot_autostart()` 三级优先级：盘内 `/etc/autostart` 存在非空 → 逐行执行；否则 `GUI_AUTOSTART=1` → 内置默认进块桌面（串口 `BOOT:autostart gui`）；否则停 shell。`autostart --install gui` 运行期把选择写入盘内 `/etc/autostart`；无参 `autostart` 重跑启动脚本。既有 `/etc/autoexec/*.sh` 横幅脚本不受影响。说明文档 `docs/用户手册/桌面自启动-说明.md`：默认关闭口径（门禁/探针必须停 prompt，避免 GUI 占用冻掉串口打点） | 本次提交 | 默认构建开机停 prompt（探针等 prompt 锚点通过）；`gui sak`/`gui cvchan` 回归 PASS、零异常；三门禁 vprobe 10/10（157.3s）、E3 2/2（80.4s）、F11 9/9（162.0s）；`--strict` RC=0；lint 0 violation GREEN（89 advisory / 52 review） | C：确认树干净后用 `mkdisk.py` 种子把 `/etc/autostart=gui` 落进交付盘，独立 `feat(disk)` 提交并记新旧 sha256 |
| 2026-11-24 21:50 | R20 SAK 安全模式 | 键盘最底层维护 Ctrl/Alt 状态，Ctrl+Alt+Del(`0x53`) 置 `sak_request` 且三键全部吞掉不下发；下一帧（`gui_idle_step`/shell 主循环 yield 点）抢占。GUI 侧系统覆盖层（`LAYER_OVERLAY`、pid=0）：全屏纯色遮罩（无 alpha）+ 中央面板「安全模式」四动作（返回桌面/块列表/锁定/重新启动）；`gui_modal_inert` 下层应用集合 inert，输入独占；Esc 或「返回桌面」退出；锁定态再按 SAK 走 root 口令校验（复用 `user_by_name`/`user_check_pw`，掩码输入）。TEXT 模式同钩：SAK 打印安全提示 + 锁定/重启两动作。CE 无热键槽；`SYS_POLLKEY` 路径 `gui_sak_active()` 时双保险过滤并打 `deny_app`。打点 `GUI:sak enter/deny_app/lock/unlock/blocks/exit leaked=`；自检 `gui sak`。规格见 `docs/developer/93-设计规格/kernel/安全模式-规格.md` | 本次提交 | `gui sak` PASS：panel=1 events_blocked=1 hit_panel=1 leaked=0 text_hook=1 result=1，anomalies 0；`gui cv`/`gui cvchan` 回归 PASS；三门禁 vprobe 10/10（154.4s）、E3 2/2（80.1s）、F11 9/9（161.9s）；`--strict` RC=0；lint 0 violation GREEN（89 advisory / 52 review） | 接续 B 自启动代码（`GUI_AUTOSTART` 默认 0）与 C 盘内 `/etc/autostart` 落盘 |
| 2026-11-24 21:10 | R19 并入控制台闸门 hotfix | `fix/gui-console-leak`（`596a78e`，基于 `d6fbecd`）`--no-ff` 并入主线：控制台闸门 `con_set_gui_mode()`/`con_gui_owned`——GUI 期间 `paint()/redraw_all()/con_write_n()/con_mouse_poll()` 直接返回，鼠标事件只由 `gui_pump_input` 消费；`gui_begin()` 收摊顺序固定为 `gui_canvas_close_all()` + notepad/filemgr/images/browser 收摊 → `gui_input_reset()` → `gui_chrome_reset()` → `gui_reset()`。闸门只在 `gui_shell_cmd` 真正进桌面时置 1，不放进 `gui_begin()`（避免冻掉探针串口打点） | 合并提交 | 合并后基线不变：`gui cv` / `gui cvchan` 探针 RESULT=PASS（anomalies 0）；三门禁 vprobe 10/10（156.9s）、E3 2/2（80.2s）、F11 9/9（161.9s）；`--strict` RC=0；lint 0 violation GREEN（88 advisory / 50 review） | 继续 SAK 安全模式段 |
| 2026-11-24 20:30 | R18 TLS 握手记录游标 | `hs_read()` 改为按游标切分握手消息：文件作用域静态量记当前 record payload/长度/偏移（`hs_rec_buf`/`hs_rec_len`/`hs_rec_off`），一条 record 装多条握手消息时连续供多次 `hs_read`，游标消费完才 `recv_record()`；消息体跨 record 时进 `hs_scratch` 续接；握手头跨 record / 超长消息返回可诊断错误 `-7` 并打串口，不再静默 `-6`。状态机、密钥派生、AES/GCM 路径未动；`tls_aes.c` 未改。串口打点 `TLS:rec msgs=<n> port=<port> host=<host>`；alert 打 `TLS:alert level=<l> desc=<d> host=<host>` | 本次提交 | 本地自签回路 0xC027(CBC) 与 0xC02F(GCM) 均 200（`CATOS_TLS_OK_278`，16 B）；三门禁 vprobe 10/10、E3 2/2、F11 9/9 全绿；`--strict` RC=0；lint 0 violation GREEN。野站 example.com / www.baidu.com 仍在 ClientHello 后收 alert 40（见 §3.2，套件口径问题，非本游标缺陷） | 野站套件扩展（ECDSA/ChaCha20 方向）另立网络线任务；本段不扩范围 |
| 2026-11-24 22:21 | v2 块化 GUI（feat/gui-v2，基线 d6fbecd，并入 hotfix 596a78e） | `BLK_FREE` 任意矩形排版（锚点/百分比 1/1000/min-max/外边距）、溢出三态 CLIP/VISIBLE/SCROLL、拖拽/缩放属性化（DRAG_*/BOUND_*/RESIZE_* 位）、画布子矩形脏区 + 页池 24→64 走帧分配器按需申请归还；修两处 moved 几何跨帧被布局重置（FREE 子块 + 叶子容器回退分支均加 moved 守卫）；新增探针 `gui free`/`gui cvdirty`/`gui interact`，样例 `shot-free-dash/sidebar/float/overflow/interact`，像素断言 `free`/`interact` 组；规格落 `docs/developer/93-设计规格/gui/块化GUI-v2-规格.md`，设计规格 §1 枚举表追加 `BLK_FREE` | 待提交 push `feat/gui-v2` | 串口探针 26/26 PASS（含 free/cvdirty/interact/cv/cvchan/drag/hit）；像素 free 3/3、interact 3/3；vprobe 10/10、E3 2/2、F11 9/9；`--strict` RC=0，`_bss_end=0x020ce7e4`；drag 帧 1.54ms ≤4ms、damage 9600px≈2.0% ≤25%；idem 哈希 0x88751F07 match=1；cvdirty outside_bad=0 | 合并进 `feat/gui-blocks`、版本号 v2.80、双 ISO 由主线收尾；v2 不碰交付盘/版本号/旧组件 |
| 2026-11-24 21:55 | R19 /Desktop 图标 + 菜单边框 + BLK_BUTTON/BLK_INPUT | `/Desktop` 图标列：`fs_mkdir("/Desktop")` 兜底建目录，`fs_enum_entries` 枚举上限 6 条，每条一个行容器（**仅文字、无图标**，容器挂 `on_click`，文本为文件名；真图标见文末 2026-11-27 补正，`moved=1` 固定桌面右侧一列），按扩展名分流 txt→记事本、bmp/ppm→图片查看器、目录→资源管理器；空目录显示 `Desktop folder is empty`，打点 `GUI:desk items=N`。开始菜单外框 `border_w` 1→2、条目行保持 1，菜单锚点 (12,396) 与桌面留边。`BLK_BUTTON`：单行按钮，底/边/居中文案，聚焦反色反馈；`BLK_INPUT`：单行输入框，聚焦接管键盘（可打印字符/Backspace/Left/Right/Home/End），文本+光标竖线自绘，Enter 触发 `on_submit`，v1 单实例复用全局 key_hook；枚举 append 末尾，规格 §1/§7 同步。`b_input` 走 `spec_or_inherit` 并默认可聚焦 | 本次提交 | 冒烟：`gui menuclick` pressed=1 active=1 damage_area=480000 result=1；两轮 `desktop` 各打点 `GUI:desk items=2`（a.txt/b.bmp 各开对组件待真事件轮补拍）；lint 0 violation GREEN；`check_link_layout.py --strict` RC=0；构建 kernel 1,280,604 B、ISO 12,007,424 B；三门禁全量复跑随最终 ISO 一轮收口 | Settings + G2 圆角/8pt/阴影；`BLK_TERM` 多会话 full shell |
| 2026-11-24 21:02 | R18 菜单点击冒泡 + 关闭残影 + desktop 命令 | 命中冒泡到最近带 `on_click` 的祖先（含自身），焦点收敛到该祖先，不再落在不响应点击的叶子上；命中顺序改为 layer 降序 → 深度降序（子块压过祖先）→ z 降序，修掉父块 `z=0` 凭 z 抢单子块点击的缺陷；`b_remove` 摘树后标脏父块（无根则根块兜底），关闭菜单/组件后旧像素由底层同帧重画；`desktop` 升为主命令、`gui` 保留别名（探针/门禁脚本仍用 `gui`，未改）；新增 `gui menuclick` 探针：开菜单 → 注入点击 Notepad 行 → 断言 `gui_notepad_active()==1`、关菜单后下一帧损伤面积 >0；清掉 `GUI:mrow` / `GUI:npopen` 临时调试打印 | 本次提交 | `gui menuclick` pressed=1 active=1 damage_area=480000 result=1；menu/hit/gesture/drag/resize 回归全 PASS、零异常；`check_link_layout.py --strict` RC=0；lint 0 violation GREEN | /Desktop 图标列、菜单边框、BLK_BUTTON/BLK_INPUT |
| 2026-11-24 19:44 | R17 基准盘入库 | 盘解禁后的第 0 步：`catos_disk.img`（64 MiB）从 `catos-os` 主线基线拷入 GUI 工作树并单独提交；`.gitignore` exceptions 小节加 `!kernel_v25/catos_disk.img`，`*.img` 规则保留，scratch/回归镜像继续忽略。提交只含 `.gitignore` 与盘，无代码改动；§3.1 登记盘/代码分提交、回退对照、两版上限口径 | 本次提交 | 工作树 `git status --porcelain` 为空；盘 sha256 `7a1b1aa5…02ecd10` 与主线基线一致；后续改盘必须单独 `feat(disk)` 提交并记新旧指纹 |
| 2026-11-24 19:25 | R16 隔离式画布通道（应用唯一合法像素出口） | 新 CE 槽 69/70/71：`blk_canvas_create(w,h,&out)` / `blk_canvas_present(&desc)` / `blk_canvas_destroy(res)`；应用缓冲走自身扩展 arena 匿名 mmap（非 VRAM、非合成器 surface、非内核 backing 指针），present 只拷脏子矩形进内核私有 backing 并标脏；`task_cleanup` 强制回收；`gui_surface_attach/dirty` 仍空桩。配额：单应用 ≤2 块、单块 ≤320×240、总面积 ≤384 KiB、单次 present ≤全屏 1/4、单帧 present ≤8 次（帧末重置）。错误码稳定编号：`E_EPERM` -1、`E_CANVAS_KIND` -30、`E_CANVAS_QUOTA` -31、`E_CANVAS_BOUNDS` -32、`E_PIX_FIELD` -33、`E_CANVAS_BADH` -34；打点 `GUI:cv_create/cv_present/cv_destroy/cv_reject`。自检子命令 `gui cvchan`（建画布→写棋盘 backing→present→销毁，负路径校验未知句柄 BADH） | 本次提交 | `gui cvchan` PASS：create=0 present=0 destroy=0 result=1，`cv_reject code=-34 pid=0`，零异常；`check_link_layout.py --strict` RC=0；lint 0 violation GREEN；vprobe 8 verdict PASS（内部 steps=10 ok=10 fail=0，157.6s）、E3 2/2、F11 9/9。未接线：`blk_commit` 的 CANVAS 记录必须带 `res`、禁内联像素指针/`pix_w/pix_h`（#32 整批拒绝不 deref）；backing→块树脏区合并上屏随声明式提交通道落地；CE 侧 arena 缓冲往返真机用例待 CE ABI 测试程序补齐 |
| 2026-11-24 19:20 | R15 CE 命令式绘制门禁 | CE 分派器收口：`display_mode(3)`（CON_MODE_VBE24）、`gfx_info`、`gfx_rect`、`gfx_blit` 一律 `-E_EPERM` 并打 `GUI:deny <slot> pid=<tid>`；文本/旧 8/16bpp 控制台前台模式保留。内核内部像素路径（`be_vbe24`、合成层 blit、图片查看器/浏览器解码贴图）与 `CON_ORIGIN_KERNEL` 崩溃屏不经 ring3 分派器，不受限。legacy `gfx24/gfxdesk/gfxtext` 已带 LEGACY 标记且不在 `apps.list`/`pkg.list`；`cc.c`/`cc_self.c` 仅 ABI 名表字符串、`atk_gfx` 属 `attacks/` 非打包，留 advisory-pending | `c41497a` | 门禁回归：三门禁 vprobe 10/10 口径、E3 2/2、F11 9/9 仍全绿；lint C8 0 violation；打包 CE 应用审计无一处调禁用 trio/模式 3。待探针线回填 `deny gfx` / `cvdeny` / `cvleak` 断言 |
| 2026-11-24 18:55 | R14 浏览器 v0 落地 | `browser.c` 自写瘦流式 HTML tokenizer（不建树）→ 极简样式映射 COLUMN/ROW/TEXT，链接 accent，列表/表格逐行 ROW 摊平；地址栏 + 前进/后退/刷新/停止 + 状态行（URL/状态码/字节数/耗时）；HTML 缓冲走帧分配页，不复用 shell 8 KiB 静态 buf；菜单/命令/探针/像素组接线。同步退役旧命令式位图原型 gfx24/gfxdesk/gfxtext（补 LEGACY 标记、gfx24 摘出 apps.list，源码保留） | `987d54a`、`9e03834` | 探针 `gui br` PASS：bytes=287 nodes=12 blocks=12 active=1 result=1，零异常；browser 像素组 2/2；真机 HTTP：`http://example.com/` 200/577B/1320ms、`http://www.baidu.com/` 200/49151B/140ms，离线内嵌样本页作确定性用例；`check_link_layout.py --strict` RC=0；lint 0 violation GREEN。vprobe 10/10、E3 2/2、F11 9/9（上一镜像口径，最终 ISO 复跑待补记） | 待办：stb_image 解码接线（v0 `<img>` 暂占位、未出图）；HTTPS 真站点握手归网络线单独立项；命令式绘制门禁 / 隔离式画布通道 / SAK 安全模式 / 桌面自启动 / CE 声明式接入按后续规划排队 |
| 2026-11-24 18:00 | R13 组件层收口 | 记事本 / 画布（BLK_CANVAS）/ 资源管理器 / 图片查看器四组件落地（源码、`build.sh` 接线、探针 EXPECT、像素断言组、回归映射）。上机修三缺陷：①运行期打开组件后显式 `layout_run()` 清掉脏位致新子树首帧不绘——新增 `gui_mark_dirty(root)` 整树标脏；②画布缓冲惰性填充（render 在默认 blit 之后执行）首帧黑缓冲——建块时先 `cv_demo_paint` 预填；③图片视口块手工 `btable_alloc` 漏 `dirty_layout`，且 `BLK_CANVAS` 未纳入 layout 叶子自然尺寸——补脏位并在 layout.c 自然宽高加入 CANVAS。状态行中文文案在 8×16 字形下渲染 `?`，改 ASCII（dirty/saved/full、ready/empty/read failed/unsupported type、unsupported format）。**四组件合并在一个提交 `6e0ab40`，不追溯拆分**；排障用的 `dbg` 调试探针在紧随的清理提交移除（`gui_mark_dirty` 为正式接口保留） | `6e0ab40` | 探针 21/21 PASS（旧 17 + note/cv/fm/img，零异常）；像素 dark/light/hc 6/6、menu 2/2、drag 1/1、crop 1/1、notepad 2/2、canvas 3/3、files 2/2、images 2/2；vprobe 10/10、E3 2/2、F11 9/9；lint 0 violation GREEN；`check_link_layout.py --strict` 退出 0，`_bss_end=0x020c32e4` | 浏览器可行性 spike（运行时 HTTP/HTTPS 实测，`NET-RUNTIME.md`）；残留 G-D5 demo.c 拆分、G-D6 分项脚本、11a 探针后端统一、PTE 取证、F11 驱动起机竞争见 REPORT §9.3 |
|---|---|---|---|---|---|
| 2026-11-24 07:55 | R12 | 冻结产品代码，补两条像素回归：11b 拖拽残影（`shot-drag`，旧矩形 64,300,120,80 非底色 0/9600）；D7 超框裁剪（`shot-crop`，200×40 位图塞 80 宽父块，父框外右条 520,80,119,40 非底色 0/4760）。补超框帧时定位到平面遍历旁路：脏叶子挂未脏祖先下，祖先裁剪框未入栈，blit 绕过父框；`paint_node_clipped()` 进入前压祖先链裁剪框、退出还原 | d8de0a1 | E3 2/2（80.2s）、vprobe 10/10（156.9s）、F11 9/9（161.9s）；17 串口探针全 PASS；像素 dark/light/hc 6/6 + menu 2/2 + drag 1/1 + crop 1/1；洁净度 2338/256000（0.91%）PASS；lint 0/39/14 GREEN | REPORT §4/§5.3/§8 回填；残留 11a 探针后端统一、D5/D6、PTE 转储 |
| 2026-11-24 06:50 | R11 | 根治尝试：`build.sh` 正常链接顺序把 `user.o`/`task.o` 前置（`boot.o cpu.o` 最前不动），关键表 `acl_tab/users/tasks/pipes/cur_task` 全部回到 `0x2000000` 以下，护栏 `--strict` 退出 0；护栏 CLI 口径修正为 `--strict` 只判关键表 RISK、`--strict-warn` 才判其余静态。审计 4 项：D2 `wins`→`menu_ids` 改名 + lint C1 收紧 `\bwin\w*`；D1 抽出 `gui_idle_step()` 生产路径 3-tick 节流（同 tick 重复提交仍去重）；D7 `gui_blit24` 接 `clip_rect()` 父链裁剪 + `gfx24_blit_stride`；D3 diff unseen 节点改 detach+mark_leaving 两阶段销毁；D8 补 v2 surface 空桩声明。B' 兜底加固：`task_map_page()` 拒绝把 `<frames_base` 内核静态帧装成用户 PTE，打 `[link][RISK]`；`paging_static_slot_guard_selftest()` 启动自检 | 67ad3ea / 95aacc9 / cc7b8b1 / fc327e3 / a87bf76 | E3 2/2（80.2s）、vprobe 10/10（156.9s）、F11 9/9（161.9s）；17 串口探针全 PASS；像素 dark/light/hc 6/6 + menu 2/2；洁净度 2338/256000（0.91%）PASS；守卫 `rejected=1 intact=1 result=1`；idle 生产 25 帧/100 tick、double_commit=0；diff `live_leaving=2 live_after=1 leaked=0`；lint 0/39/14 GREEN | REPORT §3/§4/§5/§8/§9 回填；push `feat/gui-blocks`；残留 D7 超框像素断言、探针后端统一、拖拽残影像素断言（§9.3） |
| 2026-11-24 05:10 | R10 | E3 conc 回退闭环：独立复现锁定根因为 `acl_tab/users` 随 GUI 镜像增长跨进 PDE 8/9 用户窗口，任务私有 PT 未映射该内核静态帧，syscall 在调用者 CR3 下 ring0 #PF（CR2=0x02001050=基址+206×0xac+0xa8）。采用 B' 方案：`task_space_create()` 把窗口内 `<frames_base` 的内核静态帧补成 supervisor-only PTE（不动上下文/地址布局/CE ABI）；摘 `gui/*.o` 对照 ISO 双 PASS 定性为布局非逻辑缺陷；新增 `tools/check_link_layout.py` 链接后布局护栏（关键表落窗口打 RISK，`--strict` 供 CI）；像素四组接入全量回归并自动映射 shot 子命令；六张 std 验收图按当前 ISO 重拍 | 94680d6 / b7ae5ce | E3 2/2（badptr+conc PASS）、vprobe 10/10、F11 9/9、15 探针全 PASS、dark/light/hc 6/6 + menu 2/2、洁净度 0.91% PASS | REPORT.md §5/§8 回填；push `feat/gui-blocks` |
| 2026-11-24 04:20 | R9 | 主题 live 重着色改为语义角色三级回落（块显式色 → 父链 → 活动令牌角色），`spec_panel` 按 ROLE_BG/PANEL/BAR/FG/ACCENT 取角色不固化 RGB，`gui_theme_set` 换令牌后整树标脏重解析；菜单浮层修复：容器锚点置 `moved` 避免根 STACK 重排到 (64,64)，高度改 auto 聚合条目，条目标签改静态标签池修栈缓冲悬空；断言库补 light/hc/menu 分组（region_count 计数菜单底色/前景 ≥100px）；新增 `tests/gui_console_clean.py` 进出洁净度回归并挂入全量脚本 | 6e32624 / 2916717 | dark 6/6、light 6/6、hc 6/6、menu 2/2 像素 PASS；15 条串口探针全 PASS；控制台洁净度 0.91% 差异 PASS；lint GREEN；vprobe 10/10、F11 9/9；**E3 conc 故障未过**（§3） | 排查 E3 conc spawn/acl_lookup 页错误；REPORT.md 归档；push |
| 2026-11-24 04:10 | R8 | 修复 WORK/CONTENT 层像素不上屏：第二遍损伤合成由"脏节点 + 命中 damage 的干净节点都重绘"改为只重绘脏节点（`snap`），消除全屏背景命中 damage 后整屏重填、擦掉干净前景的问题；新增 `tests/gui_pixel_assert.py`（P6 PPM 逐点采样：ne_bg / ne_color / color / pair_diff 四类断言）与 `tests/gui_pixel_regress.py`（`-vga std` 起机抓帧 + 跑默认三条断言）；`shot.sh`/回归截图统一 std | 6e32624 | std 桌面像素回归 6/6 PASS；15 条串口探针全 PASS；lint GREEN（0 violation / 36 advisory / 13 review） | 补拍其余 5 张验收图；全量门禁 vprobe/E3/F11；REPORT.md、sha256、push |
| 2026-11-24 03:10 | R7 | M0 视觉 QC 代码侧修复：令牌扩 `panel/bar/border/line` 分层色（dark bg `0x1E1E26` / panel `0x2A2A34` / bar `0x3A3A48` / border `0x555A66` / accent `0x4C8DFF`；light/HC 同步填值），`spec_panel` 按层取色（BG 桌面色 / CHROME·OVERLAY 条色 / WORK 块色），描边走令牌 border、分隔线走令牌 line；demo 内容区由 RECT 改 COLUMN 竖排（TEXT → DIVIDER → IMAGE 16×16 → SPACER，gap 8）；开始按钮/时钟行 `align_cross=XALN_CENTER` 文字垂直居中；标题栏条色显式取 bar；新增截图专用壳命令 `gui shot-menu / shot-light / shot-hc / shot-reset`（进入对应状态后空闲等截）；`shot.sh` 加 `VGA` 环境变量可切后端 | 待提交 | 15 探针全 PASS 零异常；lint GREEN；geom 转储确认子块已竖排：id6 TEXT y=92、id7 DIVIDER y=116、id8 IMAGE 16×16 y=125、id9 SPACER y=149；时钟 ASCII `HH:MM:SS` 正常出数（无 `???`） | 待可截图环境补拍 6 张验收图（判据见 §3 阻塞行）；全量门禁与 REPORT.md |
| 2026-11-24 02:00 | R6 | M4 主题/reset/完整 demo 树 + 缺口探针：`gui_theme_set` 切令牌后整树 dirty_paint；`gui reset` 探针快照节点数/哈希/孤儿数后重建比对；demo 树补 SPACER/DIVIDER/16×16 IMAGE；空闲链改为取最小空闲槽（修重建 id 乱序），demo 建树恢复根尺寸；新增 `gui gesture`（消费型 on_click 下标题栏拖拽/任务栏命中仍生效）、`gui resize`（右下角手柄改 req_w/req_h 只重排子树、兄弟不动）；leak 探针覆盖 1000 次开关；help 列表补 gui 行；跨运行 idem 哈希两次一致 | 待提交 | 15 探针全 PASS 零异常；theme result=1；reset match=1 orphan=0；gesture drag_moved=1 taskbar_hit=2；resize sibling_same=1 leaf_inside=1；leak live=0/tree=1/leaked=0；lint GREEN；跨运行哈希 0x88751F07 稳定 | 全量门禁 vprobe/E3/F11、`gui` 进出控制台洁净度、REPORT.md 与 push |
| 2026-11-24 01:10 | R5 | M3 任务栏/开始菜单/Presence：开始按钮 `on_click` 开合 LAYER_OVERLAY 菜单，菜单内逐条列出可聚焦工作块（行 `z` 存目标块 id）+ Launch demo 条目；点条目聚焦并前移兄弟链末尾，或启动第二个示例块；菜单出现时下块设 inert，Esc 与点下层空白优先关菜单；时钟按 RTC 秒刷新、只打自身 `dirty_paint`；Presence 两阶段销毁：`b_remove` 摘树标 `leaving`，存活一帧（计数到 2）下一帧由 `gui_presence_sweep` 回收并归还空闲链；新增 `gui menu`/`gui presence` 探针，leak 探针改批次两轮 sweep 支撑 1000 次开关 | 待提交 | menu open=1/items=1/overlay=5/launched=2/result=1；presence base=11 added=12 leaving=1 live_after=11 leaked=0 result=1；leak 1000 次 live=0 tree=1 leaked=0；其余 9 探针回归 PASS、零异常；lint GREEN | M4：三套主题切换接线、`gui_reset` 重建独立探针、完整 demo 树（TEXT/RECT/IMAGE/SURFACE/DIVIDER/SPACER）、六条缺口探针收尾、全量门禁 |
| 2026-11-24 00:35 | R4 | 几何缺陷修复 + lint 归零 + 首帧打点：底色块/任务栏改全出血 `bleed`，宽高从当前模式尺寸取（不写死 800）；容器子块原点 = 父内容框 + 统一 padding，标题栏/任务栏文字 4px 左内边距；新增 `gui bounds` 不变量探针（`child.rect ⊂ parent.content_rect`、`root.rect ⊂ screen`，越界打 `GUI:bounds ... result=0`）；lint 36 fail 归零：局部 `win` 改名 `sample_spec`，UI 路径硬编码色全部改取活动令牌（`gui_active_style()`），清屏色/继承兜底取当前主题 bg/fg，探针 fixture 色改令牌引用；补首帧打点 `GUI:frame first=1 us=.. rects=.. area=.. frame_us=..`，后续每 30 帧节流一行；新增 `gui home` 桌面探针供首帧测量；修 NULL 规格叶子 `visible=0` 与 layer 未继承导致文字被父底色覆盖 | 待提交 | lint GREEN（0 fail / 36 advisory / 13 review）；8 探针 idem/dirty/drag/hit/rate/leak/geom/bounds 全 PASS 零异常；measure_frame 3 次中位数：首帧 1.88ms（样本 2.19/1.87/1.88，≤8ms PASS）、拖拽帧 0.89ms（0.96/0.89/0.86，≤4ms PASS）、damage 2.0%；新几何转储（800×600）：`root 1000 (0,0,800,600)`；`id1 RECT (0,0,800,600)`；`id2 COLUMN (64,64,320,200)`；`id3 ROW (64,64,320,24)`；`id4 TEXT (68,64,96,16)`；`id5 RECT (64,88,320,176)`；`id6 TEXT (68,88,200,16)`；`id7 ROW (0,568,800,32)`；`id8 ROW (0,568,64,24)`；`id9 TEXT (4,568,40,16)`；`id10 ROW (64,568,80,24)`；`id11 TEXT (80,568,64,16)` | M3：任务栏块列表/时钟秒刷、开始菜单 OVERLAY+inert+关闭、leaving 两阶段销毁；随后 M4 主题切换/reset 重建/完整 demo 树 |
| 2026-11-23 23:35 | R3 | M2 damage 合成与交互：damage 两遍收集（脏块矩形合并，上限 8 退化包围盒），干净且不与 damage 相交的节点跳过不写 VRAM；帧前快照脏位（布局清位前记录 `snap`，绘制以快照为准）；输入侧补探针注入钩子（press/move/release）与命中查询；拖拽块加 `moved` 标记，STACK 布局保留其绝对位置；脏位向最近布局容器冒泡；新增 `gui drag`/`gui hit`/`gui rate` 探针 | 待提交 | drag：b_same=1、measured=2/5、damage 9600px（2.0%）、511µs；hit 命中 z 高块；rate 33 帧、零重复提交；idem/dirty/leak/geom 回归全 PASS、零异常；桌面截图正常 | M3：任务栏开始按钮/块列表/时钟、开始菜单、leaving 帧回收；随后 M4 主题/reset 重建/全量门禁 |
| 2026-11-23 23:10 | R2 | M1 布局与 diff 投影收尾：修复 diff 插入不按描述显式 id 落槽（btable_alloc_at + 空闲链脱链）；修复 layout_dirty 未向脏后代冒泡（根未置脏时脏子树永不重排）；新增 `gui dirty` 脏子树计数探针与 `tests/gui_probe.py` 驱动（固定命令行，判定接外部基建 gui_parse） | 待提交 | idem 20/20 match=1、OK；dirty measured=4/7、受影响子树 3、未受影响 3、result=1；leak live=0 leaked=0；三例串口零异常 | M2：damage 合并/只 blit 脏区、拖拽/resize、命中/焦点、拖拽帧耗时打点 |
| 2026-11-23 22:46 | R1 | M0 骨架落地（提交 2363243）：`include/gui/{block,gui,tokens}.h`、`src/gui/{btable,tree,desc,layout,paint,compose,input,tokens,chrome}.c`；块表+块树+声明式建块；LFB 原语 fill_rect/blit24/draw_text/draw_border + 裁剪栈；COLUMN/ROW/STACK 基础布局；`gui` 内建命令进出（复用 gfx24 路径，Esc 经 `con_force_text` 退回）；旧 desktop 退役：pkg.list 摘包、desktop.c 加 legacy 注释，两源文件保留 | 待提交 | 截图 m0-desktop.ppm/png：底色深灰、示例块 320×200 带标题栏、底部任务栏在位；Esc 后提示条回归，ls 正常；串口 m0-serial.log 无内核 fault | M1：对齐补齐（space_between/stretch 等）、20 组随机描述 rebuild vs commit 幂等哈希探针、脏子树计数 |
| — | — | 初始建表 | — | — | M0 |

## 3. 阻塞与取舍记录

### 3.1 交付盘基线与回退口径（v2.81 起）

- 基准盘入库：`kernel_v25/catos_disk.img`（64 MiB，67,108,864 B，sha256
  `7a1b1aa5b6b711379729fb6c10b85fd98e9fadb13cfa91e6b61783f8a02ecd10`），
  独立提交 `chore(disk)`，不带任何代码改动。
- **盘改动与代码改动绝不混提交**：每次改盘（重新生成 / 往 `/etc` 塞 autostart /
  换种子）前先确认工作树干净 → 改盘 → `git add kernel_v25/catos_disk.img`
  单独 `feat(disk): …` 提交（写清盘内改动 + 新旧 sha256）→ 再改代码。这是
  "新盘+旧代码 / 旧盘+新代码"两两对照定位的前提。
- 回退对照：`git checkout <旧提交> -- kernel_v25/catos_disk.img` 后
  `qemu -cdrom <同一 ISO> -hda kernel_v25/catos_disk.img` 复跑。
- 盘最多保留两版（基准 + 当前）；旧版靠 tag/分支定位，不叠第三份。注意
  GitHub 单文件 100 MiB 上限。
- 门禁继续用各自 scratch 盘（`qemu_disk_e3.img` / `qemu_disk_f11.img` /
  vprobe 盘），不受交付盘影响。

### 3.2 野站 HTTPS 仍 alert 40：客户端套件口径缺口（非握手记录游标缺陷）

- 现象：`curl https://example.com/`、`curl https://www.baidu.com/` 在
  ClientHello 发出后立即收到 TLS alert（`level=2 fatal, desc=40
  handshake_failure`），串口 `TLS:alert …` 留证；本地自签回路
  0xC027(CBC) 与 0xC02F(GCM) 均 200。
- 取证：宿主 `openssl s_client` 以同样的 RSA-AES128 套件（`ECDHE-RSA-AES128-GCM-SHA256`
  / `ECDHE-RSA-AES128-SHA256`）连 baidu 同样收 alert 40；宿主默认套件可
  与 baidu 协商 `ECDHE-ECDSA-CHACHA20-POLY1305`。即野站边缘当前优先
  ECDSA / ChaCha20-Poly1305，本客户端只Offer RSA-AES128-GCM/CBC，被对端
  在 CH 阶段拒掉——属密码套件覆盖缺口，不是"一条 record 多条握手消息"的
  解析问题（该游标问题已由 R18 修复并在本地回路验证）。
- 边界：本段未扩范围加套件（ChaCha20/Poly1305、ECDSA 签名链路均属新增
  密码学实现，需另立网络线任务）；`tls_aes.c` 未改。遗留待办：证书链/主机名
  校验 → v2.81「TLS 证书校验」；20 KiB 缓冲 / 不解析 chunked / 跨 scheme
  重定向不支持 → 浏览器 v0.1。

| 时间 | 问题 | 处理 | 结论 |
|---|---|---|---|
| 2026-11-24 06:50 | **B' 守卫首轮误杀合法 CE 映射（已修正）**：初版守卫在 `task_map_page()` 拒绝“覆盖任一 supervisor 镜像槽”，但 B' 设计本就允许合法堆/镜像帧按槽覆盖镜像；CE 镜像落在镜像槽被拒导致 E3 badptr/conc 双双超时。改精确口径：只拒绝**新物理帧 `<frames_base`**（把内核静态帧装进用户 PTE），按槽覆盖合法堆帧（`pa>=frames_base`）放行；自检改为请求静态帧映射并断言拒绝 + PTE intact | 首轮 E3 2/2 FAIL（178s 双超时）；改口径后 E3 2/2、vprobe 10/10、F11 9/9 回归绿；自检 `rejected=1 intact=1 result=1`。取舍：未选 A 抬高用户基址（动 ABI、半径大），未选 C 压 GUI 静态（治标靠体积运气） |
| 2026-11-24 05:10 | **E3 conc 回退（已修复闭环）**：根因——GUI 镜像增长把 `acl_tab`（feat `0x01ff8540..0x02003140`）、`users` 挤进 PDE 8/9 用户窗口 `[0x2000000,0x2800000)`；任务目录把 PDE 8/9 换成私有 4KiB PT，syscall 在调用者 CR3 遍历未 present 的内核静态帧 → ring0 #PF，CR2=0x02001050（=0x01ff8540+206×0xac+0xa8，与反汇编 `mov 0xa8(%esi),%edx` 吻合）。`USER_IMAGE_BASE` 是编译期常量不漂移，漂移的是 .bss 布局 | 选 B'：`paging.c` `mirror_kernel_static_in_arena()` 在 `task_space_create()` 对两窗口内物理帧 `<frames_base` 的内核静态帧装 supervisor-only PTE（P|RW 无 US），用户映射按需覆盖槽位；不切 CR3、不改地址/ABI。护栏 `tools/check_link_layout.py` 链接后 nm 审计窗口内关键表/静态。摘 gui 对象对照 ISO 双 PASS 定性布局问题 | **E3 2/2 PASS**（badptr+conc）；vprobe 10/10、F11 9/9 回归绿。残留：`acl_tab/users` 仍静态在窗口内，靠 B' 镜像兜底；根治需收缩 `.text/.bss` 把关键表拉回 `0x2000000` 以下后启用护栏 `--strict`。PTE 级运行时转储未补（BSOD 后未导 M map/P dump） |
| 2026-11-23 23:00 | diff 提交幂等探针首轮外全部 match=0：新建块走空闲链分配 id，忽略描述里的显式 id；二次 commit 按 spec id 匹配失败，旧节点被判 unseen 回收、新节点另建 | 块表新增 `btable_alloc_at(kind,id)`，插入前先把目标槽从空闲链脱链；槽位占用才退回空闲链分配 | rebuild 与增量 commit 得到同一棵块树，20 组随机描述哈希一致 |
| 2026-11-23 23:05 | 改叶子 req_w 后第二次布局不重排：`layout_dirty` 只在节点自带脏位时向下走，根脏位已清，脏后代被整棵跳过 | `layout_dirty` 改为先递归子节点、任一后代脏即标脏，再 layout_node 并清位 | 脏子树冒泡正确；未受影响兄弟子树不参与重排 |
| 2026-11-23 23:20 | damage 首帧被整帧跳过：`layout_run` 在绘制前清掉 dirty_layout，收集 damage 时所有块已变干净，只画到底色 | 布局清位前先做帧快照 `snap`；damage 收集与绘制判定都以快照为准，绘制完成后清 `snap`/dirty_paint | 首帧桌面块/任务栏恢复；后续干净帧只重绘 damage 相交区 |
| 2026-11-23 23:25 | 叶子脏位不冒泡：`measure_dirty` 只看直接子节点自带脏位，孙辈脏时父容器与根被跳过，布局计数缺节点 | 子树任一后代脏即向父节点置 `dirty_layout`（冒泡到最近布局容器） | 脏子树计数正确（dirty measured=3/7） |
| 2026-11-23 23:28 | 拖拽块的绝对位置被 STACK 布局下一帧重置回原点 | 块加 `moved` 标记，`on_drag_move` 置位；STACK 布局对 `moved` 子块保留 x/y | 拖拽位置跨帧保持；未拖拽兄弟子树位置不变 |
| 备注 | 跨运行哈希值有小幅波动，但单轮内 rebuild/commit 一致（验收口径只要求轮内一致）；波动来源待 M4 复核 | — | 不阻塞 M1 |
| 2026-11-24 00:15 | 进度正常未停滞：M2 探针运行中（build.sh + gui_probe drag 活跃），近 30 分钟 7 个串口证据持续产出，工作树 9 个文件为 M2 未提交改动 | 本线程只读，不改代码不提交 | 等 M2 提交后进 M3 |
| 2026-11-24 04:10 | **WORK/CONTENT 层像素不上屏（已定位并修复，旧"环境抓不到 LFB"结论作废）**：对照实验证明 std 与 vmware 都能抓到帧、任务栏/文字落地，问题在合成层。块树/布局/首帧 damage/几何转储均正确，填充也到达后端 `fill()`；根因是第二遍损伤合成里"干净节点只要与 damage 相交就整节点重绘"：后续帧时钟等小块产生 damage，全屏背景节点 `id1` 命中 damage 后整屏重填底色，把尚未重绘的干净 WORK 前景整片擦掉，而 WORK 不与 damage 相交、不会被恢复。| 第二遍只重绘本帧脏节点（`snap`），移除"命中即重绘干净底层块"的整节点重绘；背景擦旧位置应由背景在损伤条带内补齐，不在此整节点重填。`tests/gui_pixel_assert.py` 固化三条像素断言（块边缘非底色 / 标题条与块底互异且非底色 / 任务栏与 Start 文字非底色），`tests/gui_pixel_regress.py` 起 std 客人机抓帧并回归 | 修复后 `-vga std` 桌面 6/6 断言 PASS：(65,65)=bar `0x3A3A48`、(150,70)=fg、(200,120)=panel `0x2A2A34`、(400,585)=bar、(20,585)=fg；15 条串口探针全 PASS，lint GREEN | 待补其余 5 张验收图（菜单/三套主题/reset），判据：② `m3-menu-open.png` OVERLAY 条目展开、下层任务栏仍可见；③ dark 分层色可辨；④ light 整屏跟随变浅；⑤ HC 黑底黄描边/黄强调；⑥ reset 后桌面与首帧一致 |
| 2026-11-24 04:25 | **E3 conc 门禁在本分支 ISO 复现故障（已由 R10 修复，此行留作历史）**：`run_e3.py` badptr PASS，`parent` 场景 `run /bin/e3probe.ce parent` 触发 kernel fault：`task e3probe tid 1 EIP=0x010480ED acl_lookup+0x5D CR2=0x02001050`。同机基线 ISO（main 94be727）E3 2/2 PASS；故障地址逐次运行完全确定，fresh scratch 盘不复现偶发。F11 9/9、vprobe 10/10 通过，局限于并发 spawn/子任务路径。 | 当时未改 security/spawn 源码；后续 R10 定位为内核静态表跨进用户窗口、任务私有 PT 缺 supervisor 镜像（见上一行与 REPORT.md §5.1） | **已闭环**：R10 后 E3 2/2 PASS；本行 1/2 结论作废 |

| 2026-11-24 02:15 | 进度活跃未停滞：M3 已提交 4f39fb8，M4 侧 15 探针全 PASS、lint GREEN，当前 qemu geom3 探针（monitor 4602）在跑，近 10 分钟 5 份串口日志产出；§2 顶行时间戳写 03:10 与实际 02:15 不符，属记录笔误 | 本线程只读，不改代码不提交 | 继续 M4 收尾：补截图验收、跑全量门禁、写 REPORT.md |

| 2026-11-24 04:15 | 进度正常未停滞：M0–M3 完成且已提交（M3=4f39fb8、M4 修复 6e32624/2916717、收口 7e81168），工作树干净，REPORT.md 已出（04:11）；当时唯一门禁缺口 E3 conc FAIL（acl_lookup+0x5D、CR2=0x02001050，基线 ISO 2/2 PASS）；另有一个 geom3 探针 qemu 残留进程（pid 28395, monitor 4602）；§3 行时间顺序错乱（04:10/04:25 排在 02:15 之前） | 本线程只读，不改代码不提交 | （历史记录）E3 缺口已由 R10 闭环，见 §3 05:10 行；残留 qemu 进程已随后续探针结束清理 |

| 2026-11-24 06:15 | 进度正常且进入加固轮：M0–M4 全部完成（E3 conc 已闭环，三门禁 vprobe 10/10、E3 2/2、F11 9/9 全绿），最新提交 cc7b8b1（D2 改名/D1 生产三 tick 节流/D3 两阶段销毁），此前 95aacc9 裁剪、67ad3ea 链接布局、9bfa10f 报告收口；工作树有 paging.h/paging.c 两个未提交改动，06:11–06:12 像素与洁净度证据持续产出 | 本线程只读，不改代码不提交 | 继续加固修复并跑回归，随后更新 REPORT.md/§1 终态并 push feat/gui-blocks |

| 2026-11-24 08:15（实际巡检 08:54） | 收口轮已完成、无进程在跑（末次产出 08:12）：M0–M4 全绿，tip `5660da3` 已与 origin/feat/gui-blocks 一致，REPORT.md 九节齐备；本线程按 08:15 后口径只做汇总核对，不新开功能 | 补写 §1 收口行与本节结论，随后提交并推送 | 任务进入交付态：等 10:00 截止，仅剩 REPORT §9 残留项（D5/D6、11a 探针后端、PTE 取证、F11 驱动起机竞争） |

## 4. 性能打点基线（每次合成/布局跑完填）

| 指标 | 值 | 条件 |
|---|---|---|
| 首帧全量合成 | 中位数 **2.03 ms**（3 次 1.98 / 2.03 / 2.07 ms；µs 1975 / 2034 / 2070），整屏 area=480000 px，≤8ms PASS | 冻结 ISO `e80f5f5e`；QEMU `-cpu qemu32 -m 256 -smp 1`，800×600，`-vga std`，`gui home` 全量建树后首帧，3 次中位数 |
| 拖拽帧（damage ≤25% 屏） | 中位数 **1.09 ms**（3 次 1.05 / 1.09 / 1.10 ms；µs 1050 / 1086 / 1103）；damage 9600 px ≈ 2.0% 屏，≤4ms PASS | 同上，`gui drag` 单块 120×80 移动 |
| 布局节点数（单块拖拽） | 2（子树 2 + 根） | `stat_layout_nodes`，`gui drag` |

### 门禁基线（2026-11-24 06:50，本分支 ISO，R11 加固后）

| 门禁 | 结果 | 耗时 | 条件/备注 |
|---|---|---|---|
| vprobe（Issue #78 跨页系统调用） | 10/10 PASS | 156.9s | `run_vprobe.py`，端口 4461，std/vmware 无关；日志 `logs/gate-vprobe-r12.log` |
| E3（任务系统调用 staging buffer） | **2/2 PASS**：badptr + conc | 80.2s | `run_e3.py`，端口 4462；根因/修复见 §3 R10/R11 与 REPORT.md §5.1；日志 `logs/gate-e3-r12.log` |
| F11（$C$ 摘要/权限/掩码） | 9/9 PASS | 161.9s | `run_f11.py`，端口 4481；基准盘 `scratch/test_disk.img` 先复制 /tmp 私有副本，未写原盘；日志 `logs/gate-f11-r12.log` |
| 控制台洁净度 | PASS（差异 0.91%，2338/256000 px） | — | `gui_console_clean.py`，进/出各抓 640×400 文本帧逐点比对，阈值 5% |
| 本地串口探针 | 17/17 PASS | — | idem/leak/geom/bounds/dirty/drag/hit/rate/idle/home/menu/presence/theme/reset/gesture/resize/diff |
| 像素分组断言 | dark 6/6、light 6/6、hc 6/6、menu 2/2、drag 1/1、crop 1/1 | — | `-vga std`，`gui_pixel_regress.py`（组→shot 子命令自动映射）；drag 旧矩形 0/9600、crop 框外 0/4760 非底色 |
| 静态槽守卫自检 | PASS：`rejected=1 intact=1 result=1` | 启动期 | `paging_static_slot_guard_selftest()`，REPORT §5.2 |

ISO 指纹：`kernel_v25/catos.iso` 11,960,320 B，`kernel.bin` 1,233,052 B，`_bss_end=0x020b5e80`，sha256 `e80f5f5ea1b4d16a8035781bd771c8129be296a839c4bc438156d8174c890cbc`。

### 2026-11-27 桌面图标化（R19 补正）

R19 记的"每条一个图标块"实际只是行容器、纯文字。本日补成 Windows 风格图标：

- 新增块构造 API `b_icon(parent, spec, ic)`（`include/gui/gui.h` 声明 / `src/gui/desc.c` 实现），`blk_spec.icon` 落到 `b->icon`；`icons.c` 在块 ≥24×24 时把 16×16 位图 2× 放大到 32×32。
- `src/gui/layout.c` 的 `leaf_natural_w/h()` 补 `BLK_ICON` 分支——此前两者都返回 0，新图标块被量成 0 尺寸而不显示。
- `src/gui/chrome.c` 的 `build_desktop_icons()` 重写：每项 = `b_column`（96 宽、gap 8、`align_cross=CENTER`）容器，内含 `b_icon`（32×32、accent 色）+ `b_text`（自然宽、居中、超 9 单位补 `...`）；目录 → folder 图标(4)，普通文件 → file 图标(3)；点击仍落在容器上，沿用 txt→记事本 / bmp·ppm→图片查看器 / 目录→资源管理器分流。
- 排障要点：父容器 `z` 大于子块 `z` 时，`compose.c` 的 `sort_paint()` 把父块排到子块**之后**，父的 panel 底色整块覆盖子内容 —— 桌面只显示第一项。修法是子块给同 `z`，靠先序保证"父底先画、子内容后画"。
- 门禁：`check_link_layout.py --strict` RC=0、E3 2/2、`gui_pixel_regress` 6/6、vprobe 10/10。

### 2026-11-27 块终端输入行跟随输出（真 shell 语义）

原 `t_render()` 固定"29 行输出 + 底行输入"，输入行永远贴在窗口最下面，空会话时提示符悬在底部、中间一片空。改为按已产出内容动态计行：`used = min(ring_n, T_ROWS-1)`，输出从第 0 行开始画 `used` 行，输入行落在 `row = used`；内容满屏后取最后 `T_ROWS-1` 行，输入行自然停在底行，等价于整体上滚。体块高度仍为 `T_ROWS*16+T_PAD*2`，无需改尺寸。

实测（`f3ac74d` + 本改动，800×600）：空会话 `CatOS block terminal (builtins: ...)` 下一行即 `> `；`ls` 后 `> ` 紧接 `--- 8 entries` 下一行；`help` 满屏时输入行稳在框内底行。截图 `artifacts/parent-verify/pv-open.png` / `pv-ls.png` / `pv-help.png`；`check_link_layout.py --strict` RC=0。

### H14 复评记录（2026-11-28）

H14 24bpp MTRR-WC：H11 后拖动不再整屏标脏、damage 已收敛，顺序拷贝未成为瓶颈 → 已复评，仍不做（理由：LFB 写读混用未验证、收益未测）。未打开 MTRR-WC，未改实现。

### A7.3 画布/图片最近邻缩放铺满 + 指针逆映射（2026-11-28，d41fd40）

- block 新增内部字段 `fit`（FIT_NONE=0 / CONTAIN=1 留档 / FILL=2，默认 none 保持旧 1:1 贴左上），不入 blk_spec / CE ABI。
- `gui_blit24_scaled()`：整数最近邻；列/行源索引表在进入像素循环前预计算一次、整行复用，无每像素除法；SVGA packed4 走 u32 直写快速路径（lfb/pitch/stride 一次取出，按行基址 +4B 步进），stride3 回退逐像素 `clip_putpx`。
- BLK_IMAGE/SURFACE/CANVAS 在 `fit=FILL` 时按块框铺满；CANVAS FILL 分支整幅 blit 后 `cv_dirty_clear`。
- `gui_fit_inv_map()`：块内局部坐标 → 源图像坐标（最近邻同口径，`mx=lx*pix_w/w`，钳制到源尺寸内）；声明式点击事件经逆映射换算到源坐标再 `decl_post_click`。
- 探针 `gui scaled`（`tests/gui_scaled_probe.py`）：320×240 源铺满 640×480 块，四角采样=源四角（TL 红/TR 绿/BL 蓝/BR 黄），四角+中心逆映射误差 0，合成帧 5582µs ≤ 8ms。门禁：strict RC=0、E3 2/2、像素 6/6、vprobe 10/10、drag 2/2。
- 排障要点：① 探针在文本 shell 上下文须先 `con_request_mode(CON_MODE_VBE24,0)` 激活 gfx24 后端，否则 `gfx24_active()=0`、lfb 影子读回全 0，内核 getpx 采样无效（实机像素须以 QEMU screendump PPM 为准）。② scaled 调用点参数顺序须与签名 `(dx,dy,dw,dh,src,sw,sh,mode)` 一致，源指针误放到首参会使 `dw=0` 守卫早退、循环零像素。③ 头文件新增结构体字段后须 clean 重建，避免依赖 TU 按旧偏移读字段。

### A7.7 坑清单走查结果（2026-11-28，批次 4，静态代码核查 + 时间受限说明）

> 定位说明：先在 `docs/developer/93-设计规格/gui/块化GUI-设计规格.md`、`docs/developer/93-设计规格/gui/块化GUI-v2-规格.md` §5 及全 docs/ 检索 `△` / `A7.7`，**未找到原标 △ 的 16 条核对项表格**（grep 0 命中）。下列按任务指定的 6 类重点逐条回填；本轮 20 分钟走查窗口内以源码静态核查为主，未上机复现的项明确标注「未走查（时间/环境）」。未改写六份正文，结论仅追加本节。

| # | 重点项 | 结论 | 证据（文件:行号） | 走查状态 |
|---|---|---|---|---|
| ① | hover 与焦点框是否互不覆盖 | 静态：hover 态走 `hover_block` 注入链（`gui_inject_hover_block`），聚焦态走 `focused`/focus 栈；两者是独立静态槽（`hover_block` / `pressed_block` / `focused`），绘制态由状态位区分。未见同一槽位被 hover 与 focus 同时复用的代码路径；像素级互不覆盖未在本轮上机复测。 | `src/gui/input.c:75` 周边槽位；`src/gui/chrome.c:330-331` hover 注入；`src/render.c:858` 角色表 `hover/focus/selectionBg` 分列 | 静态核查；像素互不覆盖 **未走查（时间）** |
| ② | 列表滚到底是否仍带选中条 | 静态：filemgr 选中项 `fm_sel` 与滚动 `fm_scroll` 独立维护；下移到末行时 `fm_scroll = fm_sel - FM_ROWS_VIEW + 1` 钳制，选中行标签 `>` 在 `fm_row_label()` 内按 `i == fm_sel` 重绘；滚到底后 `fm_sel` 不被清空，选中条应随可视区保留。末行选中条像素未上机截图复核。 | `src/gui/filemgr.c:30-31`（fm_sel/fm_scroll）、`:84-87`（选中标签）、`:248-253`（滚动钳制）、`:192-193`（选中重绘） | 静态核查；末行选中条渲染 **未走查（时间）** |
| ③ | `gui_focus_raise` 是否清理全局 `key_hook` | **否（静态确认）**：`gui_focus_raise()` 只做 `focus_set(b)` + `gui_raise_to_front(id)`，**不清** `key_hook`。全局钩子的清零只发生在两处：进桌面 `gui_input_reset()`（`key_hook=0; key_ud=0`），以及各应用关闭/失焦路径显式 `gui_set_key_hook(0,0)`（filemgr/browser/images/chrome/inputbox）。风险：若某应用摘挂焦点但未走自己的关闭路径，旧 key_hook 可能残留——本轮未构造该复现场景。 | `src/gui/input.c:509-516`（focus_raise 体）、`:523-541`（reset 清零）、`:85-86`（set_key_hook）；关闭路径 `src/gui/filemgr.c:230`、`browser.c:908/960`、`images.c:236`、`chrome.c:1279`、`input.c:325` | 静态核查；残留钩子复现 **未走查（时间）** |
| ④ | `filemgr` 行高与布局是否同源 | **部分不同源（待复核）**：行高 `FM_ROW_H=18`、可视行数 `FM_ROWS_VIEW=14`、主体高 `FM_BODY_H=280` 三者是独立 `#define`；行块规格用 `FM_ROW_H`，布局容器高用 `FM_BODY_H`，不存在由行高 × 行数反推主体高的派生关系。`14×18=252 ≠ 280`，差额由标题/路径栏/ padding 占用，未在代码里以公式锁定。若以后改行高，主体高不会自动跟随。 | `src/gui/filemgr.c:21-24`（三个常量）、`:120-126`（行块规格）、`:274-292`（标题/路径/进度栏布局） | 静态核查；改行高联动 **未走查（时间）** |
| ⑤ | 块表容量上限拒绝路径是否打点 | **是（静态确认）**：超配额/超深度/超长文本/超池宽均返回 `E_DECL_QUOTA(-35)` 等错误码，并经 `decl_reject()` 写串口打点 `GUI:decl reject code=<n> pid=<tid>`，同时累计 `toast_hints` 并打 `GUI:decl toast code=`。拒绝路径覆盖文本超长、深度超限两处校验点（提交/声明两路径对称）。 | `src/gui/decl.c:103-110`（reject 打点）、`:196/:211/:277/:292`（QUOTA 拒绝点）；错误码 `E_DECL_QUOTA -35` | 静态核查；超限实机打点序列 **未走查（时间）** |
| ⑥ | VMware 路径 `text` 往返回字模 | **未走查（环境）**：本机 QEMU 无 VMware 宿主，`vmware/` 下仅 vmdk/vmx/scoreboard，无可执行 VMware 通道。文本后端动态字模槽路径在 `be_text.c`，`text` 命令回退 80×25 文本模式（CJK 走动态字模槽）；VMware 下往返回字模是否丢字需在 VMware 宿主复测。 | `src/be_text.c`（动态字模槽）；`shell.c` `cmd_text()`；`vmware/` 目录无字体相关配置 | 未走查（环境：缺 VMware 宿主） |

**未闭环项与下一步定位点**：①②④ 的像素/联动结论需下一轮在 gfx24 探针里补截图断言；③ 需构造"应用摘焦点但不触发关闭路径"用例验证 key_hook 是否残留；⑥ 待 VMware 环境复测 text 往返 CJK 字模。本轮未改任何运行时代码，未引入临时打印。

## 2026-11-28 R5 跨夜批次收尾（双审闭环）

**基线**：main，起点 955b385 → 收尾 d286a12（全部已 push）。

**已落地（按批）**
| 批次 | 内容 | commit |
|---|---|---|
| A–D | 终端标题 Close 靠右（ALN_SPACE_BETWEEN）；桌面拖拽 + `/etc/desktop.layout` 持久化；双击 `on_dblclick` 接线；空桌面去面板居中；Browser 零宽块越界 | aba338b / 24de306 / 8d1cddc |
| A–D 收尾 | 扩展名判定根因（`name+dot+1`）；双击 .ce 真运行串口留证；跨重启持久化闭环（根因=测试驱动每次开机重拷种子镜像） | 264d441 / 70e8a16 |
| H11 | 拖动窗口/滚动条只标脏被拖块+旧矩形，damage 收敛（120×80 量级）；H12 判定「H11 已足够，不做影子缓冲」 | a7fea69 |
| A7.1 | 菜单/浮层字母加速（`&X` 下划线、`kb_alt()`、Alt+字母预选/吞键、popover ↑↓/Enter/字母直达） | c903a7f |
| A7.2 | `BLK_BUTTON` 改「松开命中同块」触发，进 drag 清 armed；拖动/像素回归未退化 | 64b26ba |
| A7.3 | `gui_blit24_scaled` 最近邻铺满 + `fit` 档 + 指针逆映射；四角采样全中、误差 0、帧 7.74ms | d41fd40 |
| A7.4 | `/dev` 虚拟设备 8 节点（cluster=0+真实 size，/dev 拒写），实机 12/12 | 0d2cfa7 |
| A7.5 | 安装器 `/etc/builtin.ver` 版本+SHA-256 双判据；**实机验收被既有 `/appdevelop` LFN 目录缺陷阻断**（基线复现，非本批回归） | f51b9f5 |
| H14 | MTRR-WC 复评：damage 已收敛、顺序拷贝非瓶颈 → 仍不做 | 58dddee |
| B3 | 30 条高频成功提示双语化（trs 325→355，语义未改） | 421351e |
| A7.7 | 坑清单走查（静态核查；① ② ④ ⑥ 实机项因时间/环境未走查） | de2e713 |
| E5 | 「512K」查证：最可能指 `USER_HEAP_MAX 0x80000`（用户堆上限）或 CE 镜像+BSS 合计跨度；无 512K 显存常量 | 046bfa2 |
| 桌面审美 P0 | 图标墨迹 bbox 撑满 32×32（桌面专属 `icon_fit`，其它组件像素不变）、标签去底色、间距 1–3px | d286a12 |

**门禁（clean rebuild，d286a12）**：layout `--strict` RC=0；E3 2/2；GUI 像素 6/6 PASS；vprobe 10/10；drag 2/2。

**双审结论**
- 功能全量审：无新回归；R4 遗留「终端会话隔离」与「Browser 零宽越界」均闭环；七组件 `gui audit` 全 `zero=0 overflow=0`；D2 左下 `???` 残块未复现。
- 审美复审（新代理，Windows 10/11 基准）：**认可**（无 P0 阻断）。放行剩余 P1/P2：hover+选中态、空态文案语言、长名 ≥4px 余量、标签行高 16→12–14、列锚点并 8pt 网格、可选实心字形素材。

**遗留**
- `/appdevelop` LFN 目录创建缺陷（`fat_create_nl` 簇链/`.`/`..` 未初始化）→ 需补进内核问题清单并单独修。
- A7.6 `BOUND_LOOSE` 未做（时间）；A7.3 contain 档未做。
- 三路分流缺实机点击探针（静态分派复核 + 组件打开旁证）。

## 2026-11-29 final5 批次（离屏合成 / 滚动 / 任务栏按钮 / 浏览器地址栏 / 汉化第一刀）

**基线**：main，`391ae84` 起手 → 收尾 `357a00e`（源码树干净，版本号 2.82 未动）。本批功能 04:30 冻结，收尾轮只写取证文档，未改 `kernel_v25/src/**`、`include/**`、`tests/**`。

### 功能 commit 链与一句话结论

| commit | 功能 | 一句话结论 |
|---|---|---|
| `85ea80f` | 离屏合成影子缓冲 + 拖动残影根因修复 | 全尺寸 800×600×3=1,440,000B 影子帧缓冲，帧内绘制重定向影子、帧末只回拷损伤矩形 + 光标精灵；露出区由真背景/下层补齐，残影闭环。附带修 `kv_extent()` `pa_tmp[8]` 栈数组越界（改 VLA）。 |
| `19252fe` | docs 易错点 | 记录 `build/` 跟踪脚本不可整目录删除与 `_ce_api` 首轮自愈两条易错点。 |
| `dbcb71c` | 终端/记事本滚轮滚动 + 任务栏实例按钮 + 浏览器多实例池 | 首版落地：组件滚轮钩子、`view_top`/`follow`、任务栏注册表、浏览器实例池；此版按钮渲染与地址栏叠印尚未闭环。 |
| `42a4b0d` | M3 一轮修复 | 排查任务栏按钮零宽、浏览器正文不上屏、地址栏缓冲损坏、多实例 active 误报；排除 PAINT_MAX 挤出、零宽塌陷、损伤矩形漏标、文本规格继承等方向。 |
| `4e9bd2c` | 任务栏实例按钮上屏（根因）+ 滚动探针补 follow 打点 | 根因 = 同层绘制序中动态子块 z=0 先于已抬 z=3 的父容器，被父不透明底色覆盖；按钮 z 跟随父槽后三例（双实例/高亮/关闭移除）全部上屏。 |
| `e7262ec` | docs 易错点 | 记录「机制对但缺打点」证据易被判未取证的易错点。 |
| `831e55b` | 浏览器 URL 提交后叠印（根因） | 根因 = `br_normalize()` 在未清零栈缓冲上用 `xlen(out)` 反复扫描定偏移，扫进栈垃圾致新旧串叠印；改显式偏移顺序写后地址栏干净。 |
| `fb7959f` | GUI 汉化第一刀 | `trs()` 接入 55 处（chrome 8 / 终端 5 / 记事本 6 / 文件管理器 7 / 图片查看器 4 / 浏览器 23 / 设置 2 / 画布 1），菜单 `中文(&X)` 保加速键；第二刀砍项登记 #225。 |
| `357a00e` | docs 取证 | 补记事本状态栏汉化截图（M5 第一刀）。 |

### 本轮两条根因

1. **reorder_z 父子 z 序覆盖**（`compose.c:491 reorder_z()`）：桌面静态子树首次 raise 后父槽 `tb_slot` 被抬到 z=3，`tb_rebuild()` 动态挂入的按钮仍带默认 z=0，排序落在父容器之前；父不透明底色后画，整段盖掉按钮底色/描边/标签。修法：`BLK_BUTTON` 单块 + `ROLE_PANEL` + `bb->z = slot->z`。
2. **br_normalize 栈垃圾扫描**（`browser.c:370 br_normalize()`）：输出缓冲可能是未清零栈缓冲，循环内反复 `xlen(out)` 扫未初始化尾部，扫进栈垃圾后字符写到错误偏移，新旧两串 URL 叠印。修法：先 `out[0]=0`，按记录的偏移 `o` 显式顺序写。

### 关键数字

- **离屏合成**：影子 `GUI:shadow mode=1 w=800 h=600 bytes=1440000 heap_after=1441792`；降级 640×480×3=921,600B，再失败 mode=0 回退 legacy 直写 LFB。drag 探针 `damage_rects=1 damage_area=768 b_same=1`（门禁帧 `frame_us=3799µs`；批次 A 取证帧 `3980µs`，基线同场景 2877µs，影子增量 ≈1103µs）。稳态空闲帧 27–47µs；首帧整树标脏全量合成 18.5–23.8ms，含一次性全屏重绘 + 全屏回拷，非每帧增量。
- **滚动**：终端 `total=61`，向上回看 `SCROLL:term up top=32 total=61 follow=0`，贴底 `SCROLL:term bottom top=38 total=61 follow=1`；记事本 `total=60`，`SCROLL:note up top=37 total=60`。seed/bottom 贴底 `follow=1`，向上回看脱跟随 `follow=0`。

### 门禁汇总（clean rebuild，最终 ISO）

strict RC=0；e3 2/2 PASS；像素 6/6 PASS；vprobe 10/10 PASS；drag 2/2 PASS。

### 遗留 / 未闭环

- 汉化第二刀（七组件内部长文案、设置面板 Appearance/App custom/Calm & soft、CatOS Sample 演示窗、blkgen 探针页）未做，登记 #225，优先级低。
- 记事本 60 行测试内容全为 `x`，中段滚动仅靠串口 `top=37` 佐证，无像素级中段断言。
- 浏览器 back 停留态帧未截到（探针 back 后又 fwd），back 仅由串口 `BR:back hist=2` 佐证。
- 影子 640×480 降级路径本轮未在 QEMU 实测。
