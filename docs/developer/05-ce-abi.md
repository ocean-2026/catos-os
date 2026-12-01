# CE 用户程序 ABI

CE = CatOS Executable。它和内核 GUI 是两条线：CE 程序是**独立二进制、独立地址空间、ring3**，只能通过一张函数指针表与内核说话。

## 镜像格式

头在 `include/ce.h`：

| 字段 | 含义 |
|---|---|
| magic | `'C' 'E' '0' '1'` |
| entry | 入口偏移 |
| image_size / bss_size | 映像与 bss 长度 |
| api_offset | **4 字节 API 指针槽**在镜像内的偏移 |

限制：`CE_LOAD_BASE = 0x2000000`（32 MiB），`CE_MAX_IMAGE = 256 KiB`，`CE_MAX_BSS = 256 KiB`，`CE_ARGC_MAX = 16`。加载器把映像拷到基址、紧随其后清 bss、把 API 表指针写进 `api_offset` 槽，然后跳到 `ce_main()`。

程序侧标准写法：

```c
catos_api_t *__ce_api __attribute__((section(".ce_api")));
#define CE_API() (__ce_api)
```

## API 表：只能追加

`include/ce_abi.h` 的表按 **slot 序号**排列，**append-only**：新版本只能往末尾加，绝不重排、删除、改语义，否则老二进制会在错误的槽上调用错误函数。

版本与槽位演进（0 基）：

| 版本 | 槽位 | 内容 |
|---|---|---|
| v1.x | 0..32 | 控制台 / 文件 / 内存 / 字符串 / 网络 |
| v2.3 | 33..36 | getuid / gettid / kill / yield |
| v2.4 | 37..38 | hw_num / hw_str |
| v2.5 | 39..47 | 大文件 / 管道 / 进程 |
| v2.6 | 48 | brk |
| v2.7 | 49..51 | 显示模式 / 显示信息 / 文本样式 |
| v2.8 | 52..54 | RGB 样式 / 调色板设置 / 查询 |
| v2.10 | 55..56 | 匿名 mmap / munmap |
| v2.11 | 57..60 | SB16 PCM（info / play / stop / tone） |
| v2.12 | 61..63 | 24bpp 直绘（info / rect / blit） |
| v2.14 | 64 | pollkey |
| v2.21 | 65 | gotoxy |
| v2.69 | 66..68 | 鼠标 x / y / buttons |
| v2.81 | 69..71 | 隔离画布 create / present / destroy |
| P3 | 72..76 | 声明式块 ABI（`decl.c`） |

当前总计 72+ 槽（v2.81 为 72）。加槽时：改 `ce_abi.h`、在 `ce.c` 填实现、更新本文表格、跑 `ce` 门禁。

## 单一源：`ce_rec_gen.h`

内核与用户程序共享的 8 个 typedef 曾经两边各写一份，漂移过一次。现在它们只在 `include/ce_rec_gen.h` 里定义，`tests/ce_single_source_gate.py` 会检查没有第二份定义。**不要在任何 .c 里重新 typedef 这些结构。**

## 工具链

`extapp/` 下有完整工具链：

```
extapp/build_ce.sh  <app.c> [输出目录]
extapp/build_so.sh  <lib.c> <输出目录> <基址> [key=value...]
extapp/mkce.py      # 从 ELF 生成 .ce（扁平化 + 填头）
extapp/ce.ld        # CE 链接脚本，基址 0x2000000
extapp/ce_stub.c / ce_app.c   # 入口与 API 槽装配
```

自编译一个程序：

```
cd kernel_v25
sh extapp/build_ce.sh hello.c        # → extapp/bin/hello.ce
```

输出会打印 `image=... bss=... api_off=...`，这三个数就是镜像头。

**注意**：`build_ce.sh` 在 `calc.c` 这类“自己定义 `__ce_api`”的源上会跳过 `ce_app.o`（避免 `.ce_api` 重复），这是正常分支，不是错误。如果此时 ld 报 `cannot find entry symbol _ce_main`，先查 `extapp/build/calc.o` 是不是 0 字节。

CSO2 共享模块走 `build_so.sh`，链接在固定 VA（如 `0x2700000`），运行期由 `dl.c` 的 `dlopen/dlsym` 装载；模块表靠 `nm` 取导出槽地址再回填。

## 内嵌回落与盘内应用

`build.sh` 会把 `extapp/bin/*.ce` 通过 `gen_builtin.py` 嵌进内核（`src/builtin_apps.inc`），作为“盘里没有 /bin 时”的回落。`build.sh disk` 则把同一批 `.ce` 放进 FAT32 镜像的 `/bin`。

这就是为什么同一份源码，`iso` 目标和 `disk` 目标的内核体积不一样：内嵌应用数量不同。**不要用 kernel.bin 的字节数判断代码有没有改坏**，用 sha 和门禁。

## 应用能做什么、不能做什么

能做：控制台读写、文件（含大文件与流式读）、内存（`brk` / `mmap`）、管道与进程、网络（HTTP 走内核）、音频（SB16 PCM）、24bpp 直绘、鼠标与键盘、隔离画布。

不能做：直接碰帧缓冲（所有模式都是 supervisor-only，唯一合法像素出口是画布通道 `cvchan.c`）、绕过文件系统权限、装驱动、调用未在表里的内核函数。

声明式 GUI（P3）让应用整批提交块描述，内核 `copy_from_user` 后建树——这是给“应用自绘界面”开的正统口子，比直绘更符合块模型。细则见 `docs/developer/93-设计规格/gui-contracts/` 与 `decl.c` 头注释。
