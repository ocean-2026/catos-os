# Northstar 浏览器移植调研（CatOS v2.96 评审）

> 状态：**纯调研 + 可执行清单**。本文件不声称 Northstar 已在 CatOS 编译或运行；所有“可编译/可运行”结论均指宿主 Linux 侧的语法/链接验证，CatOS 侧仅给出门槛与缺口证据。
> 分支：`research/northstar`（基线 `15678ed7`，未 push main，未改动主工作树 `/home/user/wt/integ`）。
> 调研日期：2026-12-26。

## 0. 一句话结论

Northstar（第一阶段，单进程 GPL C 版）是一个 **22 万行量级自研 C 引擎**，但它在三个层面把 CatOS 现状顶到了墙上：

1. **GLib 是内建依赖，不是外壳**：引擎扁平源码里 GLib 调用面高达数千处（`g_free` 3776、`g_strdup` 1563、GString/GPtrArray/GArray/GHashTable/GMutex…），`glib.h` 被大量引擎文件直接包含；脱离 GLib 需要先写一层 GLib 兼容层。
2. **平台外壳绑死 GTK4/Cairo/Pango 系**：窗口、事件循环、文本 shaping、绘制全部走 GLib GMainLoop + GTK4 + Cairo + web-text-lib（Pango fork）+ HarfBuzz + FriBidi + fontconfig。
3. **运行模型是多线程单进程**：引擎线程、curl multi 线程、字节码编译线程、图像/视频解码线程、JS worker、WebSocket 线程、音频 mixer、下载线程；CatOS 当前是单核协作/可抢占任务模型，无用户态 pthread/futex ABI。

最小可编译切入点不是引擎主程序，而是 **Tier-0 纯整数/字符串解析 leaf 模块**（`src/datetime.c`，宿主 gcc 已用 4 行 GLib 类型 stub 编译通过）。

---

## 1. 仓库、版本、许可证与规模（可核对数字）

### 1.1 源码位置

| 项 | 值 |
|---|---|
| 官网 | https://nordstjernen.org/ ；Northstar 专页 https://nordstjernen.org/northstar-browser/ |
| 仓库 | https://github.com/nordstjernen-web/northstar-web-browser |
| 调研基线 HEAD（main） | `5902bb125bdcdd967755aad3cf45a8f93f2afc9e`（2026-12-25 14:41 +0100，`1.0.35-dev`） |
| 最新 release tag | `1.0.34` = `a435316bf5019212008048fb4e9f6be3a5ee93f3`（2026-12-23 12:37） |
| 建议 pin | 稳定基线取 **tag `1.0.34`**；main HEAD 仅作参考，避免 dev 漂移。 |
| 官网页面版本 | 页面文案仍标注 1.0.30（滞后于仓库 1.0.34），以仓库 tag 为准。 |
| 许可证 | **GPL-3.0-or-later**（`LICENSE` 为 GPLv3 全文；`meson.build` `license: 'GPL-3.0-or-later'`）；第三方许可证见 `THIRD-PARTY-LICENSES.md`。 |

### 1.2 代码规模（基线 main 树，`stats.txt` 为可复现输出）

| 区域 | 文件 | LOC |
|---|---:|---:|
| 全树文件总数 | 581 | — |
| `.c` 文件 | 151 | — |
| `.h` 文件 | 156 | — |
| 引擎扁平源码 `src/*.c` | 97 | **220,923** |
| 引擎扁平头文件 `src/*.h` | 87 | — |
| GTK 外壳 `src/gtk/*.c` | 13 | 7,486 |
| 音频 `src/audio/*.c` | 7 | 3,896 |
| web-text-lib（Pango fork，vendored） | 109 | 39,062 C / 12,021 H |
| pl_mpeg（vendored，头文件含实现） | 2 | 4,450 |

其他扩展名：`.lang` 43、`.sh` 30、`.md` 25、`.svg` 21、`.html` 21、`.patch` 13、`.yml` 11、`.js` 11、`.py` 6、`.json` 6、`.wrap` 5。

> 官网“约 238,000 行原始 C”与上述 220,923（引擎扁平 C）+ 外壳/音频 ≈ 23.2 万 C 量级一致；差异来自统计口径（是否含 vendored 解码库/头文件）。

### 1.3 语言与 Rust 组件专项（路线：正面支持 Rust）

**Northstar 本体：0 个 Rust 文件、0 个 Cargo.toml、0 个 build.rs。**

- 全树扫描：`*.rs` = 0，`Cargo.toml` = 0，`build.rs` = 0；`*.cpp/*.cc/*.s/*.asm` = 0。
- 跨 tag 复核：`1.0.1 / 1.0.10 / 1.0.20 / 1.0.28` 均为 0 Rust 文件。
- 构建描述符 `meson.build` 项目语言只声明 `'c'`；`1.0.21` 起“不再需要 CMake 与 C++ 编译器”。

**结论：Northstar 这条线没有需要在 CatOS 侧对接的 Rust crate、Rust std、`no_std` 或 CXX FFI 边界。** Rust 线的真正目标是同家族的 **Southstar**（见 §6.3）。

| 维度 | Northstar（本调研对象） | 说明 |
|---|---|---|
| 语言 | 纯 C（C11/C2x 方言） | 无 Rust/C++/汇编 |
| Rust crate | 无 | 不涉及 `no_std` / alloc / `std` / panic / 格式化堆 |
| Rust FFI 边界 | 无 | 不存在 Rust↔C 跨语言调用 thunk、extern "C"、cbindgen 层 |
| 若未来移植 Rust 模块 | 需自建边界 | CatOS 侧尚未具备 Rust 目标：无 Rust 交叉工具链、无 `no_std` 运行时/分配器、无 Rust 任务 ABI；不能复用 CE 函数指针表直接承载 Rust  panic/unwrap。 |

> 提示：决策上不要把“支持 Rust”押在 Northstar 上；Northstar 是 C 引擎参考实现，Southstar 才是 Rust 参考实现。

### 1.4 第三方依赖清单（目录 / 规模 / 可裁剪性）

#### A. 构建期拉取的 pinned subproject（不在本树，`subprojects/*.wrap`）

| 组件 | 角色 | pin / 版本 | 在树内位置 | CatOS 可裁剪性评估 |
|---|---|---|---|---|
| **lexbor** | HTML5→DOM 解析、WHATWG URL、选择器、编码/unicode | git `c7d7c4a56296393ed4aebf6294d64cd740466af7`（v3.0.1 后 master） | wrap；系统 lexbor ≥3.0 存在时优先系统 | **大且纯 C**，独立浅克隆实测：790 个 C/H 文件，**482,369 C LOC / 382,919 H LOC**；不依赖 glib、不用 pthread。子系统 LOC：core 6,775、html 27,327、dom 5,424、css 23,860、**url 6,910**、encoding 318,673（字符表）、unicode 2,077、selectors 2,599。CatOS 侧首轮只需 `url` + 最小 encoding，html/dom/css 后置。 |
| **QuickJS** | JS 字节码解释器（无 JIT） | git `6daaa0f12ac4614ffe81376f6f86cc962d4693e7` + 11 个 in-tree patch | wrap；始终用 pinned subproject | 后置项。C11、原子量、线程、可变长栈；体量与移植难度高于 lexbor。 |
| **Wuffs** | PNG/APNG/GIF/BMP/JPEG/WebP 解码 | 0.4.0-alpha.13，sha256 `1e3c403a…d8d3c0f` + 1 patch | wrap | 后置；图像解码可先用 CatOS 现有 `png.c` 通道兜底。 |
| **WAMR** | WebAssembly fast interpreter | WAMR-2.4.6，sha256 `6a8de3f7…2722` + 1 patch | wrap，`-Dwasm=disabled` 可整体关闭 | **可直接裁剪**：CatOS 不支持 WASM，首轮 `wasm=disabled`。 |
| **pdfjs-dist** | PDF.js 内嵌查看器 | 6.5.438，sha256 `7461aefc…6faa` | wrap，构建期嵌入 | **可直接裁剪**：`-Dpdfjs=disabled`。 |

#### B. vendored in-tree（已随仓库）

| 组件 | 角色 | 许可证 | CatOS 可裁剪性 |
|---|---|---|---|
| **web-text-lib**（`src/web-text-lib/`） | 文本分片、shaping、换行（Nordstjernen 的 Pango fork，跨布局 shaping 缓存，符号改名避免与系统 Pango 冲突） | LGPL 2.1+ | 后置。CatOS 当前只有 8×16 位图字体 + TTF 子集，无 HarfBuzz/FriBidi/行内 shaping；首轮纯文本页面可用位图排版替代。 |
| **pl_mpeg**（`subprojects/plmpeg/`） | MPEG-1 视频 + MP2 音频解码 | MIT | 后置/可裁剪：无视频目标时不编译。 |
| minimp3 / 其他 in-tree 音频解码 | MP3 等 | 见 THIRD-PARTY | 音频线后置。 |

#### C. 必需系统库（meson 硬 floor，缺失即报错）

| 库 | 最低版本 | 用途 | CatOS 现状对照 |
|---|---|---|---|
| GLib / GObject / GIO | ≥2.80 | 类型/容器/事件循环/注册表/线程原语 | **缺失**，需自建 GLib 兼容层（见 §2.2、porting-checklist） |
| Cairo（cairo-ft） | ≥1.18 | 2D 绘制 | **缺失**，CatOS 有 canvas 24bpp 像素/blit，无 Cairo 矢量路径 |
| HarfBuzz | ≥8.3 | 字形 shaping | **缺失** |
| FriBidi | ≥1.0.6 | 双向文本 | **缺失** |
| fontconfig | ≥2.15 | 字体枚举/匹配 | **缺失** |
| GTK 4 | ≥4.14（Windows ≥4.22.1） | 窗口/工具栏/控件/主循环 | **缺失**，CatOS 为块 GUI，无窗口控件体系 |
| libcurl | ≥8.5（WebSocket 需 8.11） | HTTP/2、多句柄、WebSocket、事件 | **缺失**；CatOS 仅单连接阻塞 TCP + 一次性 HTTP GET |
| OpenSSL（libcrypto） | any | WebCrypto、Safe Browsing 哈希 | **部分**：CatOS `tls.c` 有 AES/根证书/算法，但无 OpenSSL EVP 通用 API |
| libpsl | any | 可注册域名、站点分区 Cookie | **缺失**（可用静态表/后置） |
| SQLite | any | IndexedDB | **缺失**（首轮可不要持久化存储） |
| zlib | any | deflate 内容解码 | **部分**：CatOS `deflate.h` 有 deflate 通道，需核对能力 |
| libseccomp | Linux only | seccomp 默认拒绝过滤器 | **不适用/可裁剪**：CatOS 无 seccomp 概念，首轮去掉 |
| SDL3 | ≥3.2 | 音频输出 | **缺失**，`-Daudio=disabled` 可整体关闭 |

#### D. 可选库（feature option，缺省探测到才用）

opusfile / vorbisfile / libopus、GStreamer ≥1.18（Linux 视频后端）、Media Foundation（Windows）、libdav1d ≥1.0、libvpx ≥1.8、OpenH264 ≥2.0、libavif、libepoxy + glslang（WebGL）、libbrotlidec、libzstd、Enchant 2（拼写）、libthai（泰文换行）。**首轮全部 disabled**：WebGL、视频、AVIF、音频、拼写均不在最小目标。

### 1.5 构建系统与外部工具

- **主构建：meson ≥1.3 + ninja**（`meson setup builddir && meson compile -C builddir`）。无 CMake、无 C++ 编译器（1.0.21 起）。
- C 标准：`gnu2x,c2x,gnu11,c11`；release `-O3 -flto`、`-ffunction-sections/-fdata-sections`、`-fno-strict-aliasing`、hardening（栈保护、CFI、RELRO/NOW/noexecstack）。
- 平台构建残留：Windows 有 `northstar.sln` / `northstar.vcxproj`；打包有 `debian/`、`packaging/`、`rpm spec`、npm 脚本。
- 外部工具链前提：`build-essential pkg-config meson ninja-build`；子项目在 `meson setup` 时联网拉取。
- 验证脚本：`scripts/dev.sh build`、`scripts/dev.sh smoke`（headless 渲染本地 fixture 并比对基线）。

---

## 2. 运行环境依赖分析

### 2.1 进程与线程模型

- **单进程、一页一窗**：引擎在 shell 进程内，无 per-tab / per-origin 渲染进程；但进程内是**多线程**。
- 线程清单（`docs/architecture.md`）：GTK 主线程；引擎线程 `ns-engine`（独立 GMainContext）；curl multi 线程；大脚本后台编译（≤2）；图像解码任务；每条 MSE 流一个视频解码线程；JS worker（专用 worker / service worker）；WebSocket / EventSource 线程；音频 mixer 线程；下载线程。
-  pthread 原语使用（引擎扁平源码）：`pthread_create/join/detach/cancel/kill/self/equal`、`pthread_attr_init/setstacksize/setdetachstate`、`pthread_setname_np`；同步主要走 GLib `GMutex/GCond/g_atomic_ref_count`。
- 事件循环：GLib `GMainContext/GMainLoop/GSource`，定时器/空闲源/IO 源挂到引擎 context；帧时钟由 GTK tick 驱动。

**CatOS 对照**：内核有 `task.c`（协作 + 可抢占任务）、`lock.c`（mutex + 等待队列 wq）、`task_signal`、`posix_proc.c`（fork/exec/waitpid 内核侧）；但**没有对 ring3 暴露 pthread/futex ABI**，任务是内核级槽位，无线程局部存储、无条件变量、无线程命名。

### 2.2 内存需求（运行 / 编译峰值，对照 256 MiB）

- Northstar 未公布官方驻留内存指标；按单进程承载：QuickJS 运行时 + 页面 DOM/CSS 树 + 图像/视频帧缓冲 + 解码缓冲，现代网页在通用桌面环境通常百 MiB 量级。
- CatOS 内存事实（基线 15678ed7）：
  - 32 位 i386，PSE 大页，**无 PAE，物理寻址上限 4 GiB**；
  - 内核堆虚拟窗口约 32 MiB；GUI shadow 1280×1024×3 ≈ 3.75 MiB；surface 池预算 8 MiB；滚动回滚 SB 固定 8 MiB；
  - **64 MiB 为最小可行，推荐 128–256 MiB**；>4 GiB RAM 不可达。
- CE 用户镜像硬上限：**image 320 KiB、BSS 256 KiB、512 KiB 窗口**（`ce.h`）。浏览器本体（22 万行 C + QuickJS/Wuffs）远超该上限，**不能作为 CE 应用落地**；需要更大的用户空间模型（独立 ELF、动态堆/mmap 区间）或先以内核侧组件形态承载。
- 编译峰值：meson/gcc + LTO 在 x86_64 宿主上常规；CatOS 自研 cc 预算紧张（CE 自举已达 253.5 KiB 镜像），不能以 cc 直接编译引擎主程序。

### 2.3 网络

- 引擎网络层在 `src/net.c`：**libcurl multi 接口**（`curl_multi_init/add_handle/perform/poll/wakeup/info_read`）+ easy 句柄；HTTP/2；WebSocket 走 curl 8.11+；TLS 由 curl 经 OpenSSL 完成；HSTS/CSP/SRI、分区 Cookie。
- 引擎自身原始 socket 很少：`sys/socket.h` 仅 1 处；地址解析/连接/收发都交给 curl。
- 辅助：`src/ws.c`、`src/eventsource.c`、`src/netutil.c`、`src/safebrowsing*.c`、`src/cache.c`。

**CatOS 对照**：`netstack.c`（1785 行）提供单连接阻塞 TCP client（`net_tcp_connect/send/recv(ticks)`）、一个 listen/accept、UDP send/recv、DNS `net_dns_lookup`、HTTP GET/下载/分段下载；**无 poll/select/epoll、无非阻塞、无多句柄复用、无 getaddrinfo 抽象**。`tls.c`（1646 行）公开入口仅 `tls_https_get(peer, port, …)` 一次性 GET，**不是通用 TLS 流 read/write**。

### 2.4 图形 / 字体 / 图像解码

- 绘制：GTK4 控件 + Cairo(cairo-ft) 出帧；页面 SVG 由引擎内渲染（含 SMIL）；Canvas 2D；WebGL 经 libepoxy + glslang（可关闭）。
- 文本：web-text-lib（Pango fork）分片/换行 + HarfBuzz shaping + FriBidi 双向 + fontconfig 匹配 + FreeType 光栅化；40 语言 UI。
- 图像：Wuffs 解码 PNG/APNG/GIF/BMP/JPEG/WebP；AVIF 可选；SVG 自绘；PDF 走内嵌 PDF.js。
- 音频/视频：SDL3 输出；pl_mpeg MPEG-1；MSE 走 GStreamer / dav1d / vpx / OpenH264（均可关）。

**CatOS 对照**：块 GUI（`chrome.c` 窗口/桌面、`layout.c` 块树、`canvas.c` 24bpp `pixel/rect/blit`、`textlayout.c`、`font8.c` 8×16 位图 + TTF 子集）；`png.c` 有逐行 sink PNG 解码；**无 FreeType/Pango/HarfBuzz/FriBidi/fontconfig**，无矢量路径，无独立帧缓冲合成 API 给 ring3。

### 2.5 文件 I/O 与动态库加载

- Northstar 使用 POSIX：`fcntl.h`、`unistd.h`、`stdio.h`、`string.h`、`stdlib.h`、`errno.h`、`time.h`、`locale.h`、`sys/stat.h`；硬化相关 `sys/mman.h`、`sys/random.h`、`sys/file.h`、`sys/xattr.h`、`sys/utime.h`、`sys/shm.h`、`sys/prctl.h`、`sys/syscall.h`、`sys/sysctl.h`；动态链接经 GLib/GIO 与系统加载器。
- 配置/书签/历史/缓存/存储写盘；IndexedDB 走 SQLite；扩展本地包。

**CatOS 对照**：`fs.c`（1573 行）FAT32，行文本 + raw 读写，无 POSIX `open/close/read/write/seek/stat/mmap 句柄模型`暴露给应用；`dl.c` 提供内核任务间动态加载（`dl_open/dl_sym/dl_close`），CE 侧有 brk 与匿名 mmap/munmap 槽位；无 `.so`/ELF 动态链接给 ring3，无共享对象搜索路径。

### 2.6 syscall / libc 需求表（CatOS 侧缺口摘要）

| 需求类别 | Northstar 使用 | CatOS 现状 | 三态 |
|---|---|---|---|
| 标准 C 类型/头 | stdint/stddef/stdarg/stdbool/limits/string/stdio/stdlib/errno/time/locale/math | CE stub 提供少量字符串/atoi；无 stdio 流、无 locale、无 stdint 全套 | **缺失（需适配层）** |
| 内存分配 | g_new0/g_free/g_malloc、GString/GArray/GPtrArray/GHashTable 堆 | 内核 `kvmalloc`/CE alloc/brk/mmap；无 GLib 容器 | **缺失（GLib 层自建）** |
| 字符串 | g_strdup/strdup/strndup/g_ascii_*/g_strstrip/strsplit/strfreev/string_append | 仅 CE 表内 strlen/strcmp/strcpy/atoi | **缺失** |
| 时间 | g_get_monotonic_time/clock/time 格式化 | 内核 tick/`time_str`；无单调时钟基准 | **需适配** |
| 线程/同步 | pthread、GMutex/GCond/atomic refcount、TLS | 内核 task/mutex/wq；无 ring3 线程 ABI、无 futex、无 condvar | **缺失（架构级）** |
| 进程/信号 | fork/exec/wait、信号、worker | 内核 fork/exec/waitpid、task_signal；CE spawn/wait | **需适配** |
| 文件 | open/read/write/seek/stat/目录/路径 | FAT32 助手函数；无 fd 模型 | **缺失** |
| 网络 | getaddrinfo/socket/connect/ send/recv/poll、curl multi | 单连接阻塞 TCP + DNS + 一次性 HTTP | **缺失（事件循环 + 多句柄）** |
| TLS | OpenSSL EVP / TLS 流 | tls.c AES + 根证书，一次性 GET | **需适配到流接口** |
| 图形 | Cairo/字体 shaping/帧缓冲/事件 | canvas 24bpp + 位图字体 + 输入队列 | **需适配（外壳层）** |
| ELF/加载 | 系统动态链接、位置无关、LTO | CE01 扁平镜像 + 内核 dl.c | **缺失（大用户空间模型）** |

---

## 3. 已验证的宿主编译实验（证据）

- 宿主：gcc 11.4.0（Ubuntu 22.04）。
- 目标：`src/datetime.c`（civil date 数学 + HTML date/time 解析，无分配、无系统调用、零 GLib 调用）。
- 障碍：`datetime.h` 含 `<glib.h>`，实现用 `gboolean`；glib 通常带入 `NULL`/stddef。
- 处理：4 行 stub 替换 `glib.h`（`stddef.h` + `typedef int gboolean; typedef long gint64;`），`gcc -std=c99 -Wall -Wextra -c` **编译通过**，产出 `datetime.o`（4912 B）。
- 说明：这只是宿主 gcc 语法/类型验证，**不是 CatOS cc 编译结果**；CatOS cc 子集尚不支持 `long`、`typedef`、原型以外的类型，需在适配层补齐（见 porting-checklist 第 4 节）。

---

## 4. 第一 / 第二阶段范围界定

### 4.1 第一阶段：Northstar（本调研对象）

- 单进程、一页一窗、无多标签、无渲染进程隔离、无 WebGPU、无 AI API。
- 自研 C 引擎 + lexbor 解析 + QuickJS；GTK4/Cairo/Pango-fork 外壳。
- 交付目标：先在 CatOS 上编译运行**最小 leaf 模块**，沿 GLib 兼容层 → 纯引擎核心 → 网络/外壳的顺序推进；不追求现代网页全兼容。

### 4.2 第二阶段：Nordstjernen Sol（旗舰版）

- 仓库：`github.com/nordstjernen-web/nordstjernen-sol-browser`（1.0.56，Microsoft Store / dmg/AppImage）。
- 定位：多标签、沙箱渲染进程、完整浏览器；与 Northstar **共享同一手写引擎**。
- 依赖差异：在 Northstar 外壳之上还要做多进程隔离、IPC、跨进程合成；对 CatOS 的进程/调度/内存模型要求更高，**不在 v2.96 范围**。
- 网站：https://nordstjernen.org/ 。

### 4.3 家族其他版本（背景，不在本阶段）

- **Southstar**：同引擎的 Rust 重写，逐模块迁移，全 Rust + Cargo（GitHub 仓库语言 Rust，体积约 163 MB）。**Rust 线的参考实现是它，不是 Northstar。**
- **Weststar**：Northstar 分叉，SDL + 自光栅化，不用 GTK/Cairo；是“无 GTK 外壳”路线的参考，但同样为上游 x86 Linux/桌面构建。

---

## 5. 证据与复现

- 源码树（tarball）：`/home/user/src/northstar-web-browser-main`
- git 克隆（含 tag/commit）：`/home/user/src/northstar`
- lexbor pinned 克隆：`/home/user/src/lexbor`（`c7d7c4a`）
- 统计脚本：`artifacts/review/v296-northstar/scripts/survey_stats.sh`
- 统计输出：`artifacts/review/v296-northstar/stats.txt`
- CatOS 基线分支：`research/northstar` @ `15678ed7`；CatOS 侧文件读取自该 worktree，未改动主工作树。
