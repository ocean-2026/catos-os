# CatOS v2.97.0 — 多线集成：HTTP/HTTPS + cc / clang / Rust / Northstar 工具链 + 平台缺口 G3/G7

- 基线：origin/main `0e152def`（v2.96.0 agent-use-computer bridge）
- 集成分支：`integ/v2.93-1225`，HEAD `a2510c45`（再加本报告 + handoff + 问题清单追加的提交）
- 版本：`kernel_v25/include/catos_version.h` → `2.97.0`
- 最终 ISO：`kernel_v25/catos.iso`，**13,996,032 B**，sha256 `24ecd37c657a7283abe32d14b03c5e7ca2b79feb7309813349652eaec17dca0f`
- 证据目录：`artifacts/review/v297-regress/`（本 ISO 客态回归）、`artifacts/review/v296-{http,rust,clang,northstar,cc-northstar}/`（各线证据）

## 1. 合并内容（10 个 merge commit，0 遗留冲突）

| 合并 commit | 来源 commit | 线 | 内容 |
|---|---|---|---|
| `241ee027` | `71502d1d` | HTTP/HTTPS 收口 v1 | HTTPS verify 15/15 + 多站 + 负例取证；Links HTTP 失败边界与下一步清单 |
| `9e0a5a3a` | `b3b07753` | cc 北极星 v1 | 自举→独立编译 Chrome→转向 Northstar；依赖盘点 + 逐字 date/par 模块抬出 |
| `4b851273` | `bf4c1134` | clang 评估 v1 | clang-14 + ld.lld-14 i386 freestanding 静态 ELF32 可行性 |
| `2fb26c4c` | `64ca27cf` | Northstar 调研 | 97 .c/220,923 LOC 盘点；porting-checklist（G1–G16 三态表）；Tier-0 选型 `ns_datetime` |
| `b15e33db` | `01bf7ac4` | Rust 正面支持 v1 | no_std + core + alloc 最小闭环（bump 分配器）；挂已有 Linux-ABI ELF 加载器，内核零改动 |
| `1b187186` | — | 版本 | `2.97.0`；`v296_agent_bridge_probe.py` 版本校验放宽为接受 `>=2.96.0` |
| `c21f2901` | `dff99649` | Rust v2 | BrkAlloc 自由链表 brk 分配器；BTreeMap；gc-sections 瘦身；上游 url_rs/percent.rs 编成 i686 obj |
| `ca08d883` | `c866784c` | clang v2 | Northstar Tier-0 `src/datetime.c` 逐字 i386 编译 + 根客态 QEMU PASS |
| `4a2941c2` | `4b7ee9f0`（含 `c4017a09`） | Northstar G3/G7 | CE ABI 槽 106 `clock_ms()`；`net_tcp_readable()/net_tcp_recv_nb()`；Tier-0 统一验收口径 |
| `a2510c45` | `981850a9` | cc v2 | G-PP-1/G-VA-1 修复、G-FP-1 部分、标准头 v1 + glib-lite v1、逐字 datetime.c 经 cc 跑通 ce_sim |

文档类冲突（`CatOS-内核问题清单.md` / `history.md` / `experience.md`）用 `/home/user/wt/resolve_union.py` 两边保留。

## 2. 各线成果摘要

### 2.1 HTTP / HTTPS 线（`s_000dJhQHs0j`）
- **HTTPS：PASS**。`tests/v294_https_verify.py` 15/15（gzip/deflate/chunked/302/循环/`-o` 落盘/自签拒）、`tests/v2941_https_sites.py` 15/15（example.com / httpbin.org / www.baidu.com 真站 + 自签/mismatch/expired 三负例），在本 v2.97.0 新 ISO 上实跑（见 §3）。
- **P-384（secp384r1）未实现**（边界保持）：`tls.c spki_parse()` 只认 secp256r1；uECC 只编进 P-256；P-384 叶按「不支持的 EC 曲线」通用拒证。
- **Links 原生 HTTP：仍 FAIL，但第二丢包点已定位**（分支 `fix/http-closure` commit `68140ae0`，**未并入 v2.97.0**）：
  - 诊断构建 `CATOS_RX_TRACE=1` 面包屑：握手 `flags=0x12` established；请求 534 B（`write ret=0x216`）发出；响应 `flags=0x18` 时 `RX:tcp store=0x1c8 rcvbuf=0x1c8`（456 B 已完整进 `rcv_buf`）；随后 FIN。
  - 根因：FIN 把 `tcp.active` 清 0，而 L3 `select`/`poll` 就绪判定 `rd = net_tcp_active() && net_tcp_rxlen() > 0` 把「缓冲仍有数据」判成不可读 → links 客态在 `select(142)`/`clock_gettime(265)` 紧循环、从不 `read`。
  - `68140ae0` 迁移 links-port `abb20adb` 的 L3 fd 表加固（dup 41 / dup2 63、按 fd 类型分类就绪、select/poll 遍历全槽、close 回收），socket 可读放宽为 `rd = net_tcp_rxlen() > 0`：**必要但不充分**，release ISO 复测仍 FAIL（4 个期望 token 全缺）。
  - 下轮线索：① trace=1 复测确认响应是否仍进 `rcv_buf`；② select 分支 nfds/位图是否覆盖 socket 槽、`lx_sock[s]` 分类；③ links 是否走 `recvfrom`(socketcall 12) 而非 `read(3)`；④ `net_poll()` 在 e1000 后端是否每次 select 入口排空 NIC 环。证据：`artifacts/review/v296-http/links-http-trace1/root-cause-evidence.txt`。

### 2.2 cc 线（`s_000dJhQH6i6`，`exp/cc-chrome` @ `981850a9`）
- **Tier-0 逐字 `datetime.c`（+ `.h`）经 CatOS cc 通过**：宿主 ce_sim **rc=91**，`RESULT.DAT=d2=20813 ms=45045500`（21 B）；复跑 `sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh` → `TIER0 PASS: rc=91`（已在本 integ 树复跑）。
- **已修**：G-PP-1（条件编译跳过分支内 `#define`/`#undef` 仍注册宏 → `pp_process()` 加 `pp_cond_skip()` 门控）；G-VA-1（变参指针槽步进 `step = aptr ? 4 : asz`）。
- **部分**：G-FP-1 常量下标 `fa[0](a,b)` 可用；变量下标 `fa[i](a,b)` 仍未通。
- **未修**：G-DI-1 指定初始化器（conformance 405）、G-CL-1 复合字面量（406）——前置依赖 `sizeof` 表达式与 `struct T *` 声明符类型。
- **标准头 / glib-lite v1**：`include/cc_std/{string,stdlib,stdio}.h`（cc_rt 别名）、`include/cc_std/glib.h`（gboolean/gsize/固定宽类型、g_malloc/free/strdup/strndup/snprintf、g_ascii_*）；GString/GPtrArray/GHashTable 暂缓（缺 `sizeof`/struct 声明符类型）。
- **conformance**：406 例 **404 PASS / 2 FAIL**（405/406 跟踪项），401 基线不回退。

### 2.3 clang 线（`s_000dJhQHsqn`，`exp/clang-eval` @ `c866784c`）
- clang-14 + ld.lld-14，i386 freestanding，静态 ELF32。
- `src/datetime.c` 逐字：编译 PASS（obj 3192 B，0 UND）→ 链接 CE PASS（镜像 3712 B / CE 3732 B，api_off `0xe7c`）→ **QEMU 客态 PASS**（`exit(0)`，屏幕 `ns_dt: ALL PASS`，10 条断言）。
- `src/download_name.c`：编译 obj PASS（3092 B，17 UND：15 GLib + strchr/strrchr），链接阻塞（GLib 运行时缺）。
- `src/media_types.c`：预处理即止（`dom.h` 缺，另缺 `audio/mp3.h`、`mse.h`）。

### 2.4 Northstar 平台缺口 G3 / G7（`s_000dJhQjZNJ`，`research/northstar` @ `4b7ee9f0`，代码 `c4017a09`）
- **G3 单调时钟（内核侧已修）**：CE ABI 追加槽 106 `clock_ms()`（`ce_abi.h`，append-only，107 槽 0..106 对齐）；`task.c` `SYS_CLOCK_MS` nargs 0 → `uptime_ms()`。宿主回归 `tests/v296_g3_clock_ms_probe.py` → ce_sim **rc=91**（`G3 clock_ms OK`）。
- **G7 网络非阻塞 RX（内核侧已修）**：`netstack.c`/`net.h` 新增 `net_tcp_readable()`、`net_tcp_recv_nb()`（只 drain 已缓冲字节、不 poll/yield），保留阻塞 `net_tcp_recv()`。宿主回归 `tests/v296_g7_net_nb_probe.py` **PASS**。
- Tier-0 统一验收口径写入 `porting-checklist.md` §4.1（模块 `ns_datetime`，期望 `tier0 ns_datetime: OK` / CE rc=91）——cc 线与 clang 线均已按此达成。
- 残余：G7 的 CE 事件循环/多路复用/多句柄 socket syscall；G3 的 time 格式化/本地化。最高杠杆后续：G2 GLib 兼容层、G1 libc 头/原语；G12/G13 大用户空间/64 位是架构级墙。

### 2.5 Rust 线（`s_000dJhQYrZG`，`exp/rust-target` @ `dff99649`）
- **R-1a brk 可增长分配器 PASS**：客态 `VEC_A len=20 sum=0xdf0`、`VEC_B len=100 sum=0x7f80`（与手算一致）。
- **R-2 BTreeMap PASS**：`MAP pairs=10 sum=0x150 k7=16`。
- **R-3 上游子集**：`url_rs/percent.rs` 用 alloc 编成 i686 obj PASS；`html5_rs/charref.rs` 450,724 B obj。
- **瘦身 PASS**：`--gc-sections --strip-all`，ELF 1,117,792 → **21,120 B**，UND 0。
- **R-6 BLOCKED**：stable 1.101.0 拒绝 `-Z build-std`（nightly-only），本机无 nightly。
- **R-1b mmap2 匿名映射 ENOMEM（内核侧待查）**：`rusthello.elf` 客态 `mmap2(192)` len=4096 prot=3 flags=0x22 → `vma_lx_mmap_anon` 返回 0 → `-ENOMEM`。候选点：`task_space_ensure_pt3` 的 `frame_alloc()`、`vma_new` 的 `kzalloc_frame()`、spillover 区 0x2800000–0x2C00000 的 next 扫描判满。不阻塞 brk 通路。

## 3. v2.97.0 ISO 客态回归（ISO sha256 `24ecd37c…17dca0f`）

| 套件 | 结果 | 证据 |
|---|---|---|
| `tests/v296_agent_bridge_probe.py` | **46/46 PASS**，AGENT_EXIT=0 | `artifacts/review/v297-regress/agent-probe.log`、`agent/`（截图 9 张，含 `qemu-screendump-final.png`） |
| `tests/v295_taskmgr_probe.py` | **PASS 7/7** | `taskmgr.log` |
| `tests/v295_gui_fix_probe.py classic-dark-personal fresh-light-personal` | GUI_EXIT=0，2 帧均 `bad=-` | `gui-fix.log` |
| `tests/v294_https_verify.py` | **15/15 PASS**，HTTPS_EXIT=0 | `https-verify.log`、`https-verify/` |
| `tests/v2941_https_sites.py` | **15/15 PASS**，SITES_EXIT=0 | `https-sites.log`、`https-sites/` |

宿主侧（同树复跑）：cc conformance 406 例 **404 PASS / 2 FAIL**（跟踪项 405/406）；`v296_g3_clock_ms_probe.py` rc=91 PASS；`v296_g7_net_nb_probe.py` PASS；`artifacts/review/v296-cc-northstar/scripts/run_tier0.sh` → `TIER0 PASS: rc=91`。

> 说明：回归脚本 `/home/user/wt/v297_regress.sh` 依次跑上表 5 个套件，产出本目录。`v296_agent_bridge_probe.py` 只改了版本号校验正则（接受 `>= 2.96.0`），其余断言未动。

## 4. 失败边界 / 已知限制（v2.97.0）

- **Links 原生 HTTP**：仍 FAIL（见 §2.1）；根因已定位为「FIN 后缓冲不可读」，修法在 `fix/http-closure` `68140ae0` 但必要不充分，未并入本 ISO。
- **HTTPS P-384**：未实现，维持「不支持的 EC 曲线」通用拒证。
- **cc**：G-DI-1 指定初始化器、G-CL-1 复合字面量、G-FP-1 变量下标间接调用未通；GString/GPtrArray/GHashTable 未做；7 个逐字 Northstar 文件仍卡在预处理层（GLib/标准头缺失）。
- **clang**：GLib 2.80 运行时缺、内部头跨模块（dom.h/mp3.h/mse.h）、i386 libc sysroot 未建、引擎超 CE 镜像上限。
- **Rust**：R-6 需 nightly；R-1b mmap2 ENOMEM 待内核侧查；thread_local 未做。
- **内核侧新增需注意**：`ce_abi.h` 槽 106 `clock_ms` 为追加式（旧二进制不索引该槽）；`net_tcp_readable/net_tcp_recv_nb` 仅新符号，不改既有 `net_tcp_recv`。

## 5. 本轮（相对 v2.96.0）动到的内核/工具链源码

- `kernel_v25/include/catos_version.h`（2.97.0）
- `kernel_v25/include/ce_abi.h`（槽 106 `clock_ms`）
- `kernel_v25/src/task.c`（`SYS_CLOCK_MS` → `uptime_ms()`）
- `kernel_v25/src/netstack.c`、`kernel_v25/include/net.h`（G7 非阻塞 RX 钩子）
- `kernel_v25/extapp/cc.c`（+30 行：G-PP-1/G-VA-1/G-FP-1 等）
- `tests/`（cc_conformance 402–406 新用例与 gen_cases；ce_sim.py；v296_g3_clock_ms_probe.py；v296_g7_net_nb_probe.py；v296_agent_bridge_probe.py 版本校验）
- `tools/clang-eval/`（build_ns_dt.sh 等 7 脚本 + 垫片头）、`rust-target/`、`artifacts/review/v296-*/`（各线证据）
- 文档：`CatOS-内核问题清单.md` 与 canonical `docs/developer/92-经验与判例/CatOS-内核问题清单.md`（v2.96→v2.97 全部挂账）；`history.md`、`experience.md`；`artifacts/review/v296-northstar/porting-checklist.md` §4.1
- `kernel_v25/extapp/ns_dt_driver.c`（clang 线 Tier-0 驱动）**不在** `build/apps.list`，不进 ISO。