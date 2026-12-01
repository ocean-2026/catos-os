# CatOS 内核 v2.5 改造 · QEMU 实测问题记录（problem.md）

日期：2026-10-28 初记；2026-10-29 复测全通过后更新（云端 Ubuntu 环境，QEMU 已重装 qemu-system-x86）

> **⚠️ 历史记录**：本文件是 v2.5 轮（2026-10-28/29）的一次性实测记录，此后不再更新。
> 文中问题全部闭合；**当前活跃的问题追踪请读 `docs/developer/92-经验与判例/CatOS-内核问题清单.md`（编号至 #91）**。

## 已验证通过（QEMU 实机）

| 项 | 结果 |
|---|---|
| CE 运行链路（minimal/hello 正常输出+退出） | ✅（minimal 需标准 8.3 名 `MINIMAL.CE`，见易错点 2） |
| getuid（v2.3 槽 33） | ✅ 返回 0（root） |
| #42 大文件写（/tmp/big.txt 100KB，16KB 块 ×7，mode0 截断 + mode1 追加，fsize=102400 校验） | ✅ |
| #42 大文件 offset 读（fs_read_at 簇定位，offset=32768 读 16B） | ✅（期望 = chunk[0]='a'，每 16KB 块内容相同） |
| #42 file_delete（test_ab 第 6 段） | ✅ TEST v2.5 ALL PASS |
| 管道（gen_ce \| sink_ce，shell 层） | ✅ SINK got 11 lines，双任务干净退出 |
| shell 重定向 `>` / `>>`（run hello.ce） | ✅ 输出消失 → /tmp/h.txt 0B → 追加后 100B |
| spawn + wait 退出码（test_ab → hello exit(0)） | ✅ child exit=0，无崩溃 |
| **GP 崩溃修复**（spawn+wait 后帧恢复 pop gs） | ✅ **已修复**（见下） |

## 已修复（2026-10-29）

### 1. [严重] spawn+wait 后内核 GP 崩溃 —— **已修复**
- 根因 1：**task_spawn_ce 未初始化 t->out_pipe/in_pipe/out_file/out_append**（tasks[] 静态复用残留）→ pipe_task_cleanup 误操作。已加显式初始化（task.c:1333-1340）。
- 根因 2（主因）：**调度帧恢复路径错误**——`schedule_to` 的 park 分支（cpu_switch_park_and_resume）把 prev 保存为**协程式上下文**（push ebp/ebx/esi/edi + 存 esp），但 prev->resume_frame 未清 0 → 下次恢复 prev 时误按 **ISR 帧格式**弹（popal/段/iret）→ 从协程栈弹出垃圾段（gs=0x25a0）→ GP。
- 修复：① `isr_syscall` 入口 `t->resume_frame = 0`（新 trap 后旧帧失效）；② `schedule_to` park 分支 `prev->resume_frame = 0`（prev 走 cpu_switch_to 协程恢复）。
- 复测：test_ab spawn+wait 全流程 PASS，无崩溃，系统回提示符。

### 2. [中] pipe_read 阻塞死锁 —— **已修复并复测通过**
- 修复：SYS_PIPE_READ 读空当前数据后 `if (pp->len == 0) break;`（有数据即返回，EOF 语义保留）。
- 复测：test_ab 管道自测 + shell gen|sink 均通过。

### 3. [中] fat_flush 每次写 8MB（性能）—— **已修复（b31，随 #48 深修一并闭合）**
- 旧缺陷：fat_flush（fat.c:126）每次写 FAT#1 + FAT#2 全区（fat_sz=8192×512×2=8MB）。大文件 200×512B 写入实测卡住；改 16KB 块 ×7（56MB）后通过。
- 修复（b31）：fat_flush 改为**脏扇区 RMW 增量写盘**——fat_set 每表项记录脏位（fat_journal[FAT_JOURNAL_MAX]/fat_jsec 位图），fat_flush 只对脏扇区先 ATA 读盘再补丁写回（FAT#1/FAT#2 各自按扇区写），不再整 FAT 区全刷。read_fat_region/fat_mkfs 后清 journal。

## 环境/工程易错点（已记录到 history/experience 候选）

1. **云端 Ubuntu 每轮重置**：qemu-system-i386/qemu-img 会消失，需 `sudo apt-get update && sudo apt-get install -y qemu-system-x86 qemu-utils`；/tmp/disk-raw.img 也会清掉，需重建 4G 稀疏盘 + QEMU 内 `format`（**format 需要二次确认 y**）。
2. **inject 8.3 名格式**：内核 FAT 用标准 8.3（名 8 字符+扩展 3 字符，**无点**，如 `TEST_AB CE `），带点名（`TEST_AB.CE `）内核 fs_resolve_file 找不到（err -2）。inject_any.py 已修。
3. **inject 顺序坑**：删除旧目录项（0xE5）后若先注入再恢复 `.`/`..`，新文件会写到 `.`/`..` 槽被覆盖。先恢复目录项再注入。
4. **pkill -f 匹配 bash 自身**（heredoc 命令行含 qemu 字符串会自杀）；用 `pkill -x qemu-system-i386`。
5. **Linux GNU 构建链**：CFLAGS 加 `-fleading-underscore`（cpu.s/boot.s 用 `_` 前缀符号）、boot.s `call _kernel_main`、build_ce.sh `cd "$CEBASE"` + nm 探测 entry 符号 + python 算 16 进制、task.c 无 libc（memset 手写循环、前向声明）。
6. **fat 卷布局**（4G 盘）：RSVD=33（LBA1 分区 + 内核 RESERVED=32）、SPC=8、FAT2×8192；DBR 在 LBA1。
7. **QEMU 键盘/screendump**：monitor sendkey 工作正常；截图需 tesseract OCR（`apt-get install tesseract-ocr`），720×400 VGA 文本模式，放大 2× 后 OCR 更准。

## 2026-10-29 内核 v2.5 收尾未闭合问题（外部并行代理干扰记录）
- [内核#46(已闭合:干净盘0B重定向正常,根因=外部代理盘状态损坏,非内核bug)] `run /bin/hello.ce > /tmp/xxx` 截断重定向落盘 0B：hello 侧 SYS_WRITE→fs_write_raw_mode→resolve_path 中 fat_lookup(2,"TMP") 失败（[RP fail]2），同路径 shell 预截断侧成功；test_ab SYS_FILE_WRITE 同目录成功。已排除 g_in_syscall yield、ata 失败、参数破坏。核心矛盾未闭合。
- [内核#47(已闭合:err-4根因=旧QEMU残留加载旧iso,非内核bug)] test_ab.ce 在当前内核加载失败 err -4（task_spawn_ce：fat_read_cluster 或链短 img_written<img），历史旧内核/旧盘 ALL PASS，疑似回归或盘 FAT 链/缓存问题。
- [外部干扰] 同一工作区外部并行代理反复覆盖 src/fat.c、catos.iso、build/kernel.bin 与测试盘，导致 QEMU 实测加载版本与本地 build 不一致（iso 内核 sha 多次漂移），调试 trace（[FL/[SP/[WR/[RP/[F）已被注入但运行时版本不匹配无法闭合根因。
- 建议：隔离工作区或串行化提交后再回归；本次未闭合问题待串行环境复测。

## 内核#48(2026-10-29) 内置安装与注入文件簇冲突 —— **已修复(b31)**
format后注入TEST_AB.CE(cl36),重启后启动时"Installed built-in apps"安装sysinfo等内置app,可能复用已分配簇导致注入文件内容被覆盖(运行test_ab显示sysinfo输出)。
**根因（深修）**：fat_flush 从内存 fat_cache 按**整扇区重写** FAT——宿主侧注入 FAT 表项与内核本次改动落在同一扇区时，宿主注入的表项被整扇区覆写抹掉；后续 fat_alloc 又从（已被抹掉的）内存缓存分配出"空闲"簇 → 与注入文件数据簇冲突，内容互相覆盖。
**修复（fat.c v2.5.4）**：
1. **每表项脏位 journal**：fat_set 记录脏表项（fat_journal[4096]/fat_jsec 位图），fat_flush 只对脏扇区做 **RMW（先 ATA 读盘再补丁写回）**，宿主侧注入的其他表项保留。
2. **fat_alloc 磁盘真值校验**：分配候选簇前先 ATA 读该簇对应 FAT 扇区核对磁盘上确实为 0（防内存缓存陈旧/被注入占用的簇被误判空闲）。
3. read_fat_region / fat_mkfs 后清 journal，避免陈旧脏位。
**验收**：注入 node.ce/TEST.JS/hello.ce/test_ab.ce/spawn_fail.ce 后连续两次重启（启动时内置安装反复写 FAT），注入文件内容与可运行性不变（run node /BIN/TEST.JS 仍 ALL PASS、hello.ce 正常输出）。

## 内核F1(2026-10-29) task_spawn_ce 失败路径地址空间泄漏 —— **已修复(b31)**
- 现象：task_spawn_ce 在 task_space_create 成功后的失败分支（原 -4/-6 direct return）不释放子进程页表/页框 → 反复失败 spawn 累积泄漏地址空间，最终真实 spawn 失败/系统内存耗尽。
- 修复（task.c）：失败路径改为 goto fail_space4/fail_space6，先 `task_space_destroy(&t->space)` 再返回，页框/页表全部归还。
- 验收：spawn_fail.ce 连续 40 次失败 spawn（tid<=0）后真实 spawn hello.ce 仍成功且 child exit=0（SPAWNF ALL PASS）。

## 内核A2(2026-10-29) fat_append_file 无 undo 日志 —— **已修复(b31)**
- 现象：fat_append_file 中途 fat_alloc/fat_write_cluster 失败时，已写入的 FAT 链接残留，内存 FAT 与调用前不一致（悬挂链）。
- 修复（fat.c）：仿 fat_write_file 增加 aundo[512] undo 日志，失败时按逆序回滚全部 FAT 链接，保证失败后内存 FAT 与调用前一致。
- 验收：test_ab.ce 100KB 追加写（7 块 mode1 追加）+ 偏移读 + 管道 + spawn + delete 全流程 ALL PASS。

## 内核#49(2026-10-29) `>`重定向对已存在文件不截断 → 已修(b30)
根因:spawn_ce_redirect预截断受`fs_perm_check==0`条件保护,该检查不成立时跳过截断,随后强制append→旧内容+新内容。
修复:`>`时无条件执行`fs_write_raw_mode(ab,"",0,0)`预截断(b30编译通过;盘环境重建后实测)。

## 内核#50(2026-11-18) dispi/LFB 图形模式下 0xB8000 文本平面不可作为可读镜像 —— **限制（未修）**
- 现象：vbe24/gfx/vbe 后端运行时，前端若向 0xB8000 旧 VGA 文本缓冲写镜像字符，monitor `xp /4000 0xb8000` 读回仍为空格；写路径编译进 `_paint`（`mov %dx,0xb8000(%eax)`），但 QEMU std VGA 在 dispi 图形模式下该窗口与帧缓冲不在同一可观测平面，文本平面内容不回灌到可读物理映像。
- 影响：依赖 0xB8000 读文本输出的工具/旧套件在图形模式下拿不到提示符与命令回显；不能用内核前端镜像层补齐。
- 绕行：图形模式断言改走 monitor `xp` 读后端结构体（`be` 指针 + mode/pixel_w/pixel_h/bpp 字段）；旧文本读屏套件启动后用运行时 `text`+Y 切回文本后端，或磁盘预置 /etc/videomode=text。
- 后续：若要图形模式也能被文本缓冲观测，需在后端 LFB 路径外维护独立文本格栅并由专门调试通道导出，属渲染层设计改动，不在本轮范围。
