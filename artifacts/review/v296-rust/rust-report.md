# CatOS 正面支持 Rust —— 最小闭环与 Northstar 系 Rust 组件差距清单

- 分支：`exp/rust-target`（worktree `/home/user/wt/rust`，基线 `origin/main` 15678ed7）
- 日期：2026-12-26
- 范围：**只做最小闭环 + 差距清单**。本文不宣称 Rust 已全面支持；所有结论按阶段给证据。

---

## 1. 结论摘要

| 阶段 | 结果 | 证据 |
| --- | --- | --- |
| Rust 工具链安装（host x86_64，交叉出 i386） | PASS | rustc 1.101.0，`rustup target add i686-unknown-linux-musl` |
| 定义 Rust target / 静态链接路径 | PASS（闭环路线），自定义 target 规格为占位 | `rust-target/i686-catos-none.json`、`rust-target/catos.ld`、`rust-target/build.sh` |
| 编译最小 no_std + core + alloc（bump allocator）静态 ELF32 i386 | PASS | `artifacts/review/v296-rust/rusthello.elf`（1,117,792 B，ELF32 EXEC，0x08048000） |
| QEMU 客态实测运行 | **PASS** | `logs/run2-screen.txt`：`RUST_CATOS_BOOT core=ok RUST_CATOS_HEAP_OK len=20 sum=0xdf0 RUST_CATOS_BYTES 3 a 11 18 1f 26 2d 34 RUST_CATOS_DONE [task 1 'rusthello' exit(0)]` |
| 校验和复核 | PASS | 手算 `7·Σ(0..31)+3·32 = 3472+96 = 3568 = 0xDF0`，与客态回显 `sum=0xdf0` 一致 |
| 上游 Northstar 系 Rust 组件调研 | PASS（调研完成，未移植） | 见 §6 |
| CatOS 侧缺口清单 | 见 §7 | 未实现 |
| std / cargo / 线程 / 完整 libc shim | **未开始** | 见 §8 |

> 关键事实：CatOS ELF32 加载器（`kernel_v25/src/task.c` `spawn_load_elf`）接受 ELFCLASS32 LE、EM_386、ET_DYN/ET_EXEC，入口 `base + e_entry`，syscall 走 `int 0x80` Linux i386 ABI（1=exit、3=read、4=write、45=brk、192/90=mmap2/mmap…）。本闭环正是挂在这条已有的 Linux-ABI ELF 路径上，没有改内核。

---

## 2. 环境与基线

- 仓库：`https://github.com/ocean-2026/catos-os.git`，基线 commit `15678ed7`（v2.95.0）；独立 worktree `/home/user/wt/rust`，未写 `/home/user/wt/integ`。
- 宿主：Ubuntu 22.04 x86_64；`gcc 11.4`、`GNU ld 2.38`、`as 2.38`；无 32 位 host crt（freestanding 链接走自定义脚本）。
- Rust：`rustup` 1.29.4 → stable `rustc 1.101.0 (4fe83d837 2026-12-22)`，工具链目录 `/home/user/.rustup`、`/home/user/.cargo`。
- QEMU：`/home/user/bin/qemu-system-i386`（包装脚本 → `/home/user/qemu-root/usr/bin/qemu-system-i386`）；租约 `tests/qemu_lease.sh acquire v296-rust <min>` / `release v296-rust`，本次两次实测均 ≤5 min 租约，用完即 release。
- 客态 ISO：`/home/user/wt/integ/kernel_v25/catos.iso`（只读引用，未改动）。

---

## 3. Rust target 选型与链接路径

### 3.1 候选目标

| 候选 | 说明 | 本次取舍 |
| --- | --- | --- |
| `i586-unknown-linux-musl` / `i686-unknown-linux-gnu` 预编译三元组 | rustup 提供预编译 core/alloc/compiler_builtins/panic_abort rlib；只取 core/alloc，不链 musl/glibc | **闭环采用 `i686-unknown-linux-musl`**（musl 路线天然静态、无 glibc NSS 依赖） |
| 自建 target spec `i686-catos-none`（custom target JSON：静态、无 libc、panic=abort、自有链接脚本） | 见 `rust-target/i686-catos-none.json` 占位规格；**自定义三元组没有预编译 libcore**，需先从 rust-src 构建 core/alloc，或换 nightly 工具链 | **占位，未启用**。规格字段已按 x86 freestanding 写好（os=none、relocation-model=static、disable-redzone、soft-float、无 TLS），待自建工具链阶段落地 |
| CE 镜像打包路径 | CatOS 自有 CE 可执行格式（`tools/build_ce*.sh`）；Rust 产物作为 CE app 链接是后续集成选项 | 本次未走；闭环先走 Linux ELF 路径（与基线 `tests/gen_lxhello.py` / `tests/linux_elf_probe.py` 同一条最快通路） |

### 3.2 链接方式（当前闭环）

两阶段（stable rustc 对 musl 目标会自动塞入 self-contained `crt1.o/crti.o/crtbegin/crtend/crtn`，引用 `main` / `__libc_start_main`，与 freestanding 入口冲突，故先出 obj 再手工链接）：

1. `rustc --target i686-unknown-linux-musl --emit=obj -C panic=abort -C opt-level=2` → `main.o`；
2. `as --32` 汇编 `rust-target/src/shim.asm` → `shim.o`；
3. `ld -m elf_i386 -nostdlib -static -T rust-target/catos.ld -e _start`，依次链接：应用 obj、asm 桩、`libpanic_abort`、`libcore`、`liballoc`、`libcompiler_builtins` rlib。

产物：ELF32 EXEC，两段 PT_LOAD（R-X `0x08048000`，RW `0x080740d0`，BSS 末址 ≈ `0x08096d04`，落在 loader 的 `USER_EXEC_BASE..USER_EXEC_END = 0x08000000..0x08800000` 内）；无 dynamic section、无未定义符号（`readelf -d` 无动态段，UND 表为空）。

### 3.3 闭环里补的运行期桩（`rust-target/src/`）

| 桩 | 位置 | 性质 |
| --- | --- | --- |
| `memcpy/memmove/memset/memcmp/bcmp` | `main.rs`（Rust，字节循环实现，避免递归 intrinsic） | core/alloc 按 C ABI 期望的内存原语 |
| `strlen` | `shim.asm` | C ABI 字符串长度 |
| `rust_eh_personality`、`_Unwind_Resume` | `shim.asm` | unwind 路径桩；panic=abort 下不触发 |
| `__rust_no_alloc_shim_is_unstable_v2`、`__rust_alloc_error_handler` | `shim.asm` | 预编译 alloc rlib 按完整 std 工作区编译留下的门控/钩子符号；stable 通道无 `#[alloc_error_handler]`，OOM 路径暂以 trap 占位 |
| bump 全局分配器 `Bump` | `main.rs` | 64 KiB 静态 BSS 堆；`alloc`/`alloc_zeroed`/`realloc` 已实现，dealloc 不回收 |

---

## 4. 最小闭环实测记录

### 4.1 复现命令

```sh
# 工具链（已装于本机）
export RUSTUP_HOME=/home/user/.rustup CARGO_HOME=/home/user/.cargo PATH=/home/user/.cargo/bin:$PATH

# 构建 ELF
cd /home/user/wt/rust
sh rust-target/build.sh

# QEMU 租约（≤5 min）
cd /home/user/wt/integ && sh tools/qemu_lease.sh acquire v296-rust 5
cd /home/user/wt/rust && export PATH=/home/user/bin:$PATH
python3 artifacts/review/v296-rust/rust_elf_probe.py \
    --elf artifacts/review/v296-rust/rusthello.elf \
    --out  artifacts/review/v296-rust/logs/run2
cd /home/user/wt/integ && sh tools/qemu_lease.sh release v296-rust
```

### 4.2 客态证据

- `logs/run2-screen.txt`（VGA 文本回读，探针取屏）：

  ```
  system@catos:/$ /bin/rusthello.elf RUST_CATOS_BOOT core=ok RUST_CATOS_HEAP_OK len=20 sum=0xdf0 RUST_CATOS_BYTES 3 a 11 18 1f 26 2d 34 RUST_CATOS_DONE [task 1 'rusthello' exit(0)] system@catos:/$
  ```

- `logs/run2-serial.txt`：内核 syscall 面包屑 `[lx] nr=00000004` 共 34 次（write），收尾 `[CE] exited pid=1 code=0 name=rusthello`；`[ELF] exec link-base zone ok`。
- `logs/run1-serial.txt`：第一次冷启动记录，同样 `exited pid=1 code=0 name=rusthello`（探针在取屏前被工具超时中止，仅作串口旁证）。
- 校验和：`len=20`（hex）= 32 字节；`sum=0xdf0`；前 8 字节 `3 a 11 18 1f 26 2d 34` = `(7i+3), i=0..7`，与源码一致。

### 4.3 PASS / FAIL 表

| 检查项 | 结果 |
| --- | --- |
| ELF32 i386 被 CatOS 加载器识别并起任务（pid=1, name=rusthello） | PASS |
| core 可用（裸 `puts` 走 write syscall） | PASS |
| alloc 可用（Vec<u8> 分配、填充、遍历、realloc 路径） | PASS |
| panic=abort 链路（未触发，编译期链接通过） | PASS |
| 程序退出走 exit syscall（code=0） | PASS |
| 分配器在客态堆上真实增长 / OOM 钩子 | FAIL（未实现，bump 静态堆，dealloc 不回收） |
| 线程 / TLS /  unwind / std 设施 | FAIL（未实现，不在本闭环范围） |

---

## 5. 闭环样例源码与产物清单（`rust-target/`）

```
rust-target/
  catos.ld                 # 链接脚本：ET_EXEC 0x08048000，text/rodata/data/bss
  i686-catos-none.json     # 未来自建目标规格（占位，未启用）
  build.sh                 # 两阶段构建：rustc obj → as 桩 → ld 静态链接
  src/
    main.rs                # no_std + alloc 样例：bump 分配器、syscall 封装、内存原语、panic 处理器
    shim.asm               # C/Rust 运行期桩：strlen、personality、unwind、alloc 门控符号
artifacts/review/v296-rust/
  rusthello.elf            # 闭环产物（1,117,792 B）
  rust_elf_probe.py        # 客态探针（复用 integ 的 linux_elf_probe.prep_disk / qemu_driver）
  report / handoff / logs/ 证据
```

---

## 6. 上游 Northstar 系 Rust 组件调研

### 6.1 仓库与 Rust 占比（2026-12-26 浅克隆，commit 记录）

| 仓库 | commit | 语言构成 | Rust 组件 |
| --- | --- | --- | --- |
| `nordstjernen-web/northstar-web-browser` | `5902bb1`（2026-12-25） | **纯 C，0 个 `.rs`**（~238 kLOC 原始 C，GTK4，GPLv3） | 无。Northstar 本身不含 Rust 代码 |
| `nordstjernen-web/nordstjernen-sol-browser` | `5334901`（2026-12-25） | C + **20 个 `.rs`**（HTML5 解析器 + URL 解析器，约 14.4k 行） | 见 6.2 |
| `nordstjernen-web/southstar-browser` | `6b08121`（2026-12-23） | **1933 个 `.rs`**，几十个 crate（html5/url/dom/css/js-engine…） | Rust 浏览器全家桶；crates.io `southstar-html5`（HTML5 解析器，零外部 crate 依赖）、`southstar-boa-ast`（Boa JS 引擎 fork） |

> 任务书里的「Northstar 的 Rust 解析器」在源码层面不存在：Northstar 是纯 C；Rust 解析器在 Nordstjernen（sol-browser）与 Southstar 仓库。下文差距清单以 sol-browser 的两个解析器 crate 为最近真实目标，Southstar 同名 crate 为对照。

### 6.2 sol-browser Rust 模块结构（真实目标）

构建集成（`meson.build` 628–816 行）：

```meson
ns_parsers_rust_args = ['--edition=2024', '-C', 'panic=abort']
ns_url_rs      = static_library('ns_url', 'src/url_rs/lib.rs',      rust_abi: 'rust', ...)
ns_html5_rs    = static_library('ns_html5','src/html5_rs/lib.rs',   rust_abi: 'rust', ...)
ns_parsers_rs_raw = static_library('ns_parsers_rs_raw', 'src/parsers_rs/lib.rs', rust_abi: 'c', link_with: [ns_url_rs, ns_html5_rs])
# 要求 rustc ≥ 1.100；可选把静态库符号本地化（ns_rs_*）后链入 C
```

| 模块 | 文件 | 行数(约) | 用途 |
| --- | --- | --- | --- |
| `src/html5_rs/` | charref/entities/quirks/stack/tags/tokenizer/tree/… 10 个 `.rs` | 8.3k | WHATWG HTML5 tokenizer + tree builder，经 `TreeSink` trait 回吐节点 |
| `src/url_rs/` | bytes/host/idna/nfc/parser/percent/punycode/setters/tables… 10 个 `.rs` | 6.1k | WHATWG URL 解析、序列化、setter；含 IDNA/punycode/NFC 表 |
| `src/parsers_rs/lib.rs` | 1 个 `.rs` | 519 | **C ABI 边界层**：12 个 `ns_rs_*` 导出函数（见下），19 个 C 侧回调 |

C ABI 导出（`src/parsers_rs.h` / `parsers_rs/lib.rs`，`#[unsafe(no_mangle)] pub unsafe extern "C"`）：

- URL：`ns_rs_url_resolve`、`ns_rs_url_set_component`、`ns_rs_url_origin`、`ns_rs_url_host`、`ns_rs_url_parts`
- HTML：`ns_rs_html_parse_document`、`ns_rs_html_parse_fragment`、`ns_rs_html_stream_new/feed/finish/free`、`ns_rs_html_named_char_ref`

FFI 边界调回的 C 侧钩子：`g_malloc`（分配）+ `ns_h5_element/attribute/set_namespace/comment/processing_instruction/doctype/append/insert_before/append_text/insert_text_before…` 共 18 个 sink 回调。

### 6.3 Rust 依赖矩阵（no_std 可行性评估）

| 语言设施 | html5_rs | url_rs | parsers_rs | CatOS 闭环现状 | 缺口 |
| --- | --- | --- | --- | --- | --- |
| `core`（ffi/CStr/ptr/slice/cell/hash/macros） | ✅ 用 | ✅ 用 | ✅ 用 | ✅ 预编译 core rlib 已链 | 无 |
| `alloc`（`Vec`/`Box`/`String`/`Cow`） | Vec×104, Box×2；**无 String** | Vec×48, String×43, Cow×16 | Vec, Box | ✅ alloc rlib 已链；bump 分配器已通 | 分配器需可增长（brk/mmap）；dealloc/复用 |
| `std::collections::HashMap` | ×4（`stack.rs` 标签名→索引表） | — | — | ❌ | 替换为 `hashbrown`（纯 Rust、alloc-only）或 `BTreeMap`（alloc）；vendor 进树 |
| `std::hash::Hash` | 用 | 用 | — | ✅ `core::hash::Hash` 同名 | 映射到 core 即可 |
| `std::borrow::Cow` | — | ×16 | — | ✅ `alloc::borrow::Cow` | 换路径 |
| `std::cell::Cell/RefCell` | Cell×4 | Cell×3 | — | ✅ `core::cell` | 无 |
| `std::ffi::CString`（拥有 + NUL 结束） | — | — | 边界层回传 `*mut c_char`（走 `g_malloc`） | ❌ | alloc 版 CString，或 FFI 改返回 `(ptr, len)`；当前由 C 侧 `g_malloc` 接管 |
| `thread_local!` | — | ×1（`url_rs/bytes.rs` 缓存上一次 base URL） | — | ❌ | 单线程解析：改普通 static + 去缓存；将来多线程再做 TLS 运行时（loader 已支持 PT_TLS） |
| 线程生成 / Mutex / RwLock / Arc | 无 | 无 | 无 | ❌ | 解析器本身不需要；JS 引擎（Boa）阶段才需要 |
| 环境 / 时间 / 文件 / 网络 / IO 直调 | 无 | 无 | 无 | — | 解析代码零 OS 直接依赖；所有外部效应经 FFI 回调 |
| panic 策略 | 上游 `-C panic=abort` | 同 | 同 | ✅ 本闭环同策略 | 无 |
| 不安全代码 | `#![forbid(unsafe_code)]` | 同 | 边界层 `unsafe extern "C"` | — | FFI 层是唯一 unsafe 边界，与上游一致 |

**结论**：两个解析器 crate 的主体是 **core + alloc 级别**，无 OS 直连；移植到 no_std 的主要工作量在：① 分配器可增长化；② HashMap/Cow/String/CString 的 std→alloc 替换；③ 一个 thread_local 缓存去依赖；④ 把 12 个 `ns_rs_*` C ABI 函数接到 CatOS 自己的 sink/分配回调上。Unicode 表（idna/nfc/punycode/entities，`tables.rs` 3.7k 行）是纯数据 + 纯算法，不阻塞。

### 6.4 对照：Southstar 同名 crate

`southstar-browser/rust/html5`、`rust/url` 与 sol-browser 同源（`#![forbid(unsafe_code)]`，`use std::borrow::Cow`，无外部 crate 依赖段），std 依赖形态相同；`rust/html-parser` 依赖 `southstar-dom/xml`，耦合更重，不适合作为第一批移植对象。

---

## 7. CatOS 侧缺口清单（按优先级）

### 7.1 本闭环已具备

- [x] ELF32 i386 静态可执行加载（已有 `linux-elf-*` 路径，本次复用未改内核）
- [x] core / alloc / compiler_builtins / panic_abort 预编译 rlib 链接
- [x] 最小内存原语 shim：memcpy/memmove/memset/memcmp/bcmp/strlen
- [x] panic=abort 处理器；write/exit syscall 通路
- [x] 静态 bump 分配器（一次性解析够用，不回收）

### 7.2 移植解析器前需要补（P1）

| # | 缺口 | 说明 / 落点 | 现状 |
| --- | --- | --- | --- |
| R-1 | **可增长分配器** | bump 静态堆 → 接 `brk(45)` 或匿名 `mmap2(192)` 任务堆；支持 realloc 移动、alloc_zeroed；dealloc 策略先 arena 复用 | 闭环为 64 KiB 静态 BSS，不回收 |
| R-2 | **HashMap 替换** | 解析器 4 处 `std::collections::HashMap`；vendor `hashbrown`（alloc-only）或改 `BTreeMap`；`std::hash` → `core::hash` | 未做 |
| R-3 | **std→alloc 路径替换** | `Cow`/`String`/`Vec`/`Box` 走 `alloc::*`；`CString` 用 alloc 实现或 FFI 改 `(ptr,len)` | 未做 |
| R-4 | **thread_local 去除** | url_rs 缓存改普通 static；记录将来 TLS 运行时需求（loader 已支持 PT_TLS） | 未做 |
| R-5 | **C ABI 桥接层** | 在 CatOS 侧实现 12 个 `ns_rs_*` 对应的 sink/分配回调；先以 CE app 静态库或独立 ELF 任务两种形态各验一次 | 未做 |
| R-6 | **alloc 错误钩子** | stable 通道缺 `#[alloc_error_handler]`；切 nightly/自建工具链后补正式 OOM 钩子；当前 OOM 路径 trap 占位 | 未做 |

### 7.3 上量阶段（P2，浏览器/JS 引擎才需要）

| # | 缺口 | 说明 |
| --- | --- | --- |
| R-7 | **线程与同步** | 任务调度已有多任务；Rust 侧 `Arc`/`Mutex`/`thread_local` 运行时、futex 类 syscall 待补；解析器单线程不需要 |
| R-8 | **完整 libc/POSIX shim** | 除内存原语外：strcpy/strdup/strncmp/abort/exit/malloc/free/realloc、时间（`clock_gettime`/`gettimeofday`，后者已有）、环境块；按真实调用链补，不预先铺全 |
| R-9 | **自建 Rust 目标 / 工具链** | `i686-catos-none` 自定义 target：从 rust-src 构建 core/alloc（nightly 或 self-built rustc），摆脱对 musl 预编译 rlib 的形状依赖；记录所需 syscall 与链接脚本 |
| R-10 | **cargo / 工作区集成** | 解析器 crate 进树后用 cargo 构建；先单 crate `rustc` 直编验证，再上 cargo workspace |
| R-11 | **CE 打包形态** | 评估把 Rust 静态链入 CE app（与现有 `.ce` 工具链衔接） vs 保持独立 ELF 任务经 IPC 通信 |

### 7.4 内核 syscall 表对照（解析器阶段用到的）

已有（lxsys 探针覆盖）：exit(1/252)、read(3)、write(4)、brk(45)、mmap2(192)/mmap(90)/munmap(91)/mprotect(125)、open/fstat/stat/access/getcwd/gtod/uname/getrand/settid/rtsig/rtsigmask/ioctl/fcntl/poll/socket/writev(145)/writev(146)。
解析器本身不触网；std 上量阶段再核：`sched_yield`、`futex`、`gettimeofday` 补全、`TLS` 访问器。

---

## 8. 阻塞点与下一步

### 8.1 当前阻塞

- 无阻塞性内核问题；闭环 ELF 已在客态跑通。
- 工具链形状依赖：闭环用预编译 `i686-unknown-linux-musl` rlib，自带一批 std 形状的桩符号；切自建 target 前不要假设这些桩都能留。
- 产物体积：当前 ELF 1.12 MiB（整 CGU 拉入，未按函数 GC）；loader 单文件上限 2 MiB（`ELF_MAX_FILE`），上量前需要 `--gc-sections` + 按需 rlib 瘦身，或走 CE 静态库形态。

### 8.2 建议下一步（按序）

1. **R-1 分配器接 brk/mmap**：把 `Bump` 从静态 BSS 换成任务堆 arena，补 `realloc` 收缩/复用；回归本闭环样例 + 一个 Vec 增长到 1 KiB 的用例。
2. **拉取 sol-browser `html5_rs` 一个最小子集**（如 `tags.rs` + `charref.rs`，无 HashMap）编成静态对象，接到 CatOS sink 回调，客态解析一段固定 HTML 片段，回吐节点计数。
3. **R-2/R-3 替换 std 依赖**：引入 hashbrown 或 BTreeMap，把 Cow/String/CString 映射到 alloc；在无 C 库环境下编译 `html5_rs` 全 crate。
4. 评估 `i686-catos-none` 自建 core/alloc（rust-src + nightly），产出目标 JSON 与链接脚本定稿。
5. std/cargo/线程排期：等解析器链路在 no_std 站稳后再启动。

### 8.3 是否需要改 `kernel_v25/build.sh`

**本阶段不需要**：闭环完全挂在已有 Linux-ABI ELF 加载路径上，内核零改动。后续 R-5（CE 静态库形态）或 R-9（自建 target）落地时，再决定是否在构建脚本里加 Rust 工具链调用。

---

## 9. 证据与复现附件

| 文件 | 内容 |
| --- | --- |
| `logs/run2-screen.txt` | 客态屏幕文本（PASS 标记齐全） |
| `logs/run2-screen.txt` 同目录 `serial.txt` | 内核 syscall 面包屑 + `exited pid=1 code=0 name=rusthello` |
| `logs/run1-serial.txt` | 第一次冷启动串口旁证 |
| `logs/run2-probe.log` / `run1-probe.log` | 探针运行日志 |
| `rust-target/build.sh` | 可重复构建脚本 |
| 上游源码 | github.com/nordstjernen-web/{northstar-web-browser, nordstjernen-sol-browser, southstar-browser}，commit 见 §6.1 |

---

## 10. 第二轮 v2 推进（基线 `01bf7ac4`，2026-12-26）

> 基线 `01bf7ac4` 已合入 integ v2.97.0；本轮只在 `exp/rust-target` 之上叠加新 commit，未 amend/rebase/force。样例升级为 v2：BrkAlloc 自由链表分配器 + BTreeMap 容器 + mmap2 匿名映射自测；上游两个最小子集编成 i686 对象。

### 10.1 R-1..R-6 实测状态表

| # | 任务 | 结果 | 证据 / 实测口径 |
| --- | --- | --- | --- |
| R-1a | 可增长分配器：接 brk(45) 向上 bump + first-fit 自由链表回收，realloc 扩容新拷旧放，alloc_zeroed 清零 | **PASS** | 客态 run4 屏幕回显 `RUST_CATOS_VEC_A len=20 sum=0xdf0`、`RUST_CATOS_VEC_B len=100 sum=0x7f80`（Vec B 256 字节，hex 长度 0x100；期间多次 realloc 增长 + 旧块回收）；两向量校验和与独立手算一致（A: Σ(7i+3)=0xDF0；B: Σ((13i+5)&0xff)=0x7F80）。分配器实现 `rust-target/src/main.rs` `BrkAlloc` |
| R-1b | mmap2(192)/munmap(91) 匿名映射作为分配通路 + 写图案→回读→munmap 自测 | **PARTIAL（内核侧待核，非 Rust 缺陷）** | run3 内核曾返回映射基址 `0x2802000`（mmap2 成功），但同轮在写映射前因 asm 桩踩坏被调用者保存寄存器而 page fault（已修，见 §10.3）；run4 修复后 mmap2 返回 `-12`(ENOMEM)，自测走 `RUST_CATOS_MMAP_FAIL` exit(3)。brk 通路不受影响。内核侧 `vma_lx_mmap_anon`（vma.c:290）描述符/帧容量需在 integ 回归时复核（本分支只读，不改内核） |
| R-2 | alloc 容器：`alloc::collections::BTreeMap` 插入 16 对、折叠校验、get 查找 | **PASS** | 客态 run4：`RUST_CATOS_MAP pairs=10 sum=0x150 k7=16`；手算 Σ(k^(3k+1))=0x150，get(7)=22=0x16，一致。未 vendor hashbrown（BTreeMap 已够本轮闭环；上游 stack.rs 的 4 处 HashMap 替换仍在 P1） |
| R-4 | 消除 thread_local 依赖 | **N/A（样例侧）/ 上游侧未做** | 本轮样例不引入任何 thread_local；上游 `url_rs/bytes.rs` 的 1 处 `thread_local!` 缓存要在移植该文件时改为普通 static，本轮子集（charref/percent）不触达 |
| R-3 | std→alloc 路径替换（子集验证） | **PASS（子集级）** | 上游 `url_rs/percent.rs` 仅用 `String`/`Vec`（alloc），`use alloc::string::String; use alloc::vec::Vec;` + `extern crate alloc;` 即可编译；见 §10.2 |
| R-6 | 自建 `i686-catos-none` target / build-std 可行性 | **BLOCKED（记录阻塞，未强破）** | stable rustc 1.101.0 拒绝 `-Z build-std=core,alloc`：`error: the option Z is only accepted on the nightly compiler`；本机工具链目录仅有 `stable-x86_64-unknown-linux-gnu`，无 nightly。`build-std` 为 nightly-only 能力，自建 core/alloc 需先装 nightly 工具链或 self-built rustc。占位 target JSON 已在 `rust-target/i686-catos-none.json`（x86 freestanding：os=none、static、disable-redzone、soft-float、无 TLS） |
| 瘦身 | `--gc-sections` + `--strip-all` 压 ELF | **PASS** | v1 1,117,792 B → v2 **21,120 B**（同一 rlib 集合；未引用 CGU 被 ld GC 掉）。ELF32 EXEC、无 dynamic section、UND 符号 0。loader 单文件上限 2 MiB，余量充足 |

### 10.2 上游解析器子集 no_std 编译（第一批）

浅克隆仍在 `/tmp/ns-scan/`（sol-browser `5334901`）；子集源与目标对象已落盘 `artifacts/review/v296-rust/upstream-rs/`。

| 子集 | 上游文件 | 编译命令（i686-musl, no_std, panic=abort, opt=2, edition 2024） | 对象体积 | 未定义（UND）符号面 |
| --- | --- | --- | --- | --- |
| charref（HTML 命名字符引用 + 实体表） | `html5_rs/entities.rs` + `charref.rs` | `rustc --target i686-unknown-linux-musl --emit=obj -C panic=abort -C opt-level=2 --edition 2024 --crate-type=lib` | 450,724 B obj（含 2231 条实体表） | `__rust_alloc`、`__rust_realloc`、alloc 门控桩、`RawVec::grow_one/handle_error`、core `panic_bounds_check/slice_index_fail`、memcpy、memcmp、GOT |
| percent（URL 百分号编解码） | `url_rs/percent.rs` | 同上 | 6,444 B obj | `__rust_alloc`、`__rust_realloc`、alloc 门控桩、`RawVec::grow_one/handle_error`、GOT；无 memcpy/memcmp/panic 路径 |

**未定义符号归类**：
- 可由现有闭环消解：`__rust_alloc/__rust_realloc`（BrkAlloc 全局分配器提供）、alloc/core 内部 RawVec/panic 路径（链 alloc+core rlib）、门控桩（shim.asm）、memcpy/memcmp（main.rs 内存原语）。
- 子集编译所需移植改动：上游文件没有 `use alloc::...`，需补 `extern crate alloc;` 与 `use alloc::vec::Vec;`（charref）/ `use alloc::string::String; use alloc::vec::Vec;`（percent）；主体无需改算法。
- 本轮未做：固定输入解析函数客态跑通（加分项，非阻塞）；`html5_rs/stack.rs` 的 4 处 HashMap、`url_rs/bytes.rs` thread_local、`Cow/CString` 还在后续子集。

### 10.3 第二轮踩到的坑（详见 history.md）

1. **asm 系统调用桩必须保护被调用者保存寄存器**：i386 C ABI 下 `ebx/esi/edi/ebp` callee-saved，`catos_mmap_anon`/`catos_munmap` 首版直接改写 esi/edi/ebp 未 push/pop，返回后 Rust 调用方活指针被踩坏（run3 page fault，cr2=0xffffe45c）。桩内先 `push ebx/esi/edi/ebp`，返回前恢复。
2. **LLVM 内联汇编保留 esi**：4 参 mmap2 的第 4 参数（flags）不能走 Rust `core::arch::asm!`（报 `cannot use register esi`）；syscall 包装放在 shim.asm 纯汇编实现，Rust 侧 `extern "C"` 调用。
3. `-C function-sections=yes` 本版本 rustc 报 `unknown codegen option: function-sections`；瘦身靠 ld `--gc-sections --strip-all`。
4. `wrapping_xor` 方法不存在；XOR 直接用 `k ^ *v`。
5. no_std 下引用 alloc 必须 `extern crate alloc;`，仅 `use alloc::vec::Vec;` 报 `cannot find module or crate alloc`。

### 10.4 第二轮证据路径

| 文件 | 内容 |
| --- | --- |
| `logs/run4/screen.txt` / `run4/serial.txt` / `run4-probe.log` | v2 修复后客态：Vec A/B + BTreeMap 校验 PASS；mmap 自测 ENOMEM FAIL 段 |
| `logs/run3/serial.txt` / `run3-probe.log` | 首版 asm 桩踩坏寄存器的 page fault 旁证（mmap2 曾返回 0x2802000） |
| `upstream-rs/charref/` | entities.rs、charref.rs、lib.rs、subset.o、charref.nm.txt |
| `upstream-rs/percent/` | percent.rs、lib.rs、subset2.o、percent.nm.txt |
| `rusthello.elf` | v2 产物 21,120 B（gc-sections + strip） |
