# 代码地图

`kernel_v25` 里约 168 个源文件、6 万行 C。这张表的用途只有一个：**知道该去哪个文件改**，而不是从头翻。

## 内核主干（src/*.c）

| 文件 | 职责 |
|---|---|
| `kernel.c` | 引导入口 `kernel_main`，初始化顺序编排（见架构章） |
| `intr.c` | GDT（ring0/ring3/TSS）、IDT、8259 重映射、100 Hz PIT |
| `paging.c` | 4 MiB PSE 恒等映射内核、帧分配器 |
| `vma.c` | ring3 任务的 VMA 链表（每个映射区一条） |
| `task.c` | 任务表与调度：内核非抢占、用户抢占；shell 是 task 0 |
| `kvheap.c` | 页背书的连续堆，大缓冲的正规出口 |
| `fpu.c` | CPUID 探测 + CR0/CR4 懒切换；内核 TU 仍软浮点 |
| `stubs.c` | 替代编译器插入的运行时调用（memcpy 等） |

## 显示与渲染

| 文件 | 职责 |
|---|---|
| `render.c` | 显示前端，**独占全部控制台状态**（单元网格、光标、样式、UTF-8） |
| `render_font.c` | 共享位图字体：ASCII 8×16、汉字 16×16 |
| `be_text.c` | 后端 A：VGA 文本模式 03（唯一碰 0xB8000 的文件） |
| `be_gfx.c` | 后端 B：Mode 13h 320×200×256，仅文本单元 |
| `be_vbe.c` | 后端 C：VBE/dispi 800×600×32bpp |
| `be_vbe24.c` | 后端 D：dispi 800×600×24bpp LFB + 直绘（`gfx24` 的实际实现） |
| `svga.c` | VMware SVGA II 帧缓冲 |
| `tui.c` / `dash.c` | 单元格控件工具包 / TUI 仪表盘（非 GUI 路径） |

## 存储与文件系统

`ata.c`（ATA PIO，LBA28 写盘）、`part.c`（MBR 分区表）、`fat.c`（FAT32）、`fs.c`（VFS 门面 + 路径解析）、`fcache.c`（文件 mmap 缓存）、`dl.c`（CSO2 模块 dlopen/dlsym）、`builtin_apps.c`（内嵌应用回落镜像）。

## 网络与安全

`net.c`（AMD PCnet 驱动）、`netstack.c`（ARP/IP/ICMP/UDP/TCP 单连接轮询）、`e1000.c`（Intel PRO/1000）、`ssh.c` + `tls.c` + `tls_aes.c` + `crypto.c`（SSH-2 与 TLS 1.3 握手所需子集）、`user.c`（用户库/能力/ACL）、`sec.c`（能力策略 + 审计环）、`sak.c`（Ctrl+Alt+Del 安全覆盖层）。

## 输入与外围

`keyboard.c`（PS/2 + USB HID 汇合）、`keys_table.c`（集中键位描述表）、`mouse.c`（PS/2 IRQ12）、`usb_uhci.c`、`ime.c`（拼音输入）、`snd.c`（SB16/ES1371）、`rtc.c`、`power.c`（ACPI 关机）、`hw.c`（硬件属性汇总 + CPU 校准）。

## 配置与诊断

`hive.c` / `hivecmd.c`（二进制配置 hive + `hive` 命令）、`palette.c`（语义色角色）、`cdeconf.c`（`/etc/cde.conf` 外观镜像）、`lang.c` / `locale.c`（语言与本地化）、`serial_log.c`（COM1 日志）、`bsod.c`（全屏崩溃报告）、`diag.c`（故障诊断分发）、`perf.c`（性能打点，`BENCH=1` 才挂 shell 入口）、`bench_light.c` / `bench_heavy.c`（基准场景）。

## GUI 层（src/gui/*.c）

### 模型与调度（改这里要先读契约）

| 文件 | 职责 |
|---|---|
| `btable.c` | **块表唯一真源**：定长数组 + 空闲链，`block_id = 下标 + 1` |
| `tree.c` | 块树挂载/摘除/子树销毁（两阶段） |
| `layout.c` | 两阶段布局：measure 自底向上、layout 自顶向下写绝对坐标，只算脏子树 |
| `compose.c` | 帧调度、damage 合并（上限 16 矩形）、排序键 `layer→z→id`、统计打点 |
| `paint.c` | LFB 原语（fill/blit24/text/border）与各 kind 的绘制分派 |
| `input.c` | 命中（layer 降序→z 降序→最深层，`inert` 跳过）、焦点、拖拽/resize |
| `registry.c` | 实例登记表（16 槽）：`inst_register/unregister/iterate/active`，`k_inst_kinds` 单表 + `kinds_selfcheck` |
| `desc.c` | 声明式建块与 diff 提交（`build()` → `blk_desc[]` → `gui_commit_desc`） |
| `decl.c` | CE 声明式 ABI（syscall 72..76，append-only） |
| `tokens.c` | 三套令牌取值（色/间距/字级），无圆角无阴影的 v1 口径 |
| `blkgen.c` | 由 `.blk.json` 生成的块树字面量（工具 `tools/blkhtml`） |

### 能力扩展（cap2）

`anim.c`（16 ms tick 缓动动画）、`sb.c`（标准滚动条）、`popover.c`（锚定浮层：measure→place→翻转→钳制→内部滚动）、`shadows.c`（elevation 九宫阴影）、`textlayout.c`（折行/省略/四档字号/伪粗/禁则/度量缓存）、`font8.c`（8px 点阵档）、`icons.c`（内置单色 16 档图标 + tint）、`svg.c`（极简 SVG 光栅化）、`canvas.c`（`BLK_CANVAS` 兼容层）、`cvchan.c`（隔离画布通道，应用唯一合法像素出口）。

### 组件（都是块子树，不是进程）

| 文件 | 组件 |
|---|---|
| `term.c` | `BLK_TERM` 多会话块内终端（每会话独立 cwd、200 行回看环、历史环） |
| `filemgr.c` | 资源管理器（多实例，`fm_inst_t` 堆分配，池上限 `FM_MAX`） |
| `browser.c` | 块式浏览器 v0（自写流式 tokenizer，不建 DOM 树；`BR_MAX=2`） |
| `notepad.c` | 记事本（标题条 + 自绘文本区 + 状态行） |
| `images.c` | 图片查看器（BMP/PPM 解码，`BLK_CANVAS` 承载 1:1 像素） |
| `settings.c` | 外观设置（左分类右选项） |
| `inputbox.c` | `BLK_INPUT` 单行输入框 |
| `chrome.c` | 桌面骨架：任务栏、开始菜单、通知、demo 树、shell 主循环与自检探针 |

### 探针

`cap2probe.c` 分派 `gui cap2-<case>`；`cap2p_render.c` / `cap2p_text.c` / `cap2p_interact.c` / `cap2p_ce.c` 各覆盖一个能力包。门禁通过 shell 命令驱动这些探针，而不是另建测试框架。

## 头文件

`include/gui/` 是块模型的公开面：`block.h`（`blk_kind`、`struct block`、`blk_spec`）、`gui.h`（建块/提交/帧驱动 API）、`tokens.h`、`svg.h`、`decl.h`。

内核其余头文件按子系统划分：`ce.h`/`ce_abi.h`/`ce_rec_gen.h`（用户程序）、`render.h`/`render_be.h`/`gfx24.h`（显示）、`task.h`/`vma.h`/`kvheap.h`（内存与调度）、`fs.h`/`fat.h`/`ata.h`（存储）。

## 一条经验

找不到代码时，先 grep **shell 命令名**。绝大多数 GUI 能力都能从 shell 进入（`gui`、`gui cap2-*`、`desk-*`、`hive`、`sysinfo`…），命令表的字符串就是最好的入口锚点。
