# handoff — v2.97.0（多线集成：HTTP/HTTPS + cc / clang / Rust / Northstar + G3/G7）

## 已交付
- 版本 2.97.0；ISO `kernel_v25/catos.iso` **13,996,032 B**，sha256 `24ecd37c657a7283abe32d14b03c5e7ca2b79feb7309813349652eaec17dca0f`。
- 集成分支 `integ/v2.93-1225`，HEAD = `a2510c45` + 报告/交接/问题清单追加提交；已推 origin/main 并快进 `D:\CatOs`。
- 详细报告：`artifacts/review/v297-regress/REPORT.md`。
- 客态回归（新 ISO）：`artifacts/review/v297-regress/{agent-probe.log,taskmgr.log,gui-fix.log,https-verify.log,https-sites.log}`——46/46、7/7、2 帧 bad=-、15/15、15/15 全 PASS；截图在 `artifacts/review/v297-regress/agent/*.png`。

## 分支/提交地图（v2.97.0 含）
| 线 | 分支（工作树） | 已并入的 commit |
|---|---|---|
| HTTP/HTTPS 收口 | `fix/http-closure`（`/home/user/wt/httpfix`） | `71502d1d`（v1）；**未并入**：`68140ae0`（Links 就绪度放宽 + dup/dup2/fd 分类，必要不充分） |
| cc 北极星 | `exp/cc-chrome`（`/home/user/wt/cc-chrome`） | `b3b07753`（v1）、`981850a9`（v2：G-PP-1/G-VA-1、G-FP-1 部分、std 头 v1 + glib-lite v1、Tier-0 rc=91） |
| clang 评估 | `exp/clang-eval`（`/home/user/wt/clang`） | `bf4c1134`（v1）、`c866784c`（v2：Tier-0 datetime.c 逐字编译 + 客态 PASS） |
| Northstar 调研 | `research/northstar`（`/home/user/wt/northstar`） | `64ca27cf`（调研）、`c4017a09`+`4b7ee9f0`（G3 槽 106 clock_ms、G7 net_tcp_readable/recv_nb、Tier-0 口径） |
| Rust | `exp/rust-target`（`/home/user/wt/rust`） | `01bf7ac4`（v1）、`dff99649`（v2：brk 分配器/BTreeMap/gc-sections/上游子集 obj） |

## 下一轮切入点（按优先级）
1. **Links HTTP 收口**：`/home/user/wt/httpfix`，`fix/http-closure` @ `68140ae0`（基于 `71502d1d`，已含迁移自 links-port `abb20adb` 的 fd 表加固）。下一步：
   - 以 `CATOS_RX_TRACE=1` 诊断构建复跑 `tests/links_http_probe.py`，先确认响应 456 B 是否仍进 `rcv_buf`（`RX:tcp store=0x1c8`）；
   - 核对 select 分支的 nfds/位图是否覆盖客态 socket 槽（`LX_FD_BASE` 后 fd 号）、`lx_sock[s]` 分类是否正确；
   - 确认 links 客态走 `recvfrom`(socketcall 12) 还是 `read(3)`，对应分发分支是否已接 socket；
   - 核查 `net_poll()` 在 e1000 后端是否每次 select 入口排空 NIC 环并把响应送进 `tcp_handle`。
   - 修好后需在 integ 重新 build ISO + 全套回归，再合入。
2. **Rust R-1b mmap2 ENOMEM（内核侧）**：`vma_lx_mmap_anon`（vma.c:290）对 len=4096 返回 0；查 `task_space_ensure_pt3`（paging.c:301）的 `frame_alloc()`、`vma_new` 的 `kzalloc_frame()`、zone 0x2800000–0x2C00000 扫描逻辑。修后重跑 `artifacts/review/v296-rust/rust_elf_probe.py` 看 `RUST_CATOS_MMAP sum=…`。
3. **cc**：补 `sizeof` 表达式 + `struct T *` 声明符类型 → 打通 G-DI-1/G-CL-1 与变量下标 `fa[i](...)`，再做 GString/GPtrArray/GHashTable（glib-lite v2）；7 个逐字 Northstar 文件按依赖顺序抬出（media_types/css_syntax/download_name/netutil/encoding/config/css_calc）。
4. **clang**：建 i386 musl sysroot（可复用 `tools/links/build_musl.sh`），GLib-lite 运行时（GString/UTF-8/gunichar），再逐字编译 `download_name.c` 链接。
5. **平台缺口**：G2 GLib 兼容层、G1 libc 头/原语（最高杠杆）；G7 残余（CE 事件循环/多路复用/多句柄 socket syscall）；G12/G13 架构级后置。
6. **HTTPS P-384**：未实现，二选一（uECC 补 secp384r1 或 `spki_parse` 显式识别并报错）。

## 复跑命令
```sh
cd /home/user/wt/integ
export PATH=/home/user/bin:$PATH
sh /home/user/wt/v297_regress.sh            # 5 套客态回归 → artifacts/review/v297-regress/
python3 tests/cc_conformance/run.py          # 宿主：404/406（405/406 跟踪项）
python3 tests/v296_g3_clock_ms_probe.py      # 宿主 rc=91
python3 tests/v296_g7_net_nb_probe.py        # 宿主 PASS
sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh   # TIER0 PASS rc=91
cd kernel_v25 && sh build.sh iso             # 约 3–4 分钟
```
QEMU 租约：`sh tools/qemu_lease.sh acquire <owner> <min>` / `release <owner>` / `status`（当前 FREE）。

## 交付动作（本次）
- commit（报告 + handoff + 问题清单追加）→ `git push origin HEAD:refs/heads/main`
- Windows env（`client:582478:2314927965500187`）：`D:\CatOs` `git fetch origin && git merge --ff-only origin/main`
- 上传 ISO 到中转 URL → PowerShell 下载到 `D:\CatOs\catos-v2.97.0.iso.dl` → 改名 `catos-v2.97.0.iso` → `Get-FileHash -Algorithm SHA256` 核 `24ECD37C…17DCA0F`
- 主项目目录 `/home/user/Doubao/chats/38453665424926722/`：`catos-v2.97.0.iso` + `catos-v2.97.0-release-bundle.zip`