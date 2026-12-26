# 交接：v2.96/v2.97 Clang 线（Northstar 浏览器编译目标）

## 当前状态

- 分支 `exp/clang-eval`（基线 `15678ed7` v2.95.0；上一轮 `bf4c1134` 已合入 integ 构建 v2.97.0；本轮仅加新 commit，未 amend/rebase/force）；工作树 `/home/user/wt/clang`；`/home/user/wt/integ` 全程只读，未 push main。
- 宿主 clang 14 + ld.lld 14 已解压到 `/home/user/toolchain/root`（无 root，debs 来自 ubuntu jammy llvm-toolchain-14）。
- 路线 A 已打通并客态实测通过：clang 交叉编译 C 与最小 C++ CE 探针，QEMU 客态 8/8 断言 PASS，两探针 exit(0)。
- **v2.97 增量：Northstar 真实源码 Tier-0 模块 `datetime.c` 逐字编译并客态跑通**：i386 freestanding 对象 3192 B（0 未定义符号）→ CE 3732 B → QEMU 客态 `exit(0)`，10 项日期断言全过（报告 §8）。
- 另外两个采样模块：`download_name.c` 对象可编（3092 B，17 未定义符号，GLib 运行时阻塞）；`media_types.c` 预处理即阻塞（缺 `dom.h`/`audio/mp3.h`/`mse.h`）。
- 客态移植 clang 已降级为长期项：体积/内存/依赖全部越界（报告 §5.4）。

## 证据路径（本机绝对路径）

- 报告：`/home/user/wt/clang/artifacts/review/v296-clang/clang-report.md`
- 上一轮构建证据：`/home/user/wt/clang/artifacts/review/v296-clang/build-evidence.txt`
- Northstar 验收证据：`/home/user/wt/clang/artifacts/review/v296-clang/northstar-evidence.txt`
- `download_name.c` 未定义符号清单：`/home/user/wt/clang/artifacts/review/v296-clang/northstar-undef-dl_name.txt`（17 个）
- QuickJS host 对象：`/home/user/wt/clang/artifacts/review/v296-clang/quickjs-host.o`（1,413,976 B）；未定义符号 `quickjs-undef.txt`（102 个）
- CE 探针（gitignored，可由脚本重建）：`kernel_v25/extapp/bin/clangc.ce`、`clangcpp.ce`、`ns_dt.ce`
- 探针磁盘：`/home/user/wt/clang/artifacts/review/v296-clang/probe_disk.img`
- 客态实测日志：`serial.log`（clangc/clangcpp）、`serial-nsdt.log`（datetime）；`screen-clangc.txt`、`screen-clangcpp.txt`、`screen-ns_dt.txt`；PPM 帧随 .gitignore 不入库。

## 复现步骤

```sh
export LD_LIBRARY_PATH=/home/user/toolchain/root/usr/lib/x86_64-linux-gnu:/home/user/toolchain/root/usr/lib/llvm-14/lib
export PATH=/home/user/toolchain/root/usr/bin:$PATH
cd /home/user/wt/clang
sh tools/clang-eval/collect_evidence.sh        # 既有探针 + QuickJS 对象
sh tools/clang-eval/collect_ns_evidence.sh   # Northstar 三模块证据
python3 tools/clang-eval/make_probe_disk.py   # 探针 FAT32 镜像（含 ns_dt.ce）
python3 tools/clang-eval/run_qemu_probe.py   # 既有 clangc/clangcpp 客态实测
python3 tools/clang-eval/run_ns_dt_probe.py   # Northstar datetime 客态实测
```

## 阻塞点（按优先级）

1. **GLib 2.80 运行时**：`datetime.c` 只用到 `gboolean` 类型层；后续模块需要 `GString`、UTF-8 遍历/校验、`gunichar` 分类、ASCII 比较等全套实现，客态 CE API 表无对应槽位。
2. **内部头跨模块**：`dom.h`（lexbor 派生 DOM）、`audio/mp3.h`、`mse.h` 使媒体模块不能单独抽叶子；需先理清 Northstar 源文件依赖 DAG。
3. **i386 libc 头/实现**：用到 `string.h/stdlib.h/stdio.h/time.h` 的模块仍被宿主 amd64 头挡住（首错 `bits/libc-header-start.h`）；可复用 `tools/links/build_musl.sh` 产 i386 静态 musl 作 `--sysroot`（本轮未构建该 sysroot）。
4. **客态缺 libm / pthread / 编译器-rt**：CE API 表需补槽或在适配层补齐；`__udivti3` 等帮助例程需 compiler-rt 或自研。
5. **引擎体积越界**：QuickJS host 对象 1.41 MiB（64 位、未链 libc）；CE 镜像 320 KiB / bss 256 KiB / 堆 2.75 MiB。阶段 1 客态跑 JS 引擎需先扩内存预算或极致裁剪。
6. **内核链路未验证换 clang**：PE `ld -m i386pe` + 汇编下划线约定 + multiboot 布局门禁；本轮未改 `kernel_v25/build.sh`。

## 下一步建议

1. 在网络可达环境 pin Northstar 1.0.34=`a435316b`（本地 grafted 克隆为 `5902bb1` main），跑其自带 Meson 配置，补真实依赖/体积表与编译 flags。
2. 构建 i386 musl sysroot，试 clang `--target=i386-linux-musl --sysroot=<musl-i386>` 编译下一个无 GUI 依赖的纯 C 叶子模块，记录链接缺口。
3. 按依赖 DAG 继续抽叶子：优先只依赖 GLib 类型/纯 C 算法的模块；带 `dom.h`/媒体/网络/GLib 容器的模块后置。
4. 阶段 1 最小闭环：先在宿主侧用 clang 编出可在 i386 musl 环境加载的静态对象/可执行，再谈客态移植。
5. 客态 clang 移植不排期，待客态 libc/线程/内存预算到位后重估。

## 集成风险

- 未修改 `kernel_v25/build.sh`、未改内核源文件列表；新增文件均在 `extapp/` 探针与 `tools/clang-eval/`、`artifacts/review/` 下。
- 探针 CE 不进入 `apps.list`，不影响既有 ISO 内嵌应用集与门禁。
- 垫片（`glib-lite/`、`freestanding-stub/`）只含类型/原型，不含 GLib/libc 实现；未把垫片冒充上游逐字源码。
