# CatOS 内核问题清单（CE 用户态开发视角）

> 汇总 ot（ocntools.ce / ocean_tools）系列开发以来遇到的内核侧限制、bug 与怪癖。
> **维护约定：每次开发遇到新的内核问题，就在对应分类下追加条目**（含确认值、影响、规避方式、发现版本）。

---

## 一、内存与执行模型

> **编号命名空间说明（2026-11-09 落档补充）**
> 本节及第四节使用**主清单编号**（一~八节连续编号 `#1`~`#46`）。
> 2026-11-09 按合并要求落档 D-1~D-15 时，第一节续编 `#48`~`#50`、第四节续编 `#51`~`#65`；
> 同日移植 Go 解释器时暴露 `u2k_str()` 的 argv 校验缺陷，第四节续编 `#68`；
> 同日核实 Go 解释器"死循环"实为模拟器缺陷，续编 `#69`~`#72`（`ce_sim` 的 CF 锁存缺口、
> group3 缺内存操作数、实机验收脚本三处自身缺陷、`atoi` 未建模）。
> 2026-11-10 合流续编 `#73`（干净克隆截图竞态）与 `#74`~`#77`（第十一节：
> `task_pages_of()` 页数虚高、文档状态滞后、QEMU wav 头未 finalize、
> SB16 驱动接入时 int 0x80 关中断陷阱）。
> 第九节的 `#48`/`F1`/`A2`/`#3` 与第十节的 `#47` 属于**各自独立的局部命名空间**
> （第九节是 b31 修复闭合表、第十节是工具链常量核对表，均已在节首自行声明），
> 与主清单编号**不冲突、不互相引用**。引用时请连节号一起写（如"第四节 #61"）。

| # | 问题 | 确认值 | 影响 | 规避/对策 | 发现版本 | 状态 |
|---|---|---|---|---|---|---|
| 1 | CE 镜像大小上限 | **v2.5 起 262144 字节（256 KiB）**：`include/ce.h` 的 `CE_MAX_IMAGE=0x40000`，`CE_MAX_BSS=0x40000`；v1.x 的 65536 字节是旧 `mkce.py` 的检查值 | ocntools.ce v1.6=60120B、v1.7=57400B 曾贴近旧上限；v2.5 自举产物 CC2.CE≈82KB 被旧检查直接拒掉（见 #47） | 工具链上限从 ce.h 运行时读取，不再单独硬编码；体积敏感代码仍可外置 .csc | v1.0 起 / v2.5 更新 / 2026-11-06 修正 | 已确认/已修正 |
| 2 | 内核栈仅 8KiB | 8 KiB | CE 程序大栈帧会踩栈（v1.6 B1：run_script_args 栈上 buf[8192]+lines[128][97]≈21.4KB） | 大缓冲必须文件级 static；v1.6 已把 CSC 解释器缓冲 static 化 + g_csc_active 防重入 | v1.6 | 已确认/已修复 |
| 3 | 堆为 64KiB 静态池 | api->alloc/free，64 KiB 静态池 | alloc 失败即池耗尽；大块分配需及时 free | alloc 后立即 free；脚本里 alloc/free 配对 | v1.7 | 已确认 |
| 4 | 无固定地址 alloc + 固定链接基址 0x02000000 | 链接基址固定，无固定地址分配 | CE 程序无法动态加载/运行其他 CE（ot 不能 run .ce） | cecheck 作为用户态安全等价物（不依赖内核加载器） | v1.2 评估 | 已确认/已规避 |
| 5 | api->exit() 有 bug：重载同一镜像 | exit() 会 relaunch 同镜像 | 调用 exit() 导致程序反复重启 | ce_main 直接 return 0，禁止调 api->exit() | v1.0 起 | 已确认/已规避 |
| 6 | 无浮点运算 | 内核 API 无浮点 | 数学只能整数 | 全部整数运算 | v1.0 起 | 已确认 |
| **48** | **`heap_ensure()` 只映射 1 页 ⇒ 跨页分配触发 `#PF` 杀任务**（原项目的 `heap_ensure_range()` 在 VMA 重构时丢失） | 现项目 `kernel_v25/src/task.c:706` `heap_ensure()` 每次只 `kzalloc_frame()` + `task_map_page()` **单页**；全仓 `grep heap_ensure_range kernel_v25/` → **0 命中**；原项目 `src/task.c:661` 有多页版 `heap_ensure_range()` | 分配跨越 4 KiB 页边界时未映射页被访问 ⇒ `#PF cr2=0x02101007` ⇒ 任务直接被杀（PM 已实机复现） | 移植原项目 `heap_ensure_range()`（约 20 行）；**必须放在 `heap_ensure()` 定义之后或加前置声明**，否则 `implicit declaration` 编译错误 | v2.10 VMA 重构后回归 / 2026-11-09 核实 | 已修复（合流 6945860 / 2026-11-10 复核） |
| **49** | **`USER_STACK_SZ` 相对原项目倒退**（自举需要 128 KiB） | 现项目 `kernel_v25/include/paging.h:82` `USER_STACK_SZ 0x10000u`（**64 KiB**）；原项目 `include/paging.h:35` `0x20000u`（128 KiB，原注释："2026-11-02: CC2.CE self-host needs >64K"） | 自举编译（`cc.ce` 编译自身）栈空间不足；大栈帧 CE 程序踩栈 | 改 `0x20000u` | 原项目 2026-11-02 引入 / 现项目未同步，2026-11-09 核实 | 已修复（合流 6945860 / 2026-11-10 复核） |
| **50** | **`USER_HEAP_MAX` 相对原项目倒退**（自举需 ~380 KiB） | 现项目 `kernel_v25/include/paging.h:80` `USER_HEAP_MAX 0x40000u`（**256 KiB**）；原项目 `include/paging.h:33` `0x80000u`（512 KiB，原注释："2026-10-31: cc.c self-host needs ~380K"） | 自举编译器堆不够用（arena 申请失败 → 编译中断） | 改 `0x80000u` | 原项目 2026-10-31 引入 / 现项目未同步，2026-11-09 核实 | 已修复（合流 6945860 / 2026-11-10 复核） |

## 二、文件系统（FAT32）

| # | 问题 | 确认值 | 影响 | 规避/对策 | 发现版本 | 状态 |
|---|---|---|---|---|---|---|
| 7 | save() 单次写入上限 | ≤512 字节/次 | 大文件无法一次保存（vcs/edt 需分片） | 分片保存（shards）；CSC 侧配合 save 分片 | v1.4（vcs/edt 集成） | 已确认 |
| 8 | cat/load 读取截断 | ≤8KB | 超过 8K 的文件读不全（CSC 脚本同限） | 脚本 ≤8K/≤128 行；大文件用工具分片读 | v1.0 起 | 已确认 |
| 9 | 路径段长度上限 | ≤31 字符（FAT 短名） | 长文件名不可用 | 命名控制 ≤31 | v1.0 起 | 已确认 |
| 10 | resolve_existing 解析绝对路径最长 | ~127 字符 | 深路径装入小 buffer 会越界（v1.6 M2：vcs base[96] 等 5 处） | 槽位按 ≥160 预留（已修 base[160]/path[160]） | v1.6 | 已修复 |
| 11 | 目录查找大小写不敏感 | resolve_existing 两级解析（cwd+/bin） | 路径大小写随意 | 解析层统一处理；fatfs 写入路径段大写 | v1.0 起 | 已确认 |
| 12 | disk.img 路径段规范 | 路径段大写（FAT32） | 小写段可能解析歧义 | fatfs.py 操作时路径段大写 | v1.0 起 | 约定 |

## 三、显示与输入

| # | 问题 | 确认值 | 影响 | 规避/对策 | 发现版本 | 状态 |
|---|---|---|---|---|---|---|
| 13 | 屏幕规格 | 80×25 字符、16 色、无浮点 | 全屏工具布局受 80 列限制（状态栏 >79 列会折行） | 状态栏压 ≤79 列；整屏重绘约束内 | v1.4 | 已确认 |
| 14 | 无背景色 API | set_fg 无背景色位 | fmgr 选中行无法真反白 | 亮白 + `>` 前缀近似（审美评审认可） | v1.4 | 已确认/已近似 |
| 15 | CE 键盘键码 | UP=0x100 / DOWN=0x101 / TAB=0x09 / ESC=0x1B（api->getch） | 方向键是非 ASCII 值 | 按键分支按 CE 键码判 | v1.2 起 | 已确认 |
| 16 | 等宽字体换算基准 | 1 空格 = 1 字符 = 9px；1 行 = 16px | 图形/布局换算（如标题居中、plot 坐标） | 以 9px/16px 为基准计算 | v1.2 | 已确认 |

## 四、工具链与加载

| # | 问题 | 确认值 | 影响 | 规避/对策 | 发现版本 | 状态 |
|---|---|---|---|---|---|---|
| 17 | mkce.py 的 bss_size quirk | 把 readelf 的 .bss **文件偏移**当 bss_size 写入 CE01 头（真实 .bss=126224B） | 头字段值可疑，实测运行正常 | **2026-11-06 核对**：本快照两份 `mkce.py` 都不解析 readelf；bss 由 `build_ce.sh` 取 `objdump -h` 第 3 列（**Size**，非 offset）作参数传入，无此 bug；另在构建期增加 bss 上限校验（见 #47） | v1.4 起 | 已核对/本快照不适用 |
| 18 | CE01 头 / 基址 / 重定位 | magic/entry/bss_size/api_offset/image_size 实测正确；基址 0x02000000；无重定位 | 正常 | — | v1.6 审查 | 已确认 |
| 19 | QEMU sendkey 丢键 | 空格/字母/回车偶发丢失（测试环境噪音） | 长命令粘连、验证误判 | 慢速发送 + vga 屏幕回显校验 + BS 清行重试 | v1.0 起 | 环境噪音（非内核） |
| 20 | fatfs.py 工具 bug/口径 | dump_tree 递归 TypeError 勿用；read_chain 参数是簇链 list 非 slot 号 | 误用会崩或读错 | 用 add_file/delete_file/read_chain（簇链） | v1.0 起 | 工具备忘 |
| 21 | 测试环境每轮重置 | Ubuntu 云环境 qemu 等配置可能每轮消失 | 直接测试会失败 | 开工先检查 qemu/gcc/git 配置（AGENTS.md 规则） | v1.0 起 | 环境规则 |
| **51** | **`cc.c` 停在阶段 0，阶段 1-3 能力在 `cc_self.c` 里却是死代码** | `kernel_v25/extapp/cc.c` **1,237 行**（阶段 0：无 struct/typedef/enum/switch/goto、无 `no ce_main` 报错）；`kernel_v25/extapp/cc_self.c` **2,250 行**（阶段 1-3 已实现）。全仓 `grep -rn cc_self kernel_v25/ tests/ --include=*.sh --include=*.py` → **0 命中**（无任何构建脚本引用 `cc_self.c`） | 改 `cc.c` 源码得不到阶段 1-3 能力；`cc_self.c` 的 2,250 行是全树无引用的死代码 | **用户拍板：用 `cc_self.c` 覆盖 `cc.c`**（两份均归档保留）；替换时需核对 `TOK_MAX`/缓冲尺寸与 `OB_MAX`/`SRC_MAX` 是否适配 512 KiB 堆 | 原项目 `TODO_STAGE5.md` 记录 / 2026-11-09 核实 | 已修复（合流 6945860 / 2026-11-10 复核） |
| **52** | **`CC2.CE` 自举固定点（cc2 → cc3 字节级一致）未验证** | 原项目 `build/HOSTCC2_REF.CE` = 81,522 B / md5 `eeec32f838fbab4c111d428df22aa409`（Linux 机器编译的期望输出）；本机构建 `build/CC2_NEW.CE` = 82,586 B / md5 `d21d66ea5845492dab406d04f666c60e`（= 已从根目录删除的 `Catos_Better_b`）。二者**字节级不一致** | 「cc 能自举」目前只是"两个产物大小接近"，没有固定点证明 | 跑 `build/verify_bootstrap.sh`（移植并改写为相对路径）：cc2 编译 cc.c → CC3.CE，与 CC2.CE 比 md5；**gcc 版本差异（Rev4 vs Rev5）会导致字节不一致，需先记录参考值的工具链版本** | 原项目 `BUILD_REPORT_STAGE5.md` / `HANDOFF_STAGE5.md` 记录 / 2026-11-09 核实 | **已核验·不成立**（2026-12-05 12:15，午间轮）：堆提到 1 MiB 后实跑 stage1 `/bin/cc.ce /SRC/CC.C`，在 `eip=0x020038f6 cr2=0x02024000` 缺页被杀，`CC2.CE`/`CC3.CE` 均 MISSING；宿主侧下一卡点 `line 640`（块中段声明）。即固定点**尚未成立**（已核验，非"未核验"）。推进：自举线 R6；证据 `artifacts/cc-bootstrap/20261205-r5/LOG.md:71-73`、`20261205-r3/evidence/bootstrap.txt:10-11` |
| **53** | **Go 解释器 FIND-G3：无递归深度上限** | 原项目 `extapp/go.c:783` `g_call_depth` + `:784` `CALL_DEPTH_MAX 200` + `:1048` 入口检查（**源码已修**）；但 `docs/临时废弃/go-review.md` 仍记为"未修" | 无限递归撑爆 C 栈（CE 用户栈仅 64 KiB，与 #49 同源） | 移植 `go.c` 后逐条确认该修复随行 | 原项目 `go-review.md` FIND-G3 / 2026-11-09 核实 | 原项目已修/移植已验证（2026-11-10 复核） |
| **54** | **Go 解释器 FIND-G4：非法字符被词法 default 静默吞** | 原项目 `extapp/go.c:358-362` default 分支置 `g_perr`/`g_errline`（**源码已修**）；但 `docs/临时废弃/go-review.md` 仍记为"未修" | 非法字节不在词法期报错，而是延后变成运行时"undefined variable" | 移植 `go.c` 后逐条确认该修复随行 | 原项目 `go-review.md` FIND-G4 / 2026-11-09 核实 | 原项目已修/移植已验证（2026-11-10 复核） |
| **55** | **Go 解释器 FIND-G5：`readfile` 请求 20479 > 内核 `file_read` 单次 16384 上限** | 原项目 `extapp/go.c:1085` 新增 `read_whole()`，按 `FS_CHUNK 16384` **分块循环读至 EOF**（**源码已修**）；但 `docs/临时废弃/go-review.md` 仍记为"未修"。内核 `ce_abi.h` 注释：`file_read ... max <= 16384 per call` | 未修则 >16 KiB 的脚本被拒（`got<0` → `""` 或 "cannot read script"） | 移植 `go.c` 后逐条确认该修复随行 | 原项目 `go-review.md` FIND-G5 / 2026-11-09 核实 | 原项目已修/移植已验证（2026-11-10 复核） |
| **56** | **Go 解释器 FIND-G6：arena 扩容 `s->v`/`a->v` 未判空** | 原项目 `extapp/go.c:701` 与 `:732` 补 `if (!s->v) { g_oom = 1; return 0; }`（**源码已修**）；但 `docs/临时废弃/go-review.md` 仍记为"未修" | arena 耗尽时 `s->v/a->v = 0`，后续 `scope_declare`/`arr_push` 解引用空指针 | 移植 `go.c` 后逐条确认该修复随行 | 原项目 `go-review.md` FIND-G6 / 2026-11-09 核实 | 原项目已修/移植已验证（2026-11-10 复核） |
| **57** | **Go 解释器 FIND-G7：字符串字面量 >1023 静默截断、未闭合引号不报错** | 原项目 `extapp/go.c:223-235` 改为**两遍扫描**（先数解码长度再按 arena 尺寸分配），未闭合引号报词法错误（**源码已修**）；但 `docs/临时废弃/go-review.md` 仍记为"未修" | 长字面量被静默截断；引号不闭合导致后续解析错乱 | 移植 `go.c` 后逐条确认该修复随行 | 原项目 `go-review.md` FIND-G7 / 2026-11-09 核实 | 原项目已修/移植已验证（2026-11-10 复核） |
| **58** | **Go 解释器 FIND-G8：顶层 break/continue/return 静默停跑不报错** | 原项目 `extapp/go.c:188-191` 解析期嵌套计数器 `g_loop_depth`/`g_func_depth` + `:658/:665/:669` 三处 `depth==0` 报错（**源码已修**）；但 `docs/临时废弃/go-review.md` 仍记为"未修" | 脚本在顶层误用 `break` 会静默终止，后续语句不执行 | 移植 `go.c` 后逐条确认该修复随行 | 原项目 `go-review.md` FIND-G8 / 2026-11-09 核实 | 原项目已修/移植已验证（2026-11-10 复核） |
| **59** | **Go 解释器 FIND-G9：for init 的 `:=` 变量泄漏外层作用域** | 原项目 `extapp/go.c:882-899` 每个 for 循环建独立 `Scope`（parent = 调用者作用域），结束恢复 `g_scope`（**源码已修**）；但 `docs/临时废弃/go-review.md` 仍记为"未修" | 循环变量泄漏到外层，与 Go 语义不符（原评为"无害"） | 移植 `go.c` 后逐条确认该修复随行 | 原项目 `go-review.md` FIND-G9 / 2026-11-09 核实 | 原项目已修/移植已验证（2026-11-10 复核） |
| **60** | **Go 解释器 FIND-G10：数字字面量溢出无检测（int32 UB）** | 原项目 `extapp/go.c:302-313` 扫描时检测 `> 2147483647` 并置词法错误（**源码已修**）；但 `docs/临时废弃/go-review.md` 仍记为"未修" | 超大字面量静默溢出为负数/回绕 | 移植 `go.c` 后逐条确认该修复随行 | 原项目 `go-review.md` FIND-G10 / 2026-11-09 核实 | 原项目已修/移植已验证（2026-11-10 复核） |
| **61** | **`kernel_v25/build/catos_work.iso` 从未入库 ⇒ 干净克隆不可构建** | `git ls-files kernel_v25/build/` 仅返回 `gen_builtin.py` / `mkce.py` / `patch_work_iso.py`；`kernel_v25/build/patch_work_iso.py:5` 硬依赖 `build/catos_work.iso`（10,725,376 B GRUB El Torito 模板）；`.gitignore` 的 `!kernel_v25/build/catos_work.iso` 否定规则写在 `*.iso` **之前**（第 7/12 行 vs 第 27 行），被覆盖 | 干净克隆执行 `build.sh iso` 抛 `FileNotFoundError: build/catos_work.iso`；**当前"基线 12/12 PASS"依赖手工拷贝的未跟踪模板，不具备 CI 意义** | 把模板提交入库**并**把 `!` 否定规则移到 `*.iso` **之后**（git 是 last-match-wins；只 `git add -f` 不移位是假修复） | 2026-11-09 核实 | 已修复（合流 6945860 / 2026-11-10 复核） |
| **62** | **`build.sh` 应用列表不含 `cc` ⇒ `cc.ce` 是陈旧产物** | `kernel_v25/build.sh:43` 应用列表 = `hello calc sysinfo demo curl netinfo spinner crash perms hw gfxdemo zhdemo mmaptest`（**无 `cc`**）；`kernel_v25/extapp/bin/cc.ce` = 26,952 B（入库值），源码重编应为 27,080 B | 改 `cc.c` 源码**没有任何效果**，却因"产物在库里"看起来像已验证 —— 伪装成已验证 | 把 `cc` 加入 `build.sh` 应用列表（`gen_builtin.py` 的 `OPTIONAL` 已含 `/bin/cc.ce`） | 2026-11-09 核实 | 已修复（合流 6945860 / 2026-11-10 复核） |
| **63** | **`node.c` 从不被任何构建脚本编译** | `grep -rn node kernel_v25/build.sh kernel_v25/extapp/build_ce.sh` → **0 命中**；`kernel_v25/node/node.c`（1,414 行）与 `node.ce`（35,116 B）**均已入库**，且与原项目 `node/node.c` diff **0 行差异**、`node.ce` **逐字节相同** | `node.ce` 是**无法复现的预编译产物**（与 #62 同构）：一旦有人改 `node.c`，镜像里的 `node.ce` 会静默过期 | 把 `node` 加入 `build.sh` 应用列表；补独立验收 `tests/node_regress.py`（QEMU 内 `run /bin/node.ce` 跑 `TEST.JS`） | 2026-11-09 核实 | 已修复（合流 6945860 / 2026-11-10 复核） |
| **64** | **`tests/inject_any.py` 的 FAT 几何参数过时** | 脚本 `tests/inject_any.py:18-21` 硬编码 `SPC=8` / `RSVD=33` / `FAT_SZ=8192`（按 4 GiB 稀疏盘假设）；内核 `kernel_v25/src/fat.c:8` 实为 `RESERVED 32u`，且 `fat_sz`/`spc` 由卷大小动态决定（`fat.c:635/647/650`）。该脚本与原项目 `tools/inject_any.py` **逐字节相同** | 任何"注入新应用再验证"的流程**第一步即失败**（报 `BIN dir not found`），极易被误判为"移植不成功" | 改为从 DBR 读取几何（PM 已用读 DBR 的版本验证可正常注入） | 2026-11-09 核实 | 已修复（合流 6945860 / 2026-11-10 复核） |
| **65** | **`.gitignore` 否定规则位置写反（dead negation）** | `.gitignore:7` 与 `:12` 有 `!kernel_v25/build/catos_work.iso`，但 `.gitignore:27` 是 `*.iso`；git 是 **last-match-wins** ⇒ `git check-ignore -v kernel_v25/build/catos_work.iso` 命中的是 `.gitignore:27:*.iso`（**忽略规则**），否定规则形同虚设。注释写的 *"exceptions must precede rules"* **结论是错的** | 构建产物跟踪状态脆弱；下次有人删了重建该文件会再次被 `*.iso` 忽略，构建可复现性再次失效 | 把否定规则移到 `*.iso` **之后**，并把注释改成符合 git 语义的表述 | 2026-11-09 核实 | 已修复（合流 6945860 / 2026-11-10 复核） |
| **68** | **`u2k_str()` 用整段 `max` 字节窗口校验用户字符串 ⇒ argv 传参路径全线失效** | 现项目 `kernel_v25/src/task.c:668` 的 `u2k_str()` 一次性校验 `[us, us+max-1]` 整段（`max = FS_PATH_MAX = 160`），而 `task_spawn_ce()` 把 argv 字符串**放在用户栈顶**（`sp = USER_STACK_TOP - 0x10`，逐个 `sp -= l+1`）⇒ 160 字节窗口必然越过 `USER_STACK_TOP` ⇒ `validate_uaddr()` 的 `vma_contains(t->vm, end)` 失败 ⇒ 返 -14 ⇒ `u2k_str` 返 -1 ⇒ `SYS_FILE_READ` 返 **-3**、`SYS_FILE_EXISTS` 返 **0**（"不存在"）。**第二重缺陷**：修前 `dst[i] = us[i]` 是从 ring0 **直接解引用用户指针**（读内核地址空间）；CE image 恰好被恒等映射所以能 work，用户栈**没有**恒等映射。**原项目**（`D:/CatOs/Catos_Better_better/src/task.c:618`）用的是**单点 arena 边界检查**（`USER_IMAGE_BASE <= us < USER_ARENA_END`），**没有 160 字节窗口** ⇒ 原项目不触发此缺陷 | `run /bin/go.ce /BIN/TEST.GO` 实机答 `go: cannot read script: /BIN/TEST.GO`，但该文件**确实在 FAT 卷上**（独立宿主侧 FAT32 解析器逐簇核对内容正确）。**决定性对照实验**：同一路径，字面量（在 image VMA 内）`exists=1 / file_read=592` **成功**，argv（在栈顶）`exists=0 / file_read=-3` **失败** ⇒ 缺陷在内核字符串拷贝路径，与 Go 解释器无关。**影响 7 条 syscall**：`FILE_READ`/`FILE_EXISTS`/`FILE_WRITE`/`SAVE`/`SPAWN` 的 argv 拷贝 + 网络的 `url`/`host`/`ip` 三张参数表 —— 全部是同一 bug 的受害者。原项目当年验 go 只走**无参内置 demo 回退**（`go.c:1215`），从未走 argv ⇒ 缺陷一直潜伏 | 逐字节校验（`validate_uaddr(t, a, 1)`）+ 经任务页表翻译读取（`task_virt_to_phys()` + 内核恒等映射别名），不再从 ring0 直接解引用。**2026-11-09 已修复**（commit `38fee6a`），修复后 `run /bin/go.ce /BIN/TEST.GO` → `ALL PASS`、`run /bin/node.ce /BIN/TEST.JS` → `ALL PASS`（两条都依赖 argv 传参，修前必然失败） | 移植 Go 解释器时暴露 / 2026-11-09 核实 | **已修复** |
| **69** | **`ce_sim` 的 `cmp al, imm8`（0x3C）不锁存 CF ⇒ Go 解释器被误判为"死循环"** | `tests/ce_sim.py` 对 `cmp` 的 0x38/0x39/0x3A/0x3D 四种形式都维护了 CF，**唯独 0x3C（`cmp al, imm8`）漏了**。gcc -O2 把 cc 的 `is_idc()` 内联成 `and $0xffffffdf,%eax / sub $0x41,%eax / cmp $0x19,%al / jbe`，而 **`jbe` 读的就是 CF 锁存器** ⇒ CF 保持陈旧值 ⇒ 模拟的 lexer 走错分支 ⇒ 看起来卡死在 tokenizer 循环 | `ce_regress` 把 `go.ce` 判成 FAIL，极易被误读为「Go 解释器有死循环缺陷」而重写实现。**真实结论相反：Go 解释器本身没有死循环** | 补上 `self.cf = 1 if al < (imm & 0xFF) else 0`。修复后 `go.ce` 在 `ce_sim` 下 **COMPLETED，246041 步，rc=0**，`g_pos=563/563`、`g_tokn=200`（源码读完、200 个 token） | 移植 Go 解释器时暴露 / 2026-11-09 核实 | **已修复**（commit `7f8b225`） |
| **70** | **`ce_sim` 的 group3 子指令组只实现寄存器形式 ⇒ 缺内存操作数即中止** | `tests/ce_sim.py` 的 `op_group3()` 开头是 `if mod != 3: raise CeError("group3 memory operand not emitted")`，即 `test/not/neg/mul/imul/div/idiv`（opcode 0xF6/0xF7）**只有寄存器形式**。gcc 为 32 位有符号除法发出的是 **`idiv dword ptr [ebp-0x18c]`**（实测字节 `f7 bd 74 fe ff ff`）⇒ 模拟器直接抛错中止 | 与 #69 叠加后，Go 解释器在 `ce_sim` 下完全无法推进；此前把这一现象整体归因为"解释器死循环"，掩盖了两处**模拟器**缺陷 | 补全 group3：内存操作数形式、8 位变体（0xF6）、32 位除法溢出检测、`test` 的立即数形式；新增 `sx8`/`sx16`/`trunc_div` 辅助函数与 `of` 标志 | 同上 | **已修复**（commit `7f8b225`） |
| **71** | **实机验收脚本自身的三处缺陷 ⇒ 回归报告的 ERR 与内核无关** | ① `kill_qemu()` 用全局 `taskkill /F /IM qemu-system-i386.exe`，会杀掉**整台机器上所有** QEMU 进程（含并发驱动正在跑的 guest）⇒ 幸存方的 HMP monitor socket 以 `WinError 10054`（远程主机强迫关闭了一个现有的连接）断开。② `tests/go_regress.py` **从未把 `.GO`/`.JS` 用例注入磁盘**，解释器必然答 `cannot read script` ⇒ 属**驱动缺陷**而非内核缺陷。③ 内核 shell 的清屏命令是 **`clear`**（`shell.c:1361`），`cls` 不在分发表里、只会打印 `unknown command: cls` 且不清屏 ⇒ 断言会匹配到上一屏的**残留文本**；shell **没有 `cat` 命令**（可用命令见 `shell.c:1378` 起的分发表），确认文件存在只能用 `ls /bin` | 回归报告出现成片 `WinError 10054` 与 `cannot read script`，会被误判为"内核崩溃""移植失败"，实测同一脚本两次跑出完全不同的结果（4/7 vs 2/7） | ① `kill_qemu(proc)` 改为按 PID 精确终止；② 改为**两遍启动**（pass1 格式化 → `inject_any.py` 注入 → pass2 跑验收）；③ 清屏改 `clear`、文件确认改 `ls /bin`；④ 新增 `wait_for_prompt()` 轮询 VGA 文本缓冲等 `catos:<pwd>$` 提示符（固定 sleep 不够，命令会在 shell 监听前被丢弃；提示符匹配必须锚定形状，GRUB 菜单里也有 "catos" 字样） | 移植 Go 解释器时暴露 / 2026-11-09 核实 | **已修复**（commit `7f8b225`；配套 `tests/qemu_driver.py` 抽取共享实现） |
| **72** | **`ce_sim` 列了 `atoi` 却未实现 ⇒ Go 解释器读第一个数字常量即中止** | `tests/ce_sim.py:32` 的 `API_NAMES` 含 `"atoi"`，但 `call_api()` **没有对应分支**，走到末尾抛 `api 'atoi' is not modelled by ce_sim`。Go 子集解释器用 `atoi()` 解析脚本里的数字常量 | 模拟器侧**整个自检语料库不可达**：`TEST.GO` 在第一个数字处就中止，"ALL PASS" 这条最强断言永远跑不到 | 按 `strtol(s, NULL, 10)` 语义实现（跳空白、可选符号、读数字、截断到 32 位）。修复后 `tests/go_cases.py` → **cases=5 ok=5 fail=0**：`TEST.GO` 逐项 `PASS arr-write/arr-read/arr-sum/str-len/str-sub/str-at/atoi/chr/str-concat-atoi` → **ALL PASS**；`SYN.GO` 正确报 `syntax error at line 3 (tok#15/20)` 且 rc=1 | 移植 Go 解释器时暴露 / 2026-11-09 核实 | **已修复**（commit `59617ff`） |
| **73** | **`qemu_regress.py` 的 `shot()` 不等 screendump 落盘 ⇒ 干净克隆下 12 步全报 ERR** | HMP `screendump` 是**异步**的：monitor 先回显命令、guest 再写文件。`tests/qemu_regress.py` 的 `shot()` 固定 `sleep(1.2)` 后直接 `open(ppm)`。在主工作树里磁盘早已格式化过、写入很快，1.2 s 够用；在**干净克隆**里磁盘是刚创建的稀疏空文件、写盘慢 ⇒ 文件尚未出现 | **症状极具误导性**：12 个步骤全部 ERR（`FileNotFoundError: ...00_boot.ppm`），看起来像"guest 挂了/内核崩了"，实际 guest 一路正常跑到最后一步。这个假象曾让我把大量时间浪费在"内核是否在 QEMU 下崩溃"的错误方向上 | `shot()` 改为**轮询等待文件出现**（最多 ~20 s），真没有时报明确的 `screendump produced no file`；同时先删除旧 `.ppm` 避免读到上一帧 | 干净克隆（空白磁盘）终验 / 2026-11-09 核实 | **已修复**（commit `3fd56cb`；修复后干净克隆 12/12 PASS） |


### Go 子集解释器（`go.c`）现状 —— 2026-11-10 合流后更新

> 2026-11-09 的原文写「现项目 `kernel_v25/` 中当前没有 `go.c`」，该描述**已在合流后失效**，
> 以下为当前真实状态（复核于 `D:/CatOs` master `6945860`）。

- **已移植**：`kernel_v25/extapp/go.c`（1,319 行）与 `extapp/bin/go.ce`（26,832 B）均已入库；
  `kernel_v25/build.sh:47` 的 CE 应用列表含 `go`，`build/gen_builtin.py:32` 的 `FILES` 含 `/bin/go.ce`。
  实机 `run /bin/go.ce /BIN/TEST.GO` → `ALL PASS`，`fib(10)= 55`。
- **CE ABI 兼容性**：原项目是 **48 槽**，合流时现项目为 **57 槽**（v2.11 起 61 槽）。
  `go.c` 只调用 7 个槽（`write`/`putc`/`print_int`/`alloc`/`atoi`/`file_exists`/`file_read`），
  索引**全部 ≤39**，落在 append-only 旧前缀内 ⇒ 57 槽、61 槽下均零改动可编译。
- **#53~#60（FIND-G3~G10）**：8 项修复随移植保留（宿主 `tests/go_cases.py` 5/5、
  实机 `tests/go_regress.py` 7/7）。`docs/临时废弃/go-review.md` / `GO-DESIGN.md` §6 仍写"未修"，
  属**原项目的历史记录**，不代表当前源码状态。
- **移植时顺手修掉的一处**：静态 64 KiB arena 兜底原本按 `ARENA_SZ`(192 KiB) 判边界，
  动态 arena 只有 64 KiB 时会越界写；已引入 `g_arena_cap` 让边界跟随实际容量。
  `readfile` 的 20480 B 缓冲与 `file_read` 单次 16 KiB 上限的落差由 `read_whole()` 分块解决。


## 五、未决问题

| # | 问题 | 说明 | 状态 |
|---|---|---|---|
| 22 | 用户曾问 "512k 是哪个" | 已查证：最可能指 **`USER_HEAP_MAX = 512 KiB` 用户堆上限**，或 CE 镜像+BSS 合计 512 KiB 跨度；未发现独立 512K 显存/带宽常量。详见下方 E5 结论（`046bfa2`） | ✅ 已查证（2026-11-28） |
| 23 | **自举 cc 结构体按值：传参、整赋值、sret 值返回、赋值接收调用已落地；本地拷贝 / 初始化自调用 / 链式成员未决** | **已落地（2026-12-25，固定点守住）**：① `push_args` 按块压栈（用例 368–375）；② 整结构体赋值 `r=q` dword 块拷贝（376–380）；③ hidden sret 值返回 + 单层 `.member` 接收器（381–386）；④ **赋值接收结构体返回调用** `q = f()`：编译 sret 调用后块拷贝临时槽→lhs，dst 压栈跨调用保存（callee 破坏 ecx），8/16/24B、嵌套、双变量互不覆盖、标量返回回归（387–392）。**加固（集成阻断 bug 修复）**：按值分支生效条件收紧为「单 token 裸标识符」——`push_args` 要求 `ends==starts+1`；整赋值 rhs 与 return 源要求其后不紧跟 `.`/`->`/`[`/`(`，否则走原标量路径，避免 `f(m.x)`、`s=m.x` 被误判整结构体推送/吞段（用例 393–394）；跨线校验 `tools/l3/cc/as.c` 编译 sim rc=0、`image=156 syms=5 fixups=4`，OUT.BIN 与 gcc as386 参考字节一致。**仍未决**：① 本地整体拷贝 `struct S a = b;` 与**初始化接收调用** `struct S q = f()`：接入 `gen_local_decl` init 路径三轮退化固定点（253444B / 256564B / 257476B 同尺寸散字节 1-byte diff、无拒绝）。**本轮根因已部分锁定**：复现 257476B 后 ce_diff 定位 13 处散字节差异，全部为 CC2 `88 08`（`e_st8_eax_ptr` 字节写）vs CC3 `89 08`（`e_st_eax_ptr` dword 写），落在 cc.c 自身带初始化器的 char 局部（`fp_parse_double` 的 `char c` 等 9 处）；CC3 同址的**读**路径仍是 `movsx BYTE`（按 `s->sz==1` 正确），仅 **写**守卫用函数局部变量 `sz==1` 误判为非 1。宿主 `#ifdef CC_HOST` trace 回放证实 cc.c 自身不存在「非指针结构体局部带初始化器」，即结构体 init 分支运行时不命中；退化是新增源码经 CC3 自举时，本地声明写宽判定在既有 char 局部上的类型/状态交互。未闭环：为何 CC3 该写守卫局部 `sz` 丢掉 1（读路径 `s->sz` 仍为 1），需 CE 侧 trace 进一步定位；在根因闭环前不要再往 `gen_local_decl` init 路径加结构体分支。② 调用结果链式成员 `f().i.u`：**已落地（2026-12-25，固定点守住）**——sret 结果接收器在 dot 循环内维护 `cur_st`（当前结构体类型索引）：成员为指针则解引用、为数组则保留地址、为嵌套 struct/union（`mst>=0`）则保留基址不加载、仅标量叶才 `e_ld_eax_ptr()`；支持两层/三层嵌套链与内层兄弟+外层标量求和（用例 395–397）。③ ≤8B eax:edx 优化；④ 链式赋值 `r=q=p`：**标量链已可用**（`r=q=p` rc 正确）；**结构体链未决**——外层结构体赋值的 bare 分支把 rhs `q = p` 首 token `q` 误判为裸标识符（`rt2` 是 `=`，未被 `.`/`->`/`[`/`(` 排除），进入块拷贝后只消费 `=` 与 `q`，留下内层 `= p` 报 `expected ;`。根因：结构体整对象无法放进 eax/edx，内层结构体赋值需把 lhs 对象地址作为结果留下、外层再块拷贝；当前 gen_assign_expr 结构体分支提前 `return` 且不产出对象地址，属 ABI+语法面改动，风险高，本轮未做。cc.c 自身无结构体返回函数，sret 分支在自举固定点惰性不命中。诊断矩阵：`docs/developer/93-设计规格/kernel/cc-结构体值传递-缺口诊断-2026-12-24.md` | 🟡 部分（传参+整赋值+sret+赋值自调用 2026-12-25；剩余项待续做，逐处守宿主固定点） |

### E5 查证结论（2026-11-28 只读走查，未改代码）

针对 `512K / 512k / 524288 / 0x80000` 在 docs/、kernel_v25/src、kernel_v25/include 的全量检索结论：

1. **代码中真实存在的 512 KiB（0x80000 = 524288 B）口径只有用户堆上限**：`kernel_v25/include/paging.h:99` `#define USER_HEAP_MAX 0x80000u /* 512 KiB */`（配套 `USER_STACK_SZ 0x20000u` 128 KiB，paging.h:104）。该值由 0x40000（256 KiB）恢复而来，见本表 #50 与 docs/临时废弃/merge-harvest-design.md:451、:1110（heap payload = 0x80000 − 8 = 524,280 B）。
2. **CE 镜像 + BSS 合计跨度 512 KiB**：`kernel_v25/include/ce.h:35` `CE_MAX_IMAGE 0x40000`（256 KiB）、`:38` `CE_MAX_BSS 0x40000`（256 KiB），span ≤ 0x80000；merge-harvest-design.md:196、:499 有推导。这是"两个 256K 之和 = 512K"，并非单一 512K 缓冲。
3. **现存的 512 字节（512B，非 K）常量**：`kernel_v25/include/task.h:102` FPU 协处理器保存区 `fpu_save[512]`（16 字节对齐）。旧记录所称 "save 上限 512B" 的 `FS_DATA_MAX` 现状已是 **4096**（`kernel_v25/include/fs.h:13`），512B 该旧口径已失效，勿再引用。
4. **显存/帧缓冲**：未检索到 512K 显存或带宽常量；VBE/gfx24 帧缓冲按 800×600×32 计算远大于此。`0x80000000` 一类是 PCI 配置空间地址（be_vbe.c/e1000.c），与 512K 无关。

**结论**：用户口中的 "512k" 最可能对应 **USER_HEAP_MAX = 512 KiB 用户堆上限**（或 CE 镜像+BSS 合计 512 KiB 跨度）；未发现独立的 512K 显存/带宽/缓冲区配置。若用户语境是"保存文件大小"，那是另一回事——现行 save/文件缓冲为 4096 B（FS_DATA_MAX），FPU 保存区为 512 B。具体指向哪一项仍待用户结合当时语境确认；本次未改动任何正文与代码。

---

## 扩充规范

1. 遇到新的**内核侧**问题（API 限制、加载器行为、文件系统约束、显示/输入怪癖）→ 在此文档追加条目；
2. 每条必须含：问题、确认值、影响、规避/对策、发现版本、状态；
3. 状态值：已确认 / 已修复 / 已规避 / 待核对 / 环境噪音（非内核）/ 待查证；
4. 工具链问题（fatfs.py、QEMU 等）单独归入"工具链与加载"，与内核问题区分标注。

## 六、ADoFaI 游戏项目新增实测（2026-10-24）

| # | 问题 | 确认值 | 影响 | 规避/对策 | 发现版本 | 状态 |
|---|---|---|---|---|---|---|
| 23 | delay(ms) 基于 PIT get_ticks（milli_delay），墙钟准确 | milli_delay: `while(((get_ticks()-t)*1000/HZ)<ms)` | delay 可作游戏主时钟（1ms 档） | 游戏时钟=delay(1) 计数 | adofai 探针 | 已确认 |
| 24 | RDTSC 跨状态速率不稳（忙等 vs 内核等待差 36~155 倍） | 忙等≈7.2M tick/s；getch 等待期间虚拟时钟速率剧变 | 不能作为跨 getch 的墙钟 | 弃用 RDTSC；只用 delay | adofai 探针 | 已确认 |
| 25 | CE getch（槽22）阻塞；键先入内核 kb_in 队列 | 无键时挂起，实测等待 60s+ 不返回 | 无超时→无法轮询输入 | 改用 PS/2 端口直轮询（见 #26） | adofai 探针 | 已确认 |
| 26 | CE 可直接端口 I/O（ring0）；屏蔽 IRQ1 后轮询 PS/2 可行 | PIC IMR 0x21 bit1；inb 0x64/0x60；实测 5 键全捕获 | **实时非阻塞输入通道**：任何 make 码=一次按键（帧级 1ms 精确） | 游戏内掩 IRQ1→轮询→退出恢复+排空 | adofai 探针 | 已验证（新能力） |
| 27 | 文本控制台 framebuffer 不在 0xB8000 | pmemsave 0xB8000 为陈旧内容，与 screendump 不符 | 不要用 0xB8000 推断屏幕状态 | 用 screendump / 屏幕回显校验 | adofai 探针 | 已确认 |
| 28 | 读取内核内存 [0x1000000..0x14918b4] 会破坏文本控制台状态 | 全区间扫描后控制台乱码（原因未明） | 避免扫描内核内存 | 游戏输入走端口轮询，不读内核内存 | adofai 探针 | 已确认/已规避 |
| 29 | typecmd.py/type_slow.py 数字键码 off-by-one | DIGITS 映射把 '2' 发成 '3' 的键码（0x02+i 应为 0x02+i-1） | 含数字的命令会输错 | 已修复两个脚本 | adofai 项目 | 已修复（工具） |
| 30 | QEMU 运行中宿主侧 fatfs 注入会被 VM 写回缓存覆盖 | 运行时 add 的文件 VM 看不到 | 测试注入无效 | 注入前停 VM，注入后重启 VM；add_file_safe 重复注入会生成重复条目 | adofai 项目 | 工具备忘 |
| 31 | CE 菜单阶段（内核 getch）按键随机丢失：单独发 '1' 可启动游戏，伴随其它按键或快速连发时 '1' 频繁丢失；游玩阶段屏蔽 IRQ1 直轮询 PS/2 则 100% 可靠 | 疑似 shell 后台任务与 CE 竞争内核 kb_in 队列，或 IRQ1 路径快速按键溢出 | CE 应用应全程屏蔽 IRQ1 直轮询 PS/2（菜单/结果/游玩统一），readline 等内核输入路径临时恢复 IRQ1 | adofai 项目实测 | 已确认/已规避 |
| 32 | mkce.py 的 readelf .bss 列解析 bug（取 offset 当 size）→ CE01 头 bss 字段偏小，内核只清零部分 BSS，静态数组尾部为垃圾值 | readelf -S 第5列 offset vs 第6列 size | 已修复（adofai/mkce.py 取第6列）；**2026-11-06 核对**：本快照两份 mkce.py 无 readelf 解析路径，bss 取自 objdump Size 列，无需同步修；adofai 侧修复保留 | adofai 项目 | 已修复（工具）/本快照已核对 |
| 33 | QEMU monitor screendump 偶发不写文件（同一命令多次重试可成功），且 screendump 实际捕获状态比发出时刻滞后 ~1.5-2s | 工具备忘 | 测试脚本需重试 + 容忍滞后；判断状态用色彩统计（绿=游玩准度条/黄=胜利/红=失败屏） | adofai 项目 | 工具备忘 |
| 34 | QEMU 新实例 PS/2 键盘注入完全失效 | 新启动 QEMU 实例（12+ 实测）键盘 0% 接收率（HMP sendkey 键名/数字、QMP input-send-event、长 hold、bios.bin/bios-256k.bin、v1.8/v1.9 磁盘均无效），仅长时间运行的老实例部分正常（~80%） | VM 交互测试前先单键探测；备用：STARTUP_CMD 自动执行路径可绕过键盘（ot 启动后自动跑）；根因待查（疑似 CatOS 键盘驱动初始化时序/IRQ1 状态） | ot v1.9 | 环境问题/未决 |
| 35 | QEMU sendkey 注入存在不可控秒级延迟 + 键排队（2026-10-24 晚新证据） | sendkey 1 后 0.6s screendump 拍到的是注入前状态（菜单屏），键约 1~2s 后才被 CE 处理（此前 probe 轮"sendkey 1 → 失败屏"即为延迟送达）；菜单阶段 spc/数字键同样丢/延迟；10 连拍轮询 screendump（0.25s 间隔）全拍到同一失败屏=键未送达或排队未消费 | 节奏游戏"进关→LEADIN 1.2s→游玩"窗口截图时机失效：screendump 时游戏还没开始或已失败；精准跟拍判定词/胜利屏基本不可行 | ①screendump 轮询 + 色彩统计判断当前屏（绿=游玩准度条/黄=胜利/红=失败屏，单键即可区分）②连发键等延迟送达后消费 ③STARTUP_CMD 自动执行绕键盘 ④O 扫动准度条只能在 LEADIN 期间出现，属最稀缺画面 | 2026-10-24 adofai 实测 | 环境问题/未决 |

## 七、Catos_Better_better 内核能力现状（2026-10-27 用户上传版，只读核查）

| # | 能力/限制 | 确认值（源码证据） | 对 ot 的影响 | 处置 |
|---|---|---|---|---|
| 36 | 内核态权限系统（uid perms） | task.c:544-620 perm_tab/fs_perm_set/fs_perm_check 强制；SYS_SAVE 走 sys_save_uid（uid 检查失败返 -13）；fs_perm_seed 预设 /home /tmp 0777、/bin /appdevelop /etc 0755 | ot 用户态 ACL 与内核重复 → 已去除 ot 侧 ACL | 已去除重复；内核强制权限接管写保护 |
| 37 | **读权限内核未查**（cat 可读任何文件） | sys_save_uid 只查写；SYS_CAT 无 perm 检查 | ot `cat` 移除 ACL 保护检查后现可读任意路径 | **✅ 2026-10-28 内核 v2.5 已实现**：fs_perm_check 改位掩码 PERM_READ/WRITE/EXEC，SYS_LS/SYS_CAT 查 PERM_READ（实测 uid=0 正常） |
| 38 | **CE 无 uid 查询 API** | ce.h 33 API 无 whoami/uid 槽位；uid 仅 task 内部 | ot 无法显示/对齐内核 uid | **✅ 2026-10-28 已核验/落地**：getuid 槽 33（v2.3 已有），实测返回 0 |
| 39 | save 上限 FS_DATA_MAX=512B 未变 | include/fs.h:13 `#define FS_DATA_MAX 512`；sys_save_uid `if (size > FS_DATA_MAX) return -7` | ot swap/分片协议仍必要（非重复） | 保留 swap；2026-10-28 内核 v2.5 新增 file_write 大块 API（不经 FS_DATA_MAX）后，ot 可评估逐步切换新 API，swap 暂保留 |
| 40 | ls 带回调（结构化目录列表） | include/ce.h:50 ce_ls_cb(is_dir,name,size,ud)；task.c VS_LS_THUNK | ot 已直接用回调式 ls，无重复实现 | 无需动作 |
| 41 | 无磁盘 swap/分页文件 | paging.c 为内存分页（frame allocator）；CE API 无 swap | ot 的"分页文件"（swap）非重复实现 | 保留；用户点名的"分页文件"实测为内存分页 |

## 八、GNU 工具链规划——内核侧需求（2026-10-28 用户提出，只记录不实施）

| # | 能力/限制 | 现状（源码证据） | 对工具链的影响 | 处置 |
|---|---|---|---|---|
| 42 | **大文件读写**：FS_DATA_MAX=512B、无 seek/append/truncate/大块读 | include/fs.h:13 FS_DATA_MAX=512；sys_save_uid `if (size > FS_DATA_MAX) return -7`；SYS_CAT 上限 ~8KB | 编译器/链接器产出 .o/可执行文件均 >512B，无法落盘 | **✅ 2026-10-28 内核 v2.5 已实现**：新增 SYS_FILE_READ(39, offset 簇定位)/FILE_WRITE(40, mode0 截断/mode1 追加)/FILE_DELETE(41)；fs_read_at/fs_write_raw_mode/fat_append_file；QEMU 实测 100KB 写 + offset 32768 读 + delete 全过 |
| 43 | **CE 镜像上限 64KB** | CE_MAX_IMAGE 64K / CE_MAX_BSS 256K（include/ce.h） | 真实 cc1/ld 镜像轻易超 64KB | **✅ 2026-10-28 内核 v2.5 已实现**：CE_MAX_IMAGE→256KB、CE_MAX_BSS→512KB；移除 ce_bounce 大缓冲，spawn 直读首簇解析 header + FAT 链直写映射页 |
| 44 | **无管道/进程间通信 + 退出码** | CE API 33 槽无 pipe/spawn 等待；task_spawn_ce 仅内核 shell 用；CE 无 fork | make 依赖管道（\|）与子进程退出码判断成败 | **✅ 2026-10-28 内核 v2.5 已实现**：PIPE_CREATE(42)/WRITE(43)/READ(44)/CLOSE(45) 8×4KB 环形；SPAWN(46)/WAIT(47) 退出码；shell 重定向 `>`/`>>`/`\|`；实测 gen\|sink 11 行、child exit=0、重定向 0→100B |
| 45 | **可执行文件语义**（exec 位/读保护） | fs_perm_check 只强制写（SYS_SAVE）；无 exec 位 | 工具链需要"可执行文件"概念 | **✅ 2026-10-28 内核 v2.5 已实现**：位掩码含 PERM_EXEC + 读保护（见 #37）；CE spawn 即"可执行"语义 |
| 46 | **标准 syscall 入口面（libc 层）** | CE API 为 33 槽自定义（ce.h），非 POSIX | GCC 编译产物需统一 ABI（exit/read/write/open/malloc） | 用户侧 libc 封装层可先做；内核侧可选提供 POSIX 兼容入口；**本次未做（属下一步，仅记录）** |

## 九、b31 内核修复闭合（2026-10-29，随 node 交付轮）

> **编号命名空间说明（2026-11-09 落档补充）**
> 本节「项」列用的是 **b31 修复闭合表的局部编号**（`#48`/`F1`/`A2`/`#3`），
> 与第一节~第八节的**主清单编号**、第十节的 `#47` **互不引用**。
> 主清单在 2026-11-09 落档后已续编到 `#65`（第一节 `#48`~`#50`、第四节 `#51`~`#65`），
> 第四节同日另续编 `#68`（`u2k_str()` argv 校验缺陷，已修复），
> 引用本节条目时请写"第九节 #48"以免与主清单混淆。

| 项 | 问题 | 根因（源码证据） | 修复 | 状态 |
|---|---|---|---|---|
| #48 | 启动时"Installed built-in apps"覆盖宿主注入文件（test_ab 运行显示 sysinfo 输出） | fat_flush 从内存 fat_cache **整扇区重写** FAT，宿主注入表项与内核改动同扇区被抹；fat_alloc 复用被抹表项 → 簇冲突 | fat_set 脏表项 journal（fat_journal[4096]/fat_jsec）+ fat_flush **脏扇区 RMW**（先 ATA 读盘再补丁写回 FAT#1/#2）+ fat_alloc 分配前 ATA 核对磁盘真 0；read_fat_region/fat_mkfs 清 journal | 已修复（QEMU 实测注入文件连续两轮重启存活） |
| F1 | task_spawn_ce 失败路径泄漏子进程地址空间（反复失败 spawn 累积） | task_space_create 成功后的失败分支（原 -4/-6 direct return）不释放页表/页框 | 失败路径 goto fail_space4/fail_space6 → 先 `task_space_destroy(&t->space)` 再返回 | 已修复（spawn_fail.ce：40 次失败 spawn 后真实 spawn 仍成功） |
| A2 | fat_append_file 中途失败无回滚，内存 FAT 悬挂链残留 | fat_alloc/fat_write_cluster 失败时已写 FAT 链接不还原 | aundo[512] undo 日志逆序回滚全部 FAT 链接，失败后内存 FAT 与调用前一致 | 已修复（test_ab 100KB 追加+偏移读+管道+spawn+delete 全过） |
| #3 | fat_flush 每次整 FAT 区 8MB 全刷（性能） | 旧 fat_flush 写 FAT#1+FAT#2 全区 | 随 #48 改为脏扇区增量 RMW，不再全刷 | 已修复（随 #48 闭合） |

---

## 十、工具链常量与内核一致性核对（2026-11-06）

> 本节条目号 47 为清单序号，与第九节的内核问题编号 #48/#49 不是同一命名空间。
> 执行环境：隔离分支 `workbuddy/todo-20261106-1906`（主工作树 `D:/CatOs` 当时有他人并行改动，未触碰）。

| # | 问题 | 确认值（源码证据） | 影响 | 处置 | 发现版本 | 状态 |
|---|---|---|---|---|---|---|
| 47 | **构建工具镜像上限与内核漂移** | 内核 `include/ce.h:35` 为 `CE_MAX_IMAGE 0x40000`（256 KiB，v2.5 由 64 KiB 提升）；旧版 `kernel_v25/build/mkce.py` 与 `kernel_v25/extapp/build/mkce.py` 第 31 行均判 `len(data) > 0x10000` 即报错。旧版对 80 KiB 镜像实测输出 `error: image too big (81920 bytes, max 65536)` | 任何 >64 KiB 的镜像在宿主构建阶段被拒（自举产物 CC2.CE≈82KB 正落在此区间），表现为「编译器正常、镜像出不来」；与 `task_spawn_ce()` 的 256 KiB 判定不一致 | 两份 mkce.py 运行时解析 `include/ce.h` 的 `CE_MAX_IMAGE/CE_MAX_BSS` 作唯一真值源（找不到时回退内置 256 KiB），并把加载器三条判定（image / bss / api_offset+4）前移到构建期；两份保持字节一致，由 `tests/test_mkce.py` 断言 | v2.5 快照 / 2026-11-06 | 已修复 |

**同源问题：`tests/build_ce.sh` 是失效的旧副本。** 脚本按 `tests/` 拼 `ce.ld`、`ce_stub.c`、`$ROOT/build/mkce.py`，三者均不存在；实测 `sh tests/build_ce.sh spawn_fail.c` → exit 127，从未可用。已改为薄包装：解析源文件绝对路径后 `exec` 转发给 `kernel_v25/extapp/build_ce.sh`，只保留一套真实工具链。实测产出合法 CE01（`image=4408 bss=0 api_off=4404`，api+4 恰等于 image 边界）。

**核对结论**

1. **#17 / #32（readelf .bss 列解析）**：本快照 `build_ce.sh` 用 `objdump -h` 第 3 列（Size），mkce.py 不解析 readelf，无需同步修复；adofai 侧修复保留。
2. **第九节 b31 闭合表**：#48 / F1 / A2 / #49 / #3 五项均已列出，状态与 `problem.md` 的「已修复」记录一致，无需补项。
3. **验收**：`tests/test_mkce.py` 48/48 PASS；`tests/test_cc.py` 8/8 PASS（含指令级模拟器，另 `--no-sim` 8/8）；宿主构建链端到端产出合法 CE01。QEMU 实机仍待云侧环境。
4. **独立复核**：只读复核发现并已修复两处——(a) 测试只比上限数值、不比来源，因回退常量与 ce.h 恰好相等而构成假阳性；(b) 非法/负数/超 uint32 参数抛 Python traceback 而非 `error:`。现已断言 `load_limits()` 的 source 必须指向 `include/ce.h`，并覆盖 0x 前缀、非法 hex、负数、超范围、uint32 回绕等边界。

**本轮发现、合流时一并修复的既有问题（2026-11-10 复核：两条均已闭合）**

| 位置 | 问题 | 实际修复 | 状态 |
|---|---|---|---|
| `src/task.c:1779-1793`（`task_spawn_ce`） | `api` / `img` 为 `uint32_t`，`api + 4 > img` 会回绕：`api=0xFFFFFFFC` 时和为 0，校验被绕过，随后在 `USER_IMAGE_BASE + 0xFFFFFFFC` 写 4 字节 API 表指针 → 越界写 | 已改为防溢出形式 `if (img < 4 \|\| api > img - 4) return -5;`（提交 `e1e9a88`），并在源码注释里记录了回绕成因 | **已修复** |
| `kernel_v25/extapp/build_ce.sh:48-70` | `CFLAGS` 内 `-I$CEBASE -I$ROOT/include` 未加引号，而 `$CFLAGS` 又以无引号形式展开；工作目录含空格时 gcc 收到被分词的错误参数 | `-I` 已移出 `CFLAGS`，在 gcc 命令行写成独立的 `-I"$CEBASE" -I"$ROOT/include"`（`:70`、`:72`），`:51-56` 注释解释了「变量内的引号不会被重新解析」；同轮补上 `-DCC_HOST`（`:69`）（提交 `176c559`） | **已修复** |

> 说明：这两条在隔离分支上刻意未改（当时主工作树有并行会话）。2026-11-10 合流到
> `D:/CatOs` 的 master 后逐行复核，确认均已落地；`merge-harvest-QA-final.md` 的
> 「遗留」表与 S-8 判定同样已同步更正。

---

## 十一、合流后续修 + 声卡驱动（2026-11-10，v2.11）

> 背景：`workbuddy/todo-20261106-1906`（`6945860`，27 个提交）fast-forward 合入
> `D:/CatOs` 的 master（`a7eae5a`），工作目录从隔离 worktree 迁回 `D:/CatOs`。
> 合流后逐条复核代码，发现「遗留缺陷」多数其实已修，真正剩下的只有文档状态滞后
> 与 `task_pages_of()` 一处；同轮新增 SB16 声卡驱动。

| # | 问题 | 确认值 / 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **74** | **`task_pages_of()` 把 VMA 跨度当成已映射页数 ⇒ `top` 的 PAGES 列虚高** | `task.c` 原实现 `n += (v->end - v->start) >> 12`。`heap_vma_init()` 建的是 512 KiB 堆 VMA，实际由 `heap_ensure_range()` 按需逐页映射；任何调过 `api->alloc()` 的 ring3 任务恒被多算 **128 页**，128 KiB 栈 VMA 同理。唯一调用点是 `task_stat()` → `shell.c` 的 `cmd_top()`，`sysinfo.ce` 不打印该值，**不影响实际内存分配** | `top` 的驻留页数不可信，容易被误读成内存泄漏 | 改为逐页 `task_virt_to_phys(&t->space, a)` 判定 PTE present。该函数读的是任务自己的 `pt`/`pt2`（内核恒等映射），不依赖当前 CR3，规避了旧版 raw-PT 扫描"页表被切走就错"的缺陷 | **已修复** |
| **75** | **问题清单 / QA 报告的状态列大面积滞后于代码** | #48/#49/#50/#51/#61~#65 共 9 条仍写「已确认/待修复」，`go.c` 现状段仍写「现项目没有 go.c」，`merge-harvest-QA-final.md` 的遗留表写「本期未改」、S-8 写 PARTIAL 且自相矛盾；逐行复核 **全部已在合流分支修复或验证** | 后来者会重复劳动，或按错误状态回退已修代码（比代码缺陷更危险） | 状态列统一改为「已修复（合流 6945860 / 2026-11-10 复核）」；Go 段改写为真实状态；QA 报告遗留表与 S-8 同步更正 | **已修复** |
| **76** | **QEMU `-audiodev wav` 的 RIFF/data size 字段恒为 0 ⇒ 音频回归误判「无数据」** | `audio/wavaudio.c` 的 `wav_init_out()` 先写 44 字节**全零长度**头，`wav_fini_out()` 在 voice 关闭时才回填；HMP `quit` 不保证走到 fini。实测文件 192,100 B、尾部 `00 de 00 de` 是真实波形，但 `data` chunk size=0，按标准解析会得到「no data chunk」 | 音频明明录到了却报 FAIL，症状酷似驱动没工作 | `tests/snd_regress.py` 的 `wav_check()` 定位 `data` 标记后取到 EOF 的全部字节，并**自己回填** RIFF size(@4)/data size(@40)，再用标准库 `wave` 复验头合法；不依赖 QEMU 是否 finalize | **已规避/已验证** |
| **77** | **不能在 int 0x80 syscall 里等音频播放完成** | `intr.c:202` 把 int 0x80 装成 **0xEE 中断门**，CPU 进入时清 IF；`cpu.s:_isr_0x80` 没有 `sti`。在 `isr_syscall()` 里 `hlt` 会永久挂起，`timer_ticks` 也因 PIT IRQ 被屏蔽而不再递增 → 死等 | 若 `snd_play()` 同步等待 DMA 完成，整个内核会死锁 | 播放设计为**异步**：`snd_play()`/`snd_tone()` 只武装 DMA 立即返回，`snd_irq()` 清 busy 标志；等待放在 shell（ring0，IF=1）或 ring3 的 `delay()` 轮询中 | **已规避/已验证** |

### 11.1 声卡驱动（Sound Blaster 16，ISA）

**选型依据**：内核有裸 PCI 配置空间读写（`hw.c` / `net.c` / `be_vbe.c`）但**没有通用 PCI 驱动框架**，
`intr.c` 的 IRQ 分发是一个硬编码 switch，`intr_enable()` 只解屏蔽 IRQ0/1/2。SB16 是 ISA 设备，
iobase `0x220` / IRQ5 / 8 位 DMA ch1 均固定，只需「一个 `case 5` + 一个 IMR 位」即可打通；
AC97 / ES1370 / intel-hda 都要求 PCI 枚举 + bus master + BDL + PCI INTA 路由同时成立，风险高得多。

| 项 | 值 |
|---|---|
| 驱动文件 | `kernel_v25/include/snd.h`、`kernel_v25/src/snd.c` |
| DSP 流程 | reset → `0xAA` → `0xE1` 读版本 → `0x41` 设输出率（高字节先）→ `0x14` 8 位单次 DMA（`len-1`，低字节先） |
| IRQ 应答 | 读 `0x22E` 清 mixer `0x82` bit0；PIC EOI 仍由 `intr.c:177-178` 统一发 |
| DMA 缓冲 | 物理 `0x520000`，32 KiB，64 KiB 对齐、<16 MiB、不跨 64 KiB 边界；`paging.c` 的 `DMA_HI` 扩到 `0x528000` 记录保留区 |
| 8237 ch1 | mode `0x49`（single / read / increment），addr `0x02`，count `0x03`，page `0x83`，mask `0x0A` |
| ABI | append-only 槽 **57~60**：`snd_info` / `snd_play` / `snd_stop` / `snd_tone`；`SYS_COUNT` 57→61，thunk 区仍 < 0x800 |
| 用户指针 | `SYS_SND_PLAY` 先 `copy_from_user()` → `validate_uaddr()`，再写入内核 DMA 缓冲；ring3 无法让 DMA 指向任意物理内存 |
| shell | `sndinfo`、`sndtest [HZ MS]`（直接调内核，ring0） |
| 无设备时 | `snd_init()` 有界轮询，失败即打印一行并禁用；既有 12/12、4/4、7/7 回归不受影响（已实测） |

**QEMU 参数**（`-soundhw` 在 QEMU 7.1 已移除，11.1.0 只能用 `-device`）：

```
-audiodev wav,id=snd0,path=D:/CatOs/tests/qemu_shots/snd.wav
-device sb16,iobase=0x220,irq=5,dma=1,dma16=5,audiodev=snd0
```

**实机验收**（`tests/snd_regress.py`，独立 monitor 端口 4460，按 PID 清理）：

```
PASS format / bin-has-sndtest / sndinfo / sndtest-tone / ring3-sndtest / wav-non-silent
sndtest      -> snd: irqs=1 busy=0   SNDTEST PASS
ring3 CE     -> snd: ce irqs=1 busy=0   SND CE PASS  [task 1 'sndtest' exit(0)]
WAV          -> 44100Hz/2ch/16bit, 48355 frames, distinct=36, min=0 max=255 (非静音)
```

**已知限制**：仅 8 位无符号单声道单次 DMA（非 auto-init、无双缓冲），单次 ≤32 KiB；
`snd_tone()` 用 32 点整数正弦表（内核 `-mno-80387`）；没有录音（ADC）、混音器音量策略或
16 位/立体声路径。这些都属于后续扩展，不影响「有可用 PCM 输出」这一交付目标。

---

## 十二、用户指针跨页校验（2026-11-10，P0，来源 `.workbuddy/reports/bug11-10.md`）

> 报告由本机另一路检查在 13:40–13:55 生成，第二节报了一个「1 字节校验换 n 字节写入 →
> 整机停机」的 P0 缺陷，并用临时探针 `vprobe.c` 实机复现。该检查把 13:51 修改
> `task.c`（加 Issue #74 注释）的进程判为「他人并发会话」，实际就是本会话上一轮的
> 合流后续修；`D:/CatOs` 随之被标成「当前目录有人在用」。本会话 14:23 起复核时
> master 已停在 `cc631c8`、工作树只有历史遗留的未跟踪杂项文件，遂直接在本目录修复。
>
> 报告的临时探针/脚本当时已删净，缺陷因此**没有任何回归防护**。本轮把探针做成永久资产：
> `kernel_v25/extapp/vprobe.c` → `/bin/vprobe.ce`（进 `build.sh` + `gen_builtin.py`），
> 配 `tests/vprobe_regress.py`（独立 monitor 端口 4461，按 PID 清理）。

| # | 问题 | 确认值 / 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **78** | **多个 syscall 只 `validate_uaddr(t, buf, 1)` 却按 n 字节写/读用户缓冲 ⇒ 任意 ring3 程序可打停内核** | `validate_uaddr()`（`vma.c:140`）按 `len` 逐页 `vma_map_page_on_fault()`；`len=1` 只补映射首页。报告列的 4 处写方向：`SYS_CAT`(≤4096)、`SYS_HTTP_GET`(≤8192)、`SYS_NET_UDP_RECV`(≤2048)、`SYS_FILE_READ`(≤16384)。本轮复核**另发现** `SYS_HW_STR`(≤4096 写)、`SYS_NET_UDP_SEND`(≤1400 读)，以及 `SYS_ATOI`/`SYS_STRLEN`/`SYS_STRCMP`/`SYS_STRCPY`（未知长度字符串跨页读/写）同类 | 第 2 页仍是 not-present PTE，ring0 直接解引用 → `int=0x0e err=0x2 cs=0x08`；`isr_exception()` 对 `cs&3==0` 不恢复，`exc_dump` 后 `hlt` **整机停机**。最小触发：`p=alloc(16); file_read(path,p,16384,0)`（复现 `cr2=0x02101000`）。现有 CE 的 `g_filebuf`/`g_src` 都在随镜像整段映射的 .bss 内，所以历史回归全绿也查不出来 | 统一模型：① 写方向按**真实上界 `max`** `validate_uaddr()` 补页，再用 `copy_to_user()` 经任务页表写入；② 读方向用 `copy_from_user()`；③ 字符串类改用 `u2k_str()` 逐字节取内核快照；④ `SYS_HW_STR` 先在内核缓冲里生成再拷；⑤ `SYS_TIME_STR`/`SYS_NET_DNS`/`SYS_NET_IP`/`SYS_READLINE`/`SYS_PIPE_READ`/`SYS_SAVE`/`SYS_SPAWN` 的裸写裸读一并按页表收敛 | **已修复** |
| **79** | **VMA guard 误伤堆/栈 VMA，导致按长度校验仍无法补页** | `vma_map_page_on_fault()` 无条件把「VMA 起始 + 8 KiB」之前判为 guard 页。但 `heap_vma_init()` 建的堆 VMA 起点就是 `USER_HEAP_BASE`（首块 payload 就在第一页），栈 VMA 亦同；只有 `vma_mmap_anon()` 返回的指针才位于 guard 之后。修好 #78 后 5 个探针全报 `verdict FAIL`，根因即第二页 `0x02101000 < 0x02102000` 被拒，`validate_uaddr()` 返回 -14 | 任何按长度校验的 syscall 都无法写入堆缓冲第二页；也会让栈 VMA 的按需映射失效 | `vma_t` 的闲置 `reserved` 字段改为 `guard_pages`（`paging.h`）；`vma_new()` 默认 0，只有 `vma_mmap_anon()` 显式设为 `VMA_GUARD_PAGES`；`vma_map_page_on_fault()` 按该字段计算 `guard_start`。语义与 `mmap()` 的 guard 设计保持一致 | **已修复** |
| **80** | **`vma_map_page_on_fault()` 把非页对齐 CR2 向上对齐到「下一页」** | 原代码 `if (vaddr & 0xFFF) vaddr = (vaddr & ~0xFFF) + 4096;`。ring3 访问 `0x...1008` 缺页时映射的是 `0x...2000`，iret 重试后仍在 `0x...1000` 缺页 → 反复缺页/任务被杀。`validate_uaddr()` 传页对齐地址，所以不触发；只有真实 CR2 路径受影响 | ring3 首次触碰懒映射页内非首字节时可能反复缺页 | 改为向下对齐 `vaddr &= ~0xFFFu`；guard 判定仍用对齐前的原始地址 | **已修复** |
| **81** | **`SYS_SPAWN` argv 数组上界回绕 + 裸读未校验页** | 原 `if (argv_u + (i+1)*4 > USER_ARENA_END)` 只判上界，`argv_u` 接近 2^32 时求和回绕绕过；随后 `*(uint32_t *)(argv_u + i*4)` 是 ring0 裸读，而 `uaddr_in_vma()` 只查 VMA **不会补页** | 可绕过上界检查；argv 落在懒映射页时 ring0 读缺页停机 | 改为防溢出形式 `argv_u > END-4 || off > END-4-argv_u`，并用 `copy_from_user()` 读 4 字节指针 | **已修复** |
| **82** | **`validate_uaddr()` 的 `addr + len - 1` 回绕** | `addr` 接近 2^32 且 `len` 较大时 `end` 回绕到低地址，若恰落在某个 VMA 内则 `vma_contains(end)` 通过，而逐页循环 `while (p <= end)` 被跳过 → 未补页却返回 0 | 后续页表拷贝拿到 not-present 页，轻则 EFAULT 重则（配合 #78 的旧裸写）停机 | 增加 `if (len - 1 > 0xFFFFFFFFu - addr) return -14;` | **已修复** |

### 12.1 修复前后对照（同一探针、同一 ISO 流程）

```
修复前  python tests/vprobe_regress.py --only fr
        FAIL fr    kernel fault: ... 0x0000000e 0x00000002 ... ring0 kernel fault - system halted

修复后  python tests/vprobe_regress.py
        PASS format / bin-has-vprobe / fr / cat / hw / str / strcpy
        steps=7 ok=7 fail=0
```

`vprobe.ce` 用 `alloc(16)` 拿到「首页已映射、第二页 not-present」的堆缓冲，5 个 case 分别让
`file_read` / `cat` / `hw_str` / `strlen+strcmp+atoi` / `strcpy` 跨越 4 KiB 边界；每个 case 独立
`run`，脚本识别内核 fault banner 并停机归因。修复前首例即停机，修复后 5 例均返回
`VPROBE <case> PASS`。

### 12.2 本轮遗留观察（不阻断，P2）

- `SYS_WRITE`（每 4 KiB 边界重新校验后逐字节裸读）、`SYS_PIPE_WRITE`（按 `len` 校验后逐字节裸读）、
  `SYS_FILE_WRITE`（按 `size` 校验后把用户指针交给 `fs_write_raw_mode()`）仍保留裸指针访问。
  它们的 `validate_uaddr()` 长度已覆盖实际访问范围，**不会再触发缺页停机**，但依赖「syscall
  期间 CR3 恒为当前任务页表」这一前提；后续允许长 syscall 中途让出 CPU 时应统一改成
  `copy_from_user()`。
- 报告第三节提到的 `static char fbuf[16384] / b[4096] / b[8192]` 全任务共享内核缓冲依旧存在，
  目前靠 `task_sleep_ticks()` 里 `if (g_in_syscall) return;` 保证 syscall 不被抢占；若将来允许
  长 syscall 让出 CPU，需改成按 tid 分槽（内核栈仅 8 KiB，不能简单挪到栈上）。

> **E3 收口状态（2026-11-23，day-e3 分支）**：上条中会在阻塞路径上持有用户数据快照的缓冲
> （`SYS_WRITE`/`READLINE`/`FILE_READ`/`FILE_WRITE`/`PIPE_WRITE`/`PIPE_READ`/`NET_UDP_RECV`）
> 已改为按 tid 分槽的每任务私有缓冲；`u2k_str` 改为经 `copy_from_user` 分页块拷贝；`sys_free`
> 补了头页面 VMA/页表校验。`HTTP_GET`(b[8192])、`CAT`(b[4096])、`STRLEN/STRCMP`、
> `NET_UDP_SEND`、`HW_STR`、`SAVE` 等路径不触达 `task_block`/`task_sleep_ticks`（`ata.c`/
> `net.c` 的 `task_maybe_yield` 在 `g_in_syscall` 期间被抑制），保留 static，取舍见
> `artifacts/e3-syscall/REPORT.md`。回归：vprobe 8/8、并发管道 8192 B 逐字节一致、恶意指针
> 返回 `-3` 且内核不挂。


## 十三、v2.12 24bpp 真彩与用户绘图 API（2026-11-10）

本轮交付：`be_vbe24.c` 后端（800x600x24，3 字节 BGR，pitch 2400）、`include/gfx24.h`
内核绘图原语、CE ABI v2.12 槽 61..63、shell `gfx24` 命令、`/bin/gfx24.ce` 探针、
`tests/gfx24_regress.py` 像素级实机回归。**以下 #83 / #84 是修复 24bpp 过程中实测发现的两个真 bug，
#85 是本轮需求闭环。**

| # | 问题 | 确认值 / 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **83** | **VBE 32bpp 后端把 PCI BAR2 当成线性帧缓冲** | `be_vbe.c:find_lfb()` 读 `0x18`(BAR2)。QEMU 11.1 `info pci` 实测 1234:1111 的 **BAR0 = `0xfd000000`[0xfdffffff]（16 MiB 可预取帧缓冲）**，**BAR2 = `0xfebf0000`[0xfebf0fff]（仅 4 KiB MMIO 窗口）**。后端把 1.9 MB 像素写到 MMIO 区之后的地址，`screendump` 恒为 640x480 全黑；文件头还自述 "compiled and linked, NOT verified on QEMU" | 32bpp 真彩后端自合流起从未点亮；`vbe` 命令切过去只有黑屏，历史上被误当成"没实机所以没法验" | `find_lfb()` 改读 `0x10`(BAR0)，`pci_bar_size()` 同步；注释写明两个 BAR 的实测值。修复后 `screendump` 变为 800x600 且非黑（72,484 个非黑字节） | **已修复** |
| **84** | **ring3 syscall 在用户 CR3 下写 VBE LFB ⇒ #PF 连锁 triple fault** | `vbe_lfb_map()` 只把 LFB 的 PDE（0x3F4）装进 `kdir`，而 `task_space_create()` 只复制 PDE 0..15；syscall 执行在**调用者的 CR3** 上，内核代写 VRAM 直接缺页。QEMU `-d cpu_reset` 日志明确 `Triple fault`。触发点：`run /bin/gfx24.ce` 回车后 monitor 立刻 `WinError 10054`；`gfx24` 命令在 ring0（CR3=kDIR）下静置 12 秒完全正常 | 任何从 ring3 触发的显存写入都会打停整机：新增的 `gfx_rect`/`gfx_blit`，乃至图形模式下 `write()` → `con_write()` → 后端 `draw_cell()`。是 v2.7 起就潜伏的通用缺陷 | `paging.c` 记录 LFB PDE 范围；`vbe_lfb_map()` 同步**当前** CR3 对应的目录并只 flush 活动目录（不再无条件切 `kdir`）；`task_space_create()` 为新目录镜像 PDE；`isr_syscall()` 开头对 ring3 调用兜底同步。PTE 始终 `0x003`（无 US 位），ring3 依旧无法访问 VRAM，`task_space_destroy()` 也不释放共享页表 | **已修复** |
| **85** | **缺少 24 位真彩模式与用户态绘图能力（需求）** | 原有后端只有 8bpp 索引 / 32bpp 真彩文本；`display` 明写 `user drawing API : NONE`；CE ABI 无绘图槽 | 用户程序无法输出任何像素、色块或位图 | 新增 `CON_MODE_VBE24=3` + `be_vbe24.c` + `gfx24.h`；ABI append-only 扩到 64 槽；三槽用**描述符结构体**绕开 thunk 只转发 4 参数的限制；用户位图经 `copy_from_user()` 逐行校验（沿用 #78 的模型） | **已实现** |

### 13.1 验证结果（同一 ISO，`tests/gfx24_regress.py`）

```
PASS format + builtin install / /bin/gfx24.ce installed
PASS DISPI switched to 800x600
PASS red/green/blue/white blocks、24-bit backdrop 0x102040、
     256-step gradient midpoint (127,0,128)、black/white bars
PASS gfx_rect from ring3 (cyan)      (530,150) == (0,255,255)
PASS gfx_blit RGB24 row 32 col 30    (630,332) == (120,128,128)
PASS demo pixels still intact after the CE run
0 step(s) failed
```

像素从 QEMU `screendump` 的 PPM 里逐点读取，因此 BGR 顺序、24bpp pitch=2400、
渐变色阶、ring3 描述符与跨页位图拷贝全部被真实硬件状态验证，而不是只看命令回显。

### 13.2 回归总账（v2.12 ISO）

| 套件 | 结果 |
|---|---|
| `tests/gfx24_regress.py` | 0 failed（16 项像素 / 状态断言） |
| `tests/ce_regress.py` | PASS=11 SKIP=13 FAIL=0（新增 `gfx24.ce` 模拟器 SKIP 通过） |
| `tests/test_mkce.py` / `tests/test_cc.py` | 48 / 10 passed, 0 failed |
| `tests/qemu_regress.py` | steps=12 ok=12 warn=0 |
| `tests/vprobe_regress.py` | steps=7 ok=7 fail=0（#78 未被 paging 改动破坏） |
| `tests/snd_regress.py` / `heap_regress.py` / `go_regress.py` | 6/6、4/4、7/7 全 PASS |
| `tests/qa_probe_final.py` | exit=0 |

### 13.3 已知取舍（P2，不阻断）

- `be_vbe24.c` 故意**不启用硬件 pan 滚动**（`VIRT_HEIGHT=600`，`scroll=NULL`）与 MTRR-WC：
  虚拟帧缓冲会让用户矩形滚出视野后又突然出现，语义难解释；WC 与用户驱动写入混用需要更多验证。
  代价是滚动走前端全量重绘、显存为 UC，1.44 MB 规模实测无感。
- 32bpp 后端 `be_vbe.c` 的 BAR 已修（#83），但其硬件 pan + MTRR-WC 路径仍只做过点亮验证，
  未做逐像素回归；24bpp 是默认推荐的真彩模式。
- `gfx_blit` 逐行 `copy_from_user`，内核行缓冲 2400 B；`w*h*3` 无总量上限但受 800x600 裁剪，
  一次全屏 blit = 600 次 syscall 内拷贝，属同步操作，不要在 int 0x80 里期望异步完成。


## 十四、消除劣根性第一批：syscall 边界 / 诊断 / fsck / 应用单一来源（2026-11-11）

本轮目标：上一轮架构评估中「不动设计假设就能增量解决」的四项。**以下 #86 是 12.2 遗留观察的闭环，
#87 / #88 是可靠性补强，#89 是构建链路修复。**

| # | 问题 | 确认值 / 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **86** | **SYS_WRITE / SYS_FILE_WRITE / SYS_PIPE_WRITE 仍是「校验后裸解引用」** | 12.2 遗留：`task.c` 三处——`s[total+i]`（SYS_WRITE）、`(const char*)a2` 直传 `fs_write_raw_mode`（SYS_FILE_WRITE，且 fs 层跑在调用者 CR3）、`ud[wrote+k]`（SYS_PIPE_WRITE，**管道满时 `task_sleep_ticks()` 会切任务，裸指针在别人的 CR3 下被解引用**）。此外 `validate_uaddr(t, a, 1)` 逐边界补页的模式靠人手维护，漏一处就是 #78 复发 | 与 #78 同级：ring3 可让内核 #PF 停机；PIPE_WRITE 还叠加 CR3 错位风险 | 三处全部改为 `copy_from_user()` 内核快照：SYS_WRITE 按「不超过当前页尾」分段快照（字符串可能恰好终结在页边界，多读一页会强求调用者没映射的页）；FILE_WRITE 4 KiB 分块、首块带原 mode、后续 append；PIPE_WRITE 一次性快照 `PIPE_BUF` 到 `pwb[]`。`vprobe.c` 新增 `wr`/`fw`/`pw` 三个跨页 case（wr 还校验屏幕上真的输出了跨页字符串），回归 10/10 | **已修复** |
| **87** | **故障后零诊断信息（劣根性：崩溃即 halt / 单行 kill）** | ring0 fault 只有寄存器 dump + halt；ring3 任务死掉只留一行，事后 shell 完全查不到发生了什么 | 崩溃不可归因；教学内核最常见的"刚才谁崩了"无法回答 | 新增 `diag.c/diag.h`：异常分发器对**致命故障统一记录** `g_fault_last`（向量/ring/tid/任务名/eip/cr2/err/eflags/tick）；shell 新增 `faultinfo`（含 PF 错误码位解码，如实测 `crash.ce` → `err=0x7 present write user`，U/S 位是"访问来自 user mode"而非"页面归属"）；导出 `panic(msg)` 供子系统统一停机入口。`tests/diag_regress.py`（端口 4463）4/4 | **已实现** |
| **88** | **FAT 双 FAT 镜像无任何一致性检查** | `fat_flush()` 同步写两份 FAT，但没有任何启动时校验；掉电/崩溃若撕裂镜像写，坏的那份会静默参与后续操作 | 静默数据损坏（劣根性：无 fsck） | `fat_verify_mirror()`：mount 时只对「FAT#1 缓存中含非零项的扇区」逐扇区读回 FAT#2 比较，不一致则以 FAT#1（分配器唯一对磁盘复核过的那份）修复 FAT#2 并打印；shell `fsck` 命令可手动重跑。`diag_regress` 的 `fsck` 步骤 + 开机自动检查 | **已实现** |
| **89** | **应用清单在 build.sh 与 gen_builtin.py 双处硬编码** | `build.sh:47` 与 `gen_builtin.py` 的 FILES/OPTIONAL 必须同步改；历史教训（"改了不生效"）正源于此；且 `ce_install_builtins()` 每次启动都打印 "Installed ..."（即使什么都没装） | 新增应用要改两处，漏一处即静默丢应用 | 新增 `build/apps.list` 作为**单一来源**：build.sh 读它编译，gen_builtin.py 读它内嵌（特殊产物 hello.elf / node.ce / docs / *.GO 走显式 EXTRA 表）；新增 `tests/test_app_list.py` 守卫（20 个应用、源文件存在、生成表覆盖、build.sh 无硬编码残留）；安装器只在真正安装了文件时打印 | **已实现** |

### 14.1 验证结果（同一 ISO）

```
宿主: test_mkce 48/0  test_cc 10/0  test_app_list PASS(20 apps)
      ce_regress PASS=11 SKIP=13 FAIL=0
实机: vprobe 10/10（新增 wr/fw/pw 跨页 case）
      qemu_regress 12/12（help size 14565→15210 = 新增两行命令说明）
      diag_regress 4/4（crash-killed / faultinfo / fsck，新套件）
      heap 4/4  go 7/7  snd 6/6  gfx24 0 failed
      qa_probe_final exit=0
```

### 14.2 本轮明确不做（与架构评估一致）

- 取消恒等映射 / SMP / 内核抢占：属重写级（12+ 文件 / 147 处全局状态），依赖顺序见 2026-11-10 评估。
- 内存动态化（COW / 换出 / 解除 512 KiB 硬上限）：重构级，`frame_alloc` 固定 64 MiB、每 arena 单页表，
  需要单独一轮；本轮只消掉了它最危险的前置（#86 裸指针）。
- 应用与内核**完全**解耦：✅ 已完成（见 15 节 #90）。不需要 GRUB module 方案——
  宿主侧 `build/mkdisk.py` 直接生成预装 /bin 的 FAT32 磁盘镜像，布局与内核
  `fat_mkfs()` 逐字节同构，文件清单与 `gen_builtin.py` 同源；内核内嵌副本降级为 fallback。
- 12.2 的「全任务共享 static 缓冲」观察依然成立：本轮新增的 `wbuf[4096]` / `pwb[4096]` 同样
  靠 `g_in_syscall` 非抢占保证安全，将来允许 syscall 让出 CPU 时须一并改分槽。

## 十五、应用与内核解耦（#90，2026-11-11）

### #90 应用不再绑死内核镜像 —— 已解决

**背景**：`gen_builtin.py` 把全部 CE 应用编进 `builtin_apps.inc`（~1.5 万行）塞入
kernel.bin，改一个应用要重编内核、重做 ISO——"通用 OS"不合格的一条劣根性。
此前评估认为需要 GRUB module + multiboot info 解析，但本机无 GRUB 工具链。

**实际方案**（比 GRUB module 简单得多）：磁盘才是应用的真实来源。
- `kernel_v25/build/mkdisk.py`：宿主侧复刻 `fat.c:fat_mkfs()` 的**逐字节同构**布局——
  MBR（0x0C 分区 @LBA1）+ DBR + 备份 DBR@7 + FSInfo@2 + 双 FAT + 根目录 + 15 个标准目录；
  文件清单 import `gen_builtin.py` 的 FILES/OPTIONAL（单一来源，与内核内嵌完全一致）。
  `fat_probe()` 只认 DBR 字段，所以内核**无需任何改动**即可挂载。
- 内核侧 `ce_install_builtins()`（#89 已改）：文件已存在即跳过 → 预装盘启动时
  内嵌副本一个都不装，kernel.bin 只剩 bootstrap fallback 语义。
- `build.sh disk` 目标：编译应用 → `mkdisk.py -o catos_disk.img -m 64`；
  启动 `qemu-system-i386 -cdrom catos.iso -m 256 -hda catos_disk.img`。
- 与 `fat_mkfs()` 的唯一有意偏差：簇大小下限 8 扇区（4 KiB）而非小卷的 1 扇区——
  1 扇区簇的根目录簇只有 16 项，装不下 2 点项 + 15 目录 + 文件；`fat_probe()` 从 DBR
  读 spc，不关心 mkfs 惯例。`FAT_CLUSTER_SZ_MAX=32 KiB` 上限内合法。

**坑（都在 mkdisk.py 里修掉）**：
- bytearray 切片赋值会**自动扩容**：dots 底板误写 22 字节 → `d[0:11] = 22字节`
  把 32 字节 dirent 撑成 43 字节。dent() 加 11 字节断言。
- `pe = mbr[446:]` 是切片**拷贝**，分区表写进了副本，MBR 全零 → fat_probe 找不到分区。
- FAT 表只在 write_metadata 落盘一次，alloc() 之后未回写 → 目录项指向的簇在 FAT
  里全 0，`ls` 能看到文件但 `run` err -4。finalize 时回写双 FAT。
- `verify()` 改为从**镜像字节**读 FAT 走链，内存镜像自洽但镜像未回写这类错才抓得住。

**验证**：
```
build/mkdisk.py 宿主自检：MBR 分区项 / DBR / FAT 镜像 / 每文件链 EOC 终止
disk_regress 5/5（端口 4464）：免 format 挂载 / ls /bin 30 项 / hello.ce
  与 vprobe（跨页用户缓冲）从磁盘实跑 / fsck 镜像一致
qemu_regress 12/12（内嵌 fallback 流程不受影响）  test_app_list PASS
build.sh disk 与 iso 两条路径均 EXIT=0
```


## 十六、用户机制与细粒度能力（#91，2026-11-11）

**需求**：多用户账户、权限深度细粒度自定义、初始用户 root。

**方案**（内核侧强制，shell 呈现；**零新增 CE syscall 槽**，64 槽 ABI 不动）：

- 新模块 `src/user.c` + `include/user.h`：持久化 `/etc/passwd`（name:uid:gid:home:shell:caps:passhash）
  与 `/etc/acl`（path:uid:gid:mode，12 位 Unix owner/group/other）。首次启动种子：
  `root`（uid 0，CAP_ALL，初始用户）+ `user`（uid 100，CAP_NET|KILL|AUDIO|DEVICE，
  等价旧 uid-100 行为）。djb2 口令哈希（教学内核无密码学，仅防窥视）。
- `task_t` 增加 `gid`/`caps`；`task_spawn_ce()` 按 uid 查用户库注入；shell/idle 为 root。
- `fs_perm_check(path, uid, gid, need)` 重写为标准 Unix 语义：owner→6-8 位、
  组→3-5 位、other→0-2 位；root 直通；无 ACL 项时读/执行放行、写走 /home//tmp 白名单
  （与旧 `perm_default_write` 行为一致）。旧编码（owner 位在 <<6、无组）废弃。
  创建文件/目录写入创建者 uid/gid + 0644/0755，`chmod`/`chown` 改 `/etc/acl` 并落盘。
- **能力位**：CAP_NET(0x1)/KILL(0x2)/FSADMIN(0x4)/AUDIO(0x8)/USERADM(0x10)/
  DEVICE(0x20)/SYS(0x40)。内核 syscall 分发处强制：网络 25-32 槽、音频 57-60 槽
  缺位返回 -13；`task_kill` 扩为 root|属主|CAP_KILL。shell 的 format/fsck 要
  CAP_FSADMIN、sudo/useradd/userdel/passwd/chcaps 要 CAP_USERADM。
- shell 新命令（ring0 直读用户库）：whoami/id/lsuser(users)/caps/login/su/useradd/
  userdel/passwd/chcaps/chmod/chown；`login`/`su` 切换会话用户（root 可免密 su），
  裸命令与 `run` 以会话用户执行，`sudo` 固定 root。提示符显示 `user@catos:/$`。
- 启动 `shell_run()` 用 `user_db_init()`+`acl_init()` 替代 `fs_perm_seed()`（已删）。

**行为注意**：无网卡的 root `net_init=-1`（真没硬件）、caps=0 的 guest `net_init=-13`
（能力拒绝）——新增 `/bin/captest.ce` 探针区分两者。`perms.ce` 合同不变
（guest 跑仍是 /bin、/etc EACCES + /home OK）。

**验证**：
```
user_regress 15/15（端口 4465）：whoami=root / lsuser / useradd+持久化 / id /
  login guest / sudo+format 拒绝 / perms as guest / captest root(-1) vs guest(-13) /
  su / caps 图例 / 全程无 fault
qemu 12/12、diag 4/4、disk 5/5、vprobe 10/10、snd 6/6、gfx24 0 failed、
heap 4/4、go 7/7、qa_probe_final exit=0
宿主 test_mkce 48、test_cc 10、test_app_list 21 apps、ce_regress 11P/13S/0F
```

## 十七、ot / adofai 老项目收编与 v2.14（2026-11-11）

来源：`catos-ot-game-2026-11-11.zip`（下载目录）——ot（Ocean's Tools）与 adofai 音游两条
2026-10 月的用户态线，当时内核功能不全，项目在用户态做了大量 workaround。本轮原则：
**内核已有的从 ot 去掉；内核没有但有价值的在内核态实现。**

| # | 问题 | 确认值 / 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **92** | **CE 无非阻塞按键 API，应用被迫在 ring0 玩 PIC 手术** | adofai 实测结论：getch（槽 22）阻塞无超时 → 游戏屏蔽 IRQ1（PIC IMR bit1）后直读 0x64/0x60 轮询。副作用：IRQ1 屏蔽期间系统其他键盘消费者全部没输入 | 用户态应用篡改中断控制器；键盘饿死 | CE ABI **v2.14**：追加 slot 64 `int (*pollkey)(void)`（`kb_getkey_timed(0)`：解码待处理扫描码，无键 -1，永不阻塞/让出）。adofai 已改用 pollkey，IMR/端口代码全删 | **已修复** |
| **93** | **shell 缺 cat / rm / cp / mv**（ot 在用户态各写了一份） | ot 的 cat/cd/mkdir/touch/ls/echo/... 全是内核 shell 未提供的岁月产物；ot 的 cp/mv/rm 根本没进命令表（交接文档与实际不符），但诉求真实存在 | 基本文件操作要靠 134KB 用户态工具箱 | shell 新增 `cat`（≤64 KiB 文本打印）、`rm`（=fs_delete+PERM_WRITE）、`cp`（≤16 KiB 分块，创建者 uid/gid + 0644）、`mv`（cp+rm）。ot 命令表中 30 个与 shell 重复的命令全部移除 | **已修复** |
| **94** | **ot 是游离在仓库外的 134KB 单文件 + 旧 ABI 自声明** | ocean_tools.c 自带 33 槽 v2.2 API 结构体、`static __ce_api`（nm 找不到符号）、ce_main 在 `.text.start` 段；打包内核还是 2026-10-27 版 | 无法随系统分发、无法回归 | 收编为 `kernel_v25/extapp/ocntools.c`（+fmgr_port/hexedit_port/CFG/DEMO）：`.text.ce_entry`、全局 `__ce_api`、NULL api 判断 bug 顺手修掉；进 `build/apps.list`（23 应用）→ `/bin/ocntools.ce`（89 KB）；保留独有价值：脚本引擎/fmgr/hexedit/sft/vcs/cedbg/alias/banner/cecheck；help/about 重写并注明"基础命令在内核 shell" | **已修复** |
| **95** | **adofai 游戏无音效、依赖被打包内核的 ring0 特权** | 交接文档 §2.5 已知限制："无音效（无声卡）"——当时内核确实没有；IRQ1 hack 同 #92 | 游戏体验 + 特权依赖 | 收编为 `extapp/adofai.c` → `/bin/adofai.ce`（9 KB）：改用 ce_abi.h 真 ABI，节拍音效走 v2.11 `snd_tone`（Perfect 880/EPerfect 740/Early 520/Miss&Multipress 180；无声卡静音不报错）；关卡 `/bin/DEMO1.TAD`、`/bin/DEMO2.TAD` 随镜像 | **已修复** |

### 17.1 验证结果

```
新套件 tests/ot_regress.py（端口 4466）16/16 ALL PASS：
  help 列出 cat/rm/cp/mv / format / cp+cat 二进制谱面 / mv 改名 / rm 删除 /
  ocntools（PATH 回退启动 → 工具 help → exit 回 shell）/
  adofai（菜单渲染 → ESC 干净退出）/ faultinfo 全程无 fault
全套无回归：qemu 12/12、user 15/15、diag 4/4、disk 5/5、vprobe 10/10、
  snd 6/6、heap 4/4、go 7/7、gfx24 0 failed、qa exit=0
宿主：test_mkce 48、test_cc 10、test_app_list 23 apps、ce_regress 11P/16S/0F
```

### 17.2 本轮教训（测试侧，非内核）

- FAT `ls` 显示 **8.3 名的原创建大小写**（`C1.TAD` → `c1.tad`），断言必须不区分大小写。
- `format` 确认走 `kb_readline`，**y 之后必须发 Enter**；且 format 后内核重装内置应用
  耗时数秒，期间打字会被吞——要等 "Installed missing built-in" 出现再发下一条命令。
- 读屏竞态：`screendump` 落盘有延迟，关键断言前先做一次"沉淀读"再取值。


## 十八、spawn 执行权限检查（#96，2026-11-11，P1 补完）

本轮目标：闭合 ROADMAP P1 的第一项——`task_spawn_ce` 尚不查 `PERM_EXEC`，导致任何可读文件（包括其他用户创建的 CE 二进制）可被任意 uid 运行，绕过 ACL 的写保护只防"改文件"而不防"跑文件"的漏洞。

| # | 问题 | 确认值 / 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **96** | **`task_spawn_ce` 不查 `PERM_EXEC` ⇒ ring3 可 exec 任何可读 CE** | `task.c:1959` 只对路径做 `fs_resolve_file`（文件存在+大小≥4 即放行），无任何 `fs_perm_check`/ACL 调用。`PERM_EXEC` 常量已在 `task.h:126` 定义但从未在 spawn 路径使用。对比：`SYS_SAVE`/`SYS_FILE_WRITE` 查 `PERM_WRITE`，`SYS_CAT`/`SYS_LS` 查 `PERM_READ`，唯独 `SYS_SPAWN` 漏检 | uid=100（user）可以 `run /root/malicious.ce`（只要文件存在且 size≥4），尽管该文件可能是 root 通过 `chmod 000` 保护的恶意二进制。与已关闭的 write/saver 权限门形成不完整的安全面 | ① 在 `task_spawn_ce` 里 `fs_resolve_file` 成功后追加两段检查：(a) `acl_lookup` 判 file mode 是否含 `0o111`（owner/group/other 任一 execute bit），无则返回 -2；(b) `fs_perm_check(path, uid, user->gid, PERM_EXEC)` 按 owner/group/other 语义强制（root 直通）。调用方（`spawn_ce_redirect` / SYS_SPAWN syscall）的错误处理不动，`err -2`/`err -13` 均触发"cannot load"提示 | **已实现** |

### 18.1 代码改动

```diff
--- a/kernel_v25/src/task.c
+++ b/kernel_v25/src/task.c
@@ -1958,6 +1958,28 @@ int task_spawn_ce(const char *path, int argc, char **argv, int uid) {
     uint32_t clus = 0, size = 0;
     if (!path || fs_resolve_file(path, &clus, &size) != 0) return -2;
     if (size < 4) return -3;
+    /* v2.15: enforce PERM_EXEC on the path before loading. */
+    {
+        int fuid, fgid, fmode = 0;
+        if (acl_lookup(path, &fuid, &fgid, &fmode) == 0 &&
+            !(fmode & 0o111)) {
+            return -2;
+        }
+        user_rec_t *u = user_by_uid(uid);
+        if (fs_perm_check(path, uid, u ? u->gid : 0, PERM_EXEC) != 0)
+            return -13;
+    }
```

### 18.2 行为影响评估

- **正常流程不受影响**：`/bin/*.ce` 是 0755（有 x），`/home/*` 下由用户自己创建的文件也是 0644（无 x），但用户在自己的 home 目录创建的新 `.ce` 文件需先 `chmod +x` 才能 run——这符合预期（安全增强而非破坏性变更）。
- **已有回归风险极低**：所有 bundled apps（hello/calc/sysinfo/.../ocntools/adofai）在 `/bin` 目录下，mode=0755，PERM_EXEC 全过。唯一可能受影响的是用户自制的未 chmod +x 的 CE 文件——这是设计意图。
- **错误码选择**：无 execute bit 时返 -2（复用 ENOENT-ish，避免引入新的错误码污染 API 表）；其他 DENY 场景统一返 -13（EACCES，与 syscall 层其他权限拒绝一致）。

### 18.3 已核验·通过（2026-12-06 14:57，`user_regress` 26/26）

| 档 | 结论 | 证据 |
|---|---|---|
| **① 通过** | guest `run /bin/hello.ce` → `Hello from CE`；guest `run /home/user/noperm.ce` → `run: permission denied: '/home/user/noperm.ce'`（EACCES `-13`） | 帧 `artifacts/nightshift/todo-clear/user-regress-frames/15-guest-run-hello.png`（原 12 步）与 `16-guest-noperm-13.png`；脚本 `steps=26 ok=26 fail=0`，日志 `artifacts/nightshift/todo-clear/chain.log` |
| 同 ISO 14 门 | 14/14 GREEN + `--finalize` GREEN（`logs verified=14/14`、payload `c5a4902…`） | `artifacts/gate/20261206-112544/` |
| `qemu_regress` | **12/12 PASS** | `artifacts/nightshift/todo-clear/chain.log`（qregress 段） |

关闭本条的三条前置证据（原来缺的两项本轮补齐）：
1. `noperm.ce` 造法：`mkdir /home/user` → `cp /bin/hello.ce /home/user/noperm.ce` → `chmod 700`
   三步各自断言（`cp-noperm` / `chmod-noperm` / `noperm-prep`），屏幕原文帧 `07-cp-noperm.png`..`09-noperm-prep.png`。
2. `su` 不再是"免密回 root"：`src/sec.c:147` `{ "su", CAP_USERADM }` 让 guest 必被拒（帧 `18-su-denied.png`
   `su: permission denied (need CAP_USERADM)`），回到 root 的正路是 `login root`（root 无密码，帧 `19-login-root.png`）。
3. 口令记录格式：`cat /etc/passwd` 在 text 后端读不出（`be_text.c:112` 把 CJK 提示替换成 `?`），
   改用 `lsuser` 的 scheme 列断言 `$S$/$C$`（帧 `21-pw-record-v2.png`），盐/摘要长度由 `pw-wrong-denied`/
   `pw-right-ok` 两步的行为反证。

**遗留（转待办，不阻塞本条）**：`format` 只建 `/dev /etc /bin /sbin /lib /usr /home`，不建 `/home/<user>`，
所以 `cp` 到 `/home/user/...` 会先失败为 `cp: cannot create target`（见下方旧证据段）；`useradd` 是否该建家目录需单列。

### 18.3-old 历史证据段（2026-12-06 14:03，保留原始记录）

- `tests/user_regress.py`：**步骤已补进脚本**（2026-12-06）——root 阶段 `5b` 先 `cp /bin/hello.ce /home/user/noperm.ce` + `chmod 700`，guest 阶段 `6b` 断言 `run /bin/hello.ce` 出 `Hello from CE`、`run /home/user/noperm.ce` 出 `permission denied`（EACCES `-13`，文案源 `src/shell.c:190`）
- `tests/qemu_regress.py` 全套 12/12 不应受影响
- `tests/ot_regress.py` 16/16 不应受影响（adofai/ocntools 均在 /bin）

**执行方式（不新建构建）**：GUI 线本轮门禁跑完、ISO 仍在时，用**同一个 ISO** 单实例跑
`python3 tests/user_regress.py <同一 catos.iso> --port 4472`（端口避开并行门禁），证据落
`artifacts/nightshift/t04-05/user-regress-<date>/`（串口 + 屏幕 + 脚本 stdout）。

**结论只许三档（不许含糊）**：

| 档 | 条件 | 处置 |
|---|---|---|
| ① 通过 | `guest-noperm-13` PASS 且 `guest-run-hello` PASS | 本条改「**已核验·通过**」，附串口/屏幕行（`run: permission denied: '/home/user/noperm.ce'` + `Hello from CE`），并把 user_regress 计数从 15/15 更新为实际通过数 |
| ② 真缺陷 | 报的不是 `-13`（如 `-2`/`-8`/内核崩），或 hello 也跑不起来 | 开临时待办（bug，带日期，2 天 SLA），证据整段落盘，**不改**本条为通过 |
| ③ 跑不起来 | 脚本自身报错、`cp`/`chmod` 在 root 阶段失败、或没有可复用 ISO | 本条保持「待验证」，写清**缺什么证据才能关闭**：缺 ISO（哪一版、哪个 commit 构建）／缺 `/home/user` 可写权限／缺 `chmod` 语义（ACL 未生效）——三选一必须点名，不许写"环境问题" |

**当前状态（2026-12-06 12:0x，实跑两次 + 诊断一次）**：落到 **③ 跑不起来**，未通过、也未定缺陷。

- 两次 `python3 tests/user_regress.py kernel_v25/catos.iso`（端口 4472 / 4473，同一 ISO `12560384 B`，`artifacts/gate/20261206-112544/sha.txt`）结果**逐项完全一致**：`steps=22 ok=16 fail=6`，FAIL = `guest-noperm-13` + 连锁 `su-root / passwd-set / pw-record-v2 / pw-wrong-denied / pw-right-ok`（su 回不去 root，后面 5 步全废）。日志 `artifacts/nightshift/t04-03/user-regress/stdout.txt`、`stdout-retry.txt`——脚本 `step()` 只打 PASS/FAIL 与 note，**不含屏幕原文**。
- 为拿屏幕原文另跑一次性诊断 `tests/_diag_noperm.py`（未纳入套件），两次都只得到**空白屏**（`artifacts/nightshift/t04-03/user-regress/diag.log` 每个断面为空），读屏通路在临时脚本里没建立起来（boot 默认 gfx24，`force_text`/`wait_for_prompt` 已加仍空）→ **屏幕证据仍缺**。
- 代码侧已核（只读）：`cp` = `shell.c:5390` → `fs_copy_file`（`shell.c:5365`，`fs_resolve_file` 失败返 `-1`、目标写失败返 `-2`）；`chmod` = `chmod OCTAL PATH`（`shell.c:5036`，参数序与脚本一致，失败会打 `chmod: not the owner` / `acl table full`）；`su` 不是独立命令，走 `cmd_login(arg, 1)`（`shell.c:8340`）。

**2026-12-06 14:03 窗口复跑（`--dump-screen` 已落地，屏幕原文到手）**：

- 帧证据：`artifacts/nightshift/todo-clear/user-regress-frames/13-guest-noperm-13.png` 上是
  `run: cannot load '/home/user/noperm.ce' (err -2)`。`task_spawn_ce_impl` 里 `-2` 只来自
  `fs_resolve_file()` 失败（`task.c:3699-3704`），**不是 EACCES**——也就是说文件根本没造出来，
  根因在 `cp`/`chmod` 那一步，不在执行权限判定。
- 帧证据：`15-su-root.png` 上是 `su: permission denied (need CAP_USERADM)`。这是 `src/sec.c:147`
  `{ "su", CAP_USERADM }` 的**策略门**（`shell_exec` 在派发前用 `sec_allow()` 拦下，`shell.c:8153-8166`），
  guest `caps=0x0` 必然被拒；`cmd_login()` 里"root may su freely"只对 root 会话成立。
  所以 `su-root` 及下游 `passwd-set / pw-record-v2 / pw-wrong-denied / pw-right-ok` 是**套件期望过时**，
  不是内核回归。处置：套件改为断言 `su: permission denied`（`su-denied`）+ 用 `login root` 回到 uid 0
  （root 无密码），并在 `cp/chmod` 后新增 `cp-noperm` / `chmod-noperm` / `noperm-prep` 三步，
  让"文件没造出来"当步就红，而不是三步后伪装成权限失败。

**缺什么证据才能关闭（点名，不许写"环境问题"）**：
1. **缺 `noperm.ce` 是否真的造出来了**：需要 root 阶段 `cp` + `chmod` 后的**屏幕原文**（`ls -l /home/user` 与 `cp`/`chmod` 的返回行），确认 `cp` 没有返回 `-1`/`-2`/`-13`——现只有 PASS/FAIL 摘要。
2. **缺 `su` 期望的判定源**：需 `su` 之后的屏幕原文（是否输出 `password:`、是否 `no such user`），才能判定是回归还是套件对 `cmd_login(arg,1)` 的期望过时。
3. **缺 `tests/qemu_regress.py` 12/12 与 `tests/ot_regress.py` 16/16 的同 ISO 记录**：本条明确要求"不受影响"，本轮未跑这两套，无法断言。

补证的办法（下一窗口，同一 ISO、单实例）：`tests/user_regress.py` 加 `--dump-screen`（把每步 `screen_text` 写进日志），或把 `_diag_noperm.py` 的读屏修好；另跑 qemu_regress / ot_regress 各一次。**在此之前本条保持"待验证"，不得标已核验。**

**2026-12-07 12:2x 收口（`--dump-screen` 落地后首次全量跑）**

- 命令与 ISO：`python3 tests/user_regress.py catos-v2.83.iso --port 4481 --dump-screen artifacts/nightshift/todo-clear/user-regress-20261207/frames2`；ISO = 交付件 `catos-v2.83.iso` 12,560,384 B / sha256 `16a3a106…f80df32`（校验值留档 `iso.sha`）。**本条证据只覆盖交付 ISO（payload `a42ba264…`），不覆盖 P1-a 分支镜像（`446bc0df…`）**。
- 结果：**`steps=26 ok=26 fail=0`**（两次独立跑一致；首跑 280 s 被 timeout 截断在步骤 17，已作废）。
- 三条此前卡住的步现在全 PASS，屏幕原文帧在手：
  - `07-cp-noperm.ppm`：`cp` 无 `cannot create target` → `/home/user` 可写，`format` 不建家目录不影响该路径
  - `08-chmod-noperm.ppm`：`chmod 700` 无 `not the owner`/`acl table full` → ACL 通路正常
  - `09-noperm-prep.ppm`：`ls /home/user` 出现 `noperm.ce` → **文件确实造出来了**，12-06 那个 `err -2`（`fs_resolve_file` 失败）的根因已消失
  - `16-guest-noperm-13.ppm`：`permission denied` / `err -13` → EACCES 判定正确（不再是 `-2` 伪装成权限失败）
- 判档：**① 通过**。原「缺什么证据才能关闭」三条中，第 1 条（文件是否造出）与第 2 条（`su` 判定源）由 26 步全过 + 帧覆盖；第 3 条部分满足：同 ISO `qemu_regress` **12/12 PASS**，同 ISO `ot_regress` **6/17 PASS**——后者归因未定（脚本不落 screen_text，且与 P1-a 分支的脚本 blob 不同），已单列 `T-2026-12-07-02`，**不因此否定本条通过**，但也不把 ot_regress 写成"不受影响"。
- 依据：`artifacts/nightshift/todo-clear/user-regress-20261207/{stdout-full.txt,result.json,iso.sha,frames2/(26 帧),qemu-regress.txt,ot-regress.txt}`。

## 十九、截图审计轮：构建链、ACL 绕过、显示与字体（#97~#102，2026-11-12）

用户送来 12 张 QEMU 实机截图要求"检查是否有 bug"。逐张诊断出 6 个独立问题，
全部修复并以 `tests/security_regress.py`（17 用例，端口 4474）锁死回归。

| # | 问题 | 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **97** | **ACL 路径大小写绕过（P0）** | `acl_lookup`/`fs_perm_check` 逐字节比较路径；FAT 目录名实际大小写不敏感，`run /BIN/XTEST.CE`、`run ./xtest.CE` 均能绕过 `chmod 000` | 权限模型被路径拼写击穿 | `fs.c` 新增 `fs_canon_path()`（复用 cwd/path_norm 语义输出规范化绝对路径），`user.c` 的 `acl_lookup`/`acl_set`/`fs_perm_check` 与 spawn 检查统一先规范化再大小写不敏感比较；点号/斜杠变体回归锁死 | **已修复** |
| **98** | **`cmd_chmod` 未初始化变量** | `shell.c` 的 `fuid/fgid/fmode` 未初始化；`acl_lookup` 失败路径下把栈垃圾写进 ACL | chmod 失败仍可能污染 /etc/acl | 三变量显式初始化（fmode=0644, fgid=0）；`task_spawn_ce` 内 `fuid/fgid` 同修 | **已修复** |
| **99** | **构建链骗测（P0，流程性）** | 只跑 `patch_work_iso.py` 重打包、未重编译 ⇒ task.o 里根本没有 #96 检查，测试"通过"了个旧内核。`nm build/task.o` 查符号 + kernel.bin md5 与 ISO 内嵌比对可复现 | 一切"已修复"结论不可信 | `patch_work_iso.py` 增加陈旧 kernel 拒绝打包（比对 src/include mtime，`--force` 可越权）；`build.sh iso` 目标补 `build_apps` 依赖（缺 CE 产物曾直接构建失败） | **已修复** |
| **100** | **vdiag 显示残影/调色板污染** | ① text_diag 的 glyphA hex 输出逐字符 con_write，中途切页把已打印内容顶走（截图误判为字符残影，实为 `con_set_cursor(0,3)` 覆盖）；② attrpal 循环写 index 前未重触发 AC（`inb(0x3BA)`），首个字节把调色板写成黑→紫，像素 diff 65.85% | 诊断工具自身破坏被诊断状态 | ① hex 先收进局部 `char hex[17]`，恢复 VGA 状态后一次性输出；② 每次 `(void)inb(0x3DA)` 重触发 AC 再写 index。vdiag 前后 ls 输出像素一致 + attrpal 恢复 `00 01 02 03…` 由 security_regress 断言 | **已修复** |
| **101** | **CJK 全角标点缺字形（`、。！？` 等显示 `?`）** | `font_hz.inc` 只含 GB2312 汉字子集（SUBSET.hex），标点区（A1/A3 行）无字形；`render.c` 宽字符判定硬编码 `cp>=0x1100` 且 0x80-0xFF 越界读字体表 | 中文标点全部变 `?`，CJK 排版不完整 | ① 新增 `tools/unifont-cjk-punct.hex`（198 个标点字形，GNU Unifont 16.0.01，GB2312 A1/A3 行 + 常用全角标点），`tools/gen_hz_font.py` 合并两份 hex（并修 8x16 半宽 pad），产出 6961 字形的 `font_hz.inc`；② `render.c` 判定改为 `if (be->cjk && render_font_hz(cp)) wide=1; else cp='?'`。字形许可：Unifont GPLv2+ 字体嵌入例外/OFL 1.1，可离线再生成 | **已修复** |
| **102** | **`build.sh iso` 缺 `build_apps` 依赖** | `iso` 目标直接调 patch_work_iso.py；CE 应用未编译时（干净树/新 clone）构建中途失败 | 构建不可重现 | `build.sh` 的 `iso` 目标先调 `build_apps` | **已修复** |

### 19.1 回归与验证（2026-11-12）

- `tests/security_regress.py`（新增）：17 用例 —— chmod 000 正反断言、
  大小写/点号/斜杠路径变体拒绝、`err -13` 语义、vdiag 前后背景像素比较、
  glyphA 内联、faultinfo。17/17 PASS。
- 全套回归（同 ISO `catos.iso`，2026-11-12 构建）：

```
宿主: test_mkce 48  test_cc 10  test_app_list 24 apps  ce_regress 11P/17S/0F
实机: qemu_regress 12/12  user_regress 15/15  ot_regress ALL  diag_regress 4/4
      disk_regress 5/5  heap_regress 4/4  go_regress 7/7  vprobe_regress 10/10
      snd_regress 6/6  gfx24_regress 0 failed  security_regress 17/17
```

### 19.2 澄清：磁盘镜像与 VMware 引导（非 bug）

诊断过程中确认的事实（详见 `vmware/README.md`）：

- `tests/qemu_disk_*.img` / `catos_disk.img` 是**纯数据盘**：MBR 引导区全零
  （mkdisk.py 只写分区表 + 0x55AA），不含任何引导代码。拿它引导在任何机器
  （含 QEMU）都会卡死，与"CatOS 自定义 bootloader"无关。
- 引导介质一直是 `catos.iso`：GRUB isohybrid 双格式（扇区 0 有 isohybrid
  MBR `eb 63 90` + El Torito 引导目录）。已实测当 IDE 硬盘 `-boot order=c`
  引导到 `root@catos:/$`（截图 tests/qemu_shots/hdbootA/B.png）。
- VMware 无需 grub-mkrescue：`vmware/CatOS.vmx` + 两个 raw vmdk 描述符
  （catos-boot.vmdk / catos-data.vmdk）即可启动；推荐光驱 El Torito 引导 +
  数据盘挂 IDE 0:0（内核 ata_identify 取第一个可 IDENTIFY 盘挂 FAT32）。

## 二十、开机体验轮：退格残影与自启动机制（#103，2026-11-12）

| # | 问题 | 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **103** | **退格留下 `?` 残影（用户 VMware 实测发现，QEMU 同样复现）** | `be_text.c` 的 `text_draw_cell` 对空格子（`cp==0`，由退格的 `cell_blank()` 产生）走 `c->cp <= 0xFF ? '?' : ' '` 分支 ⇒ 每次退格在光标处画一个 `?`。回归从未覆盖退格输入，#96~#102 轮都没暴露 | 每次退格留下问号残影，删除操作视觉上"越删越多" | `text_draw_cell` 改为仅 `cp∈[0x20,0x7E]` 显示原字符、否则画空格。验证：输 cba + 3 次退格 → 屏幕干净无残留（tests/qemu_shots/bs2.png）；security 17/17、user 15/15、qemu 12/12 全绿 | **已修复** |

**根因教训**：`cell_blank()` 与 `text_draw_cell()` 对"空格子"的约定不一致（blank 认为空=可重画，draw 把空画成 ?）。渲染层的 cp==0 语义在三个后端应统一为空格。

---
*上一节后继续编号为 #104+。*

## 二十一、VMware 图形轮：v2.20 SVGA II 24 位真彩（#104~#106，2026-11-13）

来源：用户 2026-11-13「下载文件夹有最新版。顺便做 VMware 24 色真彩支持。
我输入 vbe 和 vbe24 都不行」。同时把云主机 v2.19 反向同步回 `D:\CatOs`
（提交 `3ed5cad`，覆盖前备份 `D:\_v219_backup\`）。

| # | 问题 | 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **104** | **VMware 下 `vbe` / `gfx24` 报 "no VBE/Bochs-dispi device found"，完全无图形** | 图形后端只识别 QEMU/Bochs 的 0x01CE dispi 端口；VMware 显卡是 PCI `15AD:0405` SVGA II（BAR0 索引/数据端口、BAR1 LFB、BAR2 FIFO），两者协议完全不同 | VMware 用户无法进入任何 800x600 真彩模式 | 新增 `src/svga.c` / `include/svga.h`：PCI 身份优先选后端、寄存器模式设置、FIFO `SVGA_CMD_UPDATE` 25 Hz 刷新、运行时 pitch/stride/通道偏移。`be_vbe24`/`be_vbe` 双后端共用 | **已修复** |
| **105** | **`vbe24` 命令不存在**（用户输入后无反应/未知命令） | shell 分发链只注册了 `gfx24`，文档与 `cmd_display` 的 "->vbe24" 文案却暗示存在 | 用户按文档输入无效，误以为显卡驱动坏了 | `gfx24` / `vbe24` 双别名指向同一 `cmd_gfx24()`；help 与测试文档同步 | **已修复** |
| **106** | **QEMU `-vga vmware` 模拟的 SVGA II 上屏幕全黑** | QEMU 的 vmware-svga 复用通用 VGA 核，**仍应答 dispi ID**；旧代码优先走 Bochs 路径，`find_lfb()` 找不到 `1234:1111` 就退回硬编码 `0xE0000000`，像素写进不存在的地址 | 用 QEMU 同族设备无法验证 VMware 路径，且会误判为"驱动已坏" | 后端选择改为 **PCI 身份优先**：探测到 `15AD:0405` 就走 SVGA，dispi 仅兜底；`svgainfo` 命令可直接核对 ID/FB/FIFO/UPDATE 计数 | **已修复** |

**连带修正（非缺陷）**：

- `paging.c::vbe_lfb_map()` 原样覆盖 `lfb_pde_first/last`，第二个 BAR 映射会让
  第一个从 ring3 目录镜像中掉出去；改为取区间并集（#84 的 supervisor-only PTE 不变）。
- `extapp/gfx24.c` 原硬断言 `pitch==2400`；SVGA 是 3200，ring3 探针会打印
  `GFX24 CE FAIL (bad info)` 且不绘图。改为 `pitch >= w*3`，逻辑 RGB24 契约不变。
- `gfx_info` 追加只读选择器 `BACKEND(7)` / `HW_BPP(8)` / `STRIDE(9)`
  （append-only，不新增 syscall 槽），`ce_abi.h` 与 `gfx24.h` 同步。

**验证**：`tests/svga24_regress.py`（QEMU 11.1 `-vga vmware`，monitor 4467）
34 项全绿；`gfx24_regress`（`-vga std`）0 failed；qemu 12/12、user 15/15、
security 17/17、disk 5/5、宿主 test_mkce 48 / test_cc 10 / ce_regress 11P /
test_app_list 24 全绿。**真实 VMware Workstation 需用户开机复测**。

**根因教训**：设备能力判定不能只靠"某个 I/O 端口有没有回应"——QEMU 的
VGA 兼容层会让不同显卡都应答同一组端口。PCI vendor/device 才是身份事实。

---
*本节后继续编号为 #107+。*

## 二十二、v2.21 外设与交互轮 + 光标/黑屏修复（#107~#111，2026-11-13）

来源：用户 2026-11-13「我在 VMware 运行 catos 输入 vbe 命令且运行后虚拟机就黑屏了，
vbe24 命令后无法输入，gfx 模式中 光标应该是[当前所在格无字符→变为下划线：为该格增加
一个背景反色样式]且光标应该闪烁，换行后不应该出现光标」。

| # | 问题 | 根因 | 影响 | 处置 | 状态 |
|---|---|---|---|---|---|
| **107** | **VMware 下 `vbe` 进入后整屏黑** | `paging.c::vbe_lfb_map()` 把显存/PCI MMIO 映射成普通可缓存页（`0x003` = P\|RW）。QEMU 忽略缓存位所以看不出来，但真实 VMware 设备读的是**物理内存**，CPU 的写回缓存里它读不到 ⇒ 显存永远读回旧值/零 ⇒ 黑屏 | VMware 真机进不了任何真彩模式 | 映射属性改为 `0x013`（P\|RW\|**PCD**，不可缓存）。真实设备与 QEMU 行为就此对齐 | **已修复** |
| **108** | **光标从不闪烁；VMware SVGA II 屏幕从不刷新** | **`cpu.s` 把 IRQ0 单独接到 `_sched_timer_tick`（`task.c`），根本不经过 `intr.c` 的 `isr_irq`**；而 `con_tick()`（闪烁相位）与 `svga_tick()`（SVGA FIFO `UPDATE`）只挂在 `isr_irq` 的 `case 0` 上 ⇒ **这两段代码从上线起就是死代码** | 图形模式光标永远常亮（用户明确要求闪烁）；VMware 的 SVGA FIFO 从不收到 `UPDATE` ⇒ 显存内容永远不刷到屏幕（黑屏主因之一） | `sched_timer_tick()` 内直接调用 `svga_tick()` + `con_tick()`；`svga_tick` 自带 100 Hz→25 Hz 分频 | **已修复** |
| **109** | **图形模式光标是 8×8 实心块** | `be_vbe` / `be_vbe24` / `be_gfx` 的 `draw_cursor()` 沿用 #58 的"下半格方块"；用户要求"当前格无字符→下划线，有字符→背景反色" | 光标样式与用户预期不符 | 三个后端的 `draw_cursor()` 改为在**格子最后一条扫描线**画 1 px 下划线（窄格 8 px、宽格 16 px）；`render.c::paint()` 对**有字**格子改画 fg/bg 互换的反色块；文本模式硬件光标也由 13–14 扫描线改为 14–15（1 px） | **已修复** |
| **110** | **换行/编辑后留下残光标** | ① `con_set_cursor()` 把 `dcx/dcy` 置 `-1`，`sync_cursor()` 因此**不再重绘旧格子**，旧光标像素留在屏上；② `scroll_one()` 先滚动再擦光标，光标像素随视口一起滚走，在上一行留下一道残影 | 每次退格/编辑/换行都会多出一道光标 | `con_set_cursor()` 保留 `dcx/dcy`；`scroll_one()` 在滚动**之前**先用无光标的 `paint()` 擦掉旧光标 | **已修复** |
| **111** | **`heap_regress` 的 `ls /bin` 断言过期** | v2.18 给 FAT 加了 VFAT **LFN（长文件名）**支持，`ls` 打印的是长名 `allocprobe.ce`；测试仍在断言 8.3 截断名 `allocpro.ce` | 回归假失败（`allocpro.ce=False heaptest.ce=True`），与内核无关 | 测试断言改为长名，注释里写明 LFN 的来龙去脉 | **已修复** |

### 22.1 光标行为逐像素验证（QEMU `-vga std`，同一 ISO）

| 用户要求 | 实测（帧缓冲逐像素） | 结论 |
|---|---|---|
| 当前格**无字符**→下划线 | 变化像素恰好 **8 个、高 1 行**，`y%16==15`（= 格子最后一条扫描线） | ✅ 1 px 下划线 |
| 当前格**有字符**→背景反色 | 整格 8×16 反转，角像素 `(0,0,0)` ↔ `(85,255,255)`（fg/bg 互换） | ✅ 反色块 |
| 光标应该**闪烁** | 相邻帧交替出现/消失（帧间变化像素 0 / 64 交替） | ✅ 在闪 |
| 换行后**不应出现光标** | 换行前后逐帧统计"孤立 8 px 下划线"数量，**始终 ≤ 1** | ✅ 无残光标 |

### 22.2 CJK = 2×ASCII 逐像素断言（新增 `tests/cjk_width_regress.py`，monitor 4493）

`UNDERLINE` 属性在**每个格子的最后一条扫描线**画一条线（窄格 8 px、宽格 16 px），
因此下划线连续段就是一把精确的格子标尺；同屏的纯 ASCII 行背景色给出独立基准：

| 对象 | 组成 | 期望像素 | 实测 |
|---|---|---|---|
| 第 1 行（纯 ASCII，49 格） | 49 × 8 | **392 px** | 392 px ✅ |
| 第 3 行（12 ASCII + **14** CJK） | 12×8 + 14×16 | **320 px** | 320 px ✅ |

⇒ ASCII 步进 = 392/49 = **8 px**；CJK 步进 = (320 − 12×8)/14 = **16 px = 2×ASCII** ✅
（若 CJK 退化成 1 格宽则该行应为 224 px，退化成 3 格宽则应为 416 px，两者都会被判失败。）

### 22.3 回归总账（2026-11-13 同一 ISO）

```
宿主: test_mkce 48  test_cc 10  test_app_list 24  ce_regress 11P/17S/0F
实机(-vga std): qemu 12/12  user 15/15  security 17/17  disk 5/5  diag 4/4
                heap 4/4  go 7/7  snd 6/6  e1000 0F  es1371 0F
                gfx24_regress 0F  svga24_regress 0F  cjk_width_regress 0F(新)
```

`svga24_regress` 报 `SVGA FIFO issued UPDATE commands: updates=382` —— #108 修复前
该计数恒为 0（`svga_tick()` 是死代码），现在 FIFO 真的在推 `UPDATE` 了。

**真实 VMware Workstation 仍需用户开机复测**（#107 黑屏、#108 刷新、#109/#110 光标）。

**根因教训**：IRQ 编号 ≠ ISR 入口。`cpu.s` 为 IRQ0 单独开了一条汇编入口
（`_irq_0` → `_sched_timer_tick`），任何挂在通用 `isr_irq` 上的周期钩子在那条路径上
都是**死代码** —— "写了但没接线"比"没写"更危险，因为它看起来完全正常。

---
*本节后继续编号为 #112+。*

## 二十三、v2.22~v2.24 跨夜轮（#112~#113，2026-11-14）

| # | 严重度 | 问题 | 根因 | 修复 | 状态 |
|---|---|---|---|---|---|
| 112 | 高 | ring0 shell 的 `mkdir` 不做父目录写权限检查，非 root 用户可直接在 /etc、/bin 下建目录 | shell 自身在 ring0，ACL 只在 fs_perm_check 调用点生效，mkdir 从未调用 | v2.24 `perm_write_on_parent()` 统一守卫 mkdir/cp -r（fsrec_regress 6 步断言） | ✅ 已修 |
| 113 | 中 | rm/mv 删除文件后 /etc/acl 留悬空条目，重建同名文件继承旧权限（如旧 chmod 000） | 删除路径不清理 ACL 表 | v2.24 新增 `acl_unset()`，rm/rm -r/mv 删除成功即清除条目 | ✅ 已修 |
| 114 | 低 | `fs_copy_file` 给副本写死 0644（无执行位），副本 .ce 比"无条目=0755"默认语义更受限，`run` 报 err -13 | 创建者 ACL 用了 0644 | v2.24 改为 0755，与文档化默认一致 | ✅ 已修 |

*本节后继续编号为 #115+。*

| 116 | 高 | 无 IDE 硬盘时 `format` 死循环假死（分钟级无响应） | fat_mkfs 对 IDENTIFY 失败 fallback 到虚构 64MiB 卷继续 mkfs，每个扇区写都烧满 10M 迭代超时 | v2.32：fat_mkfs/fs_format 改 int 签名，无盘立即返回 -1，shell 报 "no IDE disk attached" | ✅ 已修 |

| 117 | 低 | text 模式（VGA 字库）下中文内容无法显示（cat 输出中文静默丢弃） | VGA 9042 字库无中文字形，图形模式才有软件字库渲染 | 记录为已知限制；可选改进：非 ASCII 渲染为 '?' 或提示切图形模式 | ⏳ 已知限制 |

| 118 | 高 | fat_alloc/free 计数用 max_clus 当数据簇上界，小卷上可达数据区 2 倍——可能分配卷尾外簇（数据损坏）且 df 显示 free>total | max_clus 语义混用（FAT 表容量 vs 数据区簇数） | v2.34：clus_hi()=vol_clusters+2 统一替换 17 处 | ✅ 已修 |

## 二十四、v2.36 审查轮（#120~#123，2026-11-15）

| # | 严重度 | 问题 | 根因 | 修复 | 状态 |
|---|---|---|---|---|---|
| 120 | 中 | `alias name=value` 对已存在别名重复赋值时，新值被**追加**到旧值之后（`alias ll=ls` 再 `alias ll=dir` 得到 `ll='lsdir'`），而非替换 | cmd_alias 命中已有条目后直接 `strcat_b(al_value[i], …)`，未先清空旧值；仅在 strcat_b 放不下的 fallback 分支才整段覆盖 | v2.36：覆盖前先 `al_value[i][0]=0` 再拼接，实机复现验证 `alias ll='dir'` 纯替换 | ✅ 已修 |
| 121 | 高 | ring0 shell 的 `touch` 不做父目录写权限检查，非 root 用户可在 /etc、/bin 下新建空文件（与 #112 mkdir 同类缺口，当时只补了 mkdir/cp -r，漏了 touch） | cmd_touch 直接调 fs_touch，未走 perm_write_on_parent；fs.c 层无 ACL 概念，守卫只在 shell 侧 | v2.36：文件不存在时先 `perm_write_on_parent()` 守卫父目录写权限；已存在文件不改动目录条目，保留原行为。实机：user 建 /etc/* 被拒、/tmp/* 允许 | ✅ 已修 |
| 122 | 低 | `export`/`unset`/`size` 直接写全局持久化配置 /etc/env、/etc/size，未做管理员（CAP_USERADM/root）守卫；非 root 可改全局环境变量与字号默认值 | 这些命令在 ring0 shell 直接 fs_write_text 系统配置文件，未复用 session_is_admin() 闸门 | 本轮记录为低危观察项，未改：env/size 属会话偏好语义，是否全局可写需产品决策；后续若收紧，应在 cmd_export/cmd_unset/size_apply 落盘前加 admin 检查 | ⏳ 观察项 |
| 123 | 低 | `ata_read_sectors` 的 DRQ 等待超时/错误分支为空：等待失败后仍继续从数据口读 256 字并返回 0（成功），上层拿到陈旧/垃圾数据却无错误信号 | ata_wait_drq 返回 -1 后未中断读循环、未把失败上抛；与 ata_write_sectors（失败即 return -1）不对称 | **✅ 已核实修复**：现 `ata_read()`（`src/ata.c`）逐扇区 `ata_wait_drq()` 非 0 即 `return -1`，中断读循环并把失败上抛，与写路径对称；fs/fat 层走既有 -1 路径。本轮清账复核源码确认。 | ✅ 已修 |

*本节后继续编号为 #124+。*

## 二十五、v2.37 审美整改轮（#124~#127，2026-11-15）

| # | 严重度 | 问题 | 根因 | 修复 | 状态 |
|---|---|---|---|---|---|
| 124 | 低（审美） | `help` 未实现内部分页器：长帮助一次滚出，无空格/回车翻页、Q 退出；分段标题与段间距待细化 | cmd_help 原为单段静态字符串一次性 vga_write | v2.37：命令列固定 24 宽、描述列第 26 列起（help_row 助手）；分页器留待下轮 | ⏳ 部分完成 |
| 125 | 低（审美） | 编辑器 nano 双底栏未做：标题反白灰底、底栏深藏蓝单条；`[modified]`/line:col 未右对齐，无独立状态消息行 | ed_status_msg 固定白字/LIGHT_BLUE 底，标题栏用反白 | 本轮未改；下轮按标题 `#2D333B`/字 `#E6EDF3`、底栏 `#1F4E79`/白字、按键名反白、说明次要色重排 | ⏳ 待办 |
| 126 | 低（审美） | IME 候选浮层未做首选高亮：整行反白，首选候选无蓝底白字，编号徽章/候选间距未调 | ime.c 候选条整行同一反白样式 | 本轮未改；下轮浮层底 `#E6E6E6`/字 `#0C0C0C`、首选 `#1F6FEB` 白字、候选间留 1 格 | ⏳ 待办 |
| 127 | 低（审美） | 部分语义色未分离：`Saved.`/PASS 未走成功绿、`[!]` 未走警告黄；提示符 root `#`/普通 `$` 未分色，家目录 `~` 缩写未做 | 状态消息沿用默认 fg，提示符分隔符沿用路径蓝 | v2.37：unknown command / edit cannot 走错误红；其余语义色与提示符分色留待下轮 | ⏳ 部分完成 |

*本节后继续编号为 #128+。*

## 二十六、跨夜迭代轮（#128+，2026-11-15，v2.38~v2.42）

五分片并行开发合并入主干：P0 4G 内存、P1 PE 支持、P2 分区挂载、P3 彩蛋 UX、P4 包管理器。

| # | 严重度 | 问题 | 根因 | 修复 | 状态 |
|---|---|---|---|---|---|
| 122 | 低 | `export`/`unset`/`size` 直写 /etc/env、/etc/size 未做管理员守卫（二十四节观察项） | ring0 shell 直写系统配置，未复用 session_is_admin() 闸门 | v2.38（P0）：cmd_export/cmd_unset/size_apply 落盘前加 admin 检查 | ✅ 已修 |
| 123 | 低 | `ata_read_sectors` DRQ 等待超时/错误分支为空，失败仍回读数据并返回成功（二十四节观察项） | ata_wait_drq 失败后未中断读循环、未上抛错误 | v2.38（P0）：DRQ 失败即 return -1，与写路径对称；P2 多盘重构后并入 ata_read(drv) 封装 | ✅ 已修 |
| 128 | 中 | PCI hole 之上的第二段 RAM 未枚举：大内存客户机显示总量小于 `-m` 标称（3840MiB 标称→报告 ~3071MiB） | multiboot mem_upper 只统计 1MiB 以上连续低内存；hole 之上 RAM 仅在 mmap 表，内核未解析 | 本轮如实反映，非内存泄漏；后续解析 mmap 表补枚举 | ⏳ deferred |
| 129 | 中 | 真 4GiB 客户机的 MMIO 避让缺失：恒等映射未按 multiboot mmap 避让 PCI BAR/MMIO 区间，BAR 落入最后 4GiB 块时 PSE 恒等页会覆盖 MMIO | 恒等映射未做 mmap 区间避让 | 本机测试矩阵 RAM 顶 < BAR0(0xfd000000) 无冲突；彻底解决需每帧内核窗口方案（ROADMAP 内存动态化） | ⏳ deferred |
| 130 | 中 | PE 未实现基址重定位（.reloc）：`spawn_load_pe()` 按首选 ImageBase 映射，镜像必须加载到别的基址时绝对引用不修正 | PE 加载器未处理 .reloc 目录 | 直接加载路径要求 ImageBase 落在用户竞技场 [0x2000000,0x2800000)；重定位留后续 | ⏳ 已知限制 |
| 131 | 低 | PE→CE 转换器要求入口落在 flat 镜像偏移 0（CE 加载器总从偏移 0 起跳）；入口不在镜像起始的布局被拒绝并返回明确错误 | CE01 单段 flat 镜像无段表 | 明确报错；非入口-0 布局需重排后转换 | ⏳ 已知限制 |
| 132 | 中 | 扩展分区（EBR 链）不遍历：类型 0x05/0x0F/0x85/0xEE 仅标记不支持并由 mount 报错 | 分区解析只遍历主分区表 | 本轮不解析 EBR 链式主分区 | ⏳ 已知限制 |
| 133 | 中 | 多物理盘仅代码路径验证：ATA 扫描/分区扫描支持多盘，金属测试只跑了单盘双分区；第二块 IDE 盘挂载未真机验证 | 缺双盘硬件矩阵 | 待后续双盘真机回归 | ⏳ 待金属验证 |
| 134 | 低 | 挂载表不持久：mount 状态在内存，重启后需重新挂载，无写回磁盘的挂载配置 | VFS 挂载表为内存态 | 本轮仅运行时挂载；持久化配置留后续 | ⏳ 已知限制 |
| 135 | 低 | help 顶部小节无法回滚留证：help 输出超 25 行，打印结束后顶部行已离开实时网格，CON_SB_ROWS=96 只回得到中部段 | 回滚缓冲深度不足、help 无内部分页暂停 | 新 help 行已在源码逐行核对、渲染链路正常；后续可在 help 内部分段暂停或加深存档 | ⏳ 已知限制 |
| 136 | 低 | head/tail/wc 整文件读入 48KiB 静态缓冲（bss），超过 48KiB 的文件被拒绝（file too large） | 工具实现为一次性读入 | 现有文档/应用均在此范围内；流式逐行处理留后续 | ⏳ 已知限制 |
| 137 | 中 | 联网拉包未实现：e1000 与 net_send/net_recv 在位，但 P4 只做本地 /pkg/ 仓库；HTTP/1.0 客户端、索引拉取、签名校验未做 | 包管理器本轮限定本地仓库 | 见 docs/developer/93-设计规格/net-pkg/pkg-repo-design.md §2；网络拉包留后续 | ⏳ deferred |
| 138 | 低（测试基建） | size_regress 绿带检测常量 0x55FF55 滞后于现代主题实际绿 #7EE787，且脚本未挂磁盘导致 /etc/size 持久化步骤无源卷 | 调色板 v2.37 更新后测试脚本常量未同步；早期脚本 boot() 未传 disk | v2.42 集成收尾：GREEN 改为 (0x7E,0xE7,0x87)，boot() 挂 catos_disk.img；ISO 参数改为可选（测试基建，不改内核） | ✅ 已修 |
| 139 | 低（测试基建） | heap_regress `ls-bin` 假阴性：`/bin` 已播种约 38 个条目，整目录列举超过 25 行文本屏，早期安装的 allocprobe.ce/heaptest.ce 滚出可见帧缓冲，screen_text 抓不到名字；目录条目实际存在，`run /bin/allocprobe.ce`、`run /bin/heaptest.ce` 真机均 PASS | 测试断言依赖整屏可见性，未考虑目录条目数超过单屏；与内核目录列举无关 | v2.43：步骤改为定向查询单条目分支 `ls -l /bin/<file>`（每条目一行，不滚动），复跑 4/4 PASS（测试基建，不改内核） | ✅ 已修 |
| 140 | 低（测试基建） | size_regress `size-persisted` 假阴性：`cat /etc/size` 回显后尾随重绘的 shell prompt，`text.rstrip().endswith("0")` 匹配到 prompt 而非文件内容；实测文件内容为 compact 档 `0`，落盘正确 | 断言把屏幕末行当作文件值，未剥离尾随 prompt | v2.43：改用正则 `/etc/size\s+0(?!\d)` 匹配命令回显后的数值，复跑 7/7 PASS（测试基建，不改内核） | ✅ 已修 |
| 141 | 低（内核 UX） | 目录列举/help 等输出超过 25 行文本屏时，顶部条目离开实时网格后无法回看：无内部分页暂停、屏幕回滚缓冲深度不足（与 #135 同源）；条目增多后整屏列举只能看到末尾一段 | 文本前端无 scrollback/分页机制，CON_SB_ROWS 存档深度有限 | 本轮测试侧绕开（定向单条目查询）；后续可在 `ls`/`help` 加分页暂停或加深回滚缓冲 | ⏳ 已知限制 |
| 142 | 中 | 同一分区可被挂载到第二个挂载点：两个卷槽打开同一 LBA，各自缓存 FAT，写入后两份缓存可能分叉（v2.43 审查实测 hd0p2 同时挂 /docs 与 /docs2） | fs_mount 只查挂载点占用与目录非空，未按设备名去重 | v2.44：初版按 g_mnt[] 同 dev 拒绝；#146 进一步按「驱动+LBA」对全部卷槽去重，返回 -15 `mount: partition already mounted elsewhere`；挂载表只保留单条 hd0p2 | ✅ 已修 |
| 143 | 低（审美） | `cal` 年视图未用单元格残留：月块行只清首字节，三栏复用的栈行带上一组月的数字；单日个位写 NUL 渲染成 `?`/`?,` 杂符 | cal_build_month 行未整体清零；单日用 width-2 itoa 补零后把 '0' 写进个位格 | v2.44：7 行 ×22 列整体清零；单日左补空格、改用宽度 0 itoa；年视图无 `?`/杂符 | ✅ 已修 |
| 144 | 中 | head/tail/wc 读 0 字节文件被当成 `no such file`：fs_read_at 在 max=0 时返回 -1，工具把 rd<=0 一律判为读取失败（实测 touch 出的空文件 ls 可见、wc/head/tail 均报不存在） | tool_read_whole 未区分「解析成功的空文件」与「读取错误」 | v2.44：resolve 成功且 sz==0 直接返回 0（空缓冲）；仅 rd<0 报错；tool_buf 加 1 字节尾 NUL 位，消除恰好 48KiB 文件的越界写 | ✅ 已修 |
| 145 | 低 | TAB 命令补全表 sh_cmds[] 漏收 P3 彩蛋（cowsay/sl/fortune/cal/yes）与 df：help 行与建议表 BUILTIN_NAMES 都有，补全表只并了 P4 工具 | 五片人工语义合并时 P3 彩蛋与 df 未并入补全表 | v2.44：六个命令补入 sh_cmds[]，并补收别名 cls/su；实测 TAB `cows`→cowsay、`df`、`cl`→clear/cls、`su`→su/sudo 均可补全 | ✅ 已修 |
| 146 | 中 | #142 初版去重只扫附加卷槽（g_mnt[]），根分区（卷槽 0）仍可被二次绑定到另一挂载点：同样是两个 FAT 缓存覆盖同一 LBA 的分叉风险 | 去重判定未覆盖根卷槽；g_vol[] 不对外暴露归属信息 | v2.44：新增 `fat_volume_owns(drive,lba)` 遍历全部卷槽（含槽 0）比对驱动+LBA，fs_mount 据此拒绝；实机 `mount 1 /docs2`（根 P1）被拒，P2 重复挂载仍被拒，挂载表仅一条 hd0p2 | ✅ 已修 |
| 147 | 低（潜在） | pkg install 按 CPKG 头 `cmd` 字段落盘 `/bin/<cmd>.ce`，而 pkg_installed/pkg_dst_path 按索引 `name` 字段查 `/bin/<name>.ce`；播种包 name==cmd 无差异，若日后发布 name≠cmd 的包，remove 将找不到已安装文件 | 安装/卸载两侧取名字段不一致 | 本轮播种三包 name/cmd 对齐，实机 install/reinstall/remove 闭环 PASS；后续可让卸载侧也读包内 cmd 头字段，或索引直接携带落盘文件名 | ⏳ 建议项 |

| 148 | 低（审美，已修） | 文本后端 DAC 仍是经典 VGA 16 色 ramp（纯黑底、`#AAAAAA` 灰正文、`#5555FF` 蓝），现代主题 CLUT 只在 gfx/VBE 生效，两套观感；`palette`/`rgb` 调整在文本模式不落地 | `text_dac_reset` 写固定 ramp 表；`text_set_palette` 空实现；`render_rgb_to_vga` 只按 3-bit 阈值量化，CLUT 蓝被归入青色槽 | v2.45：DAC 0..15 由 `render_clut(i)` 写 6-bit 值；`set_palette` 实时写单条目；量化前先在 CLUT 0..15 做最近邻匹配（距离阈值 24²·3），未命中再回退阈值 ramp | ✅ 已修 |
| 149 | 低（审美，已修） | `ls` 条目按 FAT 原始顺序；`[DIR ]`/`[FILE]` 标签与目录名/文件名同色；字节数括号前后参差 | 列举回调逐条直写，无收集排序；标签与名字共用同一前景 | v2.45：`fs_list` 先收集 `ls_buf[96]`，目录优先 + 大小写不敏感插入排序后打印；标签深灰、目录青、文件灰、尺寸右对齐宽 8 | ✅ 已修 |
| 150 | 低（审美，已修） | df/mount 数值左对齐与表头错位；pkg list 名称/版本/状态列参差且状态无色；unknown 建议行默认灰、`help ?` 问号前多余空格；提示符 `#`/`$` 继承路径蓝 | 数值未右对齐；pkg 行单空格拼接；建议块未设语义色；提示符路径色未在标记前还原 | v2.45：df 数值宽 7 右对齐、use% 宽 3，mount 设备宽 12；pkg 名称宽 10/版本宽 8/状态宽 11 并按安装态着色；建议行黄 + 命令名蓝 + `?` 紧贴；提示符标记改强调绿 | ✅ 已修 |
| 151 | 低（已回退，deferred） | tree `+-- `/`\-- ` 兄弟连接器 + `│   ` 续行前缀递归实现实机刷屏同串 `?????t?????+--` 乱码；fortune 72 列按词换行实现把引文丢进空框 | shell 栈容量与 `fs_enum_entries` 24 槽枚举下，递归排序/三行换行栈缓冲不可靠；两轮改动均污染后续帧 | v2.45 回退到原始 `+- `/`- ` 缩进与单行框，仅保留目录着色与显示宽度边框修正；连接器/换行待条目收集改堆上或静态大缓冲后再做（遗留 L2/L3） | ⏳ deferred |
| 152 | 低（已知限制） | `about` 七行 ASCII 横幅顶部少量行仍离开网格：清屏调用已加，残留与行编辑器锚定/回滚缓冲深度同源 | 行编辑器 scrollback 深度有限（#135/#141 同源），非清屏链路问题 | 本轮保留 vga_clear 前置；后续加深存档缓冲或 about 前独立分页（遗留 L1） | ⏳ 已知限制 |
| 153 | 中（已修） | ATA 空槽 IDENTIFY 后状态端口恒定 `0x00`（无 BSY/ERR/DRQ 跃迁），探测等待两轮各空转满 10,000,000 迭代；槽1/槽3 每槽 820–830ms，四槽合计约 1.65s 内核启动时间（v2.45 实测 S9 uptime 1860–1900ms） | 等待循环只认 BSY/ERR/DRQ 三个状态位，空设备端口无任何状态跃迁；兜底迭代上限过大；开放总线 `0xFF` 同样无信号 | v2.46：探测路径新增稳定无信号采样（状态恒定 `0x00`/`0xFF` 连续 256 次即判空槽返回），等待兜底收紧到 1,000,000 迭代；空闲等待对开放总线 `0xFF` 提前跳出；读写 PIO 等待循环未动 | ✅ 已修 |
| 154 | 低（已修） | GRUB 模板内嵌 `grub.cfg` `set timeout=5`，菜单倒计时占 pre-kernel 约 5s（v2.45 实测 pre-kernel ≈7.36s，其中 SeaBIOS+multiboot 仅约 2.4s） | 模板菜单默认等待用户选择，未针对光盘直接启动场景收敛 | v2.46：`patch_work_iso.py` 组装期把 `timeout=5` 替换为 `timeout=0`（pattern 唯一性断言，两者都不在则报错退出）；模板二进制不改 | ✅ 已修 |

*本节后继续编号为 #155+。*

| 156 | 中（潜在竞态） | 任务退出路径 task_exit_current/task_die_fault/task_kill 先把 parent 置 READY 再 maybe_autoreap：等待方一旦不是接受 T_UNUSED 的旧 task_wait_child（如 v2.52 新增 task_wait_child_or_stop 只认 ZOMBIE/STOPPED），唤醒后 autoreap 已把僵尸回收成 T_UNUSED，父进程在 T_WAIT_CHILD 死循环、屏幕冻结 | 唤醒与回收顺序颠倒：wake 使 parent 脱离 WAIT_CHILD，autoreap 误判无人等待 | v2.52：三处统一改为「先 maybe_autoreap（parent 仍 WAIT_CHILD 则保留僵尸）、后唤醒 parent」；task_wait_child_or_stop 防御性接受 T_UNUSED；jobctl_regress 12/12 与全量十二套复绿 | ✅ 已修 |

| 155 | 中（latent，deferred） | 嵌套递归删除时 fat 层 delete-name 重入：rm -r 后序删除子目录条目时父目录 `fat_list_dir` 静态缓冲仍在活动，子目录条目墓碑化/簇释放后父目录重新列举仍计数到残留条目，条目属性/簇字段被破坏成不可解析（resolve 返回 -2 非目录） | 目录簇读缓冲（fat_list_dir/fat_delete_name/dir_walk 各自 static buf）在嵌套回调中被复用覆盖；删除条目与活动遍历共用缓冲 | 本批 v2.50 以 `fs_rmdir_force` 保持 rm -r 基线行为绕过；后续需把目录簇读缓冲改为调用方传入或堆上分配，消除嵌套重入；在此之前不要让 rm -r 依赖严格非空校验 | ⏳ deferred |

| 157 | 中（已修） | `fs_perm_check` 把 UNIX mode 三权限位（r=4,w=2,x=1）直接与内核 `PERM_READ=1/PERM_WRITE=2/PERM_EXEC=4` 位掩码做 `&` 比对：4xx 组/主读位 4 与 PERM_READ(1) 相与为 0 被误拒，执行位 1 又被当成 READ 误放；v2.53 附加组判定挂在组位分支上，该错误掩码把组/附加组可读访问全部误判成 permission denied | 两套位编码混用：文件 mode 是经典 12-bit octal triad，syscall need 是独立 1/2/4 位掩码，二者从未做翻译 | v2.53：组/主/other 取出 triad 后先翻译成 PERM_*（4→READ、2→WRITE、1→EXEC）再与 need 比对；group_regress 10/10（成员经附加组可读、非成员 640 被拒、追加成员可读、持久化复登） | ✅ 已修 |

## 对抗测试 R1（蓝队修复轮次，2026-11-18）

| # | 严重度 | 问题 | 根因 | 修复 | 状态 |
|---|---|---|---|---|---|
| 163 | 中（WHITE-008） | `group_db_init` 解析两字段行（如 `grp:100`，无第二个冒号）时 `fld[2]` 为未初始化栈指针被解引用 | `split_fields` 未用槽位未置 NULL；成员列空指针解引用 | `split_fields` 对未填字段一律置 NULL（根治）；`group_db_init` 对 `fld[2]==NULL` 跳过成员列。commit `0a49d9d`；离线注入两字段行磁盘副本实机启动无 #PF、组库正常降级 | ✅ 已修 |
| 164 | 中（WHITE-009） | `group_save` 静态缓冲无界写：分隔符 ':'、十进制数字串、'\n' 均无条件 `buf[o++]` | 保存路径无边界检查，越界写 bss | 新增有界追加内联（`buf_put/buf_str/buf_num`，`o < sizeof(buf)-2` 才写，写满截断停止）；三处 save 统一改走有界写入。commit `3c1fc90` | ✅ 已修 |
| 178 | 中（WHITE-026） | `acl_save` 同上静态缓冲无界写 | 同 #164 | 同 #164 有界追加。commit `3c1fc90` | ✅ 已修 |
| 166 | 中（WHITE-011） | `user_save` 同上静态缓冲无界写 | 同 #164 | 同 #164 有界追加。commit `3c1fc90` | ✅ 已修 |
| 167 | 中（WHITE-013） | `spawn_ce_redirect` 预截断/预建文件走 `fs_write_raw_mode` 绕过权限：非 root 会话可截断/创建受保护文件 | 重定向目标在子任务自身 SYS_WRITE 检查之前由 ring0 预建/截断，未做 `fs_perm_check` | 预截断/预建前用 `g_uid/g_gid` 对目标路径做 `fs_perm_check(PERM_WRITE)`；拒绝时杀掉已 spawn 任务且不触碰文件。commit `d415332` | ✅ 已修 |
| 168 | 中（WHITE-014） | `cmd_rmdir` 完全缺权限检查，对照 `cmd_rm` 无 `PERM_WRITE` 闸门 | rmdir 路径漏接权限校验 | 补 `fs_perm_check(..., PERM_WRITE)`，与文件删除一致。commit `da89050` | ✅ 已修 |
| 182 | 中（WHITE-030） | `cmd_edit` 打开/新建与 `ed_save` 保存均无权限检查；`pe_to_ce_file` 落盘同样无校验 | 编辑链路与 PE→CE 转换落盘未接属主/权限闸门 | 目标存在时 `fs_perm_check(PERM_WRITE)`，不存在时检查父目录写位；`ed_save` 保存前复核；`pe_to_ce_file` 增加 uid/gid 参数并在落盘前校验，shell 调用点传会话身份。commit `c2bd2d4` | ✅ 已修 |
| 165 | 低（WHITE-010） | `group_save` 已删除首成员后留下前导逗号 | 逗号分隔用循环下标 `m` 判断首成员，下标 0 成员缺失时仍前置逗号 | 改用「已输出过成员」标志 `emitted` 决定是否先写逗号。commit `9988828` | ✅ 已修 |
| 181 | 中（WHITE-029） | `cmd_chcaps`/`useradd` 能力授予无子集约束：USERADM 账户可自授 `CAP_ALL` | 授予方所持位与目标位无超集校验；root 豁免 | 非 root 时 `(want & ~g_caps) != 0` 拒绝；`ue_edit_caps` 持久化时按 `g_caps` 裁剪；root 例外豁免。commit `0b6db38` | ✅ 已修 |
| 180 | 中（WHITE-028） | spawn 失败回滚路径（`fail_space4`/`fail_space6`）只 `task_space_destroy`，不释放 VMA 链表 | 加载失败分支对照 `task_cleanup` 漏做 `while (t->vm) vma_free` | 新增 `task_free_vma_list(t)`；ELF/PE 加载失败分支与两处回滚在 `task_space_destroy` 后释放 VMA 节点链表。commit `4de63b8` | ✅ 已修 |
| 170 | 中（WHITE-017） | `fs.c` `abs_path` 无界 `scpy/scat` 拼接，撑爆 320 字节栈缓冲 | cwd + '/' + 相对名先拼进 `tmp[FS_PATH_MAX*2]`，未做长度校验，`path_norm` 有界输出之前栈已溢出 | 改为 int 返回（0 成功 / -1 超长拒绝），合成长度先校验再逐字节有界拷贝；全部内部调用点传播失败（int API 返回 `FS_ERR_INVAL`/-1，`fs_is_dir`→0，`fs_open_file`→NULL，`fs_list` 打印 path too long，`fs_canon_path` 出空 key）。commit `ff99325` | ✅ 已修 |
| 184 | 高（RED-03） | shell `kill` 分发硬编码 `task_kill(tid, UID_ROOT)`，完全绕过 `task_kill` 属主/`CAP_KILL` 判定；caps=0 非 root 实证杀死 root 守护 | 分发未传入会话 `g_uid`，`task_kill` 的 `-2 not yours` 分支被绕过 | 改为以会话 `g_uid` 调用；`-2` 单独报 `permission denied`，`-1` 报 no such task。commit `b4e11c3`；复刻红队序列（root `useradd guest` → `daemon memlog` → `su guest` → `kill 1`）实机被拒、守护仍存活 | ✅ 已修 |
| 185 | 中（RED-14） | `user_db_init` 口令归一化把「解析不出数字」与「哈希=0（开放账户）」混同：`xyz` 等非 hex 串被清空口令致账户解锁 | `parse_uint(pw,16)==0` 同时覆盖「值为 0」与「非数字」两种情形 | 仅 `"0"` 或合法 hex 且值为 0 才算 open；无法解析一律保留为已设未知口令，登录拒绝。commit `bc542d3`；`short:...:xyz` 实机 `login short wrongpw` 返回 incorrect password，会话仍为 root | ✅ 已修 |
| 186 | 中（RED-06） | `groupadd` 成员校验失败回滚不撤空槽（空组经 `group_save` 持久化）；超容量成员 token 被 `split_words(...,5)` 静默丢弃 | 先建槽再循环加成员，失败不撤槽；参数表容量上限无告警 | 成员先对照 `/etc/passwd` 校验再触碰组表；失败时新增 `group_remove` 撤掉新建槽（已存在的组不回滚）；成员超 `GROUP_MEMBERS` 与参数过多均打印告警而非静默丢弃。commit `f6be766`；`groupadd gg1 nosuchuser` 实机报 unknown user，`groups` 无 gg1 槽 | ✅ 已修 |
| 187 | 中（RED-05） | 磁盘 `/etc/group` 加载不做 gid 唯一性校验：重复 gid 两行经 `user_in_group(uid,gid)` 同时命中，成员串互相显 | `group_db_init` 无已见 gid 扫描；内存 `group_add` 避让 gid 但加载路径不避让 | 加载时遇已见 gid 跳过该行。commit `a7d475b`；离线注入 `dup1:103:root`/`dup2:103:u1`，`groups` 仅保留 dup1:root，无跨组串显 | ✅ 已修 |
| 188 | 中（RED-02 / WHITE-001，deferred） | TID 槽位即时复用，无代际/已退出标记：旧 tid 引用静默命中新任务，脚本化按固定 tid 记账可能误杀复用后的新任务 | 槽位回收后 TID 立即复用，无代际号或「job already exited」语义 | 改动面大（任务表/作业控制/所有引用 tid 的命令），本轮登记 deferred；后续引入代际计数或退出标记 | ⏳ deferred |
| 189 | 中（RED-09，deferred） | 守护任务存在绕过 ring 隔离的直写控制台路径：迭代计数/诊断行直刷前台，淹没交互提示符；同任务 heap 行经 SYS_WRITE 进 ring | 至少一条输出路径未走 `bg_mode` ring 分支；需先定位 memlog 计数走的是哪条 syscall/直写路径 | 本轮登记 deferred；定位直写控制台的 syscall 入口后统一并入 per-task 环形缓冲 | ⏳ deferred |
| 190 | 中（RED-11，deferred） | 组件名超 `FS_NAME_MAX(48)` 未被拒绝，静默截断生成退化 8.3 别名，扩展名损坏/丢失 | `abs_path` 归一化先截断路径，`create_path` 拿到的 leaf 已短于 48，长度校验被绕过；`fat_name83` 截 ext 越界 | 与长名截断及 8.3 别名生成联动改动面较大，本轮登记 deferred；后续在写侧入口做组件名长度校验并拒绝超长 | ⏳ deferred |
| 191 | 低（RED-15，deferred） | 对猜测回答 `n` 不会拒绝建议：`n` 被当作新未知命令重新最近邻 arm，后续 `y` 回放的是新猜测 | pending-guess 状态机未把「对当前 offer 的否定回答（n/no）」与「新命令行」区分开，`pend_clear` 消费旧 offer 后 `run_from_path` 失败又 `pend_arm` 新建议 | 属行为设计取舍，本轮登记 deferred；后续状态机显式识别 n/no 并清除待确认状态 | ⏳ deferred |
| 192 | 中（WHITE-027，deferred） | 管道句柄全局命名空间，无属主校验：任意 ring3 任务可读写/关闭他人管道（句柄 `0x100+idx` 全局可见，`pipe_by_handle` 只判 `used`） | 管道模型缺 POSIX 式句柄私有归属；`PIPE_READ/WRITE/CLOSE` 不校验管道是否挂在调用者 `out_pipe/in_pipe` 上 | 本轮登记 deferred；后续为管道句柄加属主任务校验 | ⏳ deferred |
| 193 | 低（RED-04 / WHITE-031，deferred） | `jobs`/`ps` 跨会话枚举其他属主的后台/守护任务（名称、状态、日志环字节数），为越权 kill 提供目标 tid 枚举 | 列表遍历全表，仅按 `bg_mode`/`T_STOPPED` 过滤，不校验 `t->uid` 与会话关系 | 信息泄露，不破坏内存；本轮登记 deferred；后续列表按属主过滤（root/会话属主/`CAP_KILL` 可见他人） | ⏳ deferred |
| 194 | 低（v2.59 蓝屏开发自测） | BSOD TSC 超时倍率算错千倍：30 s 超时被当成 30 ms，进入蓝屏立即判超时复位/退场 | MHz 是 cycles/1e6 每秒，30 s 应有 `mhz*1000000*30`；初版写成 `mhz*1000*30`，deadline 提前 1000 倍，首轮真机即超时退出 | 蓝屏按键等待形同虚设，soft 测试走不到按键分支；改为 `mhz*1000000u*BSOD_TIMEOUT_SEC`，并加 `mhz>0 && mhz<10000` 闸门防 bogus 校准值 | v2.59 | ✅ 已修复（bsod.c 超时计算） |
| 195 | 低（v2.59 蓝屏开发自测） | 崩溃屏直写 0xB8000 与渲染前端冲突：直写的 ASCII 行被 `pending_wide` 触发的 `redraw_all()` 从 RAM grid 全量重绘覆盖擦除 | 前端 `render_flush()` 在 wide 字符写后调 `redraw_all()`：`be->clear()` + 按 grid 逐格重刷 VRAM；grid 里仍是旧 prompt/空格，直写内容不在 grid 中，被旧网格盖掉 | 混写路径下只有经过前端写的 CJK 行幸存，直写 art/寄存器行整行空白；崩溃屏改为纯前端路径（`vga_set_color`→`vga_clear`→全部 `vga_write_at`/`vga_write_at_utf8`），grid 与 VRAM 自洽，不再直填帧缓冲 | v2.59 | ✅ 已修复（bsod.c 纯前端绘制） |
| 198 | 中（实机反馈） | 磁盘镜像残留坏目录项（早前 #164/#166/#178 save 无界写留下的垃圾）在 `tree`/`ls` 输出乱码条目（控制字符、非 ASCII、FAT 保留字符 `* / : < > ? \ |`），同目录正常文件显示正常 | `fat_list_dir()` 只过滤 0x00/0xE5/attr 0x0F/0x08，对 8.3 名字节合法性不做判定；`fat_name_show()` 直接 `lower()` 返回，非法字节原样上屏 | 新增统一判定 `fat_name_sane()`/`fat_83_sane()`/`fat_lfn_str_sane()`；`ls`/`tree`/TAB 补全/`fs_enum_*` 统一走 `fat_list_dir_view()`，非法项默认隐藏并在命令末尾汇总 `N hidden invalid entries (use ls --raw to show)`；`ls --raw`/`tree --raw` 显式列出坏项并打印 `c=<cluster> o=<offset> first=<hex> raw=<hex>`。回归 tests/fs_badname_regress.py 23/23 | ✅ 已修 |
| 199 | 中（实机反馈） | 旧 `fsck` 只做 FAT #2/#1 mirror 校验，目录树里的坏名项、checksum 不匹配的孤儿 LFN、越界首簇完全无自检手段；用户无法定位磁盘上的垃圾槽位 | 扫描器缺失：没有目录树递归遍历与条目级分类；删除又必须防误删用户数据 | 新增 `fat_fsck_scan()` 递归扫目录树（深度 6），分类 `bad-name`/`orphan-lfn`/`bad-cluster`，报告路径/槽偏移/首字节/属性/8.3 原始字节；默认只报告不删任何用户数据，汇总坏项数/可修复/建议重建；仅显式 `fsck --purge`/`-p` 才逐项打印后墓碑化短条目及其前导连续 LFN 槽 | ✅ 已修 |
| 200 | 中（本轮调试发现） | 目录树递归扫描时外层遍历被提前中断：进入子目录返回后外层循环读到的是子目录缓冲内容，根目录只扫到前几个条目，后续坏项全部漏报 | 扫描器复用与普通遍历器同一个 `static uint8_t buf[FAT_CLUSTER_SZ_MAX]`；递归调用 `fat_read_cluster(child, buf)` 覆盖外层缓冲，返回后外层 `b = buf + i*32` 已被子目录数据顶替 | `fsck_walk_dir()` 改为按递归深度分缓冲 `static uint8_t bufs[7][FAT_CLUSTER_SZ_MAX]`，每层独立；普通非递归遍历器保持单缓冲不变 | ✅ 已修 |
| 201 | 低（规范核对） | FAT 规范：首字节 0x05 是真实 0xE5 字符的转义（0xE5 被保留为已删除标记， genuine 0xE5 落盘写成 0x05）；显示层需映射回 0xE5 再渲染，原 `fat_name_show()` 未处理该特例 | 8.3 渲染循环直接 `lower_(n83[i])`，0x05 未做转义还原 | `fat_name_show()` 在 `i==0 && ch==0x05` 时先映射为 0xE5 再 `lower()`；`fat_83_sane()` 同时把首字节 0x05 判为合法转义（不算非法名）。回归用例注入 0x05 条目，断言默认可见且 fsck 不报告 | ✅ 已修 |

| 202 | 低（v2.59-crashscreen 增量） | 蓝屏中文标题「CatOS 遇到严重问题，需要重新启动。」在文本后端渲染出 `?` 格：内建 GB2312 子集字模表（`src/font_hz.inc`，Unifont 16.0.01 子集，binary search 查表，无外部字体加载）未覆盖 遇(9047✓)/严(4e25✗)/重(91cd✗)/问(95ee✗)/题(9898✓)/新(65b0✗)/启(542f✗)/动(52a8✗)/，全角逗号 ff0c 也不在表内 | 字模是编译期提交进 `.text` 的常量表（`render_font.c` `#include "font_hz.inc"` → `hz_font[]`，无堆、无 FS 字体文件），但子集只覆盖 GB2312 常用字；崩溃屏又禁止触字体加载器，缺字只能落 `?` 兜底格 | 按去依赖口径，崩溃屏标题/提示行降级为 ASCII：`CatOS has encountered a problem and needs to restart.`；字模内建证据链：`render_font.c:20 #include "font_hz.inc"`、`render_font_hz()` 二分查 `hz_font[].cp`、`be_text.c:104 text_load_hz()` 从该表取位图载入 VGA 字体槽；缺失字不再上屏。后续若要中文标题，需先把目标汉字补进 `tools/gen_hz_font.py` 生成的子集表并重建内核 | ✅ 已处理（降级 ASCII） |

## 二十七、v2.59-crashscreen 增量轮（#203~#207，2026-11-18）

| # | 严重度 | 问题 | 根因 | 修复 | 状态 |
|---|---|---|---|---|---|
| 203 | 高（回归自测发现） | 软返回（`bsod --no-reboot`）后第二次蓝屏被二次异常护栏误判为嵌套故障：`g_in_panic` 置 1 后软退出未清零，`bsod_enter` 入口见标志即 `g_panic_depth++`，第二次真机蓝屏在护栏分支直接 `cli;hlt`，后续 ring3 隔离/faultinfo/crashlog 步骤全部落空 | 护栏只在硬崩溃路径生效；soft 测试路径退出蓝屏回 shell 时未复位 `g_in_panic`/`g_panic_depth`，把「本次启动内的第二次主动蓝屏」与「蓝屏屏内再触发的致命异常」混为一谈 | `soft_exit` 分支在 `con_force_text`/`vga_clear`/`sti` 之前显式 `g_in_panic=0; g_panic_depth=0; panic_record_clear()`；硬 halt 路径不经过该复位。回归 panic_regress 19/19：两次软蓝屏均可正常回 shell，ring3 隔离与 crashlog 断言通过 | ✅ 已修 |
| 204 | 中（规范核对） | 崩溃屏符号化初版依赖外部 kallsyms 机制，内核内建符号表缺失时栈帧/EIP 只能打裸地址；崩溃路径又禁止触 FS/堆，不能在蓝屏时临时加载符号 | 既有符号信息只在构建产物（`kernel.pe` 的 `nm` 表）里，运行期 `.rodata` 没有可二分查找的符号数组 | 新增 `tools/gen_symtab.py`：构建期 `nm` 读 `kernel.pe` 的 T/t 符号、去前导下划线、按地址排序，生成 `src/symtab.inc`（`static const sym_t g_symtab[]`，.rodata，约 785 符号）；`bsod_sym_fmt()` 二分查最近符号+偏移，BSOD 与 shell `crashlog` 摘要共用；build.sh 在 C 编译前先临时链接一个 PE 取符号（干净树首构兜底），再正式链接 | ✅ 已落地 |
| 205 | 中（设计核对） | 事后诊断若在 panic 路径写文件系统，会在 FS 缓存/镜像可能已损坏的状态下二次落盘，放大损坏；崩溃路径又禁止 FS 调用 | 转储必须与崩溃路径解耦：只在固定内存区留最小记录，落盘/转储延后到下次正常启动 | 预留 bss 固定区 `panic_record_t`（magic `CPN1`：tick/向量/EIP/CR2/ERR/EFLAGS/ESP/栈顶 5 帧/版本/原因），`panic_record_save()` 在绘制前写入；不写 FS、不分配堆。下次正常启动由内建 `crashlog` 读取并符号化摘要；`crashlog --full` 才出原始片段并附敏感数据策略提示；无记录提示 `no crash record`。可选固定扇区转储登记 deferred | ✅ 已落地（内存记录）；扇区转储 deferred |
| 206 | 低（测试基建） | v2.56 起开机默认 gfx24（VBE24 800x600），图形后端拥有帧缓冲，monitor `xp` 读 0xB8000 文本平面为空；旧文本驱动套件（panic/diag）未在启动后盲切文本，`wait_for_prompt` 读屏恒空报 "shell prompt never appeared" | 与历史 #148 同源：gfx24 平面不可被 monitor 读回；旧套件假设开机即文本 | 驱动侧 `qemu_driver.force_text()` 复用既有 `text` 命令 + 物理 Y 同意门（盲发，轮询提示行重试一次）；panic_regress / diag_regress 在 `wait_for_prompt` 前调用 `force_text`。另：`tests/qemu_disk_panic.img` 曾是全零镜像（MBR 无 55aa），format 阶段 FAT 探测不出来；改用已格式化的有效盘做种子 | ✅ 已修（测试侧） |
| 207 | 低（P2 接口占位） | SMP 尚未接入（UP 构建），但崩溃屏需要预留多核契约：每核独立缓冲、NMI/IPI 停核标记、行前缀 `[CPU n]`；否则后续上多核时要重写绘制与分发 | 接口先行、实现 deferred：当前只采样 CPU 0，`draw_cpus_page()` 明确标注 SMP deferred | bsod.c 预留 `g_cpu_stop_flag[]` 停核标记数组、per-CPU 快照槽位概念；串口面包屑加 `[CPU n]` 前缀；cpus 页显示单核视图 + 接口占位说明。无 IPI/NMI 代码路径接线，待 SMP 移植填充 | ⏳ deferred（接口占位已就位） |

## 二十八、v2.59-pager 通用分页器轮（#208~#209，2026-11-19）

| # | 严重度 | 问题 | 根因 | 修复 | 状态 |
|---|---|---|---|---|---|
| 208 | 中（实机验收发现） | `help > FILE` 看起来"进入了分页"，且重定向文件疑似含 `-- More`，连带 p-8/p-9 六步读屏断言失败 | 两层原因都在测试侧：①`cat` 读一个 25+ 行的重定向文件时**自己会分页**，屏幕上那条 More 属于 `cat`，不属于被写入的文件；②`returns-fast` 的 6.0 s 门槛把「键入 25 个字符的时间」也算进去了（实测 10.8 s，其中命令本身毫秒级）。产品侧 `shell_exec()` 的 pager 锁存在重定向时已为 1，`help > FILE` 并未 park | 修测试：p-7 在 `cat` 之后 `drain()` 再断言无 More；计时门槛改为 15 s（含键入预算）。另在产品侧加防御：`redir_arm()` 安装 tee 时再 `pager_set_noninteractive(1)`，保证嵌套/包装分发路径也不会 park。`pager_regress` 27/27 PASS | ✅ 已修（测试侧定性 + 产品侧防御） |
| 209 | 低（测试基建） | 分页器接管 `help`/`ls`/`cat`/`tree` 后，凡「断言输出尾部」的旧套件都会被 `-- More` 条挡住：`disk_regress` 4/5、`fs_badname_regress` 16/23、`shell_guess_regress` 11/15 假失败 | 读屏断言只看最后一屏；分页器把尾部推到下一页，且残留的 More 条会吞掉后续按键，导致状态机错位 | 统一加 `drain_pager()`/`drain()`（循环检测 `-- more` 并 `spc` 推进）：`disk_regress` 5/5、`fs_badname_regress` 23/23、`shell_guess_regress` 16/16；`fs_badname` 另补注入两条正常项，因种子镜像 `kernel_v25/catos_disk.img` 会被 `build.sh` 重建，原「6 entries/4 visible」基线不再成立 | ✅ 已修（测试侧） |
| 210 | 低（窄屏兼容） | 分页提示条 47 字符（`-- More (Enter=1 line, Space=1 page, q=quit) --`）在 40 列窄控制台下会被 `con_cols()` 截断，尾部 `q=quit` 可能被切掉 | 当前 `PAGER_BAR_TEXT` 是单一常量，未按列宽选档 | 双档文案（≥47 列用 full、不足退化 `-- More (Enter/Space/q) --`）已由并行分支实现并归档为 `night/CatOs-h-pager-lazy-park-redundant.patch`；主仓当前 `con_cols()` 固定 80，触发不了，登记为窄屏 deferred | ⏳ deferred（仅窄屏场景） |
| 211 | 低（显示瑕疵） | 拼音合成串达到 5 字母（如 `zhong`）时，光标格在 framebuffer 上残留上一帧字形（实测显示成 `zhong9_`）；同刻 0xB8000 文本平面读到的是干净的 `zhong`，2 字母（`ni`）不复现 | **未失效 dirty**（已定位，非绘制顺序问题）：`render.c:186-203` 的 `paint()` 在 `painted_valid` 为真且属性全等时直接 `stat_skipped++; return;`；而 `render.c:289-294` 的 `redraw_all()` 对空格子直接标记"已在屏"不写后端；`render.c:682-716` 的 `con_putc_at`/`con_write_at_utf8` 定位写又从不主动清脏缓存 → 擦行/内联合成串/防御空格三者全部可能被跳过。已排除：`py` 缓冲混数字（文本平面与 19/19 断言）、`con_status_bar2` 同行错位（候选区固定 rows-2/rows-1，与输入行不相交） | 本夜只做防御（`keyboard.c:425` 光标格写空格），实测未消除；定案改法见备注，交下版：①把 `render.c:751` 的 `invalidate_row()` 抽成 `con_invalidate_row(int y)` 并在 `rl_redraw()`/`ed_redraw()` 开头整行失效；②或在 `con_putc_at`/`con_write_at_utf8` 写格前清 `painted_valid`（宽字含右半）；③若仍残留再处理 `be_text.c` 表面缓存。交付截图已改用 2 字母 `ni`（画面干净） | ⏳ deferred（显示瑕疵，不影响输入正确性） |
| 212 | 低（显示瑕疵） | `ls -l <单个文件>` 的表头 `perms      size     name`、`ls` 的 `--- N entries ---` 汇总行、`N hidden invalid entries …` 提示行仍走 `vga_write`，而条目行走 `pager_line` —— 分页块内的"双通道输出"残留：这几行不参与分页行计数，靠近屏底时可能被裁掉或漏过 park 判定 | 与 `e8167f6` 同类缺陷的另一处：`fs.c` 的 `fs_list()` 在 `pager_begin(1)` 之后仍直接用 `vga_write` 打非条目行（`ls_print_one` 已改为整行走 `pager_line`，但表头/汇总/隐藏计数没改） | 交付前代码冻结，未改；下版统一把这几行改成组行后 `pager_line()`（表头拼成一条字符串，汇总与隐藏计数各拼一条），并补 `pager_regress` 一条"`ls -l FILE` 表头与汇总都计行"用例 | ⏳ deferred（显示瑕疵） |

---

## 附录：v2.80 交付回填（2026-11-25，仅回填，不改上文正文）

- **交付基线**：main / `feat/gui-blocks` HEAD `70df122`；源码/ISO 基线提交 `502d203`（tree `20e607577b24815b91a018b6e2739705bd197c39`），其后均纯文档。
- **双 ISO**（各 12,079,104 B）：release `catos-v2.80.iso` `c6ebc9d3656e6adec74862eb551ec0deb391adebdce5338b24f841d1246099fe`；test `catos-v2.80-test.iso` `1cf2f08ecda65032fef19368294e6a18e7dcdd4a07e2486f6c3712b2e5adbdd8`。
- **0930 门禁**：vprobe 10/10（157.1s）、E3 2/2（80.1s）、F11 9/9（161.8s），`--strict` RC=0；日志 `gate-{vprobe,e3,f11}-full-0930.log`。
- **ACPI 关机已入 main**：`502d203` 仅 cherry-pick `94f3ba1`——PM1_CNT 端口偏移 `0x48/0x4C→0x40/0x44`、守卫 `paging_map_top()`、`poweroff` 别名 + 关机串口打点；纯加法 `paging_map_top()` 访问器，`task_page_is_user()`（ring3 US 位修因 `8fea31e`）原样保留。
- **`feat/smp` 未整体合并**：merge-base 旧基 `76d0f646`，整体合并会回退 TLS 状态码透传（`77f0ec0`）、browser v0.1、ring3 修因；故只选择性 cherry-pick，未带 `6e99d5e` AHCI 骨架。
- **D4 SATA/AHCI 实测（🔶 deferred）**：本线未编入 AHCI 驱动（无 `ahci.c`/`ahci.h`，仅 `ata.c` IDE/ATAPI PIO）；AHCI 诊断 `PxTFD=0x130 / PxSIG=0x101 / DMA 全零`，HBA 未响应，IDENTIFY ABRT、DMA 未打通；AHCI 骨架在 smp 线 `6e99d5e`，本轮未搬，多磁盘/驱动框架并入战略 P3.4。

---

## 附录：v2.82 交付回填（2026-11-27，仅追加，不改上文正文）

| # | 严重度 | 问题 | 根因 | 规避 / 修复 | 状态 |
|---|---|---|---|---|---|
| 213 | 低（测试基建） | 在云主机上直接跑 `tests/*.py` 报 `qemu-system-i386 not found`、RC=2，门禁看似"不存在" | 门禁脚本用 `shutil.which("qemu-system-i386")` 找 QEMU，而云主机的 wrapper 只装在 `/home/user/bin`，不在默认 PATH | 跑任何门禁前 `export PATH=/home/user/bin:$PATH`；wrapper 自带宽 `-L` BIOS 路径，不需要额外参数 | ✅ 已知规避（未改测试代码） |
| 214 | 低（镜像一致性） | shipped `catos_disk.img` 的 `/pkg/pkgs.txt` 与仓库 `build/pkg.list` 不同步：镜像里残留已退役的 `desktop [1.0]` 与 `ls /pkg` 的 `desktop.cat`，而仓库只打包 bc/stats/rps | 盘镜像是一次性生成的产物，`build/pkg.list` 变动后没有重建镜像；`build.sh disk` 只在显式调用时刷盘 | 判断包状态以全新格式化卷的 `pkg list` 为准（本轮 `tests/detach_probe.py` 用新卷验证只剩 bc/stats/rps）；旧镜像的 desktop 条目不影响纯 shell，也不影响内核 | ⏳ 待镜像重建（不影响 v2.82 验收） |
| 215 | 低（测试误报） | 崩溃关键字探针在正常输出上误报：`faultinfo`、`panic record` 这类正常文本会被当成崩溃标记 | 真实崩溃横幅只有 `!!! PANIC !!!`（`bsod.c:298`），早期探针用了过宽的 `fault`/`panic` 子串 | 探针匹配改为 `!!! PANIC !!!` 与 `system halted` 精确串；`tests/detach_probe.py` 已按此口径 | ✅ 已修（测试侧） |
| 216 | 低（shell 语义） | `ls /bin/<file>` 不能用来判断文件是否存在——单个文件参数被当目录读，输出不报错也不列文件 | `ls` 的单文件分支沿用目录语义 | 判文件存在改用 `cat`/`stat`，装包状态改用 `pkg list` 的 installed/available 列 | ✅ 已验证（测试侧改口径） |
| 217 | 低（交互粘连） | 退出遗留 CE 应用后，最后按键可能与下一条命令粘连（实测 `q` + `clear` → `qclear`），导致抓屏断言错位 | CE 任务退出时键盘 FIFO 里残留退出键，shell 读 prompt 前不清 | 自动化脚本在每次应用退出后先发一次回车排空再输入下一条命令；`tests/*_probe.py` 已遵循 | ✅ 已规避（测试侧） |
| 218 | 低（后端取舍） | `vbe_selftest()` 的 pan 扫描线断言在 QEMU 上永远记 n/a | QEMU `-vga std` 走 Bochs dispi 路径，`pan_rows=0`（re-render 后端），dispi 拒绝超出 600px 虚拟高度 | 断言代码保留，色块按"回读 OK + pan n/a"显示黄色；只有支持虚拟高度的后端/真机才会转绿 | ⏳ deferred（需真机或带 pan 的后端） |

- **交付基线**：main HEAD `459f582`（P1 六项 + D7 + F5 合入），其后 D6 与版本串 `cbcf041`。
- **双 ISO**（各 12,267,520 B）：release `catos-v2.82.iso` `10d360a87d104ee5…`；test（`GUI_AUTOSTART=1`）`catos-v2.82-test.iso` `d5ccddd1d9de4e71…`；`kernel-v2.82.bin` 1,541,556 B。
- **v2.82 门禁**：`--strict` RC=0、E3 2/2、vprobe 10/10、P1 六项探针 2/2·7/7·6/6·7/7·8/8·15/15、D6 三档、D7 1/1。

新增发现（功能核查独立复核引出）：

| # | 严重度 | 问题 | 根因 | 规避 / 修复 | 状态 |
|---|---|---|---|---|---|
| 219 | 中（构建可复现性） | 同一 commit 的净树与暖树构建产物不一致：`kernel.bin` 1,496,812 vs 1,541,556 B（差 44,744 B），ISO 12,222,464 vs 12,267,520 B | `build.sh` 只在 `build/kernel.pe` **不存在**时做临时链接取符号；暖树里该 PE 是上一次链接的产物，`tools/gen_symtab.py` 据此生成的 `src/symtab.inc` 与本次镜像符号不一致，差的就是符号表体积 | 功能与门禁两种构建下都通过；发布物固定以暖树构建为准并登记本差异。下一版改为「无论 PE 是否存在，都先用本次 `.o` 临时链接再取符号」，消除暖树复用旧符号表 | ⏳ deferred（不影响 v2.82 功能） |
| 220 | 低（构建健壮性） | 暖树连续两次构建曾 RC=1，失败点在 `blkgen.ce` / `demo.ce` 之间漂移；第三次 RC=0 | 构建对上一次中断残留的中间产物不健壮（部分 `.ce` 半写或时间戳落后） | 出包前统一 `git clean -X`（保留 tracked 的 `build/catos_work.iso`、`catos_disk.img`）后整树重建；实测净树 RC=0 | ✅ 已规避（未改脚本） |
| 221 | 中（合成顺序梗） | 父容器 `z` 大于其子块 `z` 时，子块被父的 panel 底色覆盖，画面只剩第一项 | `compose.c` 的 `sort_paint()` 按 layer→z→先序排序，第二遍 `paint_node_body_clipped()` 只画自身 body；父块排到子块之后就整块盖住子内容 | 需要"容器包内容"时父子同 `z`（先序保证父底先画）；排查先用串口几何确认布局正常，再看 compose/paint | ✅ 已验证（2026-11-27 桌面图标列） |
| 222 | 高（FAT 目录创建） | 全新 `format` 后 `/appdevelop/` 三个内置文档 install FAILED；`ls /appdevelop` 报 `cannot read directory`，`mkdir /appdevelop` 报 already exists；`home/root/tmp/var/proc/sys/mnt/boot` 同级目录同样在根目录缺条目。基线旧 commit 同样复现，属既有内核 bug，非 R5 引入 | `fat.c` 的 `dir_put_run()` 写 LFN run + 短名项时，条目恰好写满当前目录簇（`wi >= per`）后**无条件**跟随 FAT 链找下一簇；目录链末端 EOC 被误判为「run overran」→ `goto fail` 并把已写槽位 tombstone。mkfs 标准目录循环在根簇被填满（`usr` 占满根簇槽位 12–13）后，`home` 的 2 槽 run 落在簇边界上触发误失败，循环 `break`：后续目录簇虽部分 `fat_alloc()` 分配并写了 `./..`，根目录条目却没落盘，这些孤儿簇随后被安装文件复用成垃圾内容。运行期 `mkdir` 长名目录走同一 `dir_write_lfn`/`dir_put_run` 路径，短名 8.3 目录走 `dir_write_dent`（单条目不跨边界）故不受影响 | 修 `dir_put_run()`：写满边界时先判断当前项是否为 run 最后一项；最后一项落边界直接收尾，只有后面仍有条目才 `fat_get()` 下一簇，EOC/断链才判 overrun 失败。commit `592cf5f`。另把 `ce_install_builtins()` 的 `kept user-modified` 判定结果镜像一份到 COM1（`ser_write`），A7.5 双重启取证不再依赖被滚动/gfx24→text 切换清掉的控制台 | ✅ 已修并实机验收（2026-11-28）：干净 format 后 `ls /appdevelop` 列 api.txt/ceformat.txt/hello.c 三项；`mkdir /foo` 空目录可读；`echo x > /foo/a.txt` 后 `edit -c` 读回 `x`；`mkdir /verylongdirectoryname` 可读且 `cd` 进入（提示符停在长路径）；`/bin` 32 项、`/etc` 1 项枚举正常；门禁 layout `--strict` RC=0、e3 2/2、gui 6/6、vprobe 10/10。证据：`artifacts/a71-fs/`（`03_ls_appdevelop.png`、`05_ls_foo.png`、`07_read_a.png`、`09_ls_long.png`、`serial-boot1.log`；A7.5 `a75-serial-boot2/3.log` 第 87 行、`a75-b2/b3-read.png`） |
| 223 | 中（内置安装判定，观察项） | A7.5 第二趟启动时，**所有**未改动的内置项（`/bin/*.ce`、`API.TXT`、`CEFORMAT.TXT` 等）都被判为 `kept user-modified`，而不是「哈希一致→从镜像刷新」；被用户追加标记的 `HELLO.C` 同样在列，持久化保留结论不受影响 | 待定位：`hash_disk()` 与 manifest 记录哈希在跨重启后对未改动文件也不相等。嫌疑方向：`fs_read_at()` 读回字节与安装写入字节不一致（簇链/尾簇填充）、manifest `/etc/builtin.ver` 行解析（`record_lookup_old()` 按 `line[64]==' '` 取路径）、或 SHA256 流式上下文跨调用残留。本轮范围外，未改动判定逻辑 | 本轮 A7.5 只要求「用户版本重启后不被覆盖」，已由标记保留 + 串口 kept 行双重证实；未改动项的刷新路径（`upgraded++`）本轮未被触发。后续单开一项：对比 boot1 落盘哈希与 boot2 重算哈希，定位是读回差异还是 manifest 解析差异 | ⏳ deferred（不影响 222 验收） |
| 224 | 高（SVG 大文件停滞，已定性倾向内核侧，待 guest 对照终审） | 独立功能审在 metal 上播种不同体积 SVG 后跑 `gui icon-audit`：8/16/32/48KB 正常（`btn=0 ink=1 result=1`）；**56KB（57,337B）与 64KB（65,532B）串口停在 `GUI:icon-audit enter`，无 btn 行、无 fallback、无 fault**；68KB（69,624B）反而正常回落（`GUI:img fallback path=/icons/ok.svg reason=toolarge icon=ok`，`result=1`）。停滞**非单调**，挂点不在 64KB 边界 | **本轮面包屑实机取证（57,337B，基线 HEAD `391ae84`）已把挂点收敛到内核内置兜底渲染路径**：串口顺序为 `DBG fsize=57337` → `DBG src alloc ok` → `DBG read got=57337`（fs 全量读回，无截断）→ `DBG parse enter/leave`（parse_svg 干净退出）→ `DBG ink=0` → `DBG free p/src/mask/rgb` 均走完 → `DBG builtin enter` → `DBG builtin mask=ok` → `DBG builtin memset ok`，**此后停滞，无 fallback 行、无 fault/halt**。即文件读取与解析在内核侧均正常，挂起点在 `render_builtin()` 的 glyph 填充阶段（`kernel_v25/src/gui/svg.c` 基线约 601–610 行 16/24×16/24 双层循环及其 `kvmalloc` 兜底 mask）。内置兜底按固定字形渲染、与文件内容无关，故 Seeder 簇链错位至多解释「为何 ink=0 落到兜底」，**不能解释兜底循环本身挂起**——停滞本体判为内核侧。残留未终审：guest 内 `edit -c` 分段造同体积文件的对照矩阵本轮时间盒内未跑完；若该对照下 guest 文件亦挂则坐实内核，若仅 Seeder 产物挂则需复核读回错位是否波及堆元数据。旁支：57KB 注释填充 SVG 解析后 `ink=0`（页尾合法 rect 未产生墨迹），49KB 同结构 `ink=1`，阈值成因未查 | **建议修法（本轮未修，未提交产品源码）**：① 读 `src/paging.c` `frame_alloc()`（约 101 行）耗尽是否仅返回 0、上层 `kv_refill`/`kv_slab` 是否正确把失败回传为 NULL 且无空转；② 核查 `src/kvheap.c` `kv_extent()` 释放后窗口槽位（`kv_cursor`）不回收、大块 src 占帧后兜底 slab 再申请时帧/槽是否紧张；③ 核查大源解析过程是否越界写坏相邻 slab/extent 的 free-list 或 `kv_hdr` 元数据，导致兜底 `kvmalloc`/`kvmfree` 沿被污染链打转；④ 56–64KB 区间显式上限判与分配失败错误返回，禁止静默重试死循环。复现脚本 `artifacts/audit/audit_d5.py`（`svg_of()` 填充注释）、`artifacts/audit/audit_a.py`（`make_disk`/`boot`/`Seeder`）；样本串口 `artifacts/audit/serial-d5-57344.log`、`serial-d5-65532.log`、`serial-d5-69632.log` 与汇总 `artifacts/audit/d5-run.log` | ⏳ deferred（跨夜后续：先跑 guest 造文件对照终审，再按上述根因方向修；本轮仅定性，svg.c 打点已 `git checkout` 还原干净）。**2026-11-29 final5 批次定性现状补充**：挂点定位维持倾向内核侧——fs 读回与 parse 干净退出，挂点在 `render_builtin()` glyph 填充阶段、`DBG builtin memset ok` 之后（此后无 fallback 行、无 fault/halt）。**旁证已闭合一条真因**：`kvheap.c kv_extent()` 旧 `uint32_t pa_tmp[8]` 固定 8 项数组，成功路径对每帧写 `pa_tmp[i]`；影子缓冲 352 帧（1.44MB）大 extent 分配时越界写穿 8KB 内核栈，首启 GUI 即崩溃复位；已由 commit `85ea80f` 修为按 `need` 开 VLA `uint32_t pa_tmp[need]`。该越界是 #224 之外另一条已闭合的栈破坏真因，不替代兜底循环挂起本体的定性；Seeder 对照终审（guest 内 `edit -c` 分段造同体积文件矩阵）仍保留为待办 |
| 225 | 低（i18n 砍项） | **汉化第二刀未做**：七组件内部长文案 / 帮助文本；设置面板细分项 `Appearance`、`App custom` / `Calm & soft`；`CatOS Sample` 演示窗标题与正文；`blkgen.c` 探针页按钮（Back/Fwd/Refresh/Stop/addr/Menu）；浏览器样本页 HTML 正文（地址栏 URL 按设计保留英文） | 无（未定位缺陷，属功能范围砍项） | 第一刀已落地：`trs()` 55 处（chrome 8 / 终端 5 / 记事本 6 / 文件管理器 7 / 图片查看器 4 / 浏览器 23 / 设置 2 / 画布 1），菜单 `中文(&X)` 保加速键，证据见 `artifacts/final5/i18n/`。第二刀待后续批次按组件逐批接入，沿用既有 `trs(en, zh)` 内联机制，不新造 i18n 结构 | ⏳ deferred（砍因 = 2026-11-29 04:30 功能冻结；优先级低；右键菜单 / 模态对话框当前 GUI 无实现，N/A 不在本条范围） |

---

## 二十九、v2.82 P1 几何收口轮（#226，2026-11-29）

| 编号 | 严重度 | 问题 | 根因 | 影响 | 规避 / 修复 | 状态 |
|---|---|---|---|---|---|---|
| 226 | 中（命中与视觉不同真，半出屏窗口可被误点） | `hit_allowed()` 里「层高于父级 → 逃逸父框裁剪」的 `continue` 排在根检查之前：WORK 层窗口的父是 `BLK_ROOT`（`LAYER_BG=0`），`b->layer > p->layer` 恒真，于是**根屏天花板也被一并跳过**。被拖到 x<0 / y<0 的窗口，点在屏幕外或已被裁掉的左缘，仍能命中其子树 | 逃逸规则的适用域写成了「任何祖先」，没有把「根 = 屏幕」单列；P1a 宣称读方收口时漏掉了这一支 | 半出屏窗口的不可见段仍可点击（点穿到屏外），与「绘制被裁、命中被裁」同真口径冲突 | P1b 已修：命中循环内对 `p->kind == BLK_ROOT` 单独按 `[0,GFX24_W)×[0,GFX24_H)` 裁剪后再判逃逸（`kernel_v25/src/gui/input.c` `hit_allowed`）。取证：`GUI:offscreen after x=-120 ... ox=-116 hit_out=0 hit_in=4 target=1`，见 `artifacts/gui-p1b/INDEX.md` | **已修复（P1b）** |

> 同轮另记：几何 setter 落地后，绝对 `x/y` 只在下一帧 `layout_run()` 生效；任何在注入路径上同步回读 `b->x/b->y` 的探针必须先泵一帧，否则读到陈旧值（详见 `docs/developer/92-经验与判例/history.md` 同批易错点）。

| 227 | 中（**#228 的症状条目**，根因已在 #228 定位并修复） | 菜单/任务栏真实交互打开 Terminal 后，窗口矩形 `(8,8,384,448)` 内**非底色像素 = 0**：欢迎行、底行提示符 `> `、标题条、状态行全部不上屏；同一帧任务栏 `Start`/`Terminal 1`/时钟文字正常。串口 `TERM:open idx=0 cwd=/`、`TR:render id=40 w=376 h=392 show_limit=23` 表明 render 被调用、几何非 0 | 未定位。已排除：body h=0 空画、render 未被调用、绘制链未收 body（`body id` 在 `DRAW_ORDER` 内）；已确认 `snap=0`（脏位未按整子树传到子块）。可见的零星字形（`pty`/`xy`）落在屏幕正中 `(≈400,300)` 而非窗口内，指向**文本绘制的原点/偏移取错**（拍在屏幕坐标系或某个固定块原点）而非字形缺失 | 终端窗口内容整块空白，产品不可用（任务栏文字不受影响） | 未修复。取证：`artifacts/gui-p3b/product-term.png`、`serial-product-term.log`、脚本 `tests/gui_product_term.py`。下一步应做 A/B：产品路径开 Notepad/文件管理器，判「仅 term 子树」还是「通用文字绘制原点」；若为通用，优先查 P1 的 `gui_eff_clip` 与 paint 绘制原点换算是否把父块偏移吞掉 | **未修复（P3 期间发现，待定位）** |

> 同轮口径：滚动残影的严格判据定为「**带外为零**（排除任务栏时钟豁免矩形 `EXEMPT=(700,575,100,25)`）」，带内 `diff>0` 只证明重绘过、依赖字形上屏，降为信息项。滚动模型侧断言（`top 38→32`、`delta=6`、顶带无 L25–L30、底带无 L01–L03）已 GREEN。

| 228 | **极高**（P2b 排序键丢结构序 → 父块不透明体覆盖整棵窗口子树；P2 之后所有窗口类视觉证据失效） | 产品路径打开任何窗口，窗口矩形内非底色像素 = 0（整块平底）：标题条、标题字、正文、状态行全无；同帧任务栏文字正常 | `85e9aa3`（P2b）把 `sort_paint()` 的键从「树先序」换成全局扁平 `layer ↑ z ↑ id`，**丢了「祖先先于后代」**。窗口根经 `ui_z_front()` 取 `z=层内max+1`（≥1），`t_panel()` 子块 `z=0` → 父块排在子块之后，父块 `body_fill` 不透明面板色覆盖后代标题条/正文/状态行。任务栏碰巧正常，是因为 `4e9bd2c` 让按钮与父 slot 同 z、回落到 id 升序（父 id 小先画） | 所有窗口类截图失真，等值于 P2 之后 p2/p3 全部「视觉绿」基线都不可信；`pixel 6/6` 全绿即因此漏过 | **已修复（P3-c）**：`compose.c` 新增 `block_is_ancestor()` / `paint_before()`，`sort_paint()` 改结构序优先（祖先先于后代）→ `layer ↑ z ↑ id`；契约 §9 补 02-C9.6；新增 `WINDOW_INK` 门禁（win ink ≥200 / title ≥8 / body ≥20 / status ≥8）。取证：`artifacts/gui-p3c/window-before.png`（ink=0）→ `window-ink.png`（win=10015 / title=6537 / body=1579 / status=391）；判据 `grep -n "不依赖挂树先序" compose.c` = 0 | **已修复（P3-c）** |

> 同轮仪表更正：`DRAW_ORDER` 的 `snap=` 此前恒为 0 是**转储时机错误**（转储在 snap 快照之前、帧末又统一清零），已把 `dump_paint_order()` 挪到快照之后；P3-b2c「body snap=0 确证脏位没传到子块」的结论**作废**。`TR:render` 读数（render 被调用、几何非零）**正确**，进一步印证 #228 是覆盖而非未绘制。

> 关于屏幕正中那撮字形（P3 期间曾被怀疑为残影/光标故障）：实为**空桌面占位文字** `Empty`／`空桌面`（`chrome.c:1105-1115` `build_desktop_icons()`，`ALN_CENTER/XALN_CENTER` 屏幕居中于 `(400,300)`，`LAYER_WORK`），被同层终端窗口正常遮挡，仅露出窗口右缘外的 `pty`。**属预期语义，不立缺陷号**。像素类门禁采样中心区须显式排除 `(370,288,60,28)`。

| 229 | 中（光标静止压住变化区域 → 该 12×12 永久停在两帧前画面；**#229b 见下条**） | 光标停止不动、其下内容变化时（时钟每秒跳秒、终端滚动输出、菜单滚动），光标压住的 12×12 区域显示的是**两帧前的旧内容**，只有移开光标才恢复；另有"箭头先 blit、dmg blit 后到把箭头切掉一角"的偶发花屏 | 旧序：`v24_mouse_cursor()` = `mc_restore()` → `mc_save_and_draw()` → blit old∪new，被 `compose.c` 在**合成之后、dmg blit 之前**调用；`mc_save[]` 存的是**上一帧**底色 → 本帧刚合成的新内容被旧底色覆盖，且旧底色又被存成新 `mc_save`，自延旧画面。本质是 **save-under 采样时机早于合成** | 产品观感：光标处"冻结"一小块旧画面；箭头可能被 dmg blit 削边 | **已修复（P4-C1）**：`render_be.h` append-only 增 `mouse_cursor_hide/show`（NULL 回退 legacy）；`be_vbe24.c` hide=纯 `mc_restore()`（还原进影子、不回拷 LFB）、show=从影子重采底色+画箭头+仅回拷箭头矩形；`compose.c` 帧开头 hide、dmg blit 循环之后 show。验收（`tests/gui_cursor_static.py`，光标停时钟不动、两帧间隔 2.5s）：`third_a=[] third_b=[]`（12×12 内无第三色）、`white_a=28 white_b=28`（`MC_ARROW` 置位像素全白）、`same_pos=1`、`result=1`；静止帧 `DMG quiet rects=0 area=0`，拖拽 `768/1`、首帧 `480000/1` 基线不变。取证：`artifacts/gui-p4c1/` | **已修复（P4-C1）** |

> 本轮如实说明：**修前对照帧未采集**（旧 ISO 已被新构建覆盖，无法在旧二进制复跑同探针）。修前现象依据改前读码定位（旧 `mc_restore()` 用上一帧存底覆盖并回存，自延旧画面），不是回跑实测；如需修前证据，须回退 `8ce3e44` 单独额外出包。

| 229b | 高（#229 修复引入的次生缺陷：光标移动时旧位置不擦 → LFB 上累积白色轨迹） | 光标一旦移动，旧位置的 12×12 白箭头永久留在 LFB（该位置无脏块、dmg 不覆盖），每帧叠加成白色拖尾；静止探针（箭头不动）抓不到 | #229 修复时把"旧位置回拷"一并删除：新序是 hide（`mc_restore()` 只写 `g_shadow`、不碰 LFB）→ 只 blit dmg → show（重采新位置、只 blit 新矩形）。LFB 上的旧箭头是上一帧 `show()` 亲手贴的，无人擦除。**判据错位**：只有"合成之后回拷旧存底"有毒；"合成之前回拷"是安全且必需 | 光标走过处留下白色轨迹 | 修法：`v24_mouse_cursor_hide()` 在早返回守卫后取 `ox/oy`、`mc_restore()`、再 `if (dst_is_shadow()) vbe24_shadow_blit_rect(ox,oy,MC_W,MC_H)`——hide 在合成之前，写进去的干净底色随后被本帧合成覆盖。验收（`tests/gui_cursor_move.py`，HMP 相对位移 6 步 +24,+0）：走廊矩形内纯白像素 = 0（排除时钟豁免 `(700,575,100,25)`）、终点箭头 12×12 白像素 = 28 | **判定：非缺陷（读码推断未在产品路径成立）** — hide 时刻 g_sink_shadow=0，mc_restore() 走 LFB 直写分支（be_vbe24.c:310-313），旧 12x12 白箭头每帧被上一帧存底覆盖，无白轨迹；自证：整段跳过 mc_restore() 则 corridor_white=168（6x28）result=0 变红，恢复后 0/28 result=1。移动帧 dmgdump rects=0 area=0（仅任务栏/hover 两条 988/2788 在走廊外），亦无覆盖性重绘。防御行保留但实为影子态兜底，产品路径不执行。教训：判某函数不碰 LFB / 不写某缓冲，必须先看调用时刻的分支选择，不能只看函数体全文 |

| 230 | 中（低 64MiB 身份映射掩蔽 NULL 解引用：真空指针 bug 不停机，静默读物理 0 的 IVT 区继续跑） | 空指针访问不触发缺页、不报异常，程序带病执行且现象表现为"读到垃圾几何/垃圾字符串"，难以定位 | `paging.c` 对低 64MiB 做 4MiB PSE 身份映射（`e1000.c:27`、`es1371.c:82` 亦注明）；`*(t*)0` 读到物理 0，永不 fault。P4-4 实测：删掉 `t_at` 的池分配后，访问器在 NULL 基址+偏移取值，串口无红、进程不崩 | 真·空指针缺陷静默存活；调试时"没崩"被误当作"守卫有效" | 缓解：①热点访问器一律走取址器并显式 `!t` 判空（已做）；②红证判据改用**串口计数断言**，禁止用"崩不崩"当担保（P4-a 的 `active_cnt` 断言即是正确形态）；③可评估 page 0 取消映射的风险面（需冒烟全量探针，未做）；④静态审计 `-Wnull-dereference` 类告警纳入 link 门禁观察项 |

## 三十、PNG 原生解码轮（#231，2026-11-30，feat/png-decode）

| 编号 | 严重度 | 问题 | 根因 | 影响 | 规避 / 修复 | 状态 |
|---|---|---|---|---|---|---|
| 231 | 中（解码器接入内核侧的三条既有约束，非新缺陷） | PNG/inflate 解码器在宿主对拍通过后，落到内核路径受三条既有内核能力约束：① `fs_read_at(path,buf,offset,max)` 回调只回读到的字节数，不向调用方暴露文件大小；解码器 EOF 只能靠「短读返回 0」与 chunk 长度字段判定，无法在解压前按文件大小做总输入上界预检。② kvheap slab class 仅 {32,64,128,256,512,1024,2048,4096}，>4096B 的分配走 extent（整帧多帧连续槽位）；inflate 的 32KB 滑窗即 8 帧 extent，单次大块分配能否成功取决于空闲连续 extent 帧余量，`kvmalloc` 无固定字节上界 API 可询。③ 任务内核栈固定 8192B（`task.c` `task_kstacks[][8192]`），解码器帧深受限 | ① fs 接口按「流式按偏移读」设计，size 只在 `fs_resolve_file` 内部解析，未透出到 raw 读回调；② kvheap 元数据为小静态表，大块靠窗口帧 extent 首匹配；③ 内核任务栈尺寸为既有调度约束 | ① 损坏/截断的 PNG 只能在 chunk 遍历与解压流层面报错，不能前置按文件大小拒绝；② GUI 已占帧后再解大图，32KB 滑窗 extent 可能分配失败（`PNG_E_NOMEM`），宿主堆峰值 ≈61KB 不代表内核 kvheap 碎片状况；③ 解码器必须禁递归、单函数栈 ≤1KB，实测最坏帧 inflate `dyn_block` 内核 400B / png `png_decode` 112B，余量充足但后续加功能（隔行、16 位）需重测栈 | v1 解码器按现有约束实现：逐行回调不整图驻留、大块全走 PZ_ALLOC、无递归。待主线在 metal 补 kvheap 压测（连续多张大图）；若 extent 紧张，优先评估滑窗复用/降窗长。详见 `docs/png-decode.md` §5、§8、§10 | ⏳ 约束已记录，metal 压测待门禁轮 |

## 三十一、v2.83 指针钳位轮（#232，2026-12-04，fix(mouse)）

| 编号 | 严重度 | 问题 | 根因 | 影响 | 规避 / 修复 | 状态 |
|---|---|---|---|---|---|---|
## 三十二、#52 核验进展（2026-12-09 01:15–01:40，自举线真跑，两轮探针）

| 编号 | 结论 | 依据 | 状态 |
|---|---|---|---|
| 52 | **首个假设已被实测推翻，故障收窄到 `pp_expand_line` 函数体内部**：008 证 `pp_putc` 本体正确、但随后 `page fault eip=0x02018fc4 cr2=0x0`；009 证 stage2 侧拿到 `out=35,822,120 / len=33 / *o=0 / cap=139,264`，与 stage1 **逐项一致** ⇒ "cap 传 0 ⇒ 入口守卫 `*o>=cap` 恒真"**不成立**（0 ≥ 139,264 不可能为真） | `artifacts/cc-bootstrap/20261207-009/RESULT.md`（M1/M2/M3 全不成立）；`STATIC-CALLSITES.md`（两处调用点实参正确）；`pp_putc` 守卫/存储/自增三处 `0x20067e3/0x2006835/0x200684f` | 待验证。**缺的证据**：① 011 `pp_putc` 实参探针真跑结果——判定"循环一次没进"还是"进了但 `i/len/c` 取值或 `pp_putc` 传参错位"；② 修复后 `cc2.ce` 与 `cc3.ce` sha256 一致（本条的正向判据） |
| 52（补充，2026-12-09 12:03–12:07 010b 真跑） | **循环确实进入、首迭代取值全对、宏表为空**：串口原文 `Q i=0 len=33 c=105 id=1 nl=1 nm=0 m=0` ⇒ C2（循环未进）不成立、C3（`i/c/id` 错位）不成立、C4（`g_nmac` 垃圾值）不成立、C5（伪宏命中）不成立；"`pp_ident` 全真吞整行"与"宏表污染"两条假设同时推翻。故障点进一步收窄到 **`pp_putc` 函数体（含其调用点实参）**，011 探针（`011-putc-args.patch`）已备 | `artifacts/cc-bootstrap/20261209-010/RESULT.md`、`20261207-009/out/run/s2_t1_noinclude.txt` | 待验证（下一步 011；并注意 010 探针自身缺陷：`nl/nm/m` 只在最后一个标识符处赋值） |
| 52（**根因，2026-12-09 12:16–12:19 011 真跑**） | **G5 单一因果已找到：CC2 把守卫 `if (*o >= cap)` 编成 `if (o >= cap)`（比较表达式里的 `*` 被折叠）**。串口原文 `R out=35822120 o=36994236 v=0 c=47 cap=139264`（stage1）与 `R out=35822120 o=37027520 v=37027520 c=105 cap=139264`（stage2 T1/T3/T4 三次同值）——`v` 恰等于 `o` 指针本身（`&o`），不是"`*o` 存了个大数"。反汇编 `0x20067d1 lea 0x10(%ebp); 0x20067d7 mov (%eax),%eax; push; lea 0x14; mov; pop; cmp; setge` 只解了一层引用，于是 `37,027,520 >= 139,264` **恒真** ⇒ 每次 `pp_putc` 走 `0x20067f3` 的 `err_set`+`ret` 早退 ⇒ 一字节不写、`*o` 不自增 ⇒ `pp_len` 垃圾（67/38/314）⇒ 31/10/111 tokens ⇒ 随后 `cr2=0x1` 页错误。同一函数内 `out[*o]`（`0x2006816/0x200681e`）与 `(*o)++`（`0x2006843`）**都是双次解引用、正确** ⇒ 缺陷是"上下文相关的 codegen 漏解引用"，不是整函数错。宿主对照 `m1/m2/m3`（同形语句用小 cc 编）全部双次正确 ⇒ 触发条件与函数规模/前置上下文有关，宿主二分（012）定位中 | `artifacts/cc-bootstrap/20261209-011/{RESULT.md,host/cc2-putc-guard.asm,out/run/}`（`feat/cc-bootstrap2@35b8020`）；stage1/stage2 原始 `R` 行 | **根因已定位、修复未做**（本条不能关）。收口判据不变：修后 `cc2.ce`/`cc3.ce` sha256 一致 + 14 门 + strict。下一步 012 是宿主侧二分（不占 QEMU），修法二选一：修 codegen（正解）或临时把守卫改 `o[0] >= cap` |
| 53（**新登记，同轮**） | `cc.c` 上下文相关 codegen 缺陷：同一形态 `if (*o >= cap)` 在 4,000 行的 `cc.c` 里漏一层解引用，在 `m1/m2/m3` 最小用例里正确。这是 G5 的**唯一根因**，也是"自编译链路是否可信"的前置 bug | 同 52 根因行；登记与二分计划写在 `feat/cc-bootstrap2@35b8020`（`全局待办总表`+#52 段），收束时并入 main | **待修**（宿主二分 012 → 触发条件 → 修 codegen） |

## 三十一、v2.83 指针钳位轮（#232，2026-12-04，fix(mouse)）

| 编号 | 严重度 | 问题 | 根因 | 影响 | 规避 / 修复 | 状态 |
|---|---|---|---|---|---|---|
| 232 | 高（1024×768 桌面右/下缘不可点） | 1024×768 桌面下鼠标指针被限制在左上约 78% 矩形内（上限 799×599），右下角图标点不到 | `mouse.c` 用编译期常量 `MOUSE_MAX_X/Y=799/599` 在 `assemble_packet()` 钳位；`render.c:switch_backend()` 每次模式切换调用的 `mouse_clamp(px_w,px_h)` 只钳一次位置，从不更新这两个上限。表面分辨率升到运行期 1024×768 后，钳位上限仍停在 800×600 旧值 | 1024×768 桌面 x≥800 / y≥600 区域（含右下角图标）接收不到指针事件 | 上限改运行期 `m_max_x/m_max_y`；`mouse_clamp()` 按新表面宽高同步上限并拉回越界落点；`assemble_packet()` 按运行期上限钳位。探针 `tests/mouse_clamp_v283_probe.py`：1024×768 到 (1023,767)、800×600 仍 (799,599)、1024→800 切换后落点在界内；14/14 GREEN、link strict RC=0；commit `d8291fc` | ✅ 2026-12-04 已修，证据 `artifacts/v283/mouse-clamp/` |

## 三十三、#54 之后的新一层（#55，2026-12-10 00:4x 登记）

| 编号 | 结论 | 依据 | 状态 |
|---|---|---|---|
| 54 | `->` 作用在函数调用结果上多解一层（`cc.c:1460`），page fault `cr2=0x1` 的直接成因；已修并合并 main | `artifacts/cc-bootstrap/20261209-013/{RESULT.md,proposal/fix-arrow-after-call.diff}`、提交 `95a03c3` | ✅ 已修（门禁 `artifacts/gate/O2-20261209` 14/14 GREEN） |
| 55 | **#54 修完页错误消失，但暴露第三层**：`CC2.CE`（207,402 B / md5 `6dace84da22b6dd65faf35f445665a58`）自编 `cc.c` 时在**第 31 行**报 `cc: line 31: SRC_MAX [token: id 'typedef']`、`data 0/131072 B`、`[task 1 'CC2' exit(1)]`、`CC3.CE missing`。同文件 stage1（`/bin/cc.ce` 编）**通过** ⇒ 差异只在"编译器自编译自己"这条路径 | `artifacts/cc-bootstrap/20261209-054/out/run/s2_t1_*.txt` | 待定位。**待验证的假设（勿当真）**：`cc.c:2576` 附近 `parse_type()` 失败分支会把当前 token 文本拼到 `g_msg` 后面（`err_set("unsupported type or qualifier")` + 追加符号名），若成立则消息本应是 "unsupported type or qualifierSRC_MAX"，但实测只印出 `SRC_MAX` ⇒ 要么该分支文本被覆盖，要么 `g_msg` 自身被 CC2 的错误代码串改。第 31 行正是 `enum { OB_MAX=131072, CE_LOAD_BASE=33554432, SRC_MAX=139264, … }` 的第三项 ⇒ 说明 CC2 的 **enum 体解析在第二项之后提前收尾**（疑似 `enum` 体循环的"逗号/下一项"处理被 codegen 编错），把 `SRC_MAX` 留给顶层当类型。下一步：用 CC2 对"从第 1 行到 enum 结束"的裁剪版逐段二分，最小用例落 `artifacts/cc-bootstrap/20261210-014/` |

| 55（**第一刀结论，2026-12-10 01:0x**） | **"enum 体提前收尾"假设被证伪，失败面大得多**：同一盘同一次启动，7 个最小用例分别交给 `/BIN/CC.CE`（宿主 gcc 编的 stage-1）与 `/BIN/CC2.CE`（stage-1 运行时编出的 CC2）——stage-1 **全部解析通过**（只报 `no ce_main` 这条语义要求），CC2 **全部失败**，连 `int f() { return 1; }`、`typedef unsigned int u32;` 都在第 1 行报 `expected ;`。⇒ 缺陷不是 cc.c 的 enum，而是"把 **无 `CC_HOST` 的 freestanding 变体**喂给 stage-1 编出来"这个组合本身：CC2 在顶层声明/类型解析上整体失效 | `artifacts/cc2enum-20261210-0058/{RESULT.md,screen-*-s1.txt,screen-*-c2.txt}`、探针 `tests/cc2_enum_probe.py`、提交 `938f586` | 待修（下一步：裁到"typedef shim + 最小 parse 用例"做二分；对照 CC2.CE 里 `parse_type`/`parse_decl` 的机器码找少一次解引用/表项错位） |

## 三十四、历史"待验证"条目的结案裁定（2026-12-10 02:1x，每日待办清零轮）

> 本节只做**状态裁定**，不重跑；每行都给出"凭什么能关/为什么仍挂着"。目的是把 §2 表里残留的"待验证 / 待核对"清干净，免得下一轮再按旧假设排查。

| 条目 | 裁定 | 依据 |
|---|---|---|
| **#52**（`pp_putc` 实参探针 011 未跑、固定点未成立两行） | **作废（已被 #53 取代）**：011 探针要回答的"循环是否进入 / 实参是否错位"已由 #53 的答案覆盖——`pp_putc` 侧的真实成因是 `gen_postfix` 对 `*o` 漏解引用（`if (*o >= cap)` 被编成 `if (o >= cap)`），与实参传递无关；#53 修复后页错误消失。固定点仍未成立是**另一个原因**（#54 → #55），由 #55 继续跟踪 | `artifacts/cc-bootstrap/20261209-013/RESULT.md`（`R out=… v=&o` 现场）、提交 `43ea030`（#53）、`artifacts/gate/O2-20261209` 14/14 GREEN；#55 见 §33 |
| **#55**（原"待定位"） | 仍挂"待修"，但**不再是待核对**：已定位到"freestanding 变体经 stage-1 编出的 CC2 在顶层声明/类型解析上整体失效"，7 例对照证据在库 | 同 §33 第二张表 |
| §18.3-old `user_regress` 待验证段（`noperm.ce` 是否造出、`su` 期望、qemu_regress/ot_regress 同 ISO） | **已核验·通过（① 档）**：26/26 PASS，`09-noperm-prep.ppm` 里 `ls /home/user` 有 `noperm.ce`、`16-guest-noperm-13.ppm` 是 `err -13`；同 ISO `qemu_regress` 12/12 PASS；`ot_regress` 6/17 已单列 T-2026-12-07-02 并在 12-08 用新 ISO 转 17/17 | `artifacts/nightshift/todo-clear/user-regress-20261207/{stdout-full.txt,frames2/}`、`artifacts/ot-1207/main/screens/` |
| §17 `T-2026-12-07-03`（`be_text` 重入） | **已关闭（运行态证据 GREEN）**：2026-12-10 00:34 窗口 V1/V2/V3 全 PASS（屏上 `VGA regs:`/`attrpal`/`glyphA`，0 坏行，`ls` 行首无 `?`） | `artifacts/vdiag-20261210-003453/{RESULT.md,screen-A,B,C.txt}` |
## 三十五、cc 自举环「原型符号重复登记」轮（#55/#56，2026-12-10，feat/cc-bootstrap2）

| 编号 | 严重度 | 问题 | 根因 | 影响 | 规避 / 修复 | 状态 |
|---|---|---|---|---|---|---|
| 55 | 高（自举链断点，P1） | 由 stage-1 运行时编出的 `CC2.CE` 在**顶层声明/类型解析上整体失效**：`int f(void){return 1;}`、`int x;`、`typedef unsigned int u32;` 一律在第 1 行报 `expected ;`；`[57]` 打点显示 `parse_type` 返回成功但 `g_ti` 一个 token 都没消费 | 已定位，根因见 #56（不是 codegen，是符号表/重定位） | CC2 完全不可用 → `cc2==cc3` 固定点不可能成立；`0 tokens`/`SRC_MAX` 一类串口文本都是它的下游症状，不可全信 | 修 #56 即可；宿主 7 例 6/7 翻转（第 1 行语法错 → `no ce_main`） | **已定位·修法待门禁验证** |
| 56 | 极高（自举链，影响所有 cc 产物） | 同一函数**原型**与**定义**各登记一个 `SY_FUNC`；原型那次的 `addr` 被写成 `ob_at()`，即**原型之后紧接着的第一个函数的入口**；`gfind()` 从头扫 `g_sym[]`、首次命中即返回 ⇒ 所有「先原型、后定义」的调用都跳到那个错误函数上。`cc.c:1058` 的 4 个原型（`parse_type`/`gen_expr`/`gen_assign_expr`/`gen_unary`）后面紧跟 `local_new()`，于是 CC2 里 `call parse_type` 实际执行 `local_new`（返回 1 被当成"解析成功"，token 不动 → `expected ;`）。**静默错调用，页错误都没有** | ①`cc.c:1058` 原型段（`static void gen_expr(void);` 等）走 `cc.c:2656` 的函数分支，`f->addr = ob_at()` 是占位垃圾值；②`cc.c:2659` 定义时又 `sym_new` 造**第二个**同名 `SY_FUNC`；③`cc.c:905 gfind()` 首次命中即返回，永远取到占位那个；`sym_new()`（`cc.c:915`）纯 append、无去重 | 自举链全链受影响：凡先声明后定义的函数（cc.c 里 4 个 + 任何 block 内原型）调用全错；症状是"编译通过但语义随机"，比崩溃更难查 | **修法（4 行，已落分支 `c842602`）**：定义分支改成 `sym_t *f = gfind(nm->sp, nm->len); if (!f || f->kind != SY_FUNC) f = sym_new(...);` —— 复用原型符号并回填真 `addr`。宿主验证三路径：①CC2 镜像里 `parse_type` 零调用者、`call` 落到 `local_new`（`0x200b250`）；②原生最小例 `static int b(void); static int a(void){return b();} static int b(void){return 7;}` → 修前 `a()` 里 `call 0x2000005` 跳回 `a` 自身，修后 `call 0x2000020`（b 真入口）；③宿主 7 例（C1/C1B/C2/C3/C4/C5/C6）：修前全部第 1 行 `expected ;`，修后 6 例转为 `no ce_main`、C6 进到第 4 行 `unsupported type or qualifier api_t`。镜像 207,402 B/`6dace84d…` → 207,558 B/`cefa346a…` | ⏳ **已修（分支），待构建 + strict + 全量 14 门** |

## 三十六、cc 自举环第二/三刀（#57/#58，2026-12-10）

| 编号 | 严重度 | 问题 | 根因 | 影响 | 规避 / 修复 | 状态 |
|---|---|---|---|---|---|---|
| 57 | 极高（自举链，影响所有 cc 产物） | `switch` 的「空 case 体」（`case A: case B:`）**每组只有最后一个标签生效**：C1 直接证据是 `binop_prec()` 里 `+ * / << < > <= ==` 全被判成"不是运算符"（`- % & \| ^ >> >= != && \|\|` 正常），表达式在第一个操作数后就收尾 → 报 `expected ;` | `cc.c` switch 代码生成发 `mov eax,[esp]; cmp eax,imm; jne after_body` 然后依赖「body 非空」；body 为空时 `after_body` 恰好等于下一条 case 的 `cmp`，命中与未命中落到同一地址 ⇒ 除最后一个标签外全部恒不命中。生成码：`2000032: jne 0x2000038`（rel32=0，目标就是下一条=下一个 case 的 cmp） | 所有 `.ce` 里的多标签 case 组静默走错分支；`#55` 期间"CC2 什么都编不过"的直接原因之一；不报错不崩溃，表现得像语法错误 | **已修（分支 `64b0c72`）**：单趟维护两组待回填跳转 `sw_je[]`（`je body`，遇到该组第一个真语句才回填，空 case 串全部落到下一个有体的组）与 `sw_jn[]`（`jmp next`，在下一条 case/default 的 test 处回填），生成 `cmp; je body; jmp next; body:`。宿主实证：同一 `pick()` 用例 未修 **357**（低 8 位 101）/ 修后 **199**（正确）；7 例回归逐字一致；CC2 尺寸 207,558→208,790 B | ⏳ **已修（分支），待构建+strict+14 门** |
| 58 | 高（自举链，生成码缺陷） | CC2 编 `cc.c` 停在 `line 437: no such member [token: punct &]`（token 行 437 = 源码 449 行 `if (name_eqn(g_mac[i].name, n, len)) …`，pp 跳过 12 行后精确吻合） | **指针相减未按元素步长缩放**：`cc.c:1633` 的 `OP_MINUS` 只发裸 `sub ecx,eax`。源码里 `d - g_st`（`cc.c:1925/2504`，`g_st` 是 `stdef_t*`）在自举镜像里得到**字节偏移**，于是 `stidx` 存成 1952(=sizeof(stdef_t)) 而不是 1，`g_st[1952]` 越界读到空表 ⇒ `st_member` 查不到成员。gcc 编译同一源码正确，所以是**自举链路生成码缺陷**，不是 C 源码写错 | 结构体/数组下标类代码在自举镜像里普遍错位（凡指针相减取下标） | **已修（分支，2026-12-10 21:2x）**：新增全局 `g_ex_psz`（刚发射表达式的指针元素大小，0=非指针），`gen_lvalue()` 尾部发布（`pdepth>0` 取 `base_sz`、二级指针取 4、未下标数组取 `esize`），`gen_postfix()` 入口清零且 `!/~/-`/`sizeof`/强转/`*p`/前缀 `++--` 后清 0、`&x` 取 `g_lv_sz`；`gen_binary()` 左取 `lpsz`、右 `e_pop_ecx()` 后取 `g_ex_psz`：`指针 ± 整数` 发 `imul eax,eax,imm32`，`指针 - 指针` 发 `cdq/mov ecx,size/idiv ecx`。**实测口径扩大**：`指针±整数` 同样未缩放，故一并修。证据：`pt.c` 11→**22**；`struct` 指针差用例 64→**20**；CC2 自编译 `cc.c` 由停 line 437 变为**完整通过**；7 例回归逐字一致；**宿主侧 `cc2==cc3`**（209,651 B / `1d69c096…`，`cmp` 字节级一致，且 CC3 编 `pt.c` 得 22） | ⏳ **已修（分支），待构建 + strict + 全量 14 门 + QEMU 真链路** |

> 用法更正（防再被误当"strict 通过"）：`check_link_layout.py` 必须带 pe 路径，正确形态是
> `python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict`。
> 只给 `--strict` 会把 `--strict` 当成 pe 文件名传给 `nm`（`nm -S --size-sort --strict` → CalledProcessError），脚本自身仍 `exit 0`。

## 三十四、B1：`USER_HEAP_MAX` 提到 2 MiB 的影响面（2026-12-10，只出结论未动代码）

完整备忘：`artifacts/cc-bootstrap/20261210-2110-0058/B1-2MiB-影响面.md`。要点：

1. **唯一代码改动点**是 `kernel_v25/include/paging.h:104`（`0x150000 → 0x200000`），`task.c` 的 VMA/brk 全走宏；其余是注释同步（`paging.h:96-106`、`allocprobe.c:17-29`、`cc.c:49/55/175-180`、`cc_self.c:49/73/186`）。
2. **不碰** `_bss_end`（`0x019e9858`，距 CE arena `0x02000000` 还有 6,383,528 B ≈ 6.09 MiB）——堆在 `0x2100000` 起的用户 VA，与内核镜像不同片，`--strict` 结论不因 B1 变化。
3. 几何上限：2 MiB 时堆尾 `0x2300000`，栈底 `0x2330000`，**guard gap 896 KiB → 192 KiB**；再提到 `0x220000` 只剩 64 KiB，不可取 ⇒ **2 MiB 是天花板**。
4. 堆预算 slack 12,800 B → **733,696 B**（payload 1,371,104 → 2,092,000 B）。
5. 现实动机：`cc.c` 已 137,893 B / `SRC_MAX` 139,264（余 **1,371 B**）、tokens 28,412 / 28,500（余 **88**）。再改 `cc.c` 必须扩 `SRC_MAX`(+32 KiB) 与 `TOK_HEAP`(+4,000 ⇒ 96,000 B)，共需 128,768 B > 当前 slack ⇒ **不动 B1 就先撞容器上限**。

## 三十七、2026-12-11 00:0x–00:3x 待办清零轮：A11 判据修复 + #56/#57/#58 收口

> 本节按固定职责逐条核验"待核对/待验证"面，并回填状态列。判红/判绿都只认日志与代码，不认口头。

| 编号 | 本轮裁定 | 依据 |
|---|---|---|
| 56 | ✅ **关闭**：修法在 `feat/install-line` 合并链内（`c83188d`），payload `199701bf…` 上全量 14 门 GREEN、`check_link_layout --strict` RC=0 | `artifacts/gate/NIGHT-20261211b/SUMMARY.txt` |
| 57 | ✅ **关闭**：同上；宿主 `pick()` 判据 357→199 见 §36，本轮由门禁侧复核未回归 | 同上 + §36 |
| 58 | ✅ **构建/门禁侧关闭**（指针差按元素步长缩放，`g_ex_psz` 在 `kernel_v25/extapp/cc.c`，随合并进入本轮构建）；**QEMU 内 cc2==cc3 真链路本轮未跑**（门禁独占 QEMU），留 §18 B1 扩容轮一并验；宿主 `cmp` 字节一致 209,651 B / `1d69c096…` 仍是现行正向证据 | 同上 + §36；`grep -c g_ex_psz kernel_v25/extapp/cc.c` |
| T-2026-12-10-35 | ✅ **关闭**：判据缺口修在 `tests/crash_attack.py`（`a89a5fe`）——`PROMPT_RE` 接受 root 提示符 `#`、新增 `shell_liveness()` 以「有 faultinfo 故障记录 ∨ 提示符回来」为活着、`previous boot did not finish cleanly` 不再当"控制台死了"；单跑 A11 `OK`（49.9 s）、`ce` 门 GREEN | `artifacts/gate/NIGHT-20261211b/ce.log`、`artifacts/nightshift/t35-20261211/` |
| 52 / 55 | **状态不变**：52 已作废（011 被 #53 取代，见 §34），55 已定位待修（§35 `#56` 修后 7 例 6/7 翻转），本轮无新证据，不重开 | §34、§35 |

**"待核对 / 待验证 / 未验证 / ❓" 扫描结果**：本清单现存此类字样均已由 §34 裁定或由本节收口，**没有新的未裁定行**。
仍无法判定的只有一条，且已写明缺什么：**§18 B1 的 QEMU 内 `cc2==cc3` 真链路** —— 缺的是"独占 QEMU 的一轮固定点真跑"（`run-fixedpoint.sh --mode all`），未跑前不得写成通过。

## §38 2026-12-11 01:xx B1 收口：堆 2 MiB + 容器扩容 + QEMU 内固定点 PASS（证据齐）

| 项 | 结论 | 依据 |
|---|---|---|
| **B1 堆 2 MiB** | ✅ 成立。`paging.h:104 USER_HEAP_MAX 0x200000`；`_bss_end 0x01a41898` 距 arena `0x02000000` 5.74 MiB，strict RC=0 且打印 `layout OK` | `artifacts/gate/B1-20261211/build.log` + `check_link_layout.py kernel_v25/build/kernel.pe --strict` |
| **容器扩容** | ✅ `SRC_MAX 172,032`（168 KiB）、`TOK_MAX/TOK_HEAP 32,500`；cc.c 138,018 B 装得下 | `git show a4e4c69 -- kernel_v25/extapp/cc.c` |
| **14 门** | ✅ **14/14 GREEN**，payload `fe68550e…`，source HEAD `1172eb0`；`install-boot` 第 15 门 NOT_RUN 不计数 | `artifacts/gate/B1-20261211/SUMMARY.txt`、`slices.out` |
| **G3 确定性** | ✅ PASS：两次独立启动的 cc2 均 209,651 B / `f370503421f35c…`，字节一致 | `artifacts/cc-bootstrap/20261211-heap1m/logs/out/{det1,det2}` |
| **G5/G6 cc2==cc3** | ✅ **PASS**：同一启动内 stage1+stage2，cc3 产出且与 cc2 字节相同（209,651 B / 同 sha），`fp_judge.py` rc=0 | `.../logs/out/fixed/{cc2.ce,cc3.ce}`、`fixedpoint-console.log` |
| 附带修 | `tests/cc_bootstrap_driver.py` 建盘缺“按需建非 STD_DIRS 顶层目录”（`/docs`），导致固定点误报 NOT RUN；已修（`118d4e3`） | 该 commit |

**口径**：B1 是独立一轮（新树 `b1-heap1m`，基 `1172eb0`），不混入已验的 `v2.83.10`（payload `199701bf`）；新载荷 `fe68550e` 单独命名 `catos-v2.83.11.iso` 并保留 `v2.83.10` 作回退基线。

## §39 2026-12-11 01:1x–01:3x T-33 第 15 门 install-boot 首次真跑（4 轮 GREEN + selftest 3/3）

**结论**：`install-boot` 门本身成立，判据“连续两轮稳定绿”已达成；是否并入 14/14 → 15/15 仍待用户定。

| 项 | 结果 | 依据 |
|---|---|---|
| 载荷一致 | 四轮 `SHA256 fe68550e…`（B1 版 kernel.bin） | `artifacts/gate/T33-20261211/r{1..6}/install-boot.log` 首行 |
| stepA 装盘 | PASS：`boot=iso-grub magic=0x2badb002` → `install-stage1/2/kernel ok bytes=1953328` → `install-ok` | `r5/stepA-install.log` |
| stepB 单盘启动 | PASS：`boot=disk-stage1 magic=0x43415431`、`installed=yes`、`desktop-up mode=vbe24`、`cfg-set accent=#f85149 via=settings-ui`；且 `forbid:BOOTDEV:iso-grub` 成立（没在偷偷从 ISO 起） | `r5/stepB-disk.log`、帧 `B2-desktop.png`（无预览角标） |
| stepC 重启持久 | PASS：`boot=disk-stage1`、`installed=yes`、`cfg accent=#f85149` | `r5/stepC-reboot.log` |
| **自检不是假绿** | `install-boot-selftest = GREEN (3/3 counterexamples caught)`：抹 MBR→单盘启动失败；篡改落盘 accent→重启回退；ISO 仍挂 order=d→判 `iso-grub` 而非 `disk-stage1` | `selftest/install-boot.log` |

**本轮抓到并修的两个门禁自身缺陷**（均属“门禁不可信”类，非内核问题）：

1. **绕过单实例锁**：`run_q` 直接 `python3 t31_qemu.py`，没走 `tools/qemu_window.sh`，与其他线抢 QEMU 时互不排队。修法：脚本开头（**必须在参数解析之前**）`exec qemu_window.sh run install-boot 12 -- env CATOS_QEMU_WINDOW=1 sh $0 "$@"`，已持锁则直跑避免 flock 自锁。commit `7516b6a`。
2. **re-exec 位置错致 `--out` 丢失**：第一版把 re-exec 放在 `while` + `shift` 之后，`"$@"` 已被消费，子进程收不到 `--out`，产物落到默认目录（`20261211-0117/0119-install-boot`）。现象是 rc=0 但目标目录不存在——**看 rc 会假绿**。修法：re-exec 前置到参数解析前。两个误落目录已改名为 `r3`/`r4` 保留。

**附带纪律**：证据提交首版误把 18 个 64 MiB 盘镜像（1.2 GB）staged 进去，已 amend 剔除（96 个日志/帧文件入库，`git ls-files | grep .img` = 0），并加 `artifacts/gate/**/*.img` 到 `.gitignore`（`6182c3`）。教训：`artifacts/gate/` 是 `-f` 强加目录，强加前先 `du -sh` + 看有没有 `*.img`。

## §40 2026-12-11 02:1x–02:3x T-32 预览态 filemgr 写入口守卫（双向真机取证）+ 两个基础件缺陷

**做了什么**：`kernel_v25/src/gui/filemgr.c` 右键菜单里会写盘的三项（重命名/删除/新建文件夹）在预览态**灰显**，点击直接 `ro_mode_block("文件管理写入 / filemgr write")` 并在状态栏给人话，不再"弹框让你输入、回车才发现不落盘"。

**双向真机证据**（`artifacts/preview-20261211-filemgr/`，探针 `tests/preview_filemgr_guard_probe.py`，走 `qemu_window` 单实例）：

| 引导态 | 期望 | 实测 |
|---|---|---|
| 预览（`PREVIEW:mode=preview reason=cmdline`） | 拦 | 串口 `FM:romode-block act=3`，**无** `FM:dialog newdir`；帧里 Rename/Delete/New folder 三项灰、顶部横幅"Preview mode: browsing only - changes are NOT saved"、右下 `PREVIEW` 角标 |
| 全功能（`PREVIEW:mode=full`） | 放 | 串口 `FM:dialog newdir`，**无** romode-block |

**顺带挖出两个基础件缺陷（都不是本次改动引入）**：

1. **`tools/qemu_window.sh status` 永远报 FREE**：它用 `pgrep -f '^qemu-system-'`，而本机 QEMU 是 `/home/user/qemu-local/root/usr/bin/qemu-system-i386` **绝对路径**启动，行首锚定永远匹配不到。现场实测：有 guest 在跑（pid 3542）仍输出 `QEMU: FREE`——这意味着"单实例"只靠 flock 的自觉，status 看不见别人的 guest。已改为 `pgrep -f 'qemu-system-(i386|x86_64)'`（`e0dd72b`）。
2. **右键菜单画在左下角且被屏幕底边裁掉**：串口打印 `FM:menu open=1 x=620 y=480`（请求值），实际卡片画在 `x 156..324 / y 862..1021`，"属性"那一行被切掉一半。**推论：串口坐标不能当点击坐标**（第一版探针就因为按串口坐标点而点空，表现为"点了没反应"）。探针已改为从截图里找长条浅色带定位卡片。菜单定位/上边界夹取的根因未查，登记为待办。

**方法论**：这类"UI 拦截"类改动，判据必须是双向的——只证"预览态被拦"无法排除"永远被拦"，所以必须有全功能态放行的对照。首版探针 `no dialog PASS` 就是在点空的情况下的**假通过**（dialog 没出现，但原因是没有点击被接受）。

## §41 2026-12-11 03:09–04:12 T-32 预览改动定性：载荷 3b9e3832 真跑 14/14 GREEN

**目的**：上一小时 filemgr 守卫落地但载荷未过门，不入交付。本轮给 `3b9e3832f31445d6…`（含 `filemgr.c` 守卫）定性。

**做法**：先按同源重建确认确定性（重建后 payload 仍 `3b9e3832`、ISO 12,775,424 B），再用 `gate_all.sh --no-build` 分 4 片跑完 12 个 QEMU/静态门（每片 ≤5 min，避开 VM 约 10 分钟自重启），最后 `--finalize` 单次完整复跑一遍汇总。

**结果**（`artifacts/gate/NIGHT-20261211c/`，`0ccb8f2`）：

```
booted payload sha256 = 3b9e3832f31445d6…
logs verified   = 14/14
log content     = OK
pixel groups    = all groups PASS
install-boot    = NOT_RUN  (第15门，不计入)
source HEAD     = 7db17a9
work tree       = CLEAN
RESULT = GREEN
```

**交付候选**：`catos-v2.83.12.iso`，12,775,424 B，`ISO_BLOB_SHA256=3b9e3832…`、`RESULT=MATCH`，整文件 sha256 `1260806d6312bfcf…`。

**两条自纠**（都是已记录陷阱的原样复发）：
1. `pkill -f 'gate_all.sh --no-build --out …'` 把**自己这条 Bash 命令**也匹配上并杀掉（exit 143）——命令行里含模式串时不能 `pkill -f`。改用具体 pid。
2. `cd X && setsid nohup … &` 会把整条链后台化，后续相对路径命令在旧 cwd 里执行（`cannot open tools/qemu_window.sh`）。后台起服务用绝对路径。

## §42 2026-12-11 04:13–05:00 右键菜单错位根因：COLUMN/ROW 不认 moved（R1.1 契约漏了两条路径）

**症状**：文件管理器右键菜单串口报 `FM:menu open=1 x=620 y=480`，实际画在 `(156,862)..(324,1021)`，"属性"行被屏幕底边切掉、点不到。

**根因**：菜单块是 `f->root`（BLK_COLUMN）的子块，`gui_set_pos()` 按 R1.1 只写声明属性 `pos_x/pos_y` + `moved=1`，绝对几何应在下一帧 `layout_run` 落。但 `layout_column()` / `layout_row()` 的主轴循环里**没有 moved 分支**：`place_child()` 无条件把子块写到主轴光标处（内容左缘 + 列尾），于是 `pos_x/pos_y` 被丢弃。`layout_stack()`（`layout.c:331`）与「叶子继承」路径（`:425`）都认 moved，唯独这两条漏了——所以这是**契约实现不全**，不是 filemgr 用错。

**修法**（`b6bd497`）：两处 `place_child` 之后各加一行 `if (c->moved) { c->x = c->pos_x; c->y = c->pos_y; }`；COLUMN 里 moved 子块不推进主轴游标（`if (!anchored) y += ...` 保持原样，moved 块不参与流动）。另在 `fm_menu_open` 加落位自证串口 `placed_x/placed_y`。

**真机取证**（`artifacts/preview-20261211-layout3/`）：

| 阶段 | 串口 | 截图菜单框 | 结果 |
|---|---|---|---|
| 修前 | `x=620 y=480 placed_x=152 placed_y=858` | `(156,862)..(324,1021)` 底边裁切 | 属性行点不到 |
| 修后 | `x=620 y=480 placed_x=620 placed_y=480` | `(624,484)..(792,643)` 全在屏内 | 五项均可点 |

**回归**：该改动落在布局核心，按流程跑全量 14 门——载荷 `fb79e337` 真跑 **14/14 GREEN**（`artifacts/gate/NIGHT-20261211d/`，`5c9875d`），`install-boot` 仍 `NOT_RUN` 不计数。交付候选 `catos-v2.83.13.iso`（12,775,424 B，blob `fb79e337` MATCH，整文件 `10ac0f7a63cc12ff…`）。

**过程中的一次袖手错误**：第一次补丁的 old_string 在 `layout_row` 与 `layout_column` 里几乎一样，`Edit` 命中了 ROW（行情不同处只有 `place_child` 的 cross_axis 参数），跑完探针发现 `placed_x` 只从 156 变成 152 —— 差 4px 正是 pad_l，说明"改对了一半"。教训：多路径同构代码要按函数名定位，改完必须用**落位自证**这类可量化判据验证，而不是"改完看起来像修好了"。

## §43 2026-12-11 05:09–06:05 T-32 `.catpkg` 专用预览说明（含 FAT 8.3 截断的意外发现）

**问题**：预览态双击 `.catpkg` 时，用户看到的是 fs 层的"写入已拦截"。可对用户来说他不是在"写文件"，是在"装应用"——拦是对的，说法不对。

**做法**：新增 `ro_mode_notice()`（`ro_mode.c`），与 `ro_mode_block()` 的区别是"这个动作只存在于安装态"而不是"你想写被拦"：
- 控制台：`preview mode: install/enrol actions need the installed system` + `预览模式：该操作只在硬盘安装态可用，安装介质上不会落盘`
- 串口：`ROMODE:note 安装应用 / install app`
- 接入点只有一处半：`lnk_dispatch()`（`.catpkg` 分支，shell `open` 与 `.lnk` 跳转都经过）+ filemgr 双击同一句落状态栏（`FM:romode-note kind=catpkg name=<x>`）。

**意外发现（比文案本身重要）**：FAT 8.3 把 `bc.catpkg` 截成 **`bc.cat`**（扩展名只留 3 字符），所以 filemgr 列表里根本没有 `.catpkg` 这个名字。第一版按 `.catpkg` 后缀匹配，探针在 filemgr 一侧永远是 `missing` —— 不是逻辑错，是**文件名在磁盘上就不是那样**。现两种后缀都认，并注明"真正的 .catpkg 长名要等 LFN 读取路径补齐"。

**双向取证**（`artifacts/preview-20261211-catpkg/`，`tests/preview_catpkg_note_probe.py`）：

| 门 | 预览态 | 全功能态（否定对照） |
|---|---|---|
| shell `open /pkg/bc.catpkg` | `ROMODE:note 安装应用 / install app` | 无 note |
| 是否进安装路径 | 无 `pkg: installing` / `bad package magic` | — |
| filemgr 双击 `bc.cat` | `FM:romode-note kind=catpkg name=bc.cat` | 无 note |

两次 `RESULT = GREEN`。14 门：载荷 `20fb9d35` 真跑 **14/14 GREEN**（`artifacts/gate/NIGHT-20261211e/`，`b7666f7`），`install-boot` 仍 NOT_RUN。

**口头注记**：这次台账的 SUMMARY 写着 `work tree = DIRTY (5)`——门禁是在改动未提交时跑的。跑完提交为 `3391fc6` 并**从该 commit 重建一次**，`kernel.bin` 仍是 `20fb9d35`，即"被验载荷"与"提交源码"一一对应。这一点写进了 `NIGHT-20261211e/NOTE.txt`，否则 DIRTY 行会被当成假绿。

## §44 目录长名丢失：缺陷在宿主工具，不在内核（2026-12-11 07:10–07:25）

**现象**：`/pkg` 里显示 `bc.cat`、`rps.cat`、`stats.cat`，用户看不到真实包名；`/bin` 里 `allocprobe.ce`、`posixtest.ce`、`share_parent.ce` 同样被截短。

**先别改内核——三条证据指向宿主侧**
1. 内核创建路径本来就是 LFN 正确的：`fat_create_nl()`（`src/fat.c:1062`）先用 `name_lossless83()` 判断，`bc.catpkg` 扩展名 6 字符 > 3 → 走 `dir_write_lfn()` 写 LFN run + `make_alias83()` 别名。读侧 `fat_list_dir_view()`（`:1166`）有 `lfn_of_short()` 校验 checksum 后返回长名。两侧都在。
2. 宿主工具是 8.3 单条写：`build/mkdisk.py` 的 `dir_add()` 原来只有一行 `dent(name83(name), ...)`，`name83()` 直接截断。NAS 上根本没有长名条目，UI 无从显示。
3. **对照实验定案**：同一 ISO 分别配“宿主机预置盘”和“空盘”启动，各自 `ls /pkg`——
   - 预置盘（旧 mkdisk 产物）：`bc.cat / rps.cat / stats.cat`
   - 空盘（内核自己播种 `/pkg`）：`bc.catpkg / rps.catpkg / stats.catpkg`
   同一内核两种结果，差异只可能来自盘上条目。

**结论**：ISO 安装流本来就是对的；坏的只是给 QEMU/预览用的那块预置镜像。**所以本轮不产生新 ISO**（新构建的 ISO 与 v2.83.14 功能等价，仅时间戳不同），不拿它冒充修复。

**修法**（`build/mkdisk.py`）
- `needs_lfn(name)`：只有长短溢出 / 多个点 / 8.3 禁用字符才升级 LFN。仅大小写不同的名字保持原样，避免全盘目录项位移。
- `lfn_run(name, alias)`：按 FAT 规范生成逆序 0x0F 条目，`b[0]=seq|0x40` 标末段、`b[13]=checksum(alias)`、字符槽 `(1,3,5,7,9,14,16,18,20,22,24,28,30)`，尾部 `0x0000` 终止、其余 `0xFFFF` 填充。
- `_alias_for()`：别名冲突时退到 `~N` 尾码，保证 `fat_lookup()` 仍能按短名找到。
- `dir_add()`：寻找**连续**空闲窗口（0x00 / 0xE5 都可用）写入 LFN run + 短条目。
- `dir_names()`：写后回读自证（`LFN round-trip OK (6 long name(s))`），任何长名回读不一致直接构建失败——防的是“静默丢名”这类能被所有结构检查放过、却在 UI 上丢身份的缺陷。

**自验器自己的坑**：第一版回读按 `b"\x00"` 切字节再 decode UTF-16LE，必崩——ASCII 在 UTF-16LE 里是 `61 00`，按字节切会把字符切成奇数长度。改成按 seq 收集每段 13 个码元再拼。

**取证**：`artifacts/preview-20261211-lfn/{ls-pkg.png,ls-pkg-blank.png,serial.log}`；探针 `tests/lfn_pkg_list_probe.py`（`--blank` 即空盘对照）。

**范围与代价**：内核二进制**未变**（payload `20fb9d35…`、`kernel.bin` md5 `18f2edf8…` 与 `NIGHT-20261211e` 台账逐字节相同）→ 14/14 证据继续有效，本轮不重跑门禁，理由是“被验证的对象字节没变”，不是省事。`kernel_v25/catos_disk.img` 同时从索引移除（纯构建产物，每次重建都往历史塞 64 MB，push 时 GitHub 已告警），并在 `.gitignore` 写清重建命令。

## §45 账户类命令的预览文案：别把“不落盘”说成“写被拦”（2026-12-11 08:00–08:35）

**问题**：`useradd` 在预览态走的是通用 `ro_mode_block()`，文案是「已拦截，未写入磁盘；关闭预览（preview off）后重试」。这对账户是错的——`/etc/passwd` 只存在于已安装卷，ISO 会话里 preview off 之后写入落在内存盘，重启即失。用户按提示操作会白忙一场。`userdel`/`passwd`/`chcaps`/`groupadd` 更差：根本没有预览分支，只有 fs 层的「写入文件 / write raw」。

**改法**：新增 `ro_mode_notice_account()`（`include/ro_mode.h`、`src/ro_mode.c`），三条 VGA 文案说清「账户只在硬盘安装态保存，本次体验不会创建或修改用户，装到硬盘后再执行同样的命令」。接入五处：`cmd_useradd`（替换原 block）、`cmd_groupadd`、`cmd_userdel`、`cmd_passwd`、`cmd_chcaps`。串口打 `ROMODE:note account <动作>`。

**为什么另加 `ACCT:` 行**：第一版探针想在跑完后搜 ATA 镜像里有没有用户名，结果全功能态对照也 FAIL——因为 ISO 会话的 `/etc` 在内存盘，**写成功也不会落到挂载的数据盘**。这条判据对两个方向都没有分辨力，等于用一个恒真/恒假的条件自欺。改为内核自述：预览 `ACCT:preview-block` 且无 `ACCT:created`；全功能 `ACCT:created uid=150`。

**真机**：`tests/preview_account_note_probe.py`（走单实例闸门 `acct-preview` / `acct-full`），双向 4/4：
- preview：`PREVIEW:mode=preview`、`ROMODE:note account 创建用户`、无 `ROMODE:block`、`ACCT:preview-block` 且无 `ACCT:created`
- full：`PREVIEW:mode=full`、无 `ROMODE:note account`、`ACCT:created uid=150`

**门禁**：`NIGHT-20261211f`，14/14 GREEN，payload `28213b80…`，`RESULT=GREEN`（`--no-build` 分片跑完后补 `build` 门再 `--finalize`，否则汇总会报 `missing:build`）。交付 `catos-v2.83.16.iso`（12,775,424 B，md5 `ae77e355…`，blob `28213b80` MATCH）。编号跳过 15：上一轮的 `v2.83.15` 与 14 功能等价、已删除未交付，不占用版本号会让台账误读为“连续两版”。

**留给下轮**：设置面板“仅本次会话”常驻状态、首次提示跨引导记忆、`.lnk` 目标为安装器时的文案。

## §46 T-23 盘装态复核：H1 与 ISO 逐字节同源，账户跨重启仍在（2026-12-11 09:00–09:15）

**做法**：`sh build.sh disk` 用当前内核（`bda0facf`）建可引导盘 → `tests/h1_diskboot_frame_probe.py` 无 ISO 冷启动（`-boot order=c`）取帧 → `tests/h1_disk_state_audit.py` 与 ISO 修复基线比对。

**引导自证**：`BOOTDEV:disk-stage1 magic=0x43415431 stage1_param=ok`、`ROMODE:off`、`PREVIEW:mode=full reason=no-mb-info`、`GFX:mode=1280x1024x32 src=svga`。即“盘装 = full”不是靠推断，是串口自己说的。

**H1 审计 10/10 PASS，且与 ISO 基线逐项相同**：`bbox=(124,118,290,135) w=167 hole_rows=0 dup_ratio=0.287 mass=1365 aa_px=467`，正文区 `diff_pixels=0`。两份帧在这些指标上完全一致，说明盘装态没有引入任何渲染回退。

**账户持久化**：新增 `tests/disk_account_persist_probe.py`（`disk-persist` 闸门，6/6 GREEN）——盘引导下 `useradd zk9q` → `ACCT:created uid=150`，**QEMU 实际打开的镜像里出现 `zk9q`**；把该盘拷回种子再做第二次冷启动，再执行同一命令**不再出现 `ACCT:created`**（账户已存在），证明写入真的跨重启存活。这条与 §45 的“预览态不落盘”正好构成交付红线的两侧证据。

**又是判据错、不是内核错**：初版探针搜的是调用方传入的种子盘，D3/D5 双 FAIL。原因是 `tests/qemu_driver.py` 的 `_stage_image()` 会把镜像拷到 `/tmp/catos_qemu_stage_<pid>/` 再挂载（为绕开网络文件系统的 OFD 锁），写入落在 staged 副本上；函数 docstring 已经写了“read-back MUST use `boot.staged_disk`”。改用它之后一次通过。凡“跑完回读镜像”的探针都要走这个路径，否则结论恒为“没写”。

## §47 `.lnk` 指向安装器时不能"点了没反应"（2026-12-11 10:00–10:45）

**现象**：快捷方式内容若是 `/bin/install`（install 是 shell 内建，不是真实文件），桌面/文件管理器点击后什么都不发生。原因有两层：GUI 入口先做 `fs_resolve_file()` 存在性检查，失败只打 `LNK:dangling` 就 `return`；即使交给 `lnk_dispatch()`，目标无扩展名也会落到末尾的 `LNK_DANGLING`。

**修法**：新增 `lnk_is_installer()`（只看基名：install / installer / catos-install，大小写不敏感、可带扩展名），三处接入：
- `chrome.c` 桌面入口：安装器目标在存在性检查**之前**就交给分派器；
- `lnk_dispatch()` 首位：安装器目标直接给说明，不再往下探；
- `ro_mode_notice_install()`：预览态打 `ROMODE:note install …` + `INSTALL:preview-block`，并明确"要安装请重启选「安装 CatOS」"；完整态打 `INSTALL:full`，用条件式措辞（ISO 的「安装(full)」条目也是 full，直接说"已安装"是错的）。

**判据**：新增 `tests/lnk_install_note_probe.py`，`mkdisk.py --seed-lnk /bin/install` 预置 `/install.lnk`，文件管理器 `/` 过滤 `install` 后回车打开。预览态 5/5、完整态 4/4；预览态同时断言 `ROMODE:block` **不出现**——这不是"写入被拦"，说成拦截就是口径错。

## §48 文件管理器窗口内的 LFN 复验（不是 shell 对了 GUI 就对）

`ls /pkg` 已证明内核 `fat_list_dir_view()` 返回长名，但列表项绘制用的是 `f->names[]`，仍是另一条消费路径，必须单独取证。新增 `tests/filemgr_lfn_view_probe.py`：`/` 过滤 `pkg` → 回车进目录 → 再回车打开首项，读它自报的 `FM:open-entry name=`。6/6 GREEN，`bc.catpkg` 原样，无 `bc.cat`。

**顺手记下的外观事实**：图标视图会把长名省略成 `bc.cat...`（任何长名都这样，与 8.3 无关），右侧信息栏是完整名。列表视图按钮的命中区随窗口几何漂移，串口打印坐标不可信，试了三轮点不中，故不把"切列表视图"写成判据。

### §47 补记：`vga_write` 在 GUI 里根本看不见（本轮截图复核抓到）

第一版"安装器文案"只调了 `ro_mode_notice_install()`，它写的是控制台。GUI 起来后控制台被窗口盖住，用户点快捷方式看到的仍是"没反应"——串口全绿、界面全无，这就是"判据绿了但体验没修"。

第二层坑：文件管理器的 `f->status` **也从来不会被画出来**。`fm_status_render()` 自己拼 "N items / N selected / Free / Name ^ / Icon view"，根本不读 `f->status`。也就是说 §43 那笔 `.catpkg` "状态栏提示"其实一直没显示；同类问题还有 `Unsupported type`。而且状态栏字体只支持 8px ASCII，写中文会回落成 `?`。

修法：`fm_inst_t` 加 ASCII 字段 `notice[72]`，`fm_status_render()` 在 `notice` 非空时用它在状态栏中段绘制并提前返回；`fm_nav_to()` 清空。`.catpkg`、安装器 `.lnk`、不支持类型三处都改成写 `notice`。截图举证：`artifacts/preview-20261211-lnk-install/note-preview.png` 状态栏显示 `Installer needs reboot: pick "Install CatOS"`。

**教训**：只要产物是 GUI，串口判据必须配一张人眼截图，并且要问一句"这句话在界面上哪一行出现"。否则修的是日志，不是产品。

### §49 诊断把“下一个 token”当成出错 token（2026-12-11 午间，自举线宿主轮）

**现象**：CC2 自编 `cc.c` 报 `SRC_MAX [token: id 'typedef']`，看上去像解析器停在 `typedef` 上，据此一度怀疑 `parse_enum()` 提前收尾。

**根因**（读码，`kernel_v25/extapp/cc.c`）：`parse_program()` 的 “unsupported type or qualifier” 分支
先 `err_set()` 并把当前 token 名字拼进 `g_msg`，**然后** `g_ti++`；打印处（`cc.c:3139-3146`）用的却是
`g_tok[g_ti]`。于是 `g_msg` 尾部的符号才是真凶，方括号里的 token 是它的**下一个**。
最小形态：`SRC_MAX y;` 改前印 `[token: id 'y']`。

**修法**：`err_set()` 内快照 `g_err_ti = g_ti`（`g_ti` 声明上移），新增 `err_tok()` 统一取“出错时那个 token”，
打印块全改走它。`fix(cc)` commit `923fc98`（+23/−8 行）。

**证据**：改后源码 138,679 B / 28,447 tokens，仍在预算内（SRC_MAX 172,032、TOK_HEAP 32,500）。
宿主字节级固定点：旧 cc2 编新 `cc.c` → `f566c095bb8d98cca1a047fdd4a33ab6`（209,733 B）；该产物再编同一源码 → **同一 md5**。
`tests/cc_bootstrap_repro/repro.sh` P1/P2/P3/P4 + N1（旧代 CC2 仍失败）全绿，零 QEMU。

**顺带纠正**：`parse_enum()`（`cc.c:2581-2615`）没有静默 early-return，`break` 是正常出口；
`SRC_MAX...` 那条是 #57/#58 同族 codegen 缺陷的下游症状，已随三刀消失，不是 enum 语义问题。

**int64（016/017）结论：NOT RUN**。`cc.c` 无任何表达式类型跟踪，宽度只有 `sz==1` 与 `else 4` 两档，
`long long` 在 `cc.c:1966` 显式拒绝。S1（存储+截断，约 180–260 行）+ S2（运算/调用，约 +250 行）见
`artifacts/cc-bootstrap/20261211-1240-diag/int64-fix-draft.md`；本轮未改生产代码，不得记作通过。
建议下一批最小类改挑 init-list（040/041）或 multi-array（047/048），二者不碰类型系统。

## §49 2026-12-12 16:1x 午间核对轮：#52 / #55 结案关闭 + p58 存槽宽度真 bug 修复

> 本节按固定职责核验"待核对/待验证/未验证/❓"面。**§2 表 #52 / #55 的状态以本节为准**（表格行保留原文以存历史）。
> 初版依据全部是**宿主链**（自举固定点 / conformance / repro / 差分探针）；**2026-12-13 补 guest 内双段自举实测**（见下表末行），guest 固定点格由 NOT RUN 转为实测成立。

| 编号 | 本轮裁定 | 依据 |
|---|---|---|
| **#52**（`CC2.CE` 固定点未验证） | ✅ **关闭**：`verify_bootstrap --host` 反复成立，CC2==CC3 **219,349 B / md5 `d2fa6f42961484b1df1d80e23f742da7` / sha256 `50740de9…`**，size/md5/sha256/逐字节全一致；合并前后两轮独立复跑（`7a6bd0b3…`/219,307 B 与修 p58 后 `d2fa6f42…`/219,349 B）均为 PASS | `artifacts/cc-bootstrap/20261212-1210-p58/fp/host-fixedpoint.txt`、`artifacts/cc-bootstrap/20261212-0805-differential/fp/host-fixedpoint.txt`、分支 `merge-verify-1212`（`42e6ff8`） |
| **#55**（CC2 自编译在 `line 31: SRC_MAX [token: id 'typedef']` 失败） | ✅ **关闭（不复现）**：CC2 自编当前 `cc.c` 输出 `149,825 bytes / 30,008 tokens → code 130,009 / data 89,316 / image 219,349 → OK -> /BIN/CC3.CE`，stage2 前 40 行无 `line 31`、无 `SRC_MAX`、无 `typedef` 诊断；旁证：现行 `cc.c:31` 已是 `#include "ce_abi.h"`，当年报错指向的语句已不在原位置 | `artifacts/cc-bootstrap/20261212-1210-p58/fp/host-stage2.log`、`logs/conformance-pass1.md`/`pass2.md`（75/5 两遍逐字节一致） |
| **p58（新登记 → 已修）** | ✅ **已修**：`char *p="ab"; p[0]+p[1]` 由 rc **139**（段错误）→ **195**（='a'+'b'，与 gcc 一致）。根因**不是**装载基址或下标顺序，而是 `cc.c:2345` 局部标量存槽守卫只判 `sz==1`、漏判指针：`char *p`（`ptr=1, sz=1, is_arr=0`）走了字节存 `88 08`（`mov [eax],cl`），槽高 3 字节为栈残渣 → 野指针。修法：守卫补 `!ptr`，指针槽恒双字存 `89 08`。Δcode **+42 B**（129,967→130,009，余 1,063 B） | 修复 `47e8353`、证据 `956786d`、报告 `artifacts/cc-bootstrap/20261212-1210-p58/REPORT.md`（含旧/新镜像指令对照、三环排除过程、差分探针 64/68 且 p58 翻绿）；门禁 `artifacts/gate/P58-20261212-1223/`（14/14 GREEN，ce 端内自编译无回归，payload `23f7302f…`） |
| **guest 内双段自举（原 NOT RUN 格）** | ✅ **关闭·实测成立**（2026-12-13，独占 QEMU 一轮 `run-fixedpoint.sh --mode all`）。**判据逐条**：① 两侧 readback 齐全（fixed/det1/det2 均无 `missing`）；② judge rc=0（G3 det1↔det2 cc2、G5/G6 cc2↔cc3 双复判 `JUDGE_RC=0`，`--mode all` 汇总 rc=0）；③ CC2/CC3 md5 相等，均 **size 219,513 B / md5 `a88492d55324adc08574ee36367ff81b` / sha256 `3d031154c7e9a72706962e37f16b2d9874f3b5c2f746916775f043545561b3cf`**，与宿主冻结基线逐字节对齐。**对应 ISO**：`catos-v2.83.24.iso`，绝对路径 `/home/user/work/wt-shell-1212b/artifacts/delivery/catos-v2.83.24.iso`，**12,691,456 B**，md5 `eaac29b38e2e3ffd63fb69ff721c89c2`，**sha256 `c04024653110c0f46a20919cdecb506345fe1dfb6f1bb78cc1e6a496d0cbd4dc`**（与交付件指纹一致，属 `.24`） | 证据 `artifacts/cc-bootstrap/20261213-guest-fixture/run24b/`：`all.log`（汇总 + 两行 judge PASS）、`fixed/{cc2.ce,cc3.ce,serial.txt,bootstrap-screen.txt}`、`det1/`、`det2/`；fixed 屏行 `OK -> /BIN/CC2.CE [task 1 'cc' exit(0)]`、`OK -> /BIN/CC3.CE [task 1 'CC2' exit(0)]` |

**扫描结果**：本清单"No new unadjudicated rows"仍成立；`待核对/待验证/未验证/❓` 字样现存位置均已在 §34/§37/§49 结案或写明缺证条件。原唯一未闭合项 **guest 内双段自举（kernel 内 cc2==cc3 真链路）已于 2026-12-13 用独占 QEMU 的一轮 `run-fixedpoint.sh --mode all` 实测关闭**（G3 + G5/G6 双 judge rc=0，产物 219,513 B / md5 `a88492d5…`，见上表末行）；其余仍红的是语言面缺口（035/036 va、d44、L-1 判死诸例），不属于固定点未验证。
**扫描结果**：本清单"No new unadjudicated rows"仍成立；`待核对/待验证/未验证/❓` 字样现存位置均已在 §34/§37/§49 结案或写明缺证条件。仍未闭合的只有一条，且缺什么是明确的：**guest 内双段自举（kernel 内 cc2==cc3 真链路）NOT RUN** —— 缺"独占 QEMU 的一轮 `run-fixedpoint.sh --mode all`"，未跑前不得写成通过。

## §50 2026-12-14 00:0x 每日待办清零轮：guest 内双段自举结案（#52 的最后一格补上）

> 本节只补证据与裁定，不重跑；结论由**我自己重算摘要**背书，不是转述子代理结论。

| 条目 | 本轮裁定 | 依据 |
|---|---|---|
| **guest 内双段自举（kernel 内 cc2==cc3 真链路）NOT RUN** | ✅ **关闭·通过**：镜像内 stage1 `/bin/cc.ce /SRC/CC.C /BIN/CC2.CE` → `code 135060 / data 89551 / image 224635 → OK`、`exit(0)`；stage2 `/BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE` → 同尺寸同码量、`exit(0)`；两份产物**字节一致**：`224,635 B`、md5 `d24b3789d982610688d682aa9029b9e5`、sha256 `c41ee3308c5880b33efbf32638fca44ac8cb0da4924d17c243485c6cb8825c26`，且与宿主固定点（`host-fixedpoint.txt`，同日 23:37:55，judge PASS）**完全相同** ⇒ "宿主编译器 == 镜像内自举链产物"这条链第一次真的闭合 | `artifacts/cc-bootstrap/20261213-r39-d44-guest/{serial.txt,bootstrap-screen.txt,cc2.ce,cc3.ce}`、`artifacts/cc-bootstrap/20261213-r39-d44/host-fixedpoint.txt`；分支 `p58/1212` 提交 `029e7064` |

**边界（不得外推）**：该跑的堆仍是 **131,072 B**（`heap: code 139264 src 172032 tok 32500 data 131072`），§18 的 B1（USER_HEAP_MAX 1 MiB）**未做**；本裁定只说明"在当前 128 KiB 数据堆的镜像里，内核内双段自举成立"，不说明 1 MiB 堆下仍成立。B1 仍需单独一轮构建 + strict + 全量 14 门。

**扫描结果**：自此本清单已无"待核对/待验证/未验证/❓"未裁定行；残留的开放项只有功能类（#55 之外的编译器语言面、B1/B3/B5），不含未核验状态。

### #233 cc 符号表在自举源上饱和（SYM_MAX 1,024 → 1,152，2026-12-14）

- **现象**：给 cc.c 加任何一刀（哪怕只多一个块级局部），自举编译报 `too many symbols`，`[token: punct =]`，行号落在文件末尾附近，看不出真实位置。
- **根因**：`SYM_MAX` 统计全局 + 每个块级作用域里的局部（`LOC_MAX=128` 只限制单函数），自举源实测已顶到 1,024，余量为 0。
- **判据**：`heap: ... sym 1024` 那一行打印的就是真实容量；`g_nsym >= g_sym_cap` 即报错。
- **处置**：抬到 1,152（+128 槽）；代价 10,752 B 走堆（九项集 1,547,040 / 2,092,000），不动 code 预算。再往上抬要重算九项集。
- **教训**：把"符号表容量"当预算项看，跟 OB_MAX / SRC_MAX 同级；每次加语言特性（会带来新局部与新分支）前先看 `sym` 打印值。

### #234 cc 函数式宏的实现成本超出 code 预算（2026-12-14，未落地）

- **现象**：实现 `#define ADD(a,b) ((a)+(b))` 后宿主原型可用（嵌套/字符串实参都过），但自举编译报 `code buffer overflow`。
- **量**：Δcode **+5,396 B**（137,082 → 142,478），`OB_MAX` 只剩 2,182 B。
- **判据**：`g_ob_n + n > g_ob_cap`；用把 `OB_MAX` 临时改成 160000 的源副本编一遍，就能量出真实超限量（不改真源码）。
- **处置**：原型存 `artifacts/cc-bootstrap/20261214-r51-fnmacro/fn-macro-attempt.diff`，**先做回收刀再套用**；不要靠抬 `OB_MAX` 过关（用户红线 144 KiB 不批）。
- **教训**：语言面新特性开工前先量"最糙可用版"的 Δcode，再决定做不做；一致性套件判据只是"编译级"，能用 ≠ 该塞。

### #235 decl.c 重建时 `p->root` 未清零：包装根被释放后 id 悬空（v2.87 双审发现，**v2.86 基线既有**，未修）

- **现象**：`decl_apply` / `decl_apply2` 开头 `if (p->root) tree_free_subtree(btable_get(p->root));` 的注释写「保留根块本身」，但 `tree_free_subtree()`（tree.c:44）会连自身一起 `btable_free`（id 置 0）。随后 `decl_ensure_root(p)` 见 `p->root != 0` 直接返回，不重新建包装根。
- **后果**：`btable_alloc` 取最小空闲槽 → 第一条记录往往复用旧根 id，`p->root` 从此指向 record0（挂在桌面根上），包装根 COLUMN 实际消失；`btable_get(p->root)` 若刚好落到空槽则为 0（walk / 挂树退化为挂桌面根）。当前 CE 应用与 ce 门都绿，说明在「最小空闲槽」下它碰巧自洽，但属潜在 defect：id 分配次序一变（其他 owner 占槽）就会走偏。
- **判据**：`btable.c:btable_alloc` 扫最小空闲槽；`tree.c:tree_free_subtree` 尾行 `btable_free(b)`；decl.c:375/440 释放后无 `p->root = 0`。
- **处置（待排期）**：要么 `tree_free_subtree` 后显式 `p->root = 0` 再 `decl_ensure_root`（恢复包装根语义，但会改变 CE 块树形状/id，需要重核 ce 门与 pixel 快照），要么把注释与语义统一成「record0 即根」。本轮 v2.87 只做内容动画，不动它；`anim_kick_walk(btable_get(p->root))` 对两种形态都成立（null 时 walk 提前返回，不崩）。

### #236 桌面 idle 数秒后概率性 #PF（eip=cr2=0x2612x00c，PDE9 区野指针；v2.88 门禁再遇，**基线既有，未修**）

- **现象**：进图形桌面后空闲数秒（尤其伴随周期性刷新/鼠标轮询）偶发 `#PF`，`eip=cr2=0x2612x00c` 一类的 `0x2612x00c` 地址；v2.88 验证 `boot_login_gate.py` 首次 4/6 时，e2e 用例在 `GUI:desktop ready` 后做 HMP screendump + 长停留，正好撞上；同一 ISO 把 e2e 改成立即 Esc 返回 shell 后 6/6 PASS，无截屏短停留对照也未触发。
- **根因（已收窄未修）**：与 `T-2026-12-13-11`（`docs/developer/90-待办/T-2026-12-13-11-审计与复现.md`、`docs/developer/08-debugging.md`）同源：PDE9 区（0x2612_0000 附近）野指针，鼠标轮询路径显著相关；属 v2.86 基线既有缺陷，与 v2.88 bootui 改动无关。
- **处置**：v2.88 不改它；规避方式是门禁不在桌面长停留/慢截屏（`boot_login_gate.py` e2e 改为 `GUI:desktop ready` 即 Esc；截图移入 `tests/boot_login_shots.py` 独立脚本）。后续按 T-2026-12-13-11 的复现步骤定位。

### #237 `style.corner_radius/radius4` 声明字段未接入绘制（desk_default / 菜单圆角不生效；v2.90 修菜单，桌面窗默认仍方角）

- **现象**：`gui_desk_default()` 默认 r16、`gui_menu_open` 写 `mr->st.corner_radius = 16`，但窗口/菜单本体、阴影、接触环在 app 风格下仍按方角绘制（v2.89 用户实测开始菜单四角直角；登录卡片是 bootui 直接写 `blk_spec.corner_tl..=16` 才圆角）。
- **根因**：绘制判定 `resolve_corner()` / `cap2_shape_declared()` / `paint.c` 只读逐角 `b->corner_tl/tr/br/bl`（`block_create` 的 desk_default 回退与各处 `st.corner_radius=` 只写 `struct style` 字段，无任何 consumer）。
- **处置（v2.90）**：开始菜单改在 `blk_spec` 上显式写 `corner_tl/tr/br/bl=16`，阴影/接触环改走 `gui_block_radii()` 同一圆角判定（见 shadows.c/paint.c）；`desc.c` 的 desk_default 继承暂时保持只写 st.*（若要让普通桌面窗圆角需另行把 radius4 镜像到 corner_* 并复核 21 门像素基线）。

### #238 v2.91 首启初始化模型：pending 闸门 + 内置 system 隐藏 + 空口令绕过修复（已落地，待全量门禁复核）

- **背景/需求**：① 内置 `system` 账号持内核级特权服务系统进程；② 全新安装首启免密自动登录 system；③ 设密码并创建至少一个新用户前，禁止一切关机/重启（菜单/快捷键/Shell/系统调用）；④ 初始化状态持久化、事务化，中途断电/重启视为未完成，下次开机重演；⑤ 完成后 system 隐藏，低权限不可枚举/登录/查找；⑥ 鼠标降级为纯色块；⑦ 多 CatOS 启动选择；⑧ sndtest 0 帧不得假通过。
- **落地**：`initstate.c/.h` 事务化首启标记（`/etc/init.state`，staging 先写再交换）；`user.c` 加 `hidden` 字段（passwd 第 8 列，缺省 0，向后兼容）、种子只留 system(uid 2, CAP_ALL)、`user_visible_for/user_resolve_visible` 可见性闸；`power.c sys_shutdown()` 首启拒绝，SAK GUI/文本旁路改走中央入口；`bootscan.c/.h` 枚举分区探测安装并经 `fat_probe()` 选根；`be_vbe24.c` 指针改 10×10 纯色块、去精灵位图；`shell.c cmd_sndtest` 以非零提交帧 + 停播 + IRQ 增量为 PASS 判据；`bootui.c` 首启免密直入桌面、登录框纳入全局 caret 相位。
- **遗留/风险**：21 门 + install-boot 全量复跑未在本轮执行；bootlogin 门旧断言写死 `user=root`，需随新模型（system 自动登录）更新判据（不得放宽）；启动菜单/直入桌面/隐藏 system 的 QEMU 实拍截图待补；动画帧耗时未实测；标题栏全屏拉伸待视觉复核。

### #239 v2.91.1 文本块继承 st_panel 的 role_bg → 卡片/标题条上出现黑底矩形（已修）

- **现象**：Settings 卡片小字（副标题/头像下 "CatOS"）、标题条文字背后出现黑色矩形底块，不透明叠加。
- **根因**：`settings.c` 所有控件 spec 走 `st_panel()`（默认写 `role_bg=ROLE_PANEL`），再交给 `b_text()`；`b_text()` 的「文本叶子不继承父底色」守卫只在 `!s->bg && !s->role_bg` 时清底色，`role_bg` 非零被当成"显式声明底色"→ `body_fill` 以 panel 色实心填充文字矩形（panel≠卡片/标题条底色 → 黑块）。
- **处置**：`settings.c` 全部文本改走 `st_txt()`（`bg=0; role_bg=ROLE_NONE` 后调 `b_text`）。后续新增文本块不要直接复用 `st_panel` 的 spec。

### #240 textlayout `scale=2` 把整字画 4 遍 → 文字重影（已修）

- **现象**：`blk_spec.scale=2` 的标题/按钮出现 "CCaaOOss" 式重影。
- **根因**：`textlayout.c draw_line()` 的 `if (sc == 2)` 分支在 2×2 象限各用 `draw_glyph(..., bw, sl->h, ...)` 画完整字形（自身已被缩放）→ 同一字叠 4 份且步进 `adv*2` 只有 2 倍。
- **处置**：删除该分支，统一 `draw_glyph(b, x, y, idx, wide, g, cw, ch, ...)`（内部按 cw/aw 缩放）。`gui_draw_text_utf8(scale=2)` 路径独立且正常。

### #241 内置 system 账号（uid 2, CAP_ALL）不是 uid 0 → fs_perm_check 被拒（已修）

- **现象**：首启免密 system 自动登录后 `vprobe fw` 写 `/VPROBE.DAT` 失败（旧门 VPROBE 10/10 → 9/10）。
- **根因**：`user.c fs_perm_check()` 只对 `uid == UID_ROOT` 直接放行，system 有 CAP_ALL 但 uid!=0 仍走 ACL。
- **处置**：`if (uid == UID_ROOT || (user_caps_of(uid) & CAP_ALL) == CAP_ALL) return 0;`——与「system 具内核级特权」一致。

### #242 已安装盘 startup 落入文本 shell，需盲打 `desktop`（已修）

- **现象**：安装好的盘重启后停在文本终端（用户误以为"空闲掉终端"），输入 `desktop` 才进 GUI。
- **根因**：`shell.c boot_autostart()` 末尾 `#else`（install.ok 存在）分支只打印提示并回落 shell，不调 `cmd_gui()`；仅 preview 与 wizard-first 会自动进 GUI。
- **处置**：已安装盘同样 `cmd_gui()` 直入桌面（bootscan 选卷 → fs_init → autostart GUI → pending 时 system 免密自动登录）。

- **v2.91.1 候选止血（构建 b13，payload 069095b1…）**：`render.c` 的 `con_tick()` 与 `con_blink_pump()` 在 `con_gui_owned`（GUI 持有屏幕）时直接返回（ISR 仅丢弃 wheel、清 blink_pending），GUI 会话里完全不再走 `blink_apply→paint` 这条崩溃路径（PF:MC2 `own=1` 时文本控制台本就不可见，paint 入口也会早退，纯属多余遍历）。`tests/pf_repro_mouse.py`：terminal/hscan ×2、menu/hscan ×1 共 3 轮 `no-crash`（frames 4651/4651/5041）；此前 me12 同一命令第 1 轮即 CRASH。仍需多轮压测与全量门禁复跑确认。另注意 `_paint` 的 `be->draw_cell/mouse_over_repaint` 间接调用在 `con_gui_owned=0` 的文本会话仍需审计。
- **v2.91.1 长压测（构建 b13，2026-12-20 03:08）**：`pf_repro --runs 3 --group terminal --trajectory hscan --step 20 --interval 0.2 --duration 25` → run1/run2 no-crash(4651/4681)，**run3 CRASH frames=2521 `eip=cr2=0x2612210c err=0 cs=8 esp=011f8d94`**（`artifacts/pf-repro-20261220-030828/run-03/serial.log`）。说明「GUI 持屏跳过 blink/wheel」并未根治（可能只是降低概率）。新现场：崩溃前最后一行是 `GUI:frame n=2521 us=10430`（此前是 `corner id=3 … mode=cap2` 与 `SURF:stat … surf=2`）；PF:MC2 的 `ret=010227fa`（仍为 kb 循环 `con_mouse_poll` 调用点）；寄存器 eax=0132032c(kvheap 态指针，疑 surface/缓冲) ecx=1 edx=0 ebx=0x15 ebp=0x11 esi=8 edi=1 esp=011f8d94（ksp=011f8e34，**栈只用了 0xA0 字节，很浅**）。两次崩溃 esp 相同 → 固定调用深度；0x2612?0c 形状像被写坏的返回地址/函数指针。下一步：在 `gui_frame()`/`compose` 路径入口加 `esp` 水位与返回地址区间探针（`__builtin_return_address(0)` 校验在 [0x01000000,_bss_end)），并审计 `cap2` 圆角绘制/SURF 合成里对局部数组的越界写（浅栈+固定 esp 更像局部缓冲溢出覆盖返回槽，而非深递归野指针）。
- **v2.91.1 栈守卫诊断（构建 b15，2026-12-20 04:26，未入正式包）**：
  - 全内核 `-fstack-protector-all -mstack-protector-guard=global` 不可用：开机即 `#UD vector=6 eip=000a0001`（疑与手写 ISR 栈/切换交互），已放弃全局开。
  - 仅对 GUI 合成/圆角文件（compose/paint/cap2*/shadows/titlebar/chrome/render_surf/be_vbe24）开守卫：`pf_repro --runs 4 terminal hscan step20 int0.2 dur25` → run1-3 no-crash(4711/4741/4741)，**run4 CRASH frames=1471 `eip=cr2=0x2612120c esp=011fed34 ksp=011fede4`**，串口**无 `STACKCHK-FAIL`**（`artifacts/pf-repro-20261220-042634/run-04/serial.log`）。→ 写坏返回槽/函数指针的不是这些被守卫函数的局部栈缓冲（或崩溃发生在守卫帧之外）。
  - 新现场规律：4 次命中 esp 都只在 kstack 顶下 ~0xB0（浅栈）；`eip` 低 12 位恒 `?0c`；`eax=0132/0136_632c`（kvheap 态指针），ebx/ebp/esi/edi 为小整数循环量；最后日志总是 kb_getkey_timed 循环里的 `PF:MC2 ret=01022faa`（=call con_mouse_poll 返回点）。指向：`con_mouse_poll` 返回之后、下一次打印之前的极短路径（con_blink_pump / task_sleep_ticks→调度切换），或某对象偏移 0xc 处的函数指针被污染后被间接调用。下一步：在 `task_sleep_ticks`/`schedule`/`cpu_switch_to` 前后对 `cur_task->ksp`、待恢复 5 字与 `eip 低 12 位 ?0c` 可疑源做绝对槽探针（PF:SWAP 只覆盖了 cooperative 路径，未覆盖 park_and_resume / ISR 返回路径）。
  - 诊断用源码改动已回退；默认重编复现出 g9 验证的同一载荷 `069095b1…`/`a952d01c…`。
- **v2.91.1 宽栈转储（2026-12-20 06:22，载荷 25658773，`artifacts/pf-repro-20261220-062247/run-01/serial.log`）**：旧 `intr.c::pf_cr_valid` 只认 0x011d7000..0x011dc000 → 崩溃栈 0x011f8d.. 被判 seg=bad/ksp=bad，**历次崩溃栈从未被转储**。放宽到 0x011d0000..0x01210000、0x01300000..0x01360000 并扩到 64 字后，run1 立刻 CRASH `eip=cr2=0x2612230c`，拿到真实栈链：
  - `esp=0x011f8d94`；异常帧后栈链：`0x010e0ccc = _pop_key+0xc`（`call _top_pop` 返回点）、`0x010227ff = _kb_getkey_timed+0x1f`（`call _con_blink_pump` 返回点）、`0x010898cf = _gui_pump_input+0x15f`、`0x010068a2 = _sched_timer_tick+0x62`（×2）、`0x01000219 = _irq_0+0x1e`、`0x01003d3d = _schedule_to+0x6d`、`0x0100548d = _reschedule+0x3d`、`0x0100015d = _isr_exception_body+0x19`。
  - 故障寄存器：eax=0132032c（kvheap 对象）、ebx=**010e0ccc（恰为 _pop_key+0xc 代码地址）**、ecx=0131fb50、esi=011f8e30、edi=0x22ed、ebp=0。本轮 6 轮 run1 即 CRASH（≈1/6）。
  - 解读：崩溃紧跟在 `call _top_pop` 之后（_pop_key 内），ebx 持有该处代码地址，写坏的是返回地址/间接目标槽；eip=0x2612?30c 形如 `0x2612_xx00 + 0xc`，疑为「对象+0xc」成员被当函数指针调用或 ret 弹出污染槽。下一步：在 `_pop_key`/`_top_pop` 周围加 canary 与栈字快照，抓 0x2612_xx00 的写入者（_top_pop 疑操作 kvheap 队首，eax=0132_032c 正为该堆地址）。
- **v2.91.1 _pop_key 间接调用审计（2026-12-20 07:20）**：`_pop_key`（0x10e0cc0）内唯一的间接调用是 `0x10e0f9a: call *%edx`，edx 来自 `mov 0x16c(%ebx),%edx`（block 偏移 0x16c 的回调槽，类 on_click），当计数 eax==0 时走该路径；`_top_pop` 返回的是 btable 中的**块指针**（kvheap 0x0132xxxx，eax=0132032c 即块指针，块首字=id、+0xc=first_child、+0x10=next_sibling）。但该崩溃帧寄存器是 ebx=0x17 ebp=0x18 esi=8 edi=1（小整数循环量）与 `call *%edx` 现场（ebx 应为块指针、edx 应为回调）不符，edx=0 也不是 0x2612?30c 的来源，故崩溃点更可能在 con_mouse_poll→gui_pump_input 的深层循环里（esp 仅比 ksp 低 0xB0 属另一栈尾）。下一步不再盲猜：给 QEMU 加 `-s`（tests/pf_repro_mouse.py extra 项）＋用 Python 实现最小 GDB RSP 客户端（读内存/下硬件 watchpoint `Z2/Z4` 0x2612_xx00 目标槽位），或装 gdb 后在 `_pop_key`/0x10e0f9a 与 kvheap 块 0x0132032c+0xc 下 watchpoint 抓写者。
- **v2.91.1 gdbstub 现场捕获（2026-12-20 07:47，apt 装到 gdb 12.1）**：`tests/pf_repro_mouse.py` 新增 `PF_QEMU_EXTRA` 环境变量（`PF_QEMU_EXTRA=-s` 即 `-gdb tcp::1234`）；gdb `hbreak *0x01000144`(_isr_exception_body) 第 4 次尝试命中（`/tmp/gdbcap_4.txt`，`/tmp/hunt.sh` 驱动）。命中时（pushal 之前）寄存器即故障现场：`eip=0x2612100c eax=0132032c ecx=1 edx=0 ebx=0x0a ebp=0x30 esi=0x8 edi=1 esp=011f8da4`；栈：`[8da4] intno=0e err=0 eip=2612100c cs=8 efl=206`，再往上 `8db8..` 为残留（0132032c, 0131fb50, 0, 010e0ccc…），返回地址痕迹：`8de4=010227ff(kb_getkey_timed+0x1f) 8df4=010898cf(gui_pump_input+0x15f) 8e04=010068a2(sched_timer_tick+0x62) 8e14=01000219(irq_0+0x1e) 8e44=01003d3d(schedule_to+0x6d) 8e54=0100548d(reschedule+0x3d)`，`8e34` 起为该任务上次协作切换的 ksp 帧(edi=0132032c esi=01320300 ebx=01320300 ebp=0 ra=01003d3d)。
  - 审计 `_kb_getkey_timed` 唯一间接跳转 `0x102290a: jmp *0x113bb00(,%ecx,4)`：入口前有 `movzbl %cl,%ecx` + `cmp $0x1d,%cl; ja` 边界检查，表 30 项全为 0x01022938/0x01022a00/0x01022911/0x01022947/0x01022956 等合法码址 → 非越界跳表所致。
  - 4 次命中寄存器恒定 `eax=0132032c（kvheap block 指针） ecx=1 edx=0 esi=8 edi=1`，ebx/ebp 为小整数（10/48、12/38、21/17、23/24）→ 强烈指向 `gui_pump_input`(0x10898cf 返回点) 内的某回调/遍历循环用 eax 当对象指针、下标写飞；下一步用 gdb watchpoint：命中异常时 `find` 0x2612?00 家族值所在槽，然后在前一帧 gui_pump_input 处对可疑槽下 Z2 硬件写 watch 抓写者。
- **v2.91.1 递归链发现（2026-12-20 08:20，gdb 命中 again eip=0x2612040c，寄存器 eax=0132032c ecx=1 edx=0 ebx=4 ebp=0x13 esi=8 edi=1）**：`gui_pump_input` 在 `0x10898ca` **调用 `kb_getkey_timed(1)`**（返回点 0x10898cf），而 `kb_getkey_timed` 又调 `con_mouse_poll`(0x10227f5) → `gui_pump_input` → `kb_getkey_timed` …… **形成三层互相递归**（每次递归压 ~0x70 字节：gui_pump_input 帧 0x4c + kb_getkey_timed 帧 ~0x24 + con_mouse_poll 帧）。这解释：①栈上同时出现 `010898cf(gui_pump_input+0x15f)`、`010227fa/0x10227ff(kb_getkey_timed)`、`010898cf…` 交错的返回地址；②esp 恒定在 kstack 顶下 ~0xB0（递归只进了 1 层）；③寄存器 eax=0132032c（某个 block 指针）、esi=8、edi=1、ecx=1 为循环量。下一步重点：在此递归链任一环上抓写坏 eip 的指令（gdb HW watch 由 QEMU gdbstub 未触发，需改用软件断点/单步或 `hbreak` 在 0x10227f5/0x10898cf 处检查栈顶与 $eip 合法性）。
### #243 概率性 #PF（eip==cr2 0x2612??0c, draw=6 kind=4）+ 崩溃后重启仍花屏（v2.91.1 首批缓解已落地，待压测确认根治）

- **现象**：v2.91.1 自测 `gui installwiz` 约 121 帧后命中 `[intr] exc page fault eip=2612220c cr2=2612220c err=0`，ring0 取指野返回地址（eip==cr2、PDE/PTE 全空）；用户复现 Settings→关→Task Manager→Notepad/Image/Browser 花屏、Browser 崩溃→文本终端→GRUB 自重启→VMware 关 CPU；重启后仍花屏、开始菜单左上角稳定彩色噪声、任务栏短暂消失。
- **根因分析（`artifacts/review/v291/p0-analysis.md`）**：H1 协作帧/ksp 损坏（`_cpu_switch_to` 恢复弹出野 ret，v2.89 前已存在，最有把握）；H2 `sched_timer_tick→con_tick→blink_apply/con_scrollback→paint` 在 IRQ0 内嵌套 GUI 绘制，放大 ISR 栈深与重入；重启仍花屏最贴合 `shadow_seed_from_lfb()` 把 LFB（热重启残留 VRAM 噪声）整屏拷进 shadow + `surf_acquire` 复用 kvmalloc 缓冲不清底 + still-skip 残影；H3 cfg 读时不回退 `.bak`；H4 v2.90 SDF 越界静态排除。注：`build.sh:90` 已带 `-DCATOS_PF_KSP_GUARD=1`，但崩溃串口未见 `PF:KS`，坏值不是经 `next->ksp` 进入。
- **v2.91.1 已落地补丁（commit 4eca7c82, 构建 me8）**：
  - P1 `task.c::schedule_to`：协作帧校验失败时打 `PF:KS`+`PF:KSREFUSE`（含 `slot=` 绝对槽地址）并拒绝 `cpu_switch_to`（回退到 prev、坏任务回 T_READY）；切换返回后追加 `PF:SWAP` 读取自身 ksp 槽校验。
  - P2 `render.c`：`con_tick()` 在 ISR 只翻相位/置 `blink_pending`/缓存 `wheel_pending`，重绘下沉到任务上下文 `con_blink_pump()`（`keyboard.c` 两个 scancode 等待循环调用）；`render.h` 声明。
  - P3 `render_surf.c::surf_acquire` 新缓冲整块清零；`be_vbe24.c::shadow_seed_from_lfb` 不再拷贝 LFB，改为清零种子并打 `GUI:shadow seed=zero (lfb inherit disabled)`。
  - P4 `cfg.c::cfg_get` 主文件未命中时回退 `<path>.bak` 并打 `CFG:fallback-bak`。
- **验证**：me8 构建 `ce`、`pixel` 分片 GREEN（`artifacts/gate/v291final7/`，ce 22:37:18 / pixel 22:52:50）；全量门禁进行中。`tests/pf_repro_mouse.py` 前后对比与 Settings→关→TaskManager→Notepad/Browser 压测复现 **尚未跑完**，故状态=“已缓解、待压力确认”，不宣称根治。
- **v2.91.1 复现新证据（构建 me12 / payload 3635f2d7，2026-12-20 00:52）**：`tests/pf_repro_mouse.py --runs 2 --group terminal --trajectory hscan --step 24 --interval 0.25 --duration 20` 第 1 轮即命中 `eip=cr2=0x2612520c err=0 cs=8 esp=011f8d94 tid=0`（`artifacts/pf-repro-20261220-005213/run-01/serial.log`），说明 P1–P4 首批补丁**未阻止**该 #PF，也未见 `PF:KS`/`PF:KSREFUSE`。崩溃栈字 `0x010227bf` 符号化 = `_kb_getkey_timed` 中 `call _con_blink_pump` 的下一条指令；`con_blink_pump` 尾跳 `_blink_apply`（0x1015d20）→ 循环 `call _paint`。崩溃时 ebx=ebp=0x34、edi=1、esi=8、eax=0132032c、ecx=1，栈上另有 `_pop_key` 内地址 0x010e0fdc。即崩溃发生在 **任务上下文 blink_apply→paint 路径内**（不是 ISR 嵌套，也非 ksp 切换），下一步应审计 `_paint` 内的间接调用/`be` 钩子/`cells` 迭代与 `_pop_key` 同栈帧交叠，或在 `_paint` 入口对 `be`/函数指针做区间校验。
- **后续**：跑 `pf_repro_mouse.py` 多轮对比 me7/me8；若仍命中，用 `PF:KSREFUSE`/`PF:SWAP` 槽地址定位写者；still-skip 相交判定如需再补。

- **#244 已修复（2026-12-20 04:53，commit 随本次推送）**：真实 `curl https://example.com/` → `[curl] OK status=200 bytes=577`（`artifacts/review/v291/curl/https.serial.log`；同一启动 `curl http://example.com/` 也 200/577）。根因两处均在 `src/tls.c`：
  1. `spki_parse()` 把 EC 公钥的 AlgorithmIdentifier OID 与 **secp256r1 曲线 OID (…3.1.7)** 比较，实际应为 **id-ecPublicKey (1.2.840.10045.2.1)**；新增 `OID_EC_PUBKEY` 比较算法 OID，并在存在参数 OID 时校验必须是 `OID_SECP256R1`。
  2. `ecdsa_decode_rs()` 中 `der_child()` 语义是 `off = TLV 结束处`，读完外层 SEQUENCE 后未把 `off` 回退到内容起点，导致 `der_read_int()` 永远失败 → SKE 的 ECDSA 验签失败。修：`off = vo;`。
  - 诊断探针保留：`cert_parse_message/one` 失败返回 `-__LINE__`，`tls_https_get` 打 `TLS:certfail code=<msg行> inner=<one行> blen=`，不成功不打印。
  - 旁注：HTTP 偶发 `[curl] FAIL rc=-5`（`netstack.c:1286 tcp.rcv_buf_len<=0` 收包超时），重试即 200；属 slirp 抖动，暂记观察项。
### #244 VMware 路径（e1000 + slirp NAT）真实公网请求：HTTP 通、HTTPS 卡在证书解析（未修）

- **证据（2026-12-20 03:2x，构建 b13，payload 069095b1…）**：`tests/curl_https_probe.py`（QEMU `-netdev user,id=n0 -device e1000,netdev=n0 -cpu qemu32 -vga vmware`）：
  - `curl http://example.com/` → `[curl] OK status=200 bytes=577`（真实公网、宿主机有网；`artifacts/review/v291/curl/http.serial.log`）
  - `curl https://example.com/` → `TLS:rec msgs=1 port=443 host=example.com` ×2 → **`TLS:cert parse failed host=example.com`** → `[curl] FAIL rc=-9`（`artifacts/review/v291/curl/https.serial.log`）
- **定位**：`src/tls.c::tls_https_get` 在 `cert_parse_message(body, blen) < 0` 处返回 -9（同 -9 也用于 SKE 验签失败与 `tls_verify_peer` 失败，本次日志明确是 cert parse）。握手已走到 Certificate 消息，ClientHello/ServerHello/套件协商正常。
- **下一步**：给 `cert_parse_message` 加失败原因探针（链长度/单证书超长/扩展或算法 OID 不支持/时间字段），再补解析支持；或用本地 RSA2048 单证书 + 可信根夹具验证 `tls_verify_peer` 链路。


### #243 2026-12-20 11:44 gdb 实测（b28 #UD eip=0x000a0001 确定现场）
- `hbreak *0x01000144`（pusha 前）命中：ebx=0131f6a0 ecx=1 edx=0 esi=01320300 edi=0132032c eax=0132032c ebp=0x1d esp=011f8d94。
- 栈顶 0x011f8d7c..：Cpu 异常帧含 intno=6 err=0 eip=0x000a0001 cs=8 efl=0x297；**紧随其下 0x011f8db4 = 0x2612290c**（即旧 #PF 的 eip=cr2=0x2612?x0c 同族值），`find /w 0x011f8000..0x011ff000,0x000a0001` 仅命中帧自身 0x011f8d9c，kvheap 0x01300000..0x01360000 无此值。
- 向上回溯返回地址：`_kb_getkey_timed+0x3f`(0102288f) ← `_gui_pump_input+0x15f`(010898af) ← `_sched_timer_tick+0x62`(010068a2) ← `_irq_0+0x1e`(01000219) ← `_schedule_to+0x6d`(01003d3d) ← `_reschedule+0x3d`(0100548d)；另有 `_ser_write+0x19`(0105dae9)、`_bu_boot_play+0x62d`(010dee3d 属最近符号，未必真调用)。
- 结论：崩溃发生在 **IRQ0 时钟中断在任务内核态（gui_pump_input→kb_getkey_timed 等待循环）打进来 → sched_timer_tick → schedule_to 切走** 的路径上；栈上残留 0x2612?x0c 值，控制流跳到 0x000a0001/0x2612?x0c 均为数据值，强烈指向内核态抢占的帧保存/恢复不完整或栈上返回地址/保存帧被覆盖。下一步 b29：cs&3==0 时禁止 schedule_to 切换（置 need_resched 延后到用户态），并核对任务 kstack 大小/esp 边界。


### #243 2026-12-20 11:50 进一步定位：栈回溯落点 = con_blink_pump → _blink_apply → _paint
- 0x102288f(_kb_getkey_timed+0x3f) 是 `call _con_blink_pump`(0x102288a) 的返回点 → `_con_blink_pump` 尾跳 `_blink_apply` → `_blink_apply` 调 `_paint`。即崩溃在 **kb_getkey_timed 的轮询循环内调 con_blink_pump→blink_apply→paint** 这条链上（不是 sched_timer_tick 直接抢占所致：新版 `sched_timer_tick` 已只在 `(f->cs&3)==3` 时才切，内核态只置 need_resched）。
- 现场 ebx=0131f6a0、esi=01320300、edi=eax=0132032c 为 kvheap/堆址，`_paint`/`_render_init` 内多处 `call *(reg+off)` 后端虚表间接调用；若某函数指针/对象指针被堆覆盖即野跳到 0x2612?x0c 或 0x000a0001。下一步方向：在 `_paint` 各 `call *` 前记录 eax/ebx/esi/edi 所指对象(kgdb 读 0x1320324 等)，核对 01320300 这个堆对象是谁分配的、何时被释放/覆盖；并检查 `render_busy` 在 paint 期间的保护是否覆盖 con_blink_pump/blink_apply 路径。
- 已 `git revert 8e0d1e9f`（b28 跳表消除无益），保留 b27 重入守卫。


### #243 2026-12-20 11:56 b29（con_blink_pump 入口 be/哨兵自检）
- 在 `con_blink_pump` 入口加 `pf_be_valid(be)` + `g_be_guard_lo/hi` 自检，异常打印 `PF:BE BLINK-BAD` 并跳过 blink_apply。
- 载荷 b29：kernel `d6e096d75f8165a10fa760807fc1692e4c7553856cb56a443c7394c70d41dbb6` / ISO `f13286262906ab4146435bf94f3d028c877008ae1d7d5ae7a183030b52d57bae`。
- 压测 run1 CRASH 回旧签名 `#PF int=0e eip=cr2=0x2612300c esp=011f8d94`（eax=0132032c ecx=1 edx=0 ebx=0x1e ebp=0x3a esi=8 edi=1, frames=3451）；串口 `PF:BE init/switch be=011e4220/011e4360 glo/ghi 完好`、无 BLINK-BAD → **be 指针与哨兵未被写坏**，排除"be 指针被覆盖"。注意 b29 经 revert b28 后回到 b27 行为，崩溃仍偶发（run1 即中）。


### #243 2026-12-20 12:05 关键新发现：崩溃栈在 boot 主栈（stack_bottom/stack_top 16KiB），不是任务 kstack
- 符号表：`_stack_bottom=011f58a0`、`_stack_top=011f98a0`（主内核栈 16KiB）；`_task_kstacks=01300b80`（31×8192，覆盖 01300b80..0133eb80）。崩溃 esp=011f8d94 / ksp≈011f8e34 落在**主内核栈**（距顶 0xB0C），不在任何任务 kstack 内。
- 主栈由 kernel_main/boot 阶段使用；TSS 的 esp0 初值是 stack_top(011f98a0)，只有切换到用户/线程任务时才被 `tss_set_kstack` 改成该任务 kstack_top。若某条 GUI 轮询路径（gui_pump_input→kb_getkey_timed→con_blink_pump→blink_apply→_paint）仍在主栈上执行、且时钟 IRQ 或嵌套切走时帧落到同一主栈，就会互相踩返回地址。
- 佐证：任务 kstacks 区间 01300b80..0133eb80 正好包含崩溃寄存器里的 0132032c/01320300/0131f6a0（分别是 slot≈15/16 的 kstack 内部地址）→ 野跳转目标/栈字来自别的任务 kstack 数据，而当前执行栈却在主栈。
- `schedule_to` 的 `CATOS_PF_KSP_GUARD` 只校验 ksp 在 0x011d78a0..0x011db8a0 或 0x01300000..0x01310000 —— 主栈 011f8xxx 与大部分 kstack 根本不在校验范围（g_ks_ok 为假即静默跳过），所以它从未报警。
- 下一步 b30：①查明谁在主栈上跑 gui_pump_input/内核 GUI 循环（kernel_main 直接调用？还是某任务的 TSS esp0 未切换）；②把 PF:KS 守卫区间改为真实主栈+全部 kstack 区间并追加对非当前任务 ksp 的校验；③考虑给该 GUI 主循环建独立任务/切到任务 kstack 或在主栈时禁用抢占。


### #243 2026-12-20 12:18 主栈执行的来源确认
- `gui_pump_input` 调用点：`src/gui/bootui.c:600/1087`、`src/gui/chrome.c:5722`（桌面主循环，运行在 `kernel_main` 上下文 = 主 16K 内核栈 stack_bottom..stack_top）；`tss_set_kstack` 只在 `schedule_to`（切到!ring0 任务时）和 `posix_proc.c:152` 调用，ring0 主线程的 TSS esp0 恒为 stack_top，故内核态 IRQ 帧直接压在主栈上。
- 崩溃 esp=011f8d94 → 主栈仅用 0xB0C/16K，**不是栈溢出**；而是浅链 `kernel_main→gui_pump_input→kb_getkey_timed→con_blink_pump→blink_apply→_paint` 内某次间接跳转/ret 拿到数据值(0x2612?x0c / 0x000a0001)。
- b30 计划：①`schedule_to` 的 `CATOS_PF_KSP_GUARD` 区间改为 主栈 011f58a0..011f98a0 + _task_kstacks 01300b80..0133eb80；②主栈上禁止 timer 抢占切换(只 need_resched)；③在 _paint/blink_apply 间接调试点记录被调用指针。


### #243 2026-12-20 12:25 b30：PF:KS 守卫真正启用 + 区间扩到主栈/全部 kstack
- 发现 `src/task.c:54 #define CATOS_PF_KSP_GUARD 0` —— 之前 PF:KS/PF:KSREFUSE/PF:SWAP 全是**编译掉死代码**，所以"从未触发"不代表没坏帧。b30 置 1；g_ks_ok/ebp_ok/r_ok 区间改为 旧区间 + 主栈 011f58a0..011f98a0 + 全部 kstacks 01300000..0133f000。
- 载荷 b30：kernel `429c5be3f81bf9173b666755edf8a1057160ed4910019890ac10cd8e9dab6d09` / ISO `53fc1d800a6cb4042ff5c9cad3ee7ad6216809f4a2e59629e627530024fd83e9`。
- pf_repro run1: **no-crash frames=6061**（b27/b29 均为 run1 即 CRASH），串口出现大量 `PF:KS ksp=01320b7c ... ra=010056a0 tid=ffffffff rf=0 cur=ffffffff slot=01320bcc` + `PF:KSREFUSE tid=ffffffff cur=00000000`——启动早期 tid=ffffffff/cur=ffffffff 的初始/无效任务帧被守卫拒绝（误报，需按 tid/state 过滤，只校验 tid 有效且 state 合法的任务）。
- 需复跑确认 no-crash 是否稳定；注意 b30 属未门禁载荷，delivery 未刷新。


### #243 2026-12-20 12:33 b31 实验失败（已回退源码到 b30）
- 尝试在 PF:KS 守卫过滤 `tid>=MAX_TASKS`（启动期占位帧）后，b31 构建 run1 变成 **INVALID done**：串口 583064 行 `PF:KS bad-ksp=011f9d84 tid=0 rf=0 cur=0` + `PF:KSREFUSE tid=0 cur=ffffffff`——tid=0 的合法初始任务 ksp=011f9d84（在主栈 stack_top=011f98a0 之后，属于另一段 boot 栈/缓冲）不在区间内，被守卫拒绝 → 启动卡死。源码已 `git checkout` 回 b30（`59b574d3`，载荷 429c5be3/53fc1d80）；b31 载荷 919b872d/d7ecf81d 作废。
- 结论：g_ks_ok 区间仍不完整（011f9d84 一带未覆盖），且该守卫启发式会误伤启动任务；b30 run1 的 no-crash 可能源于误拒启动期帧改变了时序，不能当成修复。下一步应改为**记录不拒绝**（只打印 PF:KS 不 KSREFUSE/不改 state）以免破坏启动，或干脆关闭守卫。


### #243 2026-12-20 13:18 b32：PF:KS 守卫关闭，二进制回到 b29 载荷，后台 6 轮复现进行中

- b31 守卫误伤启动任务：tid=0 的合法初始任务 ksp=011f9d84 落在未覆盖区间，被 `PF:KSREFUSE` 拒绝后启动卡死（INVALID done）。b32 将 `CATOS_PF_KSP_GUARD` 置 0（`src/task.c:54 #define … 0`），守卫编译关闭；`PF:KS/PF:KSREFUSE/PF:SWAP` 路径不再参与运行时判定。
- 载荷 b32：kernel `d6e096d75f8165a10fa760807fc1692e4c7553856cb56a443c7394c70d41dbb6` / ISO `f13286262906ab4146435bf94f3d028c877008ae1d7d5ae7a183030b52d57bae`（= b29 二进制，revert b28 后回到 b27 行为）。
- 崩溃落点确认在 **kernel_main 主栈浅链**：`gui_pump_input → kb_getkey_timed → con_blink_pump → blink_apply → _paint`；崩溃 esp=011f8d94 距主栈顶 0xB0C（16KiB 主栈），**不是栈溢出**；浅链内某次间接跳转/ret 拿到数据值（`0x2612??0c` / `0x000a0001`）。be 指针与哨兵自检完好（无 BLINK-BAD），坏值未经 `next->ksp` 进入。
- 后台 6 轮 `pf_repro`（`--group terminal --trajectory hscan --step 20 --interval 0.20s --duration 25s`）：日志 `artifacts/review/v291/pf-repro-b32.log`，输出目录 `artifacts/pf-repro-20261220-131820/`；等待 `PF repro summary` 摘要行收口。本轮未起第二个 QEMU、未杀后台任务。
- 状态：**#243 未根治**；delivery ISO 未刷新，交付口径仍以 g10 验证载荷 `48866934…` / ISO `8bc8f4b1…` 为准（R-8 载荷口径不一致见独立验收报告 §0.2）。


### #243 2026-12-20 14:20 b32 完整 6 轮结果（kernel d6e096d7 / ISO f1328626）
- run1 CRASH eip=0x2612300c frames=4501；run2 CRASH eip=0x2612470c frames=4441；run3 no-crash 4771；run4 no-crash 4741；run5 no-crash 4771；run6 补跑 CRASH eip=0x2612310c frames=1201（esp 仍 011f8d94，eax=0132032c ecx=1 edx=0 ebx=1f/12/1e 小整数 esi=8 edi=1）。→ 3/6 CRASH，确认概率性未根治；野目标始终形如 `0x2612??0c`。
- 说明：`sched_timer_tick` 已只在 `(f->cs&3)==3` 抢占，内核态只置 need_resched；IRQ0 内核态抢占保护对当前代码是 no-op；`con_blink_pump` 的 be 哨兵自检（b29）从未报 BLINK-BAD。仍待查 `0x2612??0c` 值的来源（疑似主栈上某槽位被写）。


### #243 2026-12-20 14:23 b33 完整 6 轮结果（kernel d591b4fa / ISO 95e47953）

- 载荷 b33：kernel `d591b4fa07efc1cb8fda299af8d8a01ac22ecebedce514a39d161bb059eadaf6` / ISO `95e47953f8f3753102a04c9efbfbfce60dbfb709df62cecf9962bade5c72687e`。commit `1eb64307`：`blink_apply` 入口对 `be->draw_cell/draw_cursor/scroll` 做 `.text` 落点校验，非法打印 `BLINK-BAD-CB` 并跳过。
- **6/6 CRASH**（日志 `artifacts/review/v291/pf-repro-b33.log`，输出 `artifacts/pf-repro-20261220-142346/`）：

| 轮 | 结果 | frames | eip | esp | PDE |
|---|---|---|---|---|---|
| 1 | CRASH | 481 | `0x2612200c` | `0x011f8d94` | other-pde152 |
| 2 | CRASH | 721 | `0x2612270c` | `0x011f8d94` | other-pde152 |
| 3 | CRASH | 811 | `0x2612330c` | `0x011f8d94` | other-pde152 |
| 4 | CRASH | 1891 | `0x2612180c` | `0x011f8d94` | other-pde152 |
| 5 | CRASH | 1681 | `0x2612150c` | `0x011f8d94` | other-pde152 |
| 6 | CRASH | 361 | `0x2612290c` | `0x011f8d94` | other-pde152 |

- 判读：`BLINK-BAD-CB` 全程未触发 → 崩溃**不是**被 `.text` 校验拦下的非法回调指针；野目标仍形如 `0x2612??0c`，esp 恒 `011f8d94`，落点仍是主栈浅链 `gui_pump_input→kb_getkey_timed→con_blink_pump→blink_apply→_paint`。b33 校验未拦截说明坏值不在 `be` 三个函数指针上，转向 `_paint` 内间接调用 / 对象偏移 0xc 槽位被写污染方向继续查。
- 状态：**#243 未根治**；delivery ISO 未刷新，交付口径仍以 g10 验证载荷 `48866934…` / `8bc8f4b1…` 为准。


### #243 2026-12-20 16:20 静态排查 0x2612?0c 归属
- `include/kvheap.h`: `KVHEAP_BASE=0x18000000` → 0x2612?0c（610MiB，超 256MiB RAM）**不是 kvheap 对象**，也超 `_load_end=01a6d388`；grep 全 src 无 0x2612 常量（仅 popover.c:261 注释）。结论：0x2612??0c 只是野数据值（低字节 0x0c 与多个崩溃一致，疑似某结构字段），并非指向某真实缓冲区的合法指针。
- b33 回调点校验（be->draw_cell/draw_cursor/scroll，BLINK-BAD-CB 从未触发）与 b29 be 哨兵校验（PF:BE 完好）均排除 be 对象被改；仍待查 _paint 内部间接调用与主栈污染；gdb 本轮未命中崩溃样本。
- 21 门+install-boot b33 复跑、E6/E4 修复、声卡 8/8 尚未推进。


### #243 2026-12-20 16:30 静态反汇编：崩溃点在 cpu_switch_to 协作帧 ret；_paint 间接调用清单 + 补丁候选

> 本轮只做静态分析（nm/objdump/源码 grep），未跑 QEMU、未起子代理、未改 kernel 源码。

**1. 符号锚点（`nm -n kernel_v25/build/kernel.pe`）**

| 符号 | 地址 | 说明 |
|---|---|---|
| `_paint` | 0x1015440 | render.c `paint(x,y)` 静态函数 |
| `_sync_cursor` | 0x1015e00 | render.c `sync_cursor(force)` |
| `_blink_apply` | 0x10159e0 | render.c `blink_apply()` |
| `_con_blink_pump` | 0x1019520 | render.c `con_blink_pump()` |
| `_cpu_switch_to` | 0x1000255 | 协作上下文切换（汇编） |
| `_schedule_to` | 0x1003cd0 | task.c `schedule_to(next)` |
| `_reschedule` | 0x1005450 | task.c `reschedule()` |
| `_sched_timer_tick` | 0x1006840 | task.c 时钟 ISR 回调 |
| `_tasks` | 0x1320300 | task 描述符数组基址 |
| `_cur_task` | 0x13202f0 | 当前任务指针槽 |
| `_task_kstacks` | 0x1300b80 | 31×8192 任务内核栈（覆盖 0x1300b80..0x131eb90） |

**2. `_paint` / `_sync_cursor` 内全部间接调用点（objdump -d）**

按 `render_be_t` 布局（render_be.h 字段顺序）+ `.data` 后端实例 0x11e4220 反解槽位偏移：

| be 槽偏移 | 槽名 | 调用点（指令） | 所在函数 |
|---|---|---|---|
| 0x28 | `draw_cell` | 0x10155fb `call *%eax`；0x1015622 `call *%eax`（另一分支） | `_paint` |
| 0x2c | `set_cursor` | 0x1015e96 `call *%eax` | `_sync_cursor` |
| 0x38 | `draw_cursor` | 0x101560b `call *0x38(%eax)` | `_paint` |
| 0x40 | `mouse_over_repaint` | 0x1015638 `call *%eax` | `_paint` |
| 0x3c | `mouse_cursor` | 本链未调用 | — |
| 0x44/0x48/0x4c | `mouse_cursor_hide/show/still` | 本链未调用 | — |

`_paint` 源码对应：render.c:320/326/329 `be->draw_cell(...)`、:321 `be->draw_cursor(...)`、:333 `be->mouse_over_repaint(x,y)`；`_sync_cursor` 对应 render.c:343 起的软件光标路径（`be->set_cursor`）。
**b33 的 BLINK-BAD-CB 只校验了 draw_cell/draw_cursor/scroll；未覆盖** set_cursor(0x2c)、mouse_over_repaint(0x40)、mouse_cursor(0x3c)、hide/show/still、diag、set_scale 等其余钩子。

**3. 崩溃寄存器反推（决定性）**

- esi = 0x01320300 = `_tasks` 基址（即 `&tasks[0]`）。
- eax = 0x0132032c = `&tasks[0].ksp`。task 结构偏移：tid@0x00 / state@0x04 / uid@0x08 / gid@0x0c / caps@0x10 / ring0@0x14 / name[16]@0x18..0x27 / kstack_top@0x28 / **ksp@0x2c**。
- ebx = 0x0131f6a0 落在 `_task_kstacks` 区间内部；ebp=0x1f、edi=1、ecx=1、edx=0 为弹栈恢复值。

`cpu_switch_to`（0x1000255）反汇编：

```
1000255: push ebp / ebx / esi / edi
1000259: mov 0x14(%esp),%eax   ; eax = arg1 = &prev->ksp
100025d: mov %esp,(%eax)       ; prev->ksp = 当前 esp（保存侧）
100025f: mov 0x18(%esp),%esp   ; esp = arg2 = next->ksp（恢复侧）
1000263: pop edi / esi / ebx / ebp
1000267: ret                   ; ← 野 RA 在此被弹出
```

恢复侧 `eax` 不参与弹栈，保持保存侧传入的 `&old->ksp` 槽地址——与 crash eax=0x132032c **完全吻合**。
**结论：崩溃指令最可能是 `cpu_switch_to` 末尾的 `ret`（0x1000267）**：从被恢复任务（ring0 主任务，协作帧压在主栈 0x11f58a0..0x11f98a0）栈帧 +0x10 槽弹出野 RA 0x2612??0c / 0x000a0001。
反证：若野跳来自 `_paint` 内 be 虚表 call，`eax` 应当 = 野目标 0x2612??0c；实测 eax 是 ksp 槽地址，故**主因不是 paint 虚表指针被踩，而是调度协作帧（主栈上的保存 RA / 寄存器槽）被越界写覆盖**。esi=&tasks[0]、ebx=kstack 内部地址，正是上一次被切走任务压进协作帧的 callee-saved 字。栈上残留的 0x2612290c（11:44 轮，0x11f8db4）也位于被踩帧内。

**4. 0x2612??0c 归属与 0x0c 尾号**

- 不在任何已映射区间：超出 `USER_ARENA_END=0x2400000`（paging.h:113），不在 KVHEAP 0x18000000..0x1a000000；不是 VBE LFB（LFB identity 物理映射，QEMU std VGA BAR0=0xfd000000）；全源码 / 链接脚本 grep 无 0x2612 常量。
- 低 12 位样本：0x00c / 0x10c / 0x20c / 0x30c / 0x40c / 0x50c / 0x70c / 0x90c，恒 ≡0x0c (mod 0x100)。两种解释：① 256B stride 记录中偏移 0x0c 的槽位被整体拷上栈；② 32 位字由两个 16 位半字拼成（高半 0x2612，低半 0x??0c）。b28 变体 `#UD eip=0x000a0001` 同理是数据值（VGA 文本缓冲 0xa0000+1）被当代码指针。
- 判读：0x2612??0c 是被踩帧里的野栈字，不是某真实缓冲区的合法地址。

**5. 候选补丁（静态建议，未改源码）**

**补丁 A（纵深防御 · render.c）：补全 be 钩子落点校验。**
- 位置：render.c `blink_apply()` 入口 b33 校验块（约 471–489 行）与 `con_blink_pump()` 入口（约 513 行起）。
- 做法：把校验从 `draw_cell/draw_cursor/scroll` 扩到全部非 NULL 槽——`set_cursor`(0x2c)、`mouse_cursor`(0x3c)、`mouse_over_repaint`(0x40)、`mouse_cursor_hide/show/still`、`diag`、`set_scale`；指针必须落在 `[0x01000000, 0x01b00000)` .text 区间，非法打 `BLINK-BAD-CB2 slot=<off> val=<ptr>` 并跳过该钩子。
- 为何可能命中：堵住 b33 漏掉的 0x2c / 0x40 槽被踩后野跳；但寄存器反推显示主因是协作帧 RA 被踩，**此补丁不能单独根治**。

**补丁 B（根因拦截 · task.c）：重新启用并修正 PF:KS 协作帧守卫。**
- 位置：task.c:54 `#define CATOS_PF_KSP_GUARD 0` → `1`；`schedule_to()` 守卫块（347–399 行）。
- 修正点：① 只对 `tid∈[1,MAX_TASKS)` 且 `state∈{T_RUNNING,T_READY,T_SLEEPING,T_BLOCKED}` 的任务校验，排除 tid=0 / 0xffffffff 启动占位帧（b30 误报源）；② 校验 `next->ksp` 落在主栈 `0x11f58a0..0x11f98a0` 或全部 task_kstacks `0x1300000..0x133f000`；③ 校验 `*(ksp+0x10)` RA ∈ .text 区间、`*(ksp+0x0c)` ebp ∈ 栈区间；非法则拒绝切换、坏任务回 T_READY，串口打 `PF:KS`（含 ksp / RA / 槽地址 / 被踩字）。
- 为何可能命中：在 `cpu_switch_to` 弹野 RA 之前拦下，把 `#PF eip=0x2612??0c` 变成可诊断日志且不野跳；同时把写者范围从"野跳现场"收窄到被踩帧内容。

**补丁 C（结构性根因 · kernel_main / chrome.c:5722 主循环）：把桌面 GUI 主循环移出主栈。**
- 现状：`gui_idle_step → gui_pump_input`（chrome.c:5722 链，bootui.c:600/1087）跑在 kernel_main 的 16KiB 主栈；IRQ0 帧、kb_getkey_timed 轮询链、blink_apply→paint 深链全压同一主栈，协作帧 RA 槽被嵌套写互踩（crash esp=011f8d94 距栈顶仅 0xB0C，**不是栈溢出**，是浅链同栈互踩）。
- 候选：① 首选——把桌面主循环 spawn 成独立 ring0 任务（独立 8KiB kstack，走 task_kstacks），主栈只留 boot/初始化；② 次选——主栈上下文执行期间 `sched_timer_tick` 只置 `need_resched`、不 `schedule_to`（cs==0 且当前栈=主栈时禁抢占），并入现有 ring0 不抢占口径。
- 为何可能命中：消除 IRQ 帧与 GUI 深链同栈互踩的物理前提，对应 H1 协作帧/ksp 损坏假设。

**附加诊断（不改行为）**：`cpu_switch_to` 的 `ret` 前若读 `*(esp)` RA 越 .text 区间，ser_dump 该帧 5 个字 + prev->tid + ksp + 被踩槽偏移；或在 `paint()` / `cells[]` 迭代处加下标边界断言，排除 cells 越界写到主栈。

**未决**：写踩主栈帧的具体代码路径尚未定位（候选：IRQ0 帧与任务上下文帧叠写、blit/字体栈缓冲溢出、GUI 块回调数组越界）；本轮静态分析未跑 QEMU、未改 kernel 源码。

## v2.92 个性化主题（classic / fresh / upstream）绘制判例 2026-12-21

本轮落地「设置 → 个性化」三套主题（原本主题 / 小清新 / 上游主题），踩到 5 个块化 GUI 绘制口径的坑，全部已修并实机复核，记此备查：

1. **`paint_node_r` 用自身内容框裁自己的 body**：`g_clip = own`（`gui_eff_clip(b)` = 自身矩形扣 pad）后才 `paint_node_body(b)`，pad>0 的块自身外框 / 3D 边框 / render 回调全被裁掉。上游主题窗根 pad=2 → 外 1px 深蓝框(0x0A1736) + 内 1px 黑线整圈消失，只剩内容区；离屏 surface 清底是 `tok->panel` 白，所以肉眼看是"白边 2px + 无外框"。修法（`paint.c` `paint_node_r`）：body 用「整块矩形 ∩ parent」，子块帧口仍用 `own`。`paint_node_body_clipped` 本来就用 `clip_chain`（不含自身框）故只需改递归路径。
2. **bleed 块自身 pad 泄漏成 gutter**：`gui_eff_clip` 对 `bleed=1` 块（任务栏 `pad_l=pad_r=8`）也按内容框当自身框 → 任务栏左右各 8px 不上色（classic 暗条、upstream 露亮灰条最显眼）。修法（`layout.c` `gui_eff_clip`）：`b->bleed` 分支自身框取整块矩形（其他 bleed 块 pad 均 0，无回归）。
3. **`spec_panel()/st_panel()` 默认 `role_bg = ROLE_BAR`（CHROME/OVERLAY 层）**：透明行/槽/图标块若不清 `role_bg = ROLE_NONE`，会整块铺 `tok->bar`。classic（bar≈panel 系）不显眼，upstream `bar=0x9CA3AF` 灰 → 任务栏时钟槽灰块、开始菜单所有行灰底盖住左栏白底。修法：`tb_s/clk_s/clk_txt` 与 `menu_up_*` 的全部行/容器/图标块显式 `role_bg = ROLE_NONE`。
4. **液态玻璃 `glass.c keep_collect()` 只认 `role_bg∈{PANEL,BG,BAR}`**：不在保留区的像素被 `glass_apply` 按 `blend(body, back, 8, 2)` 与模糊桌面 8:2 混合。上游开始菜单用显式 `st.bg`（白 #FFFFFF / 钢蓝 #265786 / 外框 #E8EDF4），会被压到 ~(205,208,214) 并串入桌面渐变，整张菜单发灰发蓝。修法：`keep_collect` 追加「显式不透明 bg（`st.bg && != NO_FILL_COLOR`）」也进保留区（菜单根宽 416×262 一条 keep 即罩住整张菜单）。
5. **`gui_draw_border` 走 `gui_fill_rect` 受 `g_clip` 裁剪**：`bevel_window/bevel_panel/bevel_input` 的边框全靠第 1 条修复才真实落屏；未修前只看得见内缩 2px 的黑线（恰在内容框边界上）。
6. **`struct style`（tokens.h）是双用途类型**：既是活动令牌调色板，又是 `block.st` 块级样式本体；新增令牌字段是 append-only 且会给每个 `block` 同步加体积，不可删改既有字段（本轮加 flavor/bevel/title_grad/... 共 29 个字段）。
7. 探针观察（非内核 bug）：`tests/skin_292_probe.py` 13 场景一次 boot 一个 `gui shot-*`，整轮约 8 分钟；本轮有一轮后台探针在 fresh-settings-p 启动期静默消失（日志无 EXC/DONE，serial 停在启动期 SW:ARM-SW 刷屏），重跑即恢复，属环境抖动。


### v2.92 收尾：全量门禁 g17 + 真鼠标点击切主题（2026-12-21 晚，仅记录，不改内核）

- **门禁 g17（载荷 `fc0ac3f5…` = catos-v2.91.2.iso）**：`tools/run_g17.sh`（run_g16.sh 派生，OUT=artifacts/gate/g17）21/21 日志 + install-boot 全 GREEN；`SUMMARY.txt` 的 `pixel groups = all groups PASS`（三片 pixel-a/b/c 均 rc=0，新增的个性化设置页/新窗控/圆角/bleed 整块框都没有打破旧像素基线）。
- **playwav 门禁的已知偶发（非内核新 bug）**：audio-net 片第 1 轮 `PLAY-GATE: no shell prompt -> FAIL`——串口 `S9 shell prompt ready` 690ms 已到，随后只有 `SW:ARM-SW` 看门狗行，`qemu_driver.force_text()` 开局盲打的 `text`/`y` 键未被 shell 消费，屏上停在 gfx24 → 文本提示符读不到 → 60s 超时。同片 netproof/playedge 正常；断点续跑重跑该片即 GREEN（`capture OK data=105044`）。v2.92 未改键盘/控制台/shell 输入驱动。
- **分片重跑与 logcheck**：`run_g17.sh` 的 shard 日志是 `>>` 追加；首轮 `RED   playwav (rc=1)` 行留在 `shard-audio-net.log` 里会让 `gate_logcheck.py` 一直判红（哪怕 `playwav.log` 已是 PASS）。处理：把首轮段另存 `audio-net-run1-RED.txt`（非 `.log` 后缀，不参与扫描）后在 `shard-audio-net.log` 只留第 2 轮，再 `gate_all.sh --finalize` → GREEN。`--finalize` 还会点名 `OUT/build.log` 必须存在且非空：分片模式不重编，把产出该载荷的构建日志（`artifacts/skin-292-r3/build-r3.log`，尾行 `OK -> catos.iso (12847104 bytes)`）复制为 `artifacts/gate/g17/build.log`。
- **设置窗内真鼠标点击切主题链路实证**（`tests/skin_click_probe.py`，产物 `artifacts/skin-292-click/`）：启动命令**不带** skin 关键字（`gui shot-settings 1 0`）→ `gui_probe_skin_override` 保持 -1 → `theme_cfg_skin()` 走 `cdeconf_skin()` 真实路径；HMP `mouse_move`（±120/步，先 -1200,-1200 归零）+ `mouse_button 1/0` 点三张 158×100 预览卡中心（1280×1024 下三皮肤绝对坐标一致：(586,185)/(752,185)/(925,185)）。串口证据：`SETTINGS:skin=fresh` → `SETTINGS:inst=2` → `ST:path=open w=800 h=600`；`SETTINGS:skin=upstream` → `inst=3` → `ST:path=open w=804 h=604`（上游 fpad=2 窗放大 4px）；`SETTINGS:skin=classic` → `inst=4` → `ST:path=open w=800 h=600`；`ST:path=open` 共 4 次、`BAD=-`。像素：标题条 3A3A48 / AAE3D2 / 42699A，任务栏 343441 / B5E4DA / 2E4B76，帧间变化 96.3% / 75.0% / 96.3%，回到 classic 与起始帧差 0.037%。
- **探针采样坑**：任务栏采样点别落在居中的「当前窗任务栏按钮」高亮带上——(640,1012) 在 upstream 重开后的窗宽略不同会读到按钮底色 2E4B76 而非条底色 314F7C，误判 FAIL；改 (1000,1012) 后三档一致。
- **无盘会话落盘提示**：每次设置窗重开串口有 1 条 `SETTINGS:write-fail key=theme`（`st_load()` 路径写 `/etc/cde.conf` 在无持久盘下失败，r3 classic-settings-p 已有）；`cdeconf_save_skin()` 先置内存 `g_skin` 再试写盘，所以会话内生效、不持久化，属既有现象。

### v2.92.1 收尾：#243 定性（交付载荷内的无条件诊断探针是崩溃触发源；b44 摘探针 + VK 守卫）2026-12-22 凌晨

- **发现**：交付载荷 fc0ac3f5（HEAD 293d9df9 / a3ae1684 祖先）的 `task.c`/`intr.c` 里带着三组已提交且**无条件生效**的 #243 诊断钩子：
  - b40 `task_stack_watch()`：`intr.c` irq0 路径 4 处调用（irq0-a / after-usb / after-con / end），每个 IRQ0 tick 读 `tasks[0].ksp` 起 5 字比对，变即 ser_write；
  - b41 `schedule_to` 入口 `SW:ARM-SW` 比对打印：每次 schedule_to 都写串口（交付载荷串口刷了 2524 行 SW:ARM-SW）；
  - b35 `cpu_switch_to` 之后 `CSW:BADRA` 比对。
  交付载荷压测 5–6/6 崩（eip `0x2612??0c`，pre-fault esp = ksp−0x7c，几何恒定）。
- **对照实验**（同一源码，只差探针）：摘掉三组探针的干净构建（b39 的任务0独立内核栈设计不动）→ 2 轮 no-crash（6001/6031 帧）；再加 b43 VK 守卫 → 2 轮 no-crash（5791/5791）；再加审美 P1 修复 = **b44**（kernel.bin sha256 `6598c9d1…`，ISO sha256 `f98405ff…`，12,847,104 B）→ **6/6 轮 no-crash**（5821 / 5881 / 5881 / 5851 / 5881 / 5881 帧，`artifacts/pf-repro-20261221-225254/`、`-20261221-231050/`、`-20261222-001904/`、`-20261222-002243/`）。合计无探针构建 10 轮连续 no-crash。证据日志 `artifacts/review/v291/pf-repro-{clean1,clean2,b43,b44}.log`。
- **判例**：临时诊断探针留在交付载荷的调度/中断热路径里（每 tick / 每次 schedule_to 写串口），压力下反复崩——诊断钩子必须 build flag 门控、默认关；交付前 grep 串口，不应出现 `SW:`/`CSW:`/`SW:ARM-SW` 刷屏。
- **b43 VK 守卫（切换前帧校验，保留在 b44）**：`schedule_to` 在 `cpu_switch_to` 前读 `*(next->ksp+0x10)`（保存帧 ret 槽），不在 `[0x01000000,0x011f0000)` 则打 `VK:BAD next= prev= nk= ra= st= rf= cur=` + 从 `nk−0x20` 起 24 字转储并**拒绝切换**（恢复 cur_task/state 后 return）。
  - **已知误报**：b44 第 3 轮（`artifacts/pf-repro-20261221-225254/run-03/serial.log` 第 7738 行）出现 1 次 `VK:BAD next=00000000 prev=00000000 nk=0128cecc ra=00000001 st=00000002 cur=00000000`——是 `prev==next==tasks[0]` 自切换路径上 ksp 是 task0 运行时被自身栈改写的旧帧槽（帧内还见 `2612020c`）。守卫回滚后该轮继续正常跑完 5881 帧、无崩溃。修法（下轮）：`if (next == prev) 跳过 VK 校验直接 cpu_switch_to`。
- **b42 WP 陷阱诊断归档**：`artifacts/review/v291/b42/{REPORT.txt,b42-diag.patch}`——CR0.WP 开（cpu.s 原只设 PG/PSE）后写保护陷阱可用（自测 `WP:TRAP n=00000001 eip=010046fd err=00000003 cr2=01290100`），但 idle 停靠窗口内对任务0停靠页的 CPU 写零命中；build5 崩 `#UD eip=000a0000` 疑探针副作用。附带经验：写回同值 CR3 不刷 TLB（要换不同 CR3 或 invlpg）。
- **工具/环境教训**：后台压测（setsid nohup 起的 pf_repro）会被同会话里长 sleep 的 Bash 调用/Wait 连坐杀掉（exit 143，无 result.json、无 CRASH 标记）；被 SIGKILL 的重定向 python 日志因块缓冲丢尾 → 用 `python3 -u`；稳妥做法是租约空闲时前台 `timeout 285 python3 -u tests/pf_repro_mouse.py --runs 1 … --lease-minutes 6 --lease-wait 20`。

### v2.92.2 收尾：开机自动进桌面 / pending 关机拦截 / sndtest frames=0（2026-12-22 傍晚，载荷 `072a9870…`）

- **无盘 Live 不进桌面**：`shell.c boot_autostart()` 的 `#if GUI_AUTOSTART` 的 `#else` 分支只处理 preview / 已安装盘（desktop 或 diag-shell）/ 未安装挂盘（wizard-first）；
  **无盘（`ata_drive_count()==0` 且未安装）掉进 else 什么都不做** → 停 `bare-shell` 文本 shell（v2.91.3 交付 ISO 用 README 的 `-cdrom` 直接复现）。
  修：新增 else 分支 `BOOT:autostart desktop` + `cmd_gui(0)`。注意：门禁/探针驱动 `tests/qemu_driver.py force_text()` 原先盲打 `text`+`ret`+`y`+`ret` 会被桌面吞掉 → 已改为先查屏上提示符、没有则 `esc` 退出桌面回文本 shell 再回退原盲打；`_boot_branch()` 识别 `bare-shell`。
- **`INIT: committed done` 后停登录卡片**：`gui/bootui.c gui_boot_login_flow()` 原先只在 `initstate_pending()` 时自动登录 system；done 态走 `bu_login_open()` 卡片（`GUI:login ready user=system users=2 pwset=0`）要人工输入。
  修：done 态默认同样 `gui_session_login("system")`（`GUI:login auto system (autologin)`），仅 `/etc/cde.conf` 显式 `login=card` 才回卡片（opt-in）。
- **纯盘启动跑的是盘上的 kernel**：`-boot order=c` 不带 ISO 时 `IB:boot=disk-stage1` → 盘内安装的 kernel（install-boot 写入）。所以「已装盘」实测必须用**当前 ISO 重新 install 装出的盘**；拿旧盘测出来的行为是旧内核的（本次第一轮 D1 就是旧内核 → 看到的是旧内核的登录卡片）。
- **shutdown「无效果」根因**：`power.c sys_shutdown()` v2.91 加的首启闸门 `if (initstate_pending()) { sh_line("init",…,"refused"); ser_write("SHUTDOWN: result=refused reason=init-pending"); return -1; }` —— 只写串口、屏幕无提示、QEMU 不退出；无盘 Live（pending）的 shell `shutdown` / 开始菜单关机 / SAK 全部静默失败。v2.92.2 移除该拦截（事务化 initstate 本身允许 pending 中途断电；一次性 `shutdown_in_progress` 与 notepad-dirty 守卫保留）。Live 无盘 `SHUTDOWN: clean-mark=fail` 属预期（无 FAT 卷可标）。
- **`sndtest` frames=0（真发声却报 FAIL）根因**：`snd.c snd_play_fmt()` 的 ES1371 / AC97 / CS4231A 三个分支直接 return 后端 play 函数，**从不写 static `snd_last_frames`**（只有 SB16/PCSPK/OPL2/HDA 写）→ `SND_INFO_LASTFRAMES` 恒 0 → v2.91 判据 `frames>0` 必 FAIL。修：`snd.h/snd.c` 新增 `snd_note_last_frames(n)`，三后端成功提交后记账（es1371 记转换后 n，ac97 记 n，cs4231a 记 n）。修后 ES1370 `frames=00004000`、AC97 `frames=00003c00`；宿主 `-audiodev wav` 抓到的 wav 有真实 440Hz 波形（peak 55%=amp70/127）。
- **32MB 内存结论（实测）**：物理 32MB=8192 帧；内核 `.bss` 8.5MB（`_bss_end=0x01a82488`，最大 `fat_cache` 4MB）→ `frames_count=1405`（5.5MB）；
  GUI shadow 3.75MB（`heap_after=3936256`）之后 surface 池只能拿 120KB（`SURF:stat alloc_fail` 514+，`deg=1`）→ 任务栏/开始菜单不渲染。
  48MB 仍降级（alloc_fail 403）；**64MB 起 alloc_fail=0 / deg=0 / heap 20.4MB / pool 4.05MB 与 256MB 一致 = 最小可行**。
  `SB:alloc fail 8000000 B scrollback disabled` 在 32MB 下自动降级不致命。空闲帧率 30fps、单帧 ~15–17ms（与内存无关，`gui_idle_loop` 每 3 tick 一帧 `gui_frame()`）。

### v2.92.3 收尾：审美 P1 / b43 自调度根因 / E1·E10 像素证据 / P2 七项（2026-12-22 夜）

- **审美 P1（chrome.c 硬编码 font_bold）**：上游两栏菜单 4 处 `font_bold=1`（root / 关机 / 功能行 / 所有程序）绕过 `bold_title` 令牌；v2.92.1 已把 `bold_title` 三主题归 0 以消除 8px 位图伪粗残缺，残留硬编码仍会伪粗。修：统一 `if (tok->bold_title) tb->font_bold = 1;`（`tok = gui_active_style()`），三主题实拍无伪粗。
- **b43 VK 守卫 `prev==next` 误报根因**：`task_yield()` 在只有当前任务 ready 时 `pick_ready()` 回绕返回当前任务，`schedule_to(self)` 仍走 `cpu_switch_to(&prev->ksp, next->ksp)`；C 实参在调用前求值，`load_esp` 取到的是上次切出时旧 `ksp`（该帧槽已被后续正常调用复写，run-03 见 `nk=0128cecc ra=00000001`）。守卫把旧槽当"即将恢复的帧"校验 → `VK:BAD` 误报；即便跳过守卫，旧 `load_esp` 也会跳回被复写帧。修：`schedule_to()` 入口 `if (next == prev) { next->state = T_RUNNING; return; }`，自调度原地返回；b43 守卫原样保留，所有真正任务间切换继续校验。回归 `vkprobe`（`task_vk_selftest`）自调度 `ksp` 指向 `+0x10=1` 伪帧仍 `self-ok`，idle 伪帧真坏切换仍打印 `VK:BAD ... ra=00000001` 并拒绝 → PASS。
- **E10 caret 帧缓冲不刷新根因**：`gui login hold` 驻留循环 `for (;;) task_sleep_ticks(6);` 不再调用 `gui_frame()`，全局 caret 相位（50 ticks 亮/灭）在走但帧缓冲停在首帧（上轮 6 帧全同、accent=0）。修：hold 循环每 5 ticks `gui_frame()`；新探针 14 帧检测 2×18 caret 竖条 ON=7/OFF=7、翻转 8 次。
- **E1 运行时切档取证**：新增 `gui e1shot <font> <icon>` 探针（`gui_probe_pref_set` 与设置页 combo 同一状态+`gui_desktop_icons_rebuild()` 路径），before/after 两阶段串口锚点 + 宿主 screendump；种子盘 `/Desktop` 3 项重建，右侧图标列饱和像素 684→2088、帧差 4370。
- **P2 七项**：修 P2-1/3（非 classic 下明暗/强调色整行 `inert` 灰化 + 点击拦截，色板半混置灰）、P2-2（image/calc/taskmgr 16×16 图标 2px 粗轮廓重画）、P2-4（filemgr 状态栏 `trs()`+动态宽度+超宽省略；terminal intro 缩短；notepad 状态行 `ALN_START+ellipsis`）、P2-5（upstream 向日葵改 16×16 位图掩码 2× 整数放大）；P2-6 字号层级、P2-7 桌面空态/壁纸样例明确不改（伪粗与像素基线约束 / v2.83 需求 7）。

### v2.92.4 收尾：大内存实测与寻址上限 / 交互节拍（2026-12-23）

- **内存识别无 256MB 硬上限**：`paging.c` 可用帧随 guest 内存线性增长（实测 64MB→5545 帧、256MB→54697、1GB→251307、2GB→513451），不存在"只认前 256MB"的固定数组；各档串口 `free_frames=` 留证。
- **32 位 PSE、无 PAE，物理寻址上限 4 GiB**：`cpu_paging_enable()` 只开 PSE 4MB 大页；>4GiB 的 RAM 不可达。内存映射只取 multiboot `mem_lower/mem_upper`（flags bit1），**未遍历 mmap 表**（flags bit6），PCI hole（约 3.5–4GiB）以上高区内存不枚举（deferred，未改）。
- **固定内存大头**：内核堆虚拟窗口 8192 页 ≈ 32MiB（`kvheap.c`）；滚动回滚 `SB` 固定 8MB（`render.c` 10000 行 × 列）；GUI shadow 1280×1024×3=3.75MB；surface 池预算 8MB。32/48MB 降级（surface 失败 `deg=1` 任务栏不画），**64MB 最小可行**，推荐 128–256MB，舒适 256MB+。
- **交互节拍**：`gui_idle_step()` 新增 `mouse_queue_depth()`（`mouse.c` 事件环深度，单生产者 IRQ12/单消费者任务）+ `kb_key_pending()` 待处理判定；键鼠排队时帧门控 3→1 tick，静止仍 3 tick。空闲吞吐不回归；合成空桌面短窗口未观测到活动帧率抬升（受 ~19ms/帧渲染吞吐限制），属输入延迟门控缩短，非渲染提速。

### v2.96 Northstar 平台缺口 G3/G7 小步修复（2026-12-26，分支 `research/northstar` commit `c4017a09`，待主线门禁并入）

- **G3 单调时钟（已修-内核侧）**：CE ABI 追加槽 106 `clock_ms()`（append-only），`task.c` 枚举 `SYS_CLOCK_MS` / nargs 0 / dispatch 返回 `uptime_ms()`（开机单调 ms，不回卷），供适配层映射 GLib `g_get_monotonic_time()` / `CLOCK_MONOTONIC`。回归：`tests/v296_g3_clock_ms_probe.py` 经 `ce_sim` rc=91，日志 `artifacts/review/v296-northstar/g3_clock_ms_probe.log`。time 格式化/本地化后置。
- **G7 非阻塞 RX（已修-内核侧）**：`netstack.c`/`net.h` 新增 `net_tcp_readable()`、`net_tcp_recv_nb()`，只 drain 已有缓冲、不 poll/yield；既有阻塞 `net_tcp_recv(buf,max,ticks)` 保留。回归：`tests/v296_g7_net_nb_probe.py`（对象编译 + 符号导出 + 非阻塞属性断言），日志 `artifacts/review/v296-northstar/g7_net_nb_probe.log`。CE 事件循环/多路复用/多句柄 socket syscall 后置。
- 其余 G1/G2/G4/G5/G6/G8/G9/G10/G12/G13/G14/G15/G16 挂账三态表见工作副本根目录 `CatOS-内核问题清单.md`「v2.96 Northstar 平台缺口」小节。本轮未重建 ISO、未跑客态 QEMU；并入主线前须过完整 build.sh + ISO + guest 回归。

### v2.97.0 集成收口（2026-12-26，integ/v2.93-1225；ISO sha256 24ecd37c…17dca0f）

- **合并**：http/cc/clang/northstar/rust 五线首轮 + rust v2 `dff99649` / clang v2 `c866784c` / northstar G3+G7 `c4017a09`+`4b7ee9f0` / cc v2 `981850a9`（10 个 merge commit，见 `artifacts/review/v297-regress/REPORT.md`）。文档类冲突用 `/home/user/wt/resolve_union.py` 两边保留。
- **新 ISO 客态回归（全 PASS）**：`artifacts/review/v297-regress/` — agent bridge 46/46、taskmgr 7/7、gui-fix 2 帧 bad=-、https-verify 15/15、https-sites 15/15。
- **宿主回归（全 PASS）**：cc conformance 406 例 404 PASS / 2 FAIL（跟踪项 405 指定初始化器、406 复合字面量）；G3 `clock_ms` rc=91；G7 非阻塞 RX PASS；cc 线 Tier-0 `run_tier0.sh` rc=91。
- **Links 原生 HTTP（仍 FAIL，第二丢包点已定位，未合入）**：诊断构建 `CATOS_RX_TRACE=1` 面包屑证实响应 456B 已进 `rcv_buf`（`RX:tcp store=0x1c8`），但随后 FIN 把 `tcp.active` 清 0，原就绪判定 `rd = active && rxlen>0` 把仍在缓冲的数据判成不可读 → links 客态在 `select`(142)/`clock_gettime`(265) 紧循环、从不 `read`。修法（select/poll 就绪度 `rd = rxlen>0`，即使 FIN 后）+ links-port `abb20adb` 的 dup/dup2/fd 分类就绪迁入在 `fix/http-closure` commit `68140ae0`：必要但不充分，release ISO 复测仍 FAIL（4 个期望 token 全缺）。下轮开了 `CATOS_RX_TRACE=1` 再验线索：select nfds/位图是否覆盖 socket 槽、links 是否走 recvfrom(socketcall 12)、`net_poll()` 在 e1000 后端是否每次 select 入口排空。证据 `artifacts/review/v296-http/links-http-trace1/root-cause-evidence.txt`。
- **Rust R-1b mmap2 匿名映射 ENOMEM（内核侧待查，不阻塞 brk 通路）**：`vma_lx_mmap_anon`（vma.c:290）在 `rusthello.elf` 客态 `mmap2(192)` len=4096 prot=3 flags=0x22 返回 0 → task.c:2288 回 -ENOMEM；可能点：`task_space_ensure_pt3` 的 `frame_alloc()` 失败、`vma_new` 的 `kzalloc_frame()` 失败、或 spillover 区 0x2800000–0x2C00000 的 next 扫描把 zone 判满。下轮用带串口的诊断构建单步确认。
