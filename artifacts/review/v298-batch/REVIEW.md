# v298-batch 独立只读审查报告（REVIEW）

- 审查工作树：`/home/user/wt/integration`
- 分支：`feat/v298-batch`；HEAD `2c31346e2b7f3f543776299d954fae4727ed0917`；基线 main `620e469d`
- 审查范围：`git diff 620e469d..HEAD`（三条线合集：links-http2 内核语义 / license 落地 / efficiency 工具链）
- 审查方式：**只读**。未编辑源码/脚本/文档，未跑 QEMU 门禁，未 commit、未合并、未 push。
- 审查时间：2026-12-27 17:11 (UTC+8)
- 审查人：独立审查子代理（父代理验收前专查）

## 总判：**MERGE-READY**

- blocker：**0**
- major：**0**
- minor：**3**（M1–M3，均为文档口径/健壮性补强，不阻断合并）
- nit：**4**（N1–N4，陈旧注释/行号漂移/记录时间差）

三条线在 ABI、槽位、MAX、栈、freestanding、GPL 红线逐项有 diff 证据支撑，未发现违反；内核 EOF/别名/就绪语义与脚本调度私有化经逐行核对成立；验收证据（21/21、install-boot GREEN、三载荷 sha、ISO blob MATCH、parfix 归属）与磁盘实物一致。遗留 minor/nit 均可在合 main 前或后续批次补文档。

---

## 1. 红线核对表（任一违反即 blocker）

| # | 红线项 | 结论 | 证据（diff 内逐项核对，非推断） |
|---|---|---|---|
| R1 | CE ABI append-only，未改 `include/ce_abi.h` | **PASS** | `git diff 620e469d..HEAD -- kernel_v25/include/ce_abi.h` 输出 0 行；唯一改动的头文件 `net.h` 仅新增内部访问器声明 `net_tcp_eof()`（net.h:87），非 CE ABI 面。 |
| R2 | 未增删 syscall 槽位 / 既有 dispatch case | **PASS** | task.c diff 中新增的 `case 3/4/5/…` 全部位于 `#if CATOS_RX_TRACE` 入口打点 switch（task.c:2147-2153），未新增/删除任何业务 syscall 分派 case；dispatch 表无槽位增删。 |
| R3 | 未动既有 ABI 语义 | **PASS** | `net_tcp_recv` / `net_tcp_recv_nb` / TLS `reader_fill` 返回值与内部路径未改；EOF=0 仅在 syscall 层 `lx_recvfrom` 映射（task.c:1943），底层网络栈语义保持原样。 |
| R4 | 未抬升既有 MAX 上限 | **PASS** | diff 中无任何 `MAX_*` / 槽位数 / 缓冲容量常量改动；`LX_FD_SLOTS`、`LX_PIPE_CAP`、`MAX_TASKS` 等保持基线值。 |
| R5 | 内核栈 8KiB（task0 32KiB） | **PASS** | task.c:172 `task_kstacks[...][8192]`、task.c:255 `task0_kstack_buf[32768]`、task.c:4820 `THREAD_KSTACK_SZ 8192u` 均不在 diff 改动行内；栈尺寸未变。 |
| R6 | freestanding：无 libc / 递归 / 浮点 / SSE / x87 | **PASS** | 新增行扫描无 `memcpy/memset/strcpy/strlen/malloc/free/printf/float/double/asm/__m/xmm/movss/fld`；新增函数（`lx_slot_ready`、`lx_rx_trace_fd/args`、`net_tcp_eof` 访问器）均为迭代/单行，无递归调用环。 |
| R7 | 未引入 GPL 源码 | **PASS** | 本批新增源码仅：tiny-aes 头注释（PD/Unlicense）、`tls_p384.c` 头注释更正；无任何 GPL `.c/.h` 文本拷贝；Links 仍为预编译独立二进制（见 §3），未把源码编入内核。 |
| R8 | 无静态大数组越界 / 新增失控静态数组 | **PASS** | diff 中无新增 `static/const ...[N]` 全局数组；既有 `tcp.rcv_buf` 等缓冲结构未扩容。 |

红线总结：**8/8 PASS，无 blocker。**

---

## 2. A. http2 内核语义正确性（重点线）

### 2.1 EOF 判定（`net_tcp_eof`）

| 核对点 | 结论 | 证据 |
|---|---|---|
| EOF 仅以 `TCP_FIN_WAIT` 判 | **PASS** | netstack.c:379 `int net_tcp_eof(void) { return tcp.state == TCP_FIN_WAIT; }`。 |
| 未连接 CLOSED 不误判 EOF | **PASS** | 初始/复位态 `TCP_CLOSED=0`（netstack.c:231）；connect 前 active=0、state=CLOSED，`eof()` 为 false。 |
| RST（CLOSED+err）不误判 EOF | **PASS** | RST 分支 netstack.c:443-447：`tcp.err=-1; state=TCP_CLOSED; active=0`；state 非 FIN_WAIT，`eof()` 为 false，负错误不被吞。 |
| FIN / 半关闭路径置态正确 | **PASS** | FIN 分支 netstack.c:493-497：ACK FIN 后 `tcp.state=TCP_FIN_WAIT; tcp.active=0`。 |
| 缓冲排空优先于 EOF | **PASS** | `net_tcp_recv`（netstack.c:332-360）先排空 `rcv_buf`，有字节即返 n>0；排空后 `!active && n==0` 才返 -1；`lx_recvfrom` 在此刻映射 0。先交付残留字节、再报 EOF，顺序正确。 |

### 2.2 槽位就绪（`lx_slot_ready`）

| 核对点 | 结论 | 证据 |
|---|---|---|
| socket 可读 = 缓冲有字节或 EOF | **PASS** | task.c:2100 `*rd = net_tcp_rxlen() > 0 || net_tcp_eof();` |
| socket 可写 = active | **PASS** | task.c:2101 `*wr = net_tcp_active();` |
| 管道读端按自身缓冲判就绪 | **PASS** | task.c:2102-2104 `lx_pipe==1`：`*rd = (plen-poff)>0`。 |
| 管道写端按剩余空间判就绪 | **PASS** | task.c:2105-2107 `lx_pipe==2`：`*wr = plen < LX_PIPE_CAP`。 |
| 未用槽 / 普通文件槽不报告就绪、清陈旧位 | **PASS** | task.c:2092-2093 未用槽直接 `*rd=*wr=0`；文件槽 `lx_sock==0 && lx_pipe==0` 落到末尾不置位。poll/select 回写时把未置位的 bit 清出用户 fdset（task.c:2563、2591-2601）。 |

### 2.3 `lx_recvfrom` EOF 映射与错误保留

| 核对点 | 结论 | 证据 |
|---|---|---|
| 排空后 EOF 映射 Linux 0 | **PASS** | task.c:1939-1943：`n=net_tcp_recv(...)`；`if (n<0 && net_tcp_eof()) return 0;` |
| RST / 错误保留负 errno，不吞错 | **PASS** | RST 态 state=CLOSED，`eof()` false，`return n`（-1）原样上抛；未加 `||` 掩盖其它负返回。 |
| 缓冲未排空不提前报 EOF | **PASS** | 见 2.1：n>0 时先 `copy_to_user` 并返回 n，不走 EOF 分支。 |

### 2.4 socket alias 末引用才 reset；管道引用计数未破坏

| 核对点 | 结论 | 证据 |
|---|---|---|
| 别名存在时不 reset 单例上下文 | **PASS** | task.c:2050-2054：扫 `j!=s && lx_used[j] && lx_sock[j]`，有其它别名则 `other=1`，仅 `!other` 才 `net_tcp_reset()`。 |
| 遍历判据正确（used+sock） | **PASS** | 与 `lx_copy_slot` 拷贝的 `lx_sock` 标志一致（task.c:2077）；dup/dup2/dup3 别名均带该标志。 |
| 管道 peer 引用计数逻辑未被破坏 | **PASS** | task.c:2056-2062 管道分支按 `pidx` 扫其它引用、无引用才清 `pused/plen/poff`，与基线逻辑逐行一致；未改动。 |
| close 顺序（先原槽/先后者） | **PASS（推演）** | 先关原槽：别名仍在 → 不 reset；再关别名：无其它 → reset。反之亦然，两种顺序均不漏 reset、不误清。 |

### 2.5 poll(168) / select(142/82) 入口泵入 RX 与节流

| 核对点 | 结论 | 证据 |
|---|---|---|
| 入口先泵 NIC RX | **PASS** | poll：task.c:2549-2550 `if (net_up()) net_poll();`；select：task.c:2580-2581 同。 |
| ≤4 帧节流未改 | **PASS** | `net_poll()` 实现 net.c:688 `for (burst=0; n>0 && burst<4; ...)`，4 帧上限保留；本批未触碰 net.c。 |
| select fdset 未就绪位确实清掉 | **PASS** | task.c:2596-2601：未就绪则 `w &= ~bit` 并 `copy_to_user` 回写；poll 未就绪槽 `rev=0` 回写。 |
| 陈旧空自管道影子位不再屏蔽 | **PASS** | 旧代码只遍历 socket 槽、不清管道/未用槽位；新代码逐槽 `lx_slot_ready` 后清位，FINDINGS 记录的 fd3 影子位问题在分派层消除。 |

### 2.6 `CATOS_RX_TRACE` 条件编译

| 核对点 | 结论 | 证据 |
|---|---|---|
| 默认 0（release 编译裁剪） | **PASS** | task.c:62-65、netstack.c:16-19 均 `#ifndef CATOS_RX_TRACE / #define 0 / #endif`；`serial_log.h` 包含也在 `#if` 内（netstack.c:17-19）。 |
| build.sh 映射正确 | **PASS** | build.sh:102-109：`RX_TRACE=1` → `-DCATOS_RX_TRACE=1`；默认不设。 |
| 无遗留无条件串口打印 | **PASS** | 新增 `ser_write/ser_hex` 行全部位于 `#if CATOS_RX_TRACE … #endif`；两文件 `#if`/`#endif` 配平：task.c 62/62、netstack.c 6/6。既有基线打印不在本批 diff 内。 |
| 打点不改控制流/返回值 | **PASS** | 面包屑均为只读 COM1 记录；分派返回路径未被打点分支改动。 |

### 2.7 探针 `links_http_probe.py`

| 核对点 | 结论 | 证据 |
|---|---|---|
| 期望改为 3 个 body token | **PASS** | links_http_probe.py:50 `EXPECT_DEFAULT="LINKS_HTTP_OK 12345,TableRow123,https://example.com/next-page"`。 |
| 注释说明上游 dump 隐藏 `<title>` | **PASS** | links_http_probe.py:46-49：引 html.c:1315-1319 / 667/763 INVISIBLE 过滤口径。 |
| PAGE title 未改 | **PASS** | links_http_probe.py:35 `<title>CATOS_LINKS_HTTP_TITLE</title>` 原样保留。 |
| 未重编译 elf | **PASS** | diff 无 `.elf`/链接产物；probe 仅 Python 文本与注释改动。 |

### 2.8 边界推演

| 边界 | 结论 | 证据 |
|---|---|---|
| fd 越界 | **PASS** | `lx_fd_slot`（task.c:1843-1846）越界返 -1，poll/select/recvfrom 均判 `s<0` 置未就绪 / EBADF。 |
| 多 fd 并存 | **PASS** | 就绪判定逐槽独立；socket 槽读全局单例状态，管道槽读各自缓冲，互不串位。 |
| EOF 后二次 read | **PASS** | state 保持 FIN_WAIT、active=0，再次 `net_tcp_recv` 返 -1 → 映射 0；重复 read 持续返 0，符合 Linux EOF 重复语义。 |
| 别名 close 顺序 | **PASS** | 见 2.4。 |
| 空自管道影子位 | **PASS** | 见 2.5。 |

---

## 3. C. 许可清单一致性

### 3.1 三处 9 类口径对齐

README 表 9 行 / `legal/NOTICE` §1–9 / `artifacts/review/v298-license/REPORT.md` §2 行 1–9 逐项对齐（路径、许可、是否编入镜像）：

| # | 组件 | 许可 | 编入 | 三处一致 |
|---|---|---|---|---|
| 1 | GNU GRUB / Super Grub2 Disk 2.06s4 | GPLv3+ | 否（独立引导程序） | PASS |
| 2 | Links 2.30（源码不入库；`links-musl.elf` 嵌入 fallback，另两 elf 仅探针） | GPLv2 | 部分：仅 musl.elf 嵌入 | PASS |
| 3 | uECC（Kenneth MacKay 2014/2015） | BSD 2-Clause | 是 | PASS |
| 4 | tiny-AES-c（kokke/tiny-AES-c） | PD / Unlicense | 是 | PASS |
| 5 | TweetNaCl（crypto.c:377 起段） | public domain | 是 | PASS |
| 6 | stb_image（Sean Barrett 2017） | PD / MIT 双选 | 否（未定义 IMPLEMENTATION） | PASS |
| 7 | GNU Unifont 子集（font_hz.inc） | GPLv2+ 字体例外 / OFL 1.1 双选 | 是 | PASS |
| 8 | IBM VGA / CP437 位图（font_ascii.inc） | 事实 PD；生成器脚本 SPDX GPL-2.0，仅抽位图行 | 是 | PASS |
| 9 | DejaVu / Liberation Sans 子集 TTF | Bitstream Vera 式 / SIL OFL 1.1 | 否（ttf.c 未接 build.sh） | PASS |

- 源码不编入 vs 二进制嵌入不矛盾：README 行 2、NOTICE §2、REPORT §3.2 均说明 Links 源码不经 `build.sh` 清单编译，唯一随镜像分发的是预编译 `links-musl.elf`（gen_builtin.py:100 OPTIONAL）。
- 构建清单核实：build.sh:297 含 `src/third_party/tiny-aes/aes.c`、`src/third_party/uecc/uECC.c`；0 处 links、0 处 stb（与 REPORT §3.1 一致）。

### 3.2 原许可头保留 / 未重授权

| 组件 | 结论 | 证据 |
|---|---|---|
| uECC BSD 头保留 | **PASS** | uECC.c:1 `/* Copyright 2014, Kenneth MacKay. Licensed under the BSD 2-clause license. */`。 |
| TweetNaCl PD 出处段首注释保留 | **PASS** | crypto.c:377-379 段首注释 `public domain original: tweetnacl.cr.yp.to 20140427`。 |
| stb 许可文件留存 | **PASS** | `third_party/stb/` 含 `stb_image.h`、`LICENSE-stb.txt`、`SOURCE.md`。 |
| tiny-aes 头声明与上游核对记录一致 | **PASS** | `third_party/tiny-aes/LICENSE` 记上游 URL、README 原话 "All material in this repository is in the public domain."、核对日期 2026-12-27、Unlicense 全文；aes.c/aes.h 头注释口径一致，未编造版权人。 |
| p384.c 改 Apache-2.0 自研 | **PASS（有证据）** | tls_p384.c 无第三方版权串、无 adapted/derived/based-on 标记；函数/类型名（`bw/bmul24/rem_mod/af_add/jdbl/jadd_mixed/j_mul`）与 uECC 导出名（`uECC_*`）`comm` 交集为空（零重叠）；与 REPORT §4 逐段核对结论一致。 |

### 3.3 Links GPLv2 NOTICE / SOURCE-OFFER 要素

`legal/LINKS-GPLv2-NOTICE.txt`、`legal/LINKS-SOURCE-OFFER.txt` 要素齐全：

| 要素 | 结论 | 证据 |
|---|---|---|
| 上游 URL | **PASS** | `https://links.twibright.com/download/links-2.30.tar.bz2`（NOTICE:11、OFFER:14）。 |
| tarball sha256 | **PASS** | `c4631c6b5a11527cdc3cb7872fc23b7f2b25c2b021d596be410dadb40315f166`，6,569,493 B；与 `tools/links/SHA256SUMS` 一致。 |
| 可复现构建步骤 | **PASS** | fetch.sh 校验解压 → build_musl.sh 钉 esmil/musl commit `194f9cf9…27ae4e` → `LINKS_MODE=musl sh build_links.sh`（裁英文 UI、纯文本无 SSL/zlib/图形后端、静态 strip）。 |
| 三年书面要约 | **PASS** | OFFER:48-56：issue 附二进制 sha，三年（或持续分发期内）提供对应源码与构建材料。 |
| 嵌入二进制指纹 | **PASS（磁盘核对）** | `links-musl.elf` 812,188 B，sha256 `491d7b5b32845ce…ff1da8`；磁盘实物 size/前缀哈希与 NOTICE 一致。 |
| 无编造版权人 / URL | **PASS** | 作者列上游 AUTHORS 四人（Patocka/Kulhavy/Kulhavy/Pergel）；仓址 `github.com/ocean-2026/catos-os` 与 `git remote -v` origin 一致。 |

---

## 4. D. 工具脚本口径与生成物隔离

### 4.1 `tools/fast_check.sh`（新文件）

| 核对点 | 结论 | 证据 |
|---|---|---|
| conformance 判决：FAIL=0 且 PASS=总数 | **PASS** | fast_check.sh:67-72：`fail!=0 \|\| pass!=total` 记 RED；解析 `results.md` 用例总数/PASS/FAIL。results.md 现 439/439/0，格式与正则匹配。 |
| bootstrap：CC2==CC3（rc 透传） | **PASS** | fast_check.sh:77-79 调 `verify_bootstrap.sh --host --out`，`brc` 直传 `record`；脚本 rc=0 固定点、1 不一致、2 环境错。 |
| Tier-0：期望内部 rc=91 | **PASS** | fast_check.sh:84-90 调 `run_tier0.sh`；该脚本 :61-64 内部 `RC!=91` 即 `exit 1`，脚本 rc 可代表判决。 |
| 编译警告基线比对 | **PASS** | fast_check.sh:104-126：警告签名剥路径前缀排序，`comm -13` 取当前有/基线无的新增项；基线文件 47 条有效签名（剔注释/空行后）。 |
| 任一 RED 退出非 0 | **PASS** | fast_check.sh:134-137：`FAILS>0` → `exit 1`；全绿 `exit 0`。 |
| 不读 ISO/disk、不起 QEMU | **PASS** | 四步仅：python3 conformance runner、`verify_bootstrap --host`、tier0 宿主 CE 模拟器、`build.sh kernel`；无 QEMU/ISO 挂载调用。 |

### 4.2 `tools/gate_all.sh`（并行调度私有化修复）

| 核对点 | 结论 | 证据 |
|---|---|---|
| 五个函数变量确为私有 | **PASS** | `record`：`rec_name/rec_rc`；`run`：`run_name/run_secs`；`run_async`：`async_name/async_secs/async_rcfile`；`drain`：`dr_jname/dr_jrc/dr_jrcv`；`gate_simple`：`gs_name/gs_secs`。无私有名回写全局 `name/rc/secs/rcfile`。 |
| `FAILS/RUNNING/JOBS/OUT/CONC` 仍全局 | **PASS** | FAILS 全局累加器；RUNNING 全局计数；JOBS 全局作业登记文件；OUT/CONC 全局。 |
| 白名单未扩大 | **PASS** | `parallel_ok`：`link\|locktest\|kinds\|dedup\|drag` 返 0，其余返 1；与 REPORT §4 并行审计表一致。 |
| 资源不足回退串行 | **PASS** | gate_all.sh:160-166：`nproc<2` 或可用内存 `<640 MiB` → `CONC=1`。 |
| 默认 PARALLEL=1 串行 | **PASS** | gate_all.sh:59 `PARALLEL=${PARALLEL:-1}`；CONC=PARALLEL，默认全串行，历史口径不变。 |
| 首行 SHA 盖章 / SUMMARY / logcheck / finalize 口径未改 | **PASS** | diff hunk 仅覆盖头注释、PARALLEL 变量、record/run/run_async/drain/gate_simple 与各 gate 调用行；sha.txt 盖章（`stamp`）、SUMMARY.txt 判决、`gate_logcheck` 内容校验、`--finalize` 点名核对段无改动 hunk。 |
| 有状态门先 drain | **PASS** | pixel 前 drain（gate_all.sh:283）；stack-* 前 drain（:319）；收尾 drain（:340）；后台门不与有状态门交错。 |

### 4.3 生成物隔离

| 核对点 | 结论 | 证据 |
|---|---|---|
| diff 无新增生成物 | **PASS** | `git diff 620e469d..HEAD --name-only` 无 `.iso/.bin/.pe/.elf/.wav/.ce`；`extapp/bin` 既有 `.ce/.elf/.o32/.so` 为基线状态，未入本批 diff。 |
| 快验证据目录 gitignored | **PASS** | `artifacts/review/v298-efficiency/.gitignore` 屏蔽 `fast_check/`；基线警告文件为有意入库的比对基准。 |
| 未触 extapp 构建清单 / 嵌入脚本 | **PASS** | diff 无 `extapp/`、`gen_builtin.py`、`apps.list`、`pkg.list` 改动。 |

---

## 5. E. 验收证据与报告事实一致性

| 报告口径 | 磁盘证据 | 结论 |
|---|---|---|
| 21/21 GREEN | `artifacts/gate/v298-batch/final/SUMMARY.txt`：`logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN` | **一致 PASS** |
| install-boot GREEN | `final/install-boot/install-boot.log`：stepA/B/C 三趟 PASS，`RESULT = GREEN`、`install-boot = GREEN` | **一致 PASS**（SUMMARY 内 `install-boot = NOT_RUN` 为 finalize 快照，install-boot 系单独补跑，ROUND2 §3 已注明以日志为准） |
| kernel.bin sha `f00f974c…1e3d3a9` | 磁盘 `kernel_v25/build/kernel.bin` 3,249,468 B，sha256 前缀 `f00f974c7909c5185b5e` | **一致 PASS** |
| kernel.pe sha `3fce6fad…60ff3` | 磁盘 `kernel.pe` 前缀 `3fce6fadddebf35cd3d6` | **一致 PASS** |
| catos.iso sha `6309c79b…0b13` | 磁盘 `catos.iso` 前缀 `6309c79b982b9bcd61a6` | **一致 PASS** |
| ISO blob MATCH | `evidence-1st-parallel/sha.txt`：`ISO_BLOB_SHA256=f00f974c…`、`OFFSET=10725376 SIZE=3249468`、`RESULT=MATCH` | **一致 PASS** |
| parfix 归属正确 | `parfix/`：locktest/drag/dedup/kinds 四日志首行 SHA 同为 `f00f974c…`；`.rc-locktest/.rc-drag/.rc-dedup=0`；kinds 走串行分支无 rc 文件（设计如此）；stdout 四条 GREEN 无串门 | **一致 PASS** |
| fast_check 复跑 4/4 GREEN | `artifacts/review/v298-efficiency/fast_check/20261227-170205/`（ROUND2 §5）；conformance 439/439、bootstrap 固定点、tier0 rc=91、0 新增警告 | **一致 PASS** |

---

## 6. 发现清单（分级）

### Blocker（0）
无。

### Major（0）
无。

### Minor（3）

- **M1 — LICENSE 适用范围说明附录缺第 9 类非 Apache 组件。**
  位置：`LICENSE:214-221`。附录仅列 8 类（GRUB/Links/uECC/tiny-AES-c/TweetNaCl/stb/Unifont/IBM VGA），未列 DejaVu / Liberation Sans 子集 TTF（NOTICE §9、README 末行、REPORT §2 行 9 已覆盖，许可为 Bitstream Vera 式 / SIL OFL 1.1）。建议对外发布前把两类子集 TTF 补入 LICENSE 清单，保持四处归属说明完整。当前不构成授权错误：组件未编入镜像、许可全文已随附。

- **M2 — INVENTORY.md 盘点表第 1、2 行仍按修复前状态描述当前事实。**
  位置：`artifacts/review/v298-efficiency/INVENTORY.md` 盘点表行 1、行 2。行 1 称 “socket 别名无 per-slot refcount，关别名第二引用会重置单例 TCP 上下文”，但 task.c:2049-2055 已落地末引用才 reset；行 2 称就绪位 “只按全局 TCP active/rcv_buf_len 回写”，未含本轮新增的 EOF 可读与管道读/写端就绪判定。建议随代码口径更新盘点表，避免后续按过时现状排障。

- **M3 — fast_check conformance 对 “runner 退出 0 但 results.md 未刷新” 无防护。**
  位置：`tools/fast_check.sh:63-72`。判决依赖 run.py 退出码 + results.md 计数；脚本注释称 runner 恒返 0，若出现退出 0 却留下陈旧 results.md 的情况，旧 439/439 可能掩盖失败。建议解析前校验 results.md 时间戳与本次运行日志一致，或在 runner 内回写计数。属健壮性补强，不阻断本轮合并。

### Nit（4）

- **N1 — `lx_copy_slot` 陈旧注释：socket 别名 gap 已修。**
  位置：`kernel_v25/src/task.c:2072-2073`。注释仍写 “socket aliasing still has the refcount gap noted above”，与本轮 task.c:2050-2054 的末引用 reset 逻辑矛盾；建议改为描述别名按值拷贝、close 时末引用才释放上下文。

- **N2 — 源码清单行号引用漂移：`build.sh:289` 实为 :297。**
  位置：NOTICE §2/§3-§5、README 行 2/3/4、REPORT §3.1 引用 `build.sh:289`；本轮 RX_TRACE 块插入后，C 源文件清单实际位于 build.sh:297（偏移 +8）。行号引用建议同步，代码事实本身无误。

- **N3 — links-http2 REPORT §2.1 就绪条件未同步 EOF 口径。**
  位置：`artifacts/review/links-http2/REPORT.md:31`。§2.1 写 socket 可读 = `rxlen>0`，最终代码为 `rxlen>0 || net_tcp_eof()`（同报告 §2.5 已补 EOF 口径）；§2.1 表述建议更新一致。

- **N4 — 验收报告 HEAD 戳为父提交 `932efb6d`，最终 HEAD 为 `2c31346e`。**
  位置：`ACCEPTANCE.md:3`、`ACCEPTANCE-ROUND2.md:3`、`final/SUMMARY.txt` `source HEAD = 932efb6d…`。属报告写完后再落盘提交的正常时间差（2c31346e 即 “并行私有化 + 第二轮验收报告” 提交），记录备查，非事实错误。

---

## 7. 遗留观察项（非本批 blocker，登记备查）

- 已知 syscall 缺口：`sendmsg(370)/recvmsg(372)` ENOSYS；独立 `send(9)/recv(10)/sendto(11)/recvfrom(12)` 无分派；`writev(146)` 对 socket 显式拒绝；`rename(38)`、`fork(2)` ENOSYS；`fcntl64(221)` O_NONBLOCK 为 no-op。
- GAP-3：子集 TTF 名表被剥离，仓内未记精确上游发行版本，对外发布前需按字形匹配复核。
- dots 组首轮偶发漏采样（复跑即过），ROUND2 三轮 pixel 一次通过未复发，继续观察。
- 上游 `Nothing-Left2024/CatOS-Next` 远端变化本轮未拉取核对（预算受限）。
- 工作树残留 4 个未提交脏文件，均为门禁/快验再生产物：`artifacts/play-wav/capture.wav`、`artifacts/review/v296-cc-northstar/tier0/out/tier0.ce`、`tests/cc_conformance/results.md`、`artifacts/net-proof-1214/GATES.md`；非源码改动，未入库。

## 8. 审查结论

三条线合集在红线（ABI/槽位/MAX/栈/freestanding/GPL/静态数组）上 **8/8 PASS**；http2 内核 EOF、别名生命周期、槽位就绪、RX 泵入与条件编译口径经逐行核对成立；许可三处 9 类对齐、GPLv2 通知与要约要素齐全；快验/门禁脚本判决与私有化修复口径正确；验收证据与磁盘实物一致。**未发现 blocker / major，判定 MERGE-READY。** M1–M3 建议在合 main 前或后续批次补齐文档口径与健壮性。
