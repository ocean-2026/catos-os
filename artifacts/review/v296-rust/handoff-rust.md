# Handoff — CatOS Rust 支持（exp/rust-target）

> 交接给下一轮：现状、怎么复现、产物在哪、下一步做什么。细节与差距矩阵见 `rust-report.md`。

## 1. 分支与位置

- Worktree：`/home/user/wt/rust`，分支 `exp/rust-target`，第二轮基线 `01bf7ac4`（已合入 integ v2.97.0）；上一轮基线 `15678ed7`。
- 主工作树 `/home/user/wt/integ` 由父代理独占，**不要写**；本分支所有改动只在 wt/rust。
- 本轮只叠加新 commit，**禁止 amend/rebase/force，未 push main**。

## 2. 工具链（本机已装，持久化在 /home/user）

```sh
export RUSTUP_HOME=/home/user/.rustup CARGO_HOME=/home/user/.cargo PATH=/home/user/.cargo/bin:$PATH
rustc 1.101.0 (stable)
rustup target list | grep i686   # i686-unknown-linux-musl 已 add
```

- 宿主：gcc 11.4 / GNU ld 2.38 / as 2.38；无 32 位 host crt，freestanding 链接走自定义脚本。
- QEMU：`export PATH=/home/user/bin:$PATH`；租约 `sh /home/user/wt/integ/tools/qemu_lease.sh acquire v296-rust 5`，用完 `release v296-rust`。

## 3. 一键复现

```sh
cd /home/user/wt/rust
sh rust-target/build.sh                                  # 出 artifacts/review/v296-rust/rusthello.elf

cd /home/user/wt/integ && sh tools/qemu_lease.sh acquire v296-rust 5
cd /home/user/wt/rust && export PATH=/home/user/bin:$PATH
python3 artifacts/review/v296-rust/rust_elf_probe.py \
    --elf artifacts/review/v296-rust/rusthello.elf \
    --out  artifacts/review/v296-rust/logs/run2
cd /home/user/wt/integ && sh tools/qemu_lease.sh release v296-rust
```

期望屏幕：`RUST_CATOS_BOOT core=ok RUST_CATOS_HEAP_OK len=20 sum=0xdf0 RUST_CATOS_BYTES 3 a 11 18 1f 26 2d 34 RUST_CATOS_DONE [task 1 'rusthello' exit(0)]`。

## 4. 已完成（证据在 `artifacts/review/v296-rust/logs/`）

- 第一轮：最小 no_std + core + alloc 闭环，bump 分配器，校验和 0xdf0 客态回显 exit(0)。
- 第二轮（v2，基线 01bf7ac4）：
  - **R-1 brk 可增长分配器 PASS**：`BrkAlloc` 自由链表 + brk(45) bump + realloc 新拷旧放；客态 Vec A 32B sum=0xDF0、Vec B 256B sum=0x7F80 校验一致。
  - **R-2 BTreeMap 容器 PASS**：16 对折叠 sum=0x150、get(7)=0x16，客态一致。
  - **瘦身 PASS**：`--gc-sections --strip-all`，ELF 1,117,792 B → 21,120 B，UND 0。
  - **上游两个子集编成 i686 对象**：`html5_rs/charref.rs`+`entities.rs`、`url_rs/percent.rs`，UND 清单在 `upstream-rs/`。
- ELF32 i386 静态 EXEC 挂已有 Linux-ABI ELF 加载器（`kernel_v25/src/task.c` `spawn_load_elf`），**内核零改动**。
- 上游调研：Northstar 纯 C；Rust 解析器在 Nordstjernen sol-browser（20 .rs）与 Southstar（1933 .rs）。差距矩阵见 report §6.3 / §7。

## 4b. 第二轮未完全收口 / 阻塞

- **R-1b mmap2 匿名映射 PARTIAL**：run3 内核返回基址 0x2802000；run4 返回 -12(ENOMEM)。属内核侧 vma 描述符/帧容量问题，需在 integ 回归复核；brk 通路不受影响。
- **R-6 自建 target BLOCKED**：stable 1.101.0 拒绝 `-Z build-std`（nightly-only），本机无 nightly。`i686-catos-none.json` 占位就绪；需 nightly rustc 或 self-built rustc 才能从 rust-src 构 core/alloc。
- **R-4 thread_local**：样例不引入；上游 `url_rs/bytes.rs` 的缓存待移植该文件时改普通 static。
- 未做：HashMap→hashbrown 替换（stack.rs 4 处）、Cow/CString→alloc、C ABI 桥接（12 个 `ns_rs_*`）、固定输入解析函数客态跑通。

## 5. 代码与产物

```
rust-target/
  catos.ld            # 链接脚本 0x08048000
  i686-catos-none.json# 未来自建 target 占位（未启用）
  build.sh            # 两阶段：rustc --emit=obj → as 桩 → ld + rlibs
  src/main.rs         # v2 样例：BrkAlloc 自由链表分配器 + BTreeMap + mmap 自测 + 内存原语 shim + panic 处理器
  src/shim.asm        # strlen / personality / unwind / alloc 门控桩 / catos_mmap_anon / catos_munmap（含被调用者寄存器保护）
artifacts/review/v296-rust/
  rust-report.md      # 主报告（含 §10 第二轮实测表与上游子集 UND 归类）
  handoff-rust.md     # 本文件
  rusthello.elf       # v2 产物 21,120 B（gc-sections + strip；v1 为 1,117,792 B）
  upstream-rs/        # 上游子集源 + i686 obj + nm 符号表（charref/、percent/）
  rust_elf_probe.py   # 客态探针（期望 v2 标记：VEC_A/B、MAP、MMAP、DONE）
  logs/               # run1/run2/run3/run4 串口 + 屏幕文本 + 探针日志
```

## 6. 已知坑（再动手前先读）

1. **stable rustc 对 musl 目标会塞 self-contained crt1.o/crti.o/…**，引用 `main`/`__libc_start_main`；不能让 rustc 做最终链接，必须 `--emit=obj` 后手工 ld（build.sh 已是这么做的）。
2. **预编译 alloc rlib 按 std 工作区编译**，缺 `__rust_no_alloc_shim_is_unstable_v2`、`__rust_alloc_error_handler`、`_Unwind_Resume`、`rust_eh_personality`、`strlen`；桩在 `shim.asm`。切 nightly/自建工具链后这些桩要被正式实现替换。
3. **stable 无 `#[alloc_error_handler]`**；OOM 现在走 panic → exit(1)，`shim.asm` 里的 alloc_error 桩是 `ud2`。
4. **ELF 体积**：v2 已用 ld `--gc-sections --strip-all` 压到 21,120 B；`-C function-sections` 在本版本 stable rustc 上不可用，裁剪只靠链接器侧。
5. **asm syscall 桩必须保护 ebx/esi/edi/ebp**（被调用者保存寄存器），push/pop 齐全；mmap2 的第 4 参数走 esi 不能用 Rust 内联汇编（LLVM 保留 esi），包装放 shim.asm。
6. 闭环样例的 `memcpy/memmove/...` 用字节循环实现，不要改成 `ptr::copy_nonoverlapping` 不然可能递归成 memcpy intrinsic。
7. 客态 ISO 只读引用 `/home/user/wt/integ/kernel_v25/catos.iso`；探针复用 integ 的 `tests/linux_elf_probe.py` 的 `prep_disk` 与 `qemu_driver`，不复制进本分支。

## 7. 下一步（优先级，详见 report §8.2 / §10.1）

1. 复核内核 mmap 匿名映射 ENOMEM：integ 回归看 `vma_lx_mmap_anon` 描述符/帧容量；Rust 侧 mmap 通路桩已就位，内核放行后即可跑写图案→回读→munmap 自测。
2. 扩上游子集：`html5_rs/tags.rs`/`stack.rs`（处理 4 处 std HashMap → BTreeMap/hashbrown）、`url_rs/bytes.rs`（去 thread_local）、`host.rs`/`tables.rs`；每出一个子集先编 i686 obj 列 UND。
3. R-3 续：Cow/String/CString → alloc；评估 FFI 改 `(ptr,len)` 替代 CString。
4. R-5：在 CatOS 侧实现 12 个 `ns_rs_*` 对应的 sink/分配回调，先 CE 静态库形态验一次固定输入片段。
5. R-6：等 nightly 工具链到位后 build-std 构 core/alloc，定稿 `i686-catos-none`；stable 上不重复尝试。
6. std/cargo/线程：等 no_std 解析链路站稳再排期。

## 8. 未做（不要对外说成已支持）

- std、cargo 工作区、线程/同步、完整 libc shim、自建 Rust 目标、CE 打包形态、JS 引擎移植。
- Northstar 本体无 Rust；不要在文档里写「Northstar Rust 解析器已移植/可运行」。
