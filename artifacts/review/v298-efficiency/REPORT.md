# v298-efficiency — 门禁/快验工具链提速改造

- 基线 main：`620e469d`；分支 `feat/v298-efficiency`（**未合 main、未 push**，改动仅本工作树）。
- 范围：宿主无 QEMU 快验脚本、改动→门禁映射、门禁并行（保守默认串行）、客态前移盘点、`--no-build` 复用核查。
- 红线自查：未改 CE ABI / `include/ce_abi.h` / 系统调用槽位 / 既有 ABI 语义；未抬升既有 MAX 上限；未动 freestanding 约束；未引入 GPL；生成物（日志、.ce、ISO、bin sha）不入库；本提交只含脚本/文档/报告。

## 0. 结论一览

| 项 | 结果 |
|---|---|
| `tools/fast_check.sh` | 已交付；四项逐项 GREEN/RED + 退出码汇总，任一红退出非 0 |
| 改动→门禁映射表 | 落 `tools/gate_all.sh` 头部注释 + `docs/developer/07-gates-and-evidence.md` §21 门全集 |
| 门禁并行 | `PARALLEL=1` 默认串行；`PARALLEL=2` 仅白名单无状态门后台并行；资源不足回退 1；sha/SUMMARY/logcheck/finalize 口径不变 |
| 客态前移盘点 | 见 `INVENTORY.md`：4 项可前移、留客态项与后续实现项逐条标注 |
| `--no-build` 子集复用 | 已核查：子集不触发重建；增量构建仅记后续项，不改产物口径 |
| conformance | 439/439 PASS（基线 439） |
| bootstrap 固定点 | PASS：CC2 == CC3（277226 B，md5/sha256/逐字节全一致） |
| Tier-0 | PASS rc=91（`d2=20813 ms=45045500`） |
| 编译警告 | 47 条既有签名入基线；本轮无新增 |

## 1. 交付物清单

| 路径 | 说明 |
|---|---|
| `tools/fast_check.sh` | 宿主快验：conformance 全量 / bootstrap `--host` / Tier-0 rc=91 / 内核+extapp 编译 clean 无新增警告；逐项 GREEN/RED，末尾汇总，任一红 rc≠0。可重复跑；`FAST_CHECK_BUILD=0` 跳过编译，`FAST_CHECK_RUN_CONFORMANCE=0` 跳过 conformance。 |
| `tools/gate_all.sh` | 头部注释补改动→门禁映射表 + 并行口径；新增 `PARALLEL` 调度（`record`/`run`/`run_async`/`drain`/`gate_simple`）；白名单门后台并行，有状态门先 drain 再串行。 |
| `docs/developer/07-gates-and-evidence.md` | 补 21 门全集、改动映射、并行口径小节。 |
| `artifacts/review/v298-efficiency/INVENTORY.md` | 客态前移盘点（dup alias / select-poll 就绪 / sendmsg-recvmsg iovec / writev / EOF=0）。 |
| `artifacts/review/v298-efficiency/warnings-baseline.txt` | 编译警告签名基线（fast_check 比对用）。 |
| `artifacts/review/v298-efficiency/fast_check/` | 本轮快验证据（生成物，不入库）。 |

## 2. fast_check.sh 口径与实跑结果

### 2.1 四项判据

1. **conformance**：`python3 tests/cc_conformance/run.py`；解析 `results.md` 的用例总数 / PASS / FAIL。runner 自身恒返 0，故以表内计数为准：`FAIL=0` 且 `PASS=总数` 才 GREEN。
2. **bootstrap**：`sh tools/verify_bootstrap.sh --host --out <证据目录>`；rc=0 固定点成立，rc=1 不一致，rc=2 环境/参数错。
3. **Tier-0**：`sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh`；脚本 rc=0 即 GREEN（内部 rc=91 由脚本判定）。
4. **编译 clean**：`(cd kernel_v25 && sh build.sh kernel)` 覆盖内核 + extapp CE 应用同链编译；构建失败即 RED；warning 归一化（剥 `路径:行:列:` 前缀）后与基线做差集，出现基线外新签名即 RED。

### 2.2 本轮实跑

| 步骤 | 结果 | 证据 |
|---|---|---|
| conformance | GREEN：`cases=439 PASS=439 FAIL=0` | `tests/cc_conformance/results.md` |
| bootstrap-host | GREEN rc=0：CC2/CC3 size=277226 B，md5 `621a0bb2…`，sha256 `2672c3cf…` 逐字节一致 | `fast_check/manual/bootstrap/host-fixedpoint.txt` |
| tier0 | GREEN rc=91：`tier0 ns_datetime OK`，RESULT.DAT `d2=20813 ms=45045500` | `fast_check/manual/`（脚本原生证据目录） |
| kernel-build | GREEN：无新增警告（47 条既有签名已入基线） | `warnings-baseline.txt`、`/tmp/kbuild.log`（本轮构建日志） |

> 说明：conformance 用例含宿主 ce_sim 运行，墙钟数分钟；fast_check 把每步输出落证据目录，失败信息可读、可重复跑。

## 3. 改动 → 门禁映射（子集一律 `--no-build --subset` 复用既有 ISO）

| 改动面 | 对应门 |
|---|---|
| CE 编译器 / e3 回归 / 基础探针 | `ce e3 vprobe` |
| 内核锁 / 等待队列 / 任务栈 | `locktest` `stack-stack` `stack-region` `stack-flip` `stack-ztwo` `stack-window` `stack-menu` |
| GUI 内容 / 桌面 / 动画 / 登录 | `pixel` `drag` `dedup` `kinds` `animcontent` `bootlogin` |
| 音频（WAV 闭环 / 截断重采样） | `playwav` `playedge` |
| 多核 AP 起核 | `smp` |
| 网络 / link 布局 / notify | `link` `netproof` |

子集门禁**不重复** `build.sh iso`；只有全量整轮才在入口先构建。`--no-build` 缺 ISO/disk 时 preflight 点名 exit 2（既有口径，未改）。

## 4. 并行审计（逐探针只读/共享状态分类）

环境：2 核 4 GB、无 KVM；QEMU 为共享资源。并行只放开「只读 ISO、私有串口/monitor 口、不挂共享盘、无音频/网络/多核占用」的门。

| 门 | 磁盘 / 共享状态 | 串口 | monitor 端口 | 其它共享资源 | 分类 |
|---|---|---|---|---|---|
| `ce` | 复制 `catos_disk.img` 到 `tests/attack_disk.img` 固定名；按需编 `atk_pipe.ce`；攻击日志落 `$OUT/ce-j8` | 攻击 logs | 4571 | 客态 FS 攻击序列 | 串行 |
| `e3` | `tests/qemu_disk_e3.img` 固定名 scratch | `tests/e3_boot.serial.txt` | 4462 | — | 串行 |
| `vprobe` | `tests/qemu_disk_vprobe.img` 固定名 scratch | `tests/vprobe_boot.serial.txt` | 4461 | — | 串行 |
| `locktest` | `disk=None`，不挂盘 | `$OUT/serial-locktest.txt` | 4471 | — | **可并行** |
| `pixel` | 共享 SCRATCH_IMG 样本盘，`seed_install_ok` 写入；断点续跑态在 `pixel.log` | `ART/pixel-serial.log` | 4481 | 像素证据帧 | 串行 |
| `drag` | `disk=None`，`-net none` | `OUT/serial.log` | 4542 | — | **可并行** |
| `dedup` | `disk=None` | `ART/serial-tbdedup.log` | 4493 | — | **可并行** |
| `kinds` | `disk=None` | `ART/serial-kinds.log` | 4494 | — | **可并行** |
| `stack-*` | `disk=None`；端口族 4701–4709 跨组共享；证据帧分名 | `ART/serial-stack-*.log` | 4701–4709 | 证据帧 | 串行 |
| `link` | 无客户机，只读 PE 跑布局检查 | — | — | — | **可并行**（宿主侧） |
| `playwav` | `/tmp/play_gate_disk.img` 固定名；`-audiodev wav` 捕获 `capture.wav` | outdir/serial.log | 4762 | 音频后端 | 串行 |
| `playedge` | `/tmp/play_edge_disk.img`；音频捕获 | outdir/serial-edge.log | 4767 | 音频后端 | 串行 |
| `smp` | 不挂盘；`-smp 2`；`qemu_lease` 租约 | `artifacts/smp/serial.log` | 4763 | 占满双核 + 租约 | 串行 |
| `netproof` | `/tmp/net_proof_disk.img`；e1000 + 宿主 HTTP 服务（临时端口）；`qemu_lease` 租约 | outdir/serial.log | 4764 | 网络栈 + 租约 | 串行 |
| `animcontent` | `/tmp/anim_content_disk.img` 固定名 | `ART/serial.log` | 4768 | — | 串行（盘名参数化后可入白名单） |
| `bootlogin` | `/tmp/boot_login_disk.img` 固定名 | `ART/serial.log` | 4790 | — | 串行（同上） |

补充：
- 证据落盘经 `tests/evid.py` 仲裁：已入库证据被复跑时改落 `artifacts/_rerun/<时间戳>-<名>`，不会原地覆盖，并行不互踩。
- `smp` / `netproof` 经 `tools/qemu_lease.sh` 拿单实例租约，本身已与其它 QEMU 排队；其余门不持租约，故白名单只收无状态项。
- 回退条件：`nproc < 2` 或可用内存 `< 640 MiB` → `CONC=1` 全串行。

## 5. 并行实现与口径不变性

- `PARALLEL=${PARALLEL:-1}`；`CONC` 按核数/内存回退。
- `run_async` 先由父进程 `stamp` 写日志首行 SHA，后台子Shell 跑 `timeout`，rc 落独立 `.rc-<name>`；`drain` 用 `wait` 收齐后按登记序逐条 `record`。
- 判决口径逐项保持：每门日志首行 SHA、`GREEN/RED` 汇总、`gate_logcheck` 内容校验、`--finalize` 点名核对（份数 + 首行 sha + RESULT 行）、install-boot 单独判 GREEN/RED/NOT_RUN 不计 21 门，均未改。
- 有状态门（pixel / stack-* / 音频 / smp / netproof / animcontent / bootlogin / ce / e3 / vprobe）在进入前先 `drain`，不与后台门交错。

## 6. 子集并行验证证据

- 代码层：`sh -n tools/gate_all.sh` 语法通过；调度路径（`run_async` → `.rc-<name>` → `wait` → `drain` → `record`）逐行核对，首行 SHA 由父进程先 `stamp`，判决/汇总/logcheck/finalize 口径未变。
- 本轮未起子集 QEMU 并行实跑：本批隔离边界下不起全量 QEMU，ISO/disk 刚在本树重建，2–3 个无状态门（建议 `link locktest kinds`，`PARALLEL=2 --no-build --subset "link locktest kinds"`）的并行实跑留到批次门禁统一验收；届时核：各门日志首行 sha 一致、SUMMARY PARTIAL、logcheck 无 RED、`.rc-*` 全部回收。
- 回退已内置：核数 <2 / 可用内存 <640 MiB 自动 `CONC=1`。

## 7. `--no-build` 复用核查与增量构建后续项

### 7.1 `--no-build` 不重建（已核查）

- `gate_all.sh` 仅在 `DO_BUILD=1` 时执行 `sh build.sh iso`；`--no-build` / `--finalize` 跳过。
- 子集门读取既有 `kernel.pe` / `catos.iso` / `catos_disk.img`；探针各自挂私有 scratch 或 `disk=None`，不写共享盘。
- 唯一例外是 `ce` 门按需编译缺失的攻击 CE（`atk_pipe.ce`），属 extapp 镜像补编，不重建内核/ISO；为既有行为，本轮未改。
- preflight 缺 ISO/disk 仍点名 exit 2；`--finalize` 不参与该检查。

### 7.2 增量构建（仅后续项，本轮不改产物口径）

- `build.sh kernel` 对每个内核 `.c` 无 mtime 守卫，全量重编；后续可按对象 mtime 做增量（或接 make/ninja）。
- `build_apps` 每轮重编全部 CE 应用；后续可按源码哈希跳过未变应用。
- bsod 两遍固定点强制两次 `bsod.o` 编译；后续可缓存 v1 符号表。
- `l3` 构建无条件执行；后续可接依赖判定。
- 本轮不改构建产物口径，以上仅登记。

## 8. 客态前移盘点摘要

详见 `INVENTORY.md`。要点：

- **可补宿主 harness**：dup/dup2/dup3 槽位别名与释放规则；select/poll fdset 就绪位运算；writev/readv iov 遍历记账；管道 EOF 状态机（标志位落地后）。
- **留客态**：真实 NIC、VGA 帧缓冲、跨任务阻塞唤醒、ring3 并发交错。
- **后续实现项**：sendmsg/recvmsg（当前 ENOSYS，先设计后实现）。

## 9. 遗留后续项 / 待办增补建议

- 白名单扩展前提：`animcontent` / `bootlogin` 的 `/tmp` 固定盘名参数化（按 OUT 隔离）后可评估入并行白名单。
- `sendmsg`/`recvmsg`：msghdr/iov 布局设计先行，落地后先补宿主 iov 解析单测。
- LX 管道 EOF：补 peer-closed 状态位；阻塞唤醒仍留客态。
- socket dup 别名 per-slot refcount（task.c 已知 gap）。
- 警告基线维护：消警后同步更新 `warnings-baseline.txt`；新增告警必须 fast_check 可见。

## 10. 约束自查

- 未改 ABI / 槽位 / MAX / 栈 / freestanding 红线；未引入 GPL。
- 生成物（gate 日志、capture.wav、tier0.ce、ISO、bin sha、`_rerun` 证据）不入库；提交只含脚本/文档/报告。
- 未合 main、未 push；未改动其它工作树。
