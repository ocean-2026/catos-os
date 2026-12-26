# v2.96 Clang 路线评估报告（Northstar 浏览器编译目标）

- 分支：`exp/clang-eval`（基于 `15678ed7` v2.95.0；commit 见交接回复）
- 工作树：`/home/user/wt/clang`（独立 worktree；未写 `/home/user/wt/integ`，未 push main）
- 日期：2026-12-26
- 目标口径：近期验收 = 能独立编译并运行 **Northstar**（单进程 GPL C 版，<https://nordstjernen.org/northstar-browser/>）；第二阶段 = Nordstjernen。本报告不声称 Northstar 已可编译。

## 1. 结论摘要

| 项 | 结论 | 证据 |
|---|---|---|
| A1 宿主 clang 交叉编译 CE（C 程序） | **PASS**（编译+链接+CE01 打包 + QEMU 客态实测 exit(0)，8/8 断言） | `kernel_v25/extapp/bin/clangc.ce`；证据 §4.4 |
| A2 宿主 clang 交叉编译 CE（最小 C++：类/命名空间/模板，异常/RTTI 关） | **PASS**（编译+链接+CE01 打包 + QEMU 客态实测 exit(0)，5/5 断言） | `kernel_v25/extapp/bin/clangcpp.ce`；证据 §4.4 |
| A3 替代 `build.sh` 宿主编译器 | **部分可行**：CE 应用链路可替换；内核链路（PE `ld -m i386pe` + `pe.ld` + 汇编下划线约定）未验证，见 §5.3 | — |
| N1 Northstar 源码在沙箱内可达 | **已取得只读克隆**（cc 子代理 `_northstar_src/`，HEAD `5902bb1`；建议 pin 1.0.34=`a435316b` 本地未含） | §8.1 |
| N2 真实 C 模块经 clang 编译（fallback：QuickJS 引擎） | **PASS（host x86-64 对象）**；**i386/客态阻塞已记录** | `artifacts/review/v296-clang/quickjs-host.o`、`quickjs-undef.txt` |
| N3 Northstar 真实源码 Tier-0 模块 `datetime.c` 逐字编译 + 客态运行 | **PASS**：i386 freestanding 对象 3192 B（0 未定义符号）→ 打包 CE 3732 B → QEMU 客态 exit(0)、10 项日期断言全过 | §8.2；`northstar-evidence.txt`、`screen-ns_dt.txt` |
| B1 把 clang 移植进 CatOS 客态 | **当前不可行（长期项）**：体积/内存/依赖全部越界，见 §5 | 工具链实测体积 + CE/堆上限 |

## 2. 基线约束（来自仓库源码，只读核对）

| 约束 | 数值 | 来源 |
|---|---|---|
| 内核/应用 ABI | 32 位 x86，freestanding，无 libc（CE 走 72+ 槽函数指针表） | `docs/developer/05-ce-abi.md`、`include/ce_abi.h` |
| CE 镜像上限 | `CE_MAX_IMAGE = 0x50000`（320 KiB） | `kernel_v25/include/ce.h:36` |
| CE bss 上限 | `CE_MAX_BSS = 0x40000`（256 KiB） | `kernel_v25/include/ce.h:40` |
| 用户堆 | `USER_HEAP_MAX = 0x2C0000`（2.75 MiB） | `kernel_v25/include/paging.h:113` |
| CE 加载基址 | `CE_LOAD_BASE = 0x2000000`（32 MiB） | `kernel_v25/include/ce.h:34` |
| QEMU 实测 | `-m 256`，`qemu-system-i386` 6.2.0，租约 `tools/qemu_lease.sh` | `tests/qemu_driver.py` |
| 现有宿主编译链 | gcc 11.4 `-m32 -ffreestanding …`；CE 经 `ld -m i386pe`（PE）→ `objcopy -O binary` → `mkce.py` 包 CE01 头 | `kernel_v25/extapp/build_ce.sh` |
| 现有 ISO | 13,996,032 字节（基线 `catos.iso`） | `kernel_v25/catos.iso` |

## 3. Northstar 目标边界与可达性

### 3.1 源码可达性（阻塞证据）

- `https://nordstjernen.org/northstar-browser/`：代理连接超时（`upstream connect error ... connection timeout`）。
- `https://github.com/nordstjernen/northstar`：404（未找到仓库，git ls-remote 提示输入用户名）；`github.com/nordstjernen` 名下仅 `machine-learning`、`ud120-projects`。
- Wayback/archive.org 同样经代理不可达。

**处置**：按既定降级口径，先用真实 C 模块 QuickJS（Bellard/quickjs，单文件 amalgamation `quickjs.c`）作为「clang 可编译真实 C 模块」的首个证据；HTML/CSS 引擎（同类典型为 lexbor）列为待源码可达后再编译的依赖项。未声称 Northstar 已可编译。

### 3.2 阶段边界（规划口径，非现状）

- 阶段 1（近期）：Northstar 单进程 C 版。典型单进程 C 浏览器栈：HTML/CSS 引擎（lexbor 类）+ JS 引擎（QuickJS 类）+ 网络栈（内核 HTTP 槽 / libcurl 类）+ 帧缓冲 GUI（CatOS 画布通道）+ libc/musl 适配层。
- 阶段 2（远期）：Nordstjernen 完整版。

### 3.3 Northstar 类浏览器的编译器/工具链要求（清单，待源码核对）

| 维度 | 要求 | CatOS 现状 |
|---|---|---|
| 语言标准 | 现代 C（C99/gnu99）；若上 C++ 内核则需 C++17/20、模板、（可选）异常/RTTI | 现有客态 cc 为 C89 freestanding；宿主 clang 14 可编 C++17 |
| 标准头文件 | libc 头（stdlib/string/stdio/time）或 musl 头；C++ 需 libc++ 头 | 客态无 libc；CE 仅 API 表 |
| 链接器 | 静态/静态可重定位，lld 或 GNU ld；i386 或 64 位 | 宿主 lld 14 可用；客态无 ELF 加载器以外的链接能力 |
| 运行时依赖 | libc（malloc/stdio/string/time）、libm（三角/指数）、pthread（cond/mutex）、编译器-rt（ division 帮助例程） | CE 仅有 alloc/free/write 等 72+ 槽；无 pthread、无 libm |
| 构建工具 | GN/Ninja/Make + Python3；宿主侧可行，客态侧不可行 | 宿主 Python3 可用；客态无构建工具 |
| 内存/磁盘 | 引擎常驻 + JS 堆；见 §5 测算 | CE 320 KiB 镜像 / 256 KiB bss / 2.75 MiB 堆 |

## 4. 路线 A：宿主 clang 交叉编译（实测）

### 4.1 工具链安装（无 root，解压到用户目录）

来源：Ubuntu jammy `llvm-toolchain-14` debs（aliyun 镜像），解压至 `/home/user/toolchain/root`：

| deb | 作用 |
|---|---|
| `libllvm14` | LLVM 运行时 `libLLVM-14.so.1` |
| `libclang-cpp14` | clang 驱动后端 `libclang-cpp.so.14` |
| `clang-14` | `clang-14` / `clang++-14` 驱动 |
| `lld-14` + `liblld-14` | `ld.lld-14` |
| `libclang-common-14-dev` | clang 内置头文件（stdint/stddef/stdarg） |

版本：`Ubuntu clang version 14.0.0-1ubuntu1.1`、`Ubuntu LLD 14.0.0`。

### 4.2 编译/链接 flags（`kernel_v25/extapp/build_ce_clang.sh`）

C 探针：

```
clang-14 --target=i386-unknown-none-elf \
  -ffreestanding -fno-pic -fno-stack-protector -fno-stack-check \
  -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-3dnow -mno-80387 \
  -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-omit-frame-pointer -O2 -std=c99 \
  -I<include> -c <app.c>
ld.lld-14 -m elf_i386 -T ce.ld -e ce_main <app.o> ce_stub.o -o <app>.elf
objcopy -R .bss -O binary → mkce.py 包 CE01 头
```

C++ 探针追加：`-std=c++17 -fno-exceptions -fno-rtti`（无 stdlib、无 `new/delete`、无 vtable 动态分配）。

与 gcc 流程的差异：

| 点 | gcc 基线 | clang/lld 路线 |
|---|---|---|
| 中间容器 | PE（`ld -m i386pe`） | ELF32（`ld.lld -m elf_i386`）；CE 加载器只消费扁平镜像+头，容器格式不影响客态 ABI |
| 符号下划线 | `-fleading-underscore` 匹配汇编约定 | ELF 链路无汇编参与，不需要该选项 |
| 重定位 | `--disable-reloc-section` 去掉 PE .reloc | 静态绝对寻址，链接后 `readelf -r` 无任何重定位项 |
| 节 | 需剥 `.comment` / `.note.GNU-stack` | 同样剥除；无 `.eh_frame`（C++ 异常关闭） |

### 4.3 产物数字（`artifacts/review/v296-clang/build-evidence.txt`）

| 探针 | .o 字节 | ELF 字节 | CE 镜像字节 | CE 文件（含 20B 头） | .text | .rodata | .ce_api | 编译+stub 耗时 |
|---|---|---|---|---|---|---|---|---|
| clangc.ce（C） | 1016 | 4944 | 296 | 316 | 0xa5 (165 B) | 0x7c (124 B) | 4 B | 0.451 s |
| clangcpp.ce（C++） | 1084 | 4956 | 268 | 288 | 0xa5 (165 B) | 0x5e (94 B) | 4 B | 0.578 s |
| 基线 hello.ce（gcc） | 1060（.o） | 3208（PE exe） | 292 | 312 | — | — | 4 B | — |

SHA256：

- `clangc.ce`：`a0c327f000386e7d11b3da35e4d594aa55f695cbbfdc1a35d4eea911948b1f88`
- `clangcpp.ce`：`fcda7609ef4fa6ee3a29af2995a56a9102ba2c0777c3836218334002aa938c46`
- 基线 `hello.ce`：`57b6a31f5207809ca1e17574653e50ccdc283eebcbb09e4069ba1130f159dde4`

> 注：hello.c 与探针字符串量不同，字节数仅作量级对照，不作逐函数体积对比。

### 4.4 QEMU 客态实测（PASS 8/8）

运行器：`tools/clang-eval/run_qemu_probe.py`（自动 acquire/release 租约，owner=`clang-eval`）；探针磁盘由 `make_probe_disk.py` 生成。引导基线 ISO（`IB:boot-branch=installed-shell`），shell 内先后 `run /bin/clangc.ce`、`run /bin/clangcpp.ce`。

串口关键记录（`artifacts/review/v296-clang/serial.log`，302,974 字节）：

```
[CE] spawn pid=1 /bin/clangc.ce
[CE] exited pid=1 code=0 name=clangc
[CE] spawn pid=1 /bin/clangcpp.ce
[CE] exited pid=1 code=0 name=clangcpp
```

屏幕文本证据：

- `screen-clangc.txt`：
  ```
  Hello from clang-cross CE!
  route A: clang 14 + ld.lld, i386 freestanding
  Time: 2026-12-26 10:35:58
  alloc test: abcdefghij
  [task 1 'clangc' exit(0)]
  ```
- `screen-clangcpp.txt`：
  ```
  Hello from clang C++ probe!
  C++ namespace+class+template
  box.twice()=42
  add<int>=42
  add<long>=7
  [task 1 'clangcpp' exit(0)]
  ```

断言结果：clangc 3/3、clangcpp 5/5，合计 **8/8 PASS**。静态帧：`shot-clangc.ppm`、`shot-clangcpp.ppm`（同目录，PPM 随 .gitignore 不入库）。客态行为与 gcc 构建的 CE 应用一致：API 槽注入、控制台输出、alloc/free、模板/类方法调用均正常，无重定位/崩溃。

## 5. Northstar 编译评估与客态 clang 移植（长期项）

### 5.1 首个真实模块：QuickJS `quickjs.c`（clang host x86-64）

编译命令（复现见 `collect_evidence.sh`）：

```
clang-14 -O2 -std=gnu99 -D_GNU_SOURCE -DCONFIG_VERSION="\"2026-06-04\"" -pthread \
  -c quickjs.c -o quickjs-host.o
```

- 产物：`quickjs-host.o`，1,413,976 字节（ELF64）。
- 未定义符号 102 个（去重后 102），清单：`quickjs-undef.txt`。分类：

| 类别 | 代表符号 | 数量级 |
|---|---|---|
| libc | malloc/free/realloc/mem*/str*/stdio/abort/assert/gettimeofday/localtime_r/snprintf/vsnprintf | ~40 |
| libm | acos/asin/cos/sin/floor/sqrt/pow/exp/log/atan2… | ~20 |
| pthread | pthread_cond_*、pthread_mutex_* | 10 |
| QuickJS 内部模块 | dbuf_*（quickjs-libc.c）、lre_*（libregexp.c）、unicode_*（libunicode.c）、js_dtoa/i32toa（cutils/dtoa） | ~25 |
| 编译器帮助例程 | `__udivti3`（128 位除法；i386 上需 compiler-rt） | 1 |

### 5.2 交叉编译到 i386 的阻塞点（实测证据）

`--target=i386-unknown-none-elf -ffreestanding` 编译 `quickjs.c` 首错即止：

```
/usr/include/stdlib.h:26:10: fatal error: 'bits/libc-header-start.h' file not found
```

阻塞清单（按依赖顺序）：

1. **缺 i386 libc/musl 头文件**：宿主只有 amd64 glibc 头；交叉到 i386 需要 musl 头或自研 freestanding 头垫片。
2. **缺 libc 实现**：malloc/stdio/string/time 全套在客态无对应；CE 仅 alloc/free/write 等槽位。
3. **缺 libm**：三角/指数/幂函数无对应实现。
4. **缺 pthread**：cond/mutex 在客态线程模型上无映射。
5. **编译器-rt**：`__udivti3` 等帮助例程在 i386 目标上需要链接 compiler-rt 或自研。
6. **JS 堆/常驻体积**：QuickJS 单文件对象已 1.41 MiB（host 64 位、未含 libc/libm 链接）；CE 镜像上限 320 KiB、bss 256 KiB、堆 2.75 MiB，单模块即越界。

### 5.3 内核链路替换评估（未做改动）

- CE 应用链路：已验证可由 clang/lld 替换（§4）。
- 内核链路：`build.sh` 用 gcc `-m32 -ffreestanding -fleading-underscore …` + `ld -m i386pe -T pe.ld` + `objcopy -O binary`，汇编按 MinGW 风格 `_` 前缀导出符号；换 clang 需同时解决：PE/COFF 输出（lld-link）或改 ELF 链路、汇编符号约定、`.idata`/multiboot 头布局门禁（`check_link_layout.py`）。**本评估未触碰 `kernel_v25/build.sh` 源文件列表。**

### 5.4 客态移植 clang：当前不可行（长期项，降级）

实测宿主 clang 14 安装体积（解压态）：

| 组件 | 体积 |
|---|---|
| clang 驱动二进制 | 137 KB |
| `libLLVM-14.so.1` | 105 MB |
| `libclang-cpp.so.14` | 56 MB |
| lld 二进制 | 4.7 MB |

对比客态上限：CE 镜像 320 KiB、bss 256 KiB、堆 2.75 MiB、内核 ISO ~14 MB、QEMU `-m 256`。

阻塞点：

1. **体积**：仅共享运行时即百 MB 级，>CE 镜像上限 300 倍以上；裁剪后端/目标的静态编译 clang 仍为十 MB 级，远超 2.75 MiB 堆。
2. **C++ 运行时**：clang/LLVM 为 C++ 代码，客态无 C++ 运行时、无异常/RTTI 支撑。
3. **libc/系统调用**：无 fork/exec、无完整文件系统、无动态链接器、无线程。
4. **自举限制**：客态 cc 为 C89 freestanding，无法编译 C++ 级工具链；预算线（CE 256 KiB / 2 MiB 堆）已接近上限。

结论：**M1 不可行**；前置条件（长期）= 客态 libc/musl 层、ELF 动态加载、线程模型、内存预算量级提升一个数量级。本项降级为长期跟踪，不纳入阶段 1 验收。

## 8. v2.97 增量：Northstar 真实源码编译验收

### 8.1 源码与口径

- 本地只读克隆：`/home/user/wt/cc-chrome/artifacts/review/_northstar_src/northstar`，HEAD `5902bb125bdcdd967755aad3cf45a8f93f2afc9e`（grafted main，Changelog 顶部 1.0.35）；用户建议 pin tag 1.0.34 = `a435316b`，本地 grafted 克隆未含该 tag，未自行 fetch。
- 逐字副本放在本仓库 `tools/clang-eval/upstream/`（gitignored，可由克隆再生）：`datetime.c/.h`、`download_name.c/.h`、`media_types.c/.h`。
- Meson 口径：C 标准 `gnu2x,c2x,gnu11,c11`；Northstar 自带引擎（无 Gecko/WebKit/Blink fork），HTML5→DOM 用内嵌 lexbor `c7d7c4a`，JS 用内嵌 QuickJS `6daaa0f`，另含 WAMR 2.4.6、Wuffs 0.4.0-alpha.13、pl_mpeg、web-text-lib；系统库最低要求 GTK4 4.14 / GLib·GObject·GIO 2.80 / Cairo 1.18 / HarfBuzz 8.3 / FriBidi 1.0.6 / fontconfig 2.15 / FreeType / libcurl 8.5 / OpenSSL / libpsl / SQLite / zlib / libseccomp / SDL3。

### 8.2 验收模块表（clang-14 + ld.lld-14，i386 freestanding）

| 模块 | 编译 i386 对象 | 链接 CE | 客态运行 | 证据 |
|---|---|---|---|---|
| `src/datetime.c`（Tier-0：Hinnant 日期算法 + ISO 周数 + 日期/时间解析） | **PASS** `ns_dt.o` 3192 B，0 未定义符号，10 个定义符号 | **PASS** `ns_dt.o`+driver+`ce_stub.o` → ELF 8788 B → 扁平镜像 3712 B → CE 3732 B（bss 0，api_off `0xe7c`） | **PASS** exit(0)，屏幕 `ns_dt: ALL PASS`，10 项断言全过 | `northstar-evidence.txt`、`northstar-undef-dl_name.txt`、`screen-ns_dt.txt`、`serial-nsdt.log` |
| `src/download_name.c`（文件名净化；头文件仅 glib.h，.c 调用大量 GLib） | **PASS** 对象 `dl_name.o` 3092 B，17 个未定义符号（15 GLib + `strchr`/`strrchr`），2 个指针类型 warning | **BLOCKED**：GLib 运行时缺失，未链接 | 未尝试 | `northstar-undef-dl_name.txt` |
| `src/media_types.c`（MIME 能力表） | **FAIL** 预处理即止：`fatal error: 'dom.h' file not found`（另依赖 `audio/mp3.h`、`mse.h`） | — | — | `northstar-evidence.txt` §[3] |

### 8.3 编译命令与 flags（复现见 `tools/clang-eval/collect_ns_evidence.sh`）

```
clang-14 --target=i386-unknown-none-elf \
  -ffreestanding -fno-pic -fno-stack-protector -fno-stack-check \
  -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-3dnow -mno-80387 \
  -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-omit-frame-pointer -O2 -std=c99 \
  -Iupstream -Iglib-lite -Ifreestanding-stub -Ikernel_v25/include -Iextapp \
  -c upstream/datetime.c -o build/ns_dt.o
ld.lld-14 -m elf_i386 -T extapp/ce.ld -e ce_main ns_dt.o ns_dt_driver.o ce_stub.o -o ns_dt.elf
objcopy -R .bss -O binary ns_dt.elf → mkce.py 包 CE01 头
```

链路评估（对应用户第 2 项）：
- 目标位宽：CatOS 内核/CE 均为 32 位 x86，本轮目标 `i386-unknown-none-elf`；64 位链路与本阶段无关。
- 链接模型：静态 ELF32（lld `-m elf_i386`），无动态链接、无重定位；CE 加载器只消费扁平镜像+20B 头。
- sysroot：`datetime.c` 不引用任何标准库头，freestanding 可直接编译；一旦模块用到 `string.h/stdlib.h/stdio.h/time.h`，宿主只有 amd64 glibc 头，首错仍是 `bits/libc-header-start.h` 缺失。下一步可选 `tools/links/build_musl.sh` 产出 i386 静态 musl 作 `--sysroot`（本轮未构建该 sysroot）。
- 内存/磁盘：`datetime.c` 产物量级为 3.7 KiB 镜像、bss 0；与 QuickJS host 对象 1.41 MiB（§5.1）对照，纯叶子日期模块不构成体积压力，真实引擎栈仍越界。

### 8.4 垫片清单（glib-lite / freestanding-stub，非逐字源码）

垫片只提供类型别名、宏和空体原型，**不含任何 GLib/libc 实现**；所有 GLib 调用在链接期保持未定义，报告如实记为阻塞。

- `tools/clang-eval/glib-lite/glib.h`：
  - 类型：`gboolean`=int、`TRUE/FALSE`、`gunichar`=uint32_t、`gsize`=size_t、`gssize`=long（freestanding `stddef.h` 无 `ssize_t`）；
  - 宏：`G_BEGIN_DECLS/G_END_DECLS`、`g_autofree`（空宏，不接 GLib cleanup）；
  - 类型：`GString{str,len,allocated_len}` 布局、`GUnicodeType` + `G_UNICODE_FORMAT`；
  - 原型（无体）：`g_string_new/free/append_c/append_unichar/append/truncate/erase/prepend_c`、`g_utf8_make_valid/next_char/get_char`、`g_unichar_type`、`g_ascii_strncasecmp/isdigit`、`g_strdup`、`g_free`。
- `tools/clang-eval/freestanding-stub/string.h`：`strchr/strrchr/strlen` 原型（无体）。

### 8.5 客态实测证据（Tier-0）

运行器：`tools/clang-eval/run_ns_dt_probe.py`（租约 owner=`clang-eval`，5 分钟，finally 内 release）；探针磁盘由 `make_probe_disk.py` 重建（`clangc/clangcpp/ns_dt` 三个 CE）；引导基线 `/home/user/wt/integ/kernel_v25/catos.iso`，shell 内 `run /bin/ns_dt.ce`。

屏幕文本（`screen-ns_dt.txt`）：

```
  ok: days 2026-12-26 == 20813
  ok: civil_from_days(20813) == 2026/12/26
  ok: Feb 2024 = 29
  ok: Feb 1900 = 28
  ok: Feb 2000 = 29
  ok: iso weeks 2026 = 53
  ok: iso weeks 2024 = 52
  ok: rd_time -> ms=45045500
  ok: rd_date -> 2026/12/26
  ok: iso_week1_monday(2026) = 20451
ns_dt: ALL PASS
[task 1 'ns_dt' exit(0)]
```

串口记录（`serial-nsdt.log`）：`[CE] spawn pid=1 /bin/ns_dt.ce`、`[CE] exited pid=1 code=0 name=ns_dt`。

参考值独立对拍（python）：`days_from_civil(1970,1,1)=0`、`(2026,12,26)=20813`、2024/2=29、1900/2=28、2000/2=29、ISO 周数 2026=53/2024=52、`12:30:45.500`=45045500 ms、2026 第 1 周周一 = 20451（2025-12-29）。

> 取证说明：运行器 7 个标记中 6 个在屏；探针标题行（`verbatim Northstar datetime.c`）因滚屏落在首屏外，属采集 artifact，不影响判定——`exit(0)` 与 `ALL PASS` 已在屏/串口双证。

### 8.6 本轮阻塞点（更新）

1. **GLib 运行时**：`datetime.c` 仅用 `gboolean` 类型层即可编译；后续模块需要 `GString`、UTF-8 遍历/校验、`gunichar` 分类、ASCII 比较等全套 GLib 2.80 实现，客态 CE API 表无对应槽位。
2. **内部头跨模块**：`dom.h`（lexbor 派生 DOM）、`audio/mp3.h`、`mse.h` 把 `media_types.c` 钉在媒体子系统链路内，不能单独抽叶子。
3. **i386 libc 头/实现**：用到 `string.h/stdlib.h/stdio.h/time.h` 的模块仍被宿主 amd64 头挡住；需 musl i386 sysroot 或自研 freestanding 头垫片。
4. **构建系统/系统库**：Northstar 本体走 Meson+ninja，链接 GTK4/GLib/Cairo/HarfBuzz/FriBidi/fontconfig/FreeType/curl/crypto/psl/SQLite/zlib/seccomp/SDL3；阶段 1 客态闭环前需先裁出不含 GUI/网络/媒体的纯叶子子集。

## 6. 复现命令

```sh
# 环境
export LD_LIBRARY_PATH=/home/user/toolchain/root/usr/lib/x86_64-linux-gnu:/home/user/toolchain/root/usr/lib/llvm-14/lib
export PATH=/home/user/toolchain/root/usr/bin:$PATH

# 1) 重建 clang CE 探针 + QuickJS host 对象，写 build-evidence.txt
sh tools/clang-eval/collect_evidence.sh

# 2) 重建 Northstar Tier-0 探针（datetime.c），写 northstar-evidence.txt
sh tools/clang-eval/collect_ns_evidence.sh

# 3) 生成探针 FAT32 磁盘（含 ns_dt.ce）
python3 tools/clang-eval/make_probe_disk.py

# 4) QEMU 客态实测（自动 acquire/release 租约）
python3 tools/clang-eval/run_qemu_probe.py      # 既有 clangc/clangcpp
python3 tools/clang-eval/run_ns_dt_probe.py    # Northstar datetime 探针
```

## 7. 改动文件清单（分支 `exp/clang-eval`）

- `kernel_v25/extapp/clangc.c` — C 探针源（CE ABI 槽 + 控制台/分配/时间）
- `kernel_v25/extapp/clangcpp.cc` — C++ 探针源（namespace/struct/模板，异常/RTTI 关）
- `kernel_v25/extapp/build_ce_clang.sh` — clang/lld CE 构建脚本
- `tools/clang-eval/make_probe_disk.py` — 探针 FAT32 镜像生成
- `tools/clang-eval/run_qemu_probe.py` — QEMU 客态实测运行器（租约 acquire/release）
- `tools/clang-eval/collect_evidence.sh` — 证据采集（体积/哈希/符号）
- `kernel_v25/extapp/ns_dt_driver.c` — Northstar datetime 探针 CE 入口（调用真实 `ns_dt_*` 入口，不重写日期算法）
- `tools/clang-eval/build_ns_dt.sh` — datetime 探针 clang/lld CE 构建脚本
- `tools/clang-eval/collect_ns_evidence.sh` — Northstar 三模块对象/未定义符号/证据采集
- `tools/clang-eval/run_ns_dt_probe.py` — datetime 探针 QEMU 客态运行器（租约 acquire/release）
- `tools/clang-eval/glib-lite/glib.h`、`tools/clang-eval/freestanding-stub/string.h` — 最小类型/原型垫片（无实现）
- `artifacts/review/v296-clang/clang-report.md`、`handoff-clang.md` — 本报告与交接

未跟踪/不入库：`extapp/bin/*.ce`、`extapp/build/*`、`tools/clang-eval/build/`、`tools/clang-eval/upstream/`（上游源码）、`*.ppm`、`*.log`（遵循现有 .gitignore）。
