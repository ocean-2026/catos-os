# 交接：v2.96 Clang 线（Northstar 浏览器编译目标）

## 当前状态

- 分支 `exp/clang-eval`（基于 15678ed7，commit 见交接回复）；工作树 `/home/user/wt/clang`；`/home/user/wt/integ` 全程只读，未 push main。
- 宿主 clang 14 + ld.lld 14 已解压到 `/home/user/toolchain/root`（无 root，debs 来自 ubuntu jammy llvm-toolchain-14）。
- 路线 A 已打通并客态实测通过：clang 交叉编译 C 与最小 C++ CE 探针，CE01 打包通过；QEMU 客态 8/8 断言 PASS，两探针均 exit(0)（串口 `[CE] exited pid=1 code=0`）。
- Northstar 源码在沙箱不可达（站点超时、GitHub 404）；fallback 用真实 C 模块 QuickJS 完成首个 clang 编译证据。
- 客态移植 clang 已降级为长期项：体积/内存/依赖全部越界（见报告 §5.4）。

## 证据路径（本机绝对路径）

- 报告：`/home/user/wt/clang/artifacts/review/v296-clang/clang-report.md`
- 构建证据：`/home/user/wt/clang/artifacts/review/v296-clang/build-evidence.txt`
- QuickJS host 对象：`/home/user/wt/clang/artifacts/review/v296-clang/quickjs-host.o`（1,413,976 B）
- QuickJS 未定义符号清单：`/home/user/wt/clang/artifacts/review/v296-clang/quickjs-undef.txt`（102 个）
- CE 探针（gitignored，可由脚本重建）：`/home/user/wt/clang/kernel_v25/extapp/bin/clangc.ce`、`clangcpp.ce`
- 探针磁盘：`/home/user/wt/clang/artifacts/review/v296-clang/probe_disk.img`
- 客态实测日志：`/home/user/wt/clang/artifacts/review/v296-clang/serial.log`（302,974 B）、`screen-clangc.txt`、`screen-clangcpp.txt`、`shot-clangc.ppm`、`shot-clangcpp.ppm`

## 复现步骤

```sh
export LD_LIBRARY_PATH=/home/user/toolchain/root/usr/lib/x86_64-linux-gnu:/home/user/toolchain/root/usr/lib/llvm-14/lib
export PATH=/home/user/toolchain/root/usr/bin:$PATH
cd /home/user/wt/clang
sh tools/clang-eval/collect_evidence.sh        # 重建探针 + QuickJS 对象，写 build-evidence.txt
python3 tools/clang-eval/make_probe_disk.py    # 探针 FAT32 镜像
python3 tools/clang-eval/run_qemu_probe.py     # QEMU 客态实测（自动租约）
```

## 阻塞点（按优先级）

1. **Northstar 源码不可达**：需在网络可达环境拉取官网给的源码地址；拿到后先跑其自带构建脚本，记录依赖与 flags。
2. **i386 交叉编译缺 musl/libc 头与实现**：仓库已有 `tools/links/build_musl.sh`（i386 静态 musl）先例；可复用其头文件与 `libc.a` 作为 clang `--sysroot` 输入。
3. **客态缺 libm / pthread / 编译器-rt**：CE API 表需补槽或在适配层补齐；`__udivti3` 等帮助例程需 compiler-rt 或自研。
4. **引擎体积越界**：QuickJS host 对象 1.41 MiB（64 位、未链 libc），CE 镜像 320 KiB / bss 256 KiB / 堆 2.75 MiB；阶段 1 若要在客态跑 JS 引擎，需要先扩内存预算或做极致裁剪。
5. **内核链路未验证换 clang**：PE `ld -m i386pe` + 汇编下划线约定 + multiboot 布局门禁；本次未改 `kernel_v25/build.sh`。

## 下一步建议

1. 网络可达后拉 Northstar 源码，判定其依赖（lexbor? QuickJS? 自研?），补一张真实依赖/体积表。
2. 用现有 musl i386 构建脚本产出 sysroot，试 clang `--target=i386-linux-musl --sysroot=<musl-i386>` 编译 QuickJS 单模块，记录链接缺口。
3. 阶段 1 最小闭环：先在宿主侧用 clang 编出可在 i386 musl 环境加载的静态对象/可执行，再谈客态移植。
4. 客态 clang 移植不排期，待客态 libc/线程/内存预算到位后重估。

## 集成风险

- 未修改 `kernel_v25/build.sh`、未改内核源文件列表；新增文件均在 `extapp/` 探针与 `tools/clang-eval/`、`artifacts/review/` 下。
- 探针 CE 不进入 `apps.list`，不影响既有 ISO 内嵌应用集与门禁。
