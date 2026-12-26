# Handoff — CatOS Rust 支持（exp/rust-target）

> 交接给下一轮：现状、怎么复现、产物在哪、下一步做什么。细节与差距矩阵见 `rust-report.md`。

## 1. 分支与位置

- Worktree：`/home/user/wt/rust`，分支 `exp/rust-target`，基线 `origin/main` `15678ed7`。
- 主工作树 `/home/user/wt/integ` 由父代理独占，**不要写**；本分支所有改动只在 wt/rust。
- 本次只 commit 到本地分支，**未 push main**。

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

- 最小 no_std + core + alloc 闭环：bump 分配器、Vec 填充、校验和 0xdf0 客态回显，exit(0)。
- ELF32 i386 静态 EXEC，挂已有 Linux-ABI ELF 加载器（`kernel_v25/src/task.c` `spawn_load_elf`），**内核零改动**。
- 上游调研：Northstar 纯 C；Rust 解析器在 Nordstjernen sol-browser（20 .rs，html5_rs/url_rs/parsers_rs C ABI 边界 12 个 `ns_rs_*` 导出）与 Southstar（1933 .rs）。差距矩阵见 report §6.3 / §7。

## 5. 代码与产物

```
rust-target/
  catos.ld            # 链接脚本 0x08048000
  i686-catos-none.json# 未来自建 target 占位（未启用）
  build.sh            # 两阶段：rustc --emit=obj → as 桩 → ld + rlibs
  src/main.rs         # 样例 + bump 分配器 + 内存原语 shim + panic 处理器
  src/shim.asm        # strlen / personality / unwind / alloc 门控符号桩
artifacts/review/v296-rust/
  rust-report.md      # 主报告（结论/证据/缺口/下一步）
  handoff-rust.md     # 本文件
  rusthello.elf       # 闭环产物 1,117,792 B
  rust_elf_probe.py   # 客态探针
  logs/               # run1/run2 串口 + 屏幕文本 + 探针日志
```

## 6. 已知坑（再动手前先读）

1. **stable rustc 对 musl 目标会塞 self-contained crt1.o/crti.o/…**，引用 `main`/`__libc_start_main`；不能让 rustc 做最终链接，必须 `--emit=obj` 后手工 ld（build.sh 已是这么做的）。
2. **预编译 alloc rlib 按 std 工作区编译**，缺 `__rust_no_alloc_shim_is_unstable_v2`、`__rust_alloc_error_handler`、`_Unwind_Resume`、`rust_eh_personality`、`strlen`；桩在 `shim.asm`。切 nightly/自建工具链后这些桩要被正式实现替换。
3. **stable 无 `#[alloc_error_handler]`**；OOM 现在走 panic → exit(1)，`shim.asm` 里的 alloc_error 桩是 `ud2`。
4. **ELF 体积** 1.12 MiB（整 CGU 拉入）；loader 单文件上限 2 MiB，上量前需 `--gc-sections` 瘦身或走 CE 静态库形态。
5. 闭环样例的 `memcpy/memmove/...` 用字节循环实现，不要改成 `ptr::copy_nonoverlapping` 不然可能递归成 memcpy intrinsic。
6. 客态 ISO 只读引用 `/home/user/wt/integ/kernel_v25/catos.iso`；探针复用 integ 的 `tests/linux_elf_probe.py` 的 `prep_disk` 与 `qemu_driver`，不复制进本分支。

## 7. 下一步（优先级，详见 report §8.2）

1. **R-1 分配器接 brk(45)/mmap2(192)**：静态 bump → 任务堆 arena，支持 realloc 移动；回归闭环样例 + Vec 长到 1 KiB 用例。
2. 拉 sol-browser `html5_rs` 最小子集（`tags.rs`+`charref.rs`，无 HashMap）编成静态对象，接 CatOS sink 回调，客态解析固定 HTML 片段并回吐节点计数。
3. R-2/R-3：HashMap→hashbrown/BTreeMap；Cow/String/CString→alloc；去 url_rs 的 thread_local。
4. 评估 `i686-catos-none` 自建 core/alloc（rust-src + nightly），定稿 target JSON。
5. std/cargo/线程：等 no_std 解析链路站稳再排期。

## 8. 未做（不要对外说成已支持）

- std、cargo 工作区、线程/同步、完整 libc shim、自建 Rust 目标、CE 打包形态、JS 引擎移植。
- Northstar 本体无 Rust；不要在文档里写「Northstar Rust 解析器已移植/可运行」。
