# v2.96 cc 路线：Northstar 浏览器目标 — 差距评估、首版阻塞点与可运行证据

- 日期：2026-12-26
- 工作树：`/home/user/wt/cc-chrome`（独立 worktree，分支 `exp/cc-chrome`，基线 `15678ed7` = v2.95.0）
- 未触碰：`/home/user/wt/integ`（父代理 v2.96 agent bridge 独占）
- 证据目录：`artifacts/review/v296-cc-northstar/`
- 事实边界：**本轮不宣称 cc 已能编译 Northstar**。本报告只交付：Northstar 源码调研与依赖清单、cc 现状对照、第一批实测阻塞点、两个可运行最小证据（P1 样例 + 一个 Northstar 派生纯 C 模块），以及阶段路线与下一步。
- 上一版（Chrome/Chromium 口径）的差距盘点保留在 `artifacts/review/v296-cc-chrome/`，本目录替代其北极星口径；Chrome 结论（x86-64 / C++20 / libc++ / GN+Ninja，不在本批边界）仍然成立。

> 参考源码：本 worktree 内克隆只读镜像 `artifacts/review/_northstar_src/northstar/`（GPL-3.0-or-later），
> 克隆 HEAD `5902bb125bdcdd967755aad3cf45a8f93f2afc9e`（`1.0.35-dev`，2026-12-25）；
> 官方发布口径为 Northstar 1.0.30（2026-12-13）。该克隆 **不进入本分支 commit**。

---

## 0. 一句话结论

CatOS cc 仍是一个 **freestanding C 子集编译器**（i386 32 位、单翻译单元、扁平 CE 镜像、经 vsyscall 表访问运行时），宿主一致性套件 406 例 PASS=404 FAIL=2（既有 401 基线不回退）。Northstar 是一个约 240 kLOC 自有 C 引擎 + GLib/GTK4 壳、meson/ninja 构建、并内嵌 QuickJS/lexbor/WAMR/Wuffs 等子项目的单进程浏览器；cc 与其之间隔着**标准头文件映射、GLib 类型层、链接期系统库、完整 C 语言面、多 TU 链接**这几层。**v2.97 增量**：Tier-0 目标逐字 `src/datetime.c`（+ `datetime.h`）已在 cc 下编译并在 ce_sim 通过断言（rc=91，第二个真实验收样例）；新增 `string.h/stdlib.h/stdio.h` 最小映射与 glib-lite v1 头；修掉 G-PP-1、G-VA-1，G-FP-1 常量下标部分打通。G-DI-1 指定初始化器、G-CL-1 复合字面量、G-FP-1 变量下标仍为阻塞点；其余 7 个逐字 Northstar 文件仍卡在预处理层。

---

## 1. 目标转向：Chrome/Chromium → Northstar

### 1.1 两个候选仓库与定位

| 项目 | 仓库 | 定位 | 语言/形态 | 本轮口径 |
|---|---|---|---|---|
| **Northstar** | github.com/nordstjernen-web/northstar-web-browser | 极简单窗口/单页/单进程兄弟版，GPL-3.0-or-later，Linux 为主平台 | 原 C，约 238–240 kLOC；GTK4 壳；无 Gecko/WebKit/Blink | **第一阶段目标**：优先纯 C、依赖最少版本，必要时 pin 旧版 |
| **Nordstjernen（旗舰）** | github.com/nordstjernen-web/nordstjernen-sol-browser | 多标签/多进程旗舰 | 自有 C + 约 9 k 行 Rust（HTML/URL 解析器） | 第二阶段，本轮不评估构建 |
| Southstar / Weststar | 见官网 | Rust 全量移植 / SDL  fork | Rust / SDL | 不在 cc C 路线 |

- 官网：https://nordstjernen.org/ ；Northstar 专页：https://nordstjernen.org/northstar-browser/ 。
- **Rust 解析器是否在 Northstar 树内：否。** 在克隆树内 `find -name '*.rs' -o -name 'Cargo.toml'` 命中 0；Rust HTML/URL 解析属于旗舰 Nordstjernen 与 Southstar。Northstar 的 HTML5→DOM 解析走 **lexbor（C）**，URL 模块也来自 lexbor；JS 走 **QuickJS（C，pinned 补丁版）**。

### 1.2 Northstar 构建口径（来源：克隆树 `meson.build`、`docs/Dependencies.md`、`docs/building.md`）

- **构建系统**：meson ≥ 1.3 + ninja-build + pkg-config；**无 CMake、无 C++ 编译器**（1.0.21 起去掉）。
- **C 标准**：`c_std = 'gnu2x,c2x,gnu11,c11'`（C11/C2X，GNU 扩展兜底）；警告档 `-Wshadow -Wstrict-prototypes -Wold-style-definition -Wvla …`；release `-O3 -fno-strict-aliasing -fstack-protector-strong -D_FORTIFY_SOURCE=3`，LTO + PIE。
- **规模**：`src/` 内 97 个 `.c` + 87 个 `.h`，引擎约 240 kLOC（另内嵌 `src/web-text-lib/` Pango fork 约 51 kLOC，不计入自有引擎）。
- **平台**：Linux（primary）、macOS、FreeBSD、NetBSD、Windows；Linux 上 Landlock + `PR_SET_NO_NEW_PRIVS` + 默认拒绝 seccomp 过滤器；无 JIT。

### 1.3 必需系统库（Northstar 链接期）

| 库 | 最低版本 | 用途 |
|---|---|---|
| GTK 4 | 4.14（Windows 4.22.1） | UI 壳；4.22+ 优选 |
| GLib / GObject / GIO | 2.80 | 核心类型层、事件循环、工具容器 |
| Cairo（cairo-ft） | 1.18 | 绘制 |
| HarfBuzz | 8.3 |  shaping |
| FriBidi | 1.0.6 | 双向排版 |
| fontconfig | 2.15 | 字体发现 |
| FreeType | any | 光栅化 |
| libcurl | 8.5（WebSocket 需 8.11+ 或带 WS 构建） | 网络，HTTP/2，HTTP/3 走 alt-svc |
| OpenSSL（libcrypto） | any | WebCrypto、Safe Browsing 哈希 |
| libpsl | any | 可注册域名（站点分区 cookie） |
| SQLite | any | IndexedDB |
| zlib | any | 压缩 |
| libseccomp | any | Linux 系统调用过滤器 |
| SDL3 | 3.2 | 音频输出（`-Daudio=disabled` 可去） |

### 1.4 可选库（发现到即用，feature option 可关闭）

opusfile/vorbisfile、libopus、GStreamer 1.18（`gstreamer`）、Media Foundation（Windows）、libdav1d 1.0（`av1`）、libvpx 1.8（`vp9`）、OpenH264 2.0（`h264`）、libavif（`avif`）、libepoxy + glslang（`webgl`）、libbrotlidec、libzstd、Enchant 2（拼写）、libthai 0.1.9（泰文换行）。

### 1.5 内嵌 /  pinned 子项目（非系统包，meson subproject 或 vendored in-tree）

| 组件 | 版本/引脚 | 角色 | 形态 |
|---|---|---|---|
| lexbor | master `c7d7c4a`（v3.0.1 之后） | HTML5→DOM 解析、WHATWG URL | 系统有新版则用系统，否则 pinned subproject |
| QuickJS | 2026-06-04 master `6daaa0f`（树内补丁） | JS 引擎，无 JIT | 始终 pinned 补丁 subproject |
| Wuffs | 0.4.0-alpha.13（SHA-256 固定，带 1 处 Northstar 补丁） | PNG/APNG/GIF/BMP/JPEG/WebP 解码 | 系统有则用系统 |
| WAMR | 2.4.6（SHA-256 固定，带补丁） | WebAssembly 快速解释器 | vendored/pinned |
| pl_mpeg | MIT | MPEG-1 视频 / MP2 音频解码 | vendored in-tree（`subprojects/plmpeg/`） |
| minimp3 / web-text-lib | in-tree | MP3；Pango fork（改名符号，与系统 Pango 共存） | vendored in-tree |
| pdfjs-dist | 6.5.438 | PDF.js 查看器（构建期内嵌，`-Dpdfjs`） | npm 包 subproject |

---

## 2. cc 现状对照（基于本轮实测 + 401 例 conformance）

### 2.1 cc 已具备（证据：`tests/cc_conformance/results.md` 401/401 PASS）

- 标量：int/unsigned/short/char/long（ILP32 32 位）/long long（8 B 槽）、float/double 及 FP 转换、算术/移位/比较/三元/逻辑。
- 结构/联合/按值传递与返回、结构成员链、位域；一维数组；二维数组（受限）；指针与指针算术；函数指针（裸名/`(*fp)()`；数组元素 fptr 调用 **未打通**，见 G-FP-1）。
- 预处理：`#define`（目标/函数式宏）、`#if/#ifdef/#ifndef/#else/#endif`、`#include`、`##` 粘贴、包含守卫；`__attribute__` 不支持。
- 运行时：`include/cc_std/` 内 `stdint/stddef/stdarg/stdbool/limits/float/iso646/stdalign/stdnoreturn` + `cc_rt.h`（mem/str/atoi/snprintf 纯 C 实现）。
- 宿主编译链：gcc `-DCC_HOST` + `tests/host_shim.c` 构建宿主 cc；`tests/ce_sim.py` 宿主 CE/x87 模拟器跑 `.ce`；不起 QEMU。

### 2.2 cc 缺口对照 Northstar 需求

| 维度 | Northstar 需求 | cc 现状 | 差距 |
|---|---|---|---|
| 标准 C 头 | `string.h` 87、`stdlib.h` 13、`stdio.h` 12、`math.h` 33、`errno.h` 8、`time.h` 5、`unistd.h` 5、`fcntl.h` 7、`wchar.h` 1、`signal.h` 1、`stdarg.h` 5 … | cc_std 仅子集；`string/stdlib/stdio/errno/time/unistd/fcntl/wchar/signal/math` **未提供** | 标准头最小映射（P1） |
| GLib 类型层 | `<glib.h>` 86、`<glib/gstdio.h>` 14；`gboolean/gsize/gunichar/gchar/gint64/gchar*`、`GList/GSList/GHashTable/GString`、`g_ascii_*`、`g_unichar_type`、`G_BEGIN_DECLS`/`G_END_DECLS`、`TRUE/FALSE` | 无 GLib；无对应类型别名 | 类型垫片或改用原生 C（P2） |
| 链接期系统库 | GTK4/GLib/GIO、Cairo、HarfBuzz、FriBidi、fontconfig、FreeType、curl、OpenSSL、psl、SQLite、zlib、seccomp、SDL3、GStreamer、epoxy/glslang、dav1d/vpx/openh264、avif、brotli/zstd、enchant、thai | 无链接器、无外部库加载 | 多 TU 链接 + 系统 ABI（P2/P3） |
| 语言面 | 指定初始化器（32 个文件）、复合字面量、`static inline`、`restrict`、变长数组、跨 TU 外部链接、枚举 typedef、函数式宏、变参 | 指定初始化器/复合字面量未支持；fptr 数组调用未打通；变参 `%s` 后 int 槽错位（G-VA-1）；跳过分支宏污染（G-PP-1） | 见 §4 阻塞点清单 |
| 内存/预算 | 浏览器级堆、动态字符串、变长容器、多进程 | CE 镜像 ≤ 320 KiB、用户堆 2.75 MiB、i386 32 位 | 量级差，需 64 位用户态 + 更大地址空间（远期） |
| 解析/引擎 | lexbor DOM、QuickJS、自有 CSS/布局/绘制 | 不涉及 | 不在 cc 编译器本身边界 |

---

## 3. 本轮可运行证据

### 3.1 P1 最小证据：使用既有标准头的真实 C 程序 —— **PASS**

- 源：`probe/src/probe_p1.c`；staged 输入 `probe/stage/INPUT.DAT`（4 B，`seed`）。
- 编译：宿主 cc → `probe/out/probe_p1.ce`（8 461 B，code 8 235 B / data 202 B）。
- 运行：`ce_sim.py` → `probe/out/sim.log`，**rc=89**；产物 `probe/out/RESULT.DAT` = `sum=62 best=27`（14 B）。
- 说明：沿用既有验收样例，在本轮 cc 补丁后重编译重跑，确认基线未回归。

### 3.2 Northstar 派生模块：剥离 GLib 的日期/解析子集 —— **PASS**

-  lifted 源：`northstar/src/ns_dt_probe.c`，算法逐字取自克隆树 `src/datetime.c`（Hinnant days-from-civil、ISO 周数、HTML 日期/时间数字解析）。
-  lifted 适配（已在源头注释与 §5.1 记录）：`gboolean→int`、去 `<glib.h>`、声明上提到块首（cc 的 C89 式声明位置）；算法/常量/控制流保持不变。
- 编译：`northstar/out/compile.log`，镜像 13 065 B（code 12 938 B / data 103 B）。
- 运行：`northstar/out/sim.log`，**rc=91**；产物 `northstar/out/RESULT.DAT` = `d2=20813 ms=45045500`（20 B）。
- 对拍参考值（独立 Python 计算，非 cc 推测）：

| 检查 | 期望 | 实测 |
|---|---|---|
| `days_from_civil(1970,1,1)` | 0 | 0 |
| `days_from_civil(2026,12,26)` | 20813 | 20813 |
| `civil_from_days` 回环 2026/12/26 | y=2026 m=12 d=26 | 通过 |
| 2 月天数：2024 / 1900 / 2000 | 29 / 28 / 29 | 通过 |
| ISO 周数：2026 / 2024 | 53 / 52 | 通过 |
| 解析 `12:30:45.500` | 45 045 500 ms | 45 045 500 |
| 解析 `2026-12-26` | 2026/12/26 | 通过 |

### 3.2b Tier-0 逐字 `datetime.c`（+ `datetime.h`）—— **PASS**（v2.97 增量）

- **逐字源（未改一行）**：`tier0/src/datetime.c`、`tier0/src/datetime.h`，与只读镜像 `_northstar_src/northstar/src/` `diff` 完全一致（VERBATIM）。
- **CatOS 侧 shim（与逐字源分开）**：驱动 `tier0/src/tier0_main.c`（`ce_main` 断言 + `RESULT.DAT` 落盘）；GLib 垫片 `include/cc_std/glib.h`（glib-lite v1）；运行时 `cc_rt.h`。
- **编译方式**：cc 为单翻译单元，其预处理器无法在 `.c` 里 `#include "datetime.c"`（递归 include 撑爆预处理缓冲）。构建脚本把逐字 `datetime.c` 文本与驱动（去掉那行 include）拼接成生成物 `tier0/src/tier0_combined.c`（脚本 `scripts/run_tier0.sh` 第 2 步生成）；逐字源保持不动。
- 编译镜像：`tier0/out/tier0.ce`（14 482 B，code 14 340 B / data 118 B）。
- 运行：`python3 tests/ce_sim.py tier0/out/tier0.ce --dump-dir tier0/out` → **rc=91**；日志 `tier0/out/tier0.log`；`tier0/out/RESULT.DAT` = `d2=20813 ms=45045500`（21 B）。
- 断言返回码：11=epoch / 12=days / 13=回环 / 14=2月29 / 15=1900=28 / 16=2000=29 / 17=周53 / 18=周52 / 19=time / 20=date；rc=91 为全通过。
- `datetime.c` 实际用到的 GLib 符号仅 `gboolean`（`days_in_month`）与 `NULL`；无 string/stdlib/stdio/math 调用，纯字符算术。glib-lite v1 覆盖超过该需求。
- 复现：`sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh`（期望末尾 `TIER0 PASS: rc=91`）。

### 3.3 逐字 Northstar 源文件喂给 cc —— **FAIL（预处理层阻塞，证据已留）**

> 进展（v2.97 增量）：Tier-0 目标 `src/datetime.c`（+ `datetime.h`）已作为**逐字**源在 cc 下编译并通过断言，见 §3.2b。其余 7 个文件仍卡在预处理层。

- 矩阵：`northstar/verbatim/matrix.log`。8 个代表性 `.c`（`datetime.c media_types.c css_syntax.c download_name.c netutil.c encoding.c config.c css_calc.c`）全部在预处理阶段终止，cc 首条诊断统一为 `cc: preprocess: include not found`。
- 定位：按源码 include 链，第一个找不到的是 GLib 系统头（`<glib.h>` / `<glib/gstdio.h>`），随后是 cc_std 未映射的标准头；cc 当前不解析到任何 GLib 符号。
- 逐字源副本：`northstar/verbatim/datetime.c`、`datetime.h`（只读证据，不参与编译产物）。

### 3.4 回归门禁

- conformance 全量：`python3 tests/cc_conformance/run.py` → **cases=406 PASS=404 FAIL=2**（`tests/cc_conformance/results.md`）。既有 401 例基线不回退；新增 402–406 五例：402 pp-cond-skip-define（reject 对照）、403 va-mixed-pointer-int、404 fptr-array-num-index 均 PASS；405 指定初始化器、406 复合字面量为 FAIL 跟踪项。
- 宿主 cc 自解析：`bash tests/cc_self_probe.sh` → `probe_rc=0`，`OK -> .../cc_host.out.ce`（cc.c 完整解析通过）。

---

## 4. 第一批阻塞点（分类清单）

### 4.1 头文件 / 库缺失（链接与预处理层）

- **B1 — GLib 全家桶（最高层硬阻塞）**：每个引擎头经 `<glib.h>` 进入；类型 `gboolean/gsize/gunichar/guchar/gint/gint64/gchar`、容器 `GList/GSList/GHashTable/GString/GArray`、字符串工具 `g_ascii_strncasecmp/g_ascii_isdigit/g_strcmp0/g_strdup`、Unicode `g_unichar_type`、宏 `G_BEGIN_DECLS/G_END_DECLS/TRUE/FALSE`、`g_autofree` 等。cc 无 GLib 垫片。
- **B2 — 未映射标准 C 头**：`string.h`（strlen/strcmp/strcpy/strncmp/memcpy/…）、`stdlib.h`（malloc/free/atoi/qsort/abs/…）、`stdio.h`（FILE/printf/fopen/…）、`math.h`（sin/cos/floor/… 33 文件）、`errno.h`、`time.h`、`unistd.h`、`fcntl.h`、`wchar.h`、`signal.h`、`ctype.h`、`limits.h`（部分在 cc_std）。
- **B3 — POSIX/平台头与系统调用**：`sys/mman.h`、`sys/socket.h`、`sys/stat.h`、`sys/prctl.h`、`sys/random.h`、`pthread.h`、`seccomp.h`、`sched.h`、`fcntl.h`；Windows `windows.h`/`io.h`/`shellapi.h`；macOS `mach-o/dyld.h`/`sys/sysctl.h`。CE 目标经 vsyscall 表拿服务，不直接展开 POSIX 头。
- **B4 — 链接期第三方库**：见 §1.3/§1.4，GTK4/GLib/GIO/Cairo/HarfBuzz/FriBidi/fontconfig/FreeType/crypto/curl/psl/SQLite/zlib/seccomp/SDL3/GStreamer；子项目 lexbor/QuickJS/WAMR/Wuffs/pl_mpeg/web-text-lib。cc 当前为单 TU 扁平镜像，无独立链接器与外部符号解析。

### 4.2 cc 语言/语义缺口（本轮实测或既有记录）

| 编号 | 类别 | 现象 | 证据 / 落点 | 状态 |
|---|---|---|---|---|
| **G-CAST-1** | 表达式 cast | cast 到 `long/long long/short/signed/unsigned long/…` 不被识别，报 `undeclared name [token: id 'long']`；只认 char/float/double/int/void/unsigned + typedef | 探针 `northstar/scratch/h.c`、`g.c`；cc.c cast 识别块（`gen_postfix` 附近） | **本轮已修**（见 §5.1） |
| **G-CONST-1** | const 语义 | 指针形参 `const char *p` 被当成对象自身 const，`p++`/`p =` 报 `assignment to const object`；const 限定的是解引用物不是指针对象 | 探针 `northstar/src/ns_dt_probe.c` 编译期；cc.c `parse_func` 参数登记 | **本轮已修**（见 §5.1） |
| G-PP-1 | 预处理器 | 条件编译跳过分支内的 `#define`/`#undef` 仍注册进宏表 | cc.c `pp_process()` define/undef 包进 `if (!pp_cond_skip())` 门控；conformance 402 | **已修**（v2.97） |
| G-VA-1 | 变参 | `rt_snprintf` 中 `%s`（char* 槽）之后的局部 int 实参 va_arg 错位；两个局部 int 的 `%d %d` 正常 | 根因：`parse_type` 星号循环只递增 `is_ptr` 未改 `sz`，`char*` 仍按 pointee 宽 1；修在 va_arg builtin 步进取 `step = aptr ? 4 : asz`（指针槽取 4 字节）；conformance 403 rc=7 | **已修**（v2.97） |
| G-FP-1 | 函数指针 | 数组元素上的间接调用；裸名/`(*fp)()` 可用 | **部分打通**：常量下标 `fa[0](a,b)` 可用（conformance 404 rc=41）；变量下标 `fa[i](a,b)` 仍未通（gen_lvalue 索引链结束后尾随 `(` 未调度为间接调用），cc.c `gen_postfix`/`gen_lvalue` | 部分（v2.97） |
| G-DI-1 | 初始化器 | 指定初始化器 `.a = 1` 报 `bad constant expression [token: punct .]` | conformance 405；未实现 | 未修 |
| G-CL-1 | 复合字面量 | `(int[]){1,2,3}` 报 `undeclared name [token: id 'int']` | conformance 406；未实现 | 未修 |
| — | 其他待核 | `static inline`、`restrict`、VLA、跨 TU 外部符号、字符串字面量拼接、`size_t` 作为返回/形参、多声明符 `int a, b` | 下一轮逐文件落到 conformance 用例 | 未核 |

### 4.3 本轮已修的 cc 缺口（代码改动）

- **G-CAST-1**：cast 类型识别块在既有 `char/float/double/int/void/unsigned` 基础上补入 `long/long long/short/signed`，并消费尾随宽度词（`int|long|long long|short|char|signed`）。i386 ILP32 下 `long/short` 落 32 位 int cast 路径；`long long` 语法已识别，**64 位 cast 截宽行为本轮未做运行验证**（conformance 无 long-long cast 用例）。
- **G-CONST-1**：函数参数登记时，指针形参按 `ptr ? 0 : pconst` 丢弃对象 const（与局部/全局声明既有口径一致：`const` 限定解引用物，不限定指针对象本身）。
- 两处改动均在 `kernel_v25/extapp/cc.c`；conformance 401/401 与自解析门禁全绿后才记录。

#### v2.97 增量改动（`kernel_v25/extapp/cc.c` + 标准头/垫片）

- **G-PP-1（已修）**：`pp_process()` 的 `#define`/`#undef` 两个分支体包进 `if (!pp_cond_skip())` 门控（与既有 `#include` 分支一致；`#ifdef/#if/#else/#endif` 仍无条件执行以维护条件栈）。
- **G-VA-1（已修）**：变参 va_arg builtin 处指针槽步进取 `step = aptr ? 4 : asz`（`char *` 等指针对象槽按指针宽 4 字节步进，不再沿用 pointee 大小）。此前在 `parse_type` 星号循环里直接把 `*sz=4` 会破坏 `rt_snprintf` 单字符输出，已回退；指针宽只在 va_arg 步进处处理。
- **标准头最小映射（真实代码，非文档）**：`include/cc_std/string.h`（memcpy/memmove/memset/memcmp/strlen/strcmp/strncmp/strcpy/strncpy/strchr/strrchr/strstr → cc_rt 静态例程宏别名）、`stdlib.h`（malloc/free/realloc 走 api 堆、atoi、strtol 十进制可选符号、abs；未提供 qsort/bsearch/exit/strtod）、`stdio.h`（snprintf/sprintf → rt_snprintf、puts、putchar；未提供 FILE 流）。`stdint/stddef/stdbool` 沿用既有占位。
- **glib-lite v1**：`include/cc_std/glib.h`（gboolean/gsize/gint/guint/gint8..32/guint8..32/gulong、TRUE/FALSE、g_malloc/g_free/g_realloc/g_strdup/g_strndup/g_snprintf、g_ascii_is_digit/alpha/space/tolower/toupper）。**未提供** GString/GPtrArray/GHashTable/GList：cc 暂无 `sizeof` 表达式、结构声明符（`struct T *` 作返回/形参类型）尚未打通，容器级垫片待 cc 补齐后再加；本轮 Tier-0 实际只用到 gboolean/NULL。
- 回归：conformance 406 例（404 PASS / 2 FAIL 跟踪项），宿主 cc 自解析通过。

---

## 5. 适配说明与口径限制

### 5.1 lifted 探针与 Northstar 原源的差异（非 cc 缺陷）

1. 去 `<glib.h>`：`gboolean`→`int`，`TRUE/FALSE`→1/0，`NS_DT_MAX_YEAR` 宏本地保留。
2. 声明上提到每个块首（cc 的声明/语句分界按 C89 式位置判定）；原源中混合在语句间的局部声明被顺序上提，不改表达式语义。
3. 字符串/格式化走 `cc_rt.h`（`rt_strlen/rt_snprintf`），不引入 `string.h/stdio.h`。
4. 返回值/形参宽度：原 `long` 在 ILP32 为 32 位，与 cc 现状一致；探针未使用 64 位日期区间（年上限 275760）。
5.  lifted 只覆盖 `datetime.c` 的纯计算/解析函数；同文件里依赖 GLib 或平台的分支未纳入。

### 5.2 不能据此推断的结论

- 不能说 Northstar 的 HTML/CSS/JS/网络/媒体模块可编译；本轮只跑通一个剥离后的纯 C 子集。
- 不能说 lexbor/QuickJS/Wuffs/WAMR 可编译；它们是下一批需要独立评估的第三方 C 依赖。
- 不能说 cc 已支持 C11/C2X 完整语义；当前只是接受部分关键字与语法形式。

---

## 6. 阶段路线与下一步

### 6.1 阶段锚点（承接上轮 P1/P2/P3，按 Northstar 重排）

- **P1（本轮已起步）**：freestanding 真实 C 程序跑通；补齐最小标准头映射（`string/stdlib/stdio` 的 cc_rt 等价物落地为头文件形态）；把 Northstar 纯计算/字符串/解析小函数逐模块 lifted 对拍。
- **P2（下一阶段）**：完整 C 语言面——指定初始化器、复合字面量、VLA、跨 TU 外部链接、fptr 数组调用、变参槽错位、跳过分支宏污染；`size_t/ptrdiff_t` 原生类型；多文件编译 + 简单链接。
- **P3**：择一个真正的 Northstar 非平台核心文件（候选：`media_types.c` 类型表、`download_name.c` 文件名清洗、`encoding.c`、CSS 词法拆分的纯字符串部分）在垫片层上编译；再评估 lexbor 子集的可达性。GLib/GTK/Cairo/网络/媒体/WASM/JS 留到链接层与平台层之后。
- **不做（远期边界）**：x86-64 用户态、多进程沙箱、JIT、浏览器级内存预算——属内核/工具链战略，不在本轮 cc 改动范围。

### 6.2 下一步（按优先级）

1. 为 cc_std 补 `string.h`/`stdlib.h` 最小映射（复用既有 `cc_rt.h` 实现，改为标准头可见的内联/原型），解除 B2 里最高频的 `string.h` 87 处。
2. 把 G-DI-1（指定初始化器）、G-CL-1（复合字面量）补成 conformance 用例并修 cc.c；G-PP-1/G-VA-1/G-FP-1 继续按上轮定位点推进。
3. 选 `media_types.c` 类型表做下一个 lifted 对拍（先剥离 GLib 枚举/容器，保留表格与判定函数），记录新一批语言/语义阻塞。
4. 独立拉取并评估 lexbor（c7d7c4a）与 QuickJS（6daaa0f）的构建文件与头依赖，出一份「子项目可达性」子报告，不并入本分支编译证据。

### 6.3 证据产物清单

| 路径 | 说明 |
|---|---|
| `artifacts/review/v296-cc-northstar/gap-report.md` | 本报告 |
| `artifacts/review/v296-cc-northstar/handoff-cc.md` | 交接说明（分支/证据/PASS/FAIL/阻塞/下一步） |
| `artifacts/review/v296-cc-northstar/scripts/run_probe.sh` | 可复现脚本（建 cc → 编译两探针 → ce_sim 判定 rc=89 / rc=91） |
| `artifacts/review/v296-cc-northstar/probe/src/probe_p1.c` | P1 验收样例 |
| `artifacts/review/v296-cc-northstar/probe/out/` | P1 编译/模拟日志、`.ce`、`RESULT.DAT` |
| `artifacts/review/v296-cc-northstar/northstar/src/ns_dt_probe.c` | Northstar 派生 lifted 模块源 |
| `artifacts/review/v296-cc-northstar/northstar/out/` | lifted 模块编译/模拟日志、`.ce`、`RESULT.DAT` |
| `artifacts/review/v296-cc-northstar/northstar/verbatim/` | 逐字副本 + `matrix.log` 阻塞矩阵 |
| `artifacts/review/v296-cc-northstar/northstar/scratch/` | 阻塞点 bisection 探针（a–i、di、cl） |
| `artifacts/review/v296-cc-northstar/baseline/results.md` | 401/401 conformance 快照 |
| `artifacts/review/_northstar_src/` | 只读克隆（**不入 commit**） |
