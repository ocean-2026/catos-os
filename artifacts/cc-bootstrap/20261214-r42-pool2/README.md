# R42 第二级抬池 —— 边界论证材料（2026-12-14 00:1x，**只写材料，未改代码、未起构建**）

> 口径：本轮只做论证与落地准备。结论若「能抬」，按两笔 commit 拆分落地；`--strict` 若因 `.bss` 上移断言失败，整刀回退 139,264，不许「先抬了再说」。
> 基线：R39 d44 落地态（host-fixedpoint 2026-12-13 23:37:55），code **135,060** / data **89,551**，image 224,635 B，CC2==CC3 PASS；md5 `d24b3789…29b9e5`，sha256 `c41ee330…8825c26`。

## 结论先行

- **抬池本身：能抬。** 两档都不碰 `.bss` 禁放大数组红线，heap / 镜像 slack 余量充足，`--strict` 预期仍 rc=0。
- **推荐过渡档 +4 KiB → `OB_MAX = 143,360`（35 页）**：pool-only 实测 **Δcode 0**；叠加第二笔刀后 code 136,481，落完 code slack **6,879 B**，heap slack 551,616 B，镜像 slack ≈ 36,038 B。
- **+8 KiB → 147,456（36 页，144 KiB）** 同样安全（落完 code slack 10,975 B，heap slack 547,520 B）；仅当第二笔实测 Δcode 明显超 +1,421 时再上此档。既往 R29 论证已核过 144 KiB heap 侧不越界。
- **落地门禁现状（scratch 宿主链实测，未入主树）**：pool 笔与 combo 笔宿主固定点均 CC2==CC3 PASS；72 探针全 42、d48/d59/d62/d65 零回归。**但 iso646 两向门未过**：去 `#include` 方向仍编过、未报未声明（详见 §五）。**commit-2（257+iso646）暂缓；commit-1 抬池可单独推进，待门禁链与窗口确认。**

---

## ① 九项工作集合计与抬池后余量

九项集从 per-task heap（`USER_HEAP_MAX 0x200000`，可用 arena payload **2,092,000 B**）申请；当前合计 **1,536,288 B**，heap slack **555,712 B**（cc.c:45–65 注释）。

| 档位 | OB_MAX | 九项合计 | heap slack | 说明 |
|---|---:|---:|---:|---|
| 现状（d44） | 139,264 | 1,536,288 | **555,712** | R35/R36 抬池后基线 |
| **+4 KiB（推荐）** | 143,360 | 1,540,384 | **551,616** | 九项集只增 OB_MAX 这一项 |
| +8 KiB | 147,456 | 1,544,480 | **547,520** | 与 R29 论证 144 KiB 档一致 |

- 抬 4 KiB 只吃掉 heap slack 4,096 B（占 0.74%）；抬 8 KiB 吃掉 8,192 B（占 1.47%）。**heap slack 不会被吃紧**，两档余量均 ≥ 547 KiB。

## ② heap slack 与镜像 slack 是否被吃

### heap slack（per-task heap，2,092,000 B payload）
- 抬池本身仅增大 OB_MAX 这一项申请，4/8 KiB 已计入上表；其余八项工作集不变。
- 第二笔刀（257 + iso646）不新增工作集类别，只抬高已有的 OB_MAX（code）与 DATA_MAX（data）使用量，不额外申请第九、第十项 heap。heap 侧无新增固定开销。

### 镜像 slack（IMG_MAX 262,144 B，独立于 OB_MAX）
- `IMG_MAX` 是 CE 镜像文件上限（cc.c:77、3294），`g_imglen = 20 + img`（code + data + api slot）；**OB_MAX 是运行时 code 缓冲容量，不进镜像尺寸**，抬池本身不消耗镜像 slack。
- 基线镜像 slack：R36 转正口径 **42,151 B**；d44 实测 image 224,635 → slack **37,509 B**。
- 第二笔刀预估镜像增长 ≈ Δcode 1,421 + Δdata 50 ≈ **1,471 B**（上界，两 scratch 分别量得，合并值待落地实测）；预估落完 image ≈ 226,106，镜像 slack ≈ **36,038 B**，仍在安全线内。
- 约束：若第二笔实测镜像逼近 262,144，先收 code，不靠抬 OB_MAX 解镜像墙。

## ③ OB_MAX 性质证据：编译期常量，不在 bss 大数组里（红线判定）

**结论：`OB_MAX` 是 enum 编译期常量，作为 heap 申请尺寸传入；code 缓冲 `g_ob` 落在 per-task heap，失败才回退到一个 8 KiB 静态小数组。没有任何静态 bss 大数组由 OB_MAX/SRC_MAX/TOK_MAX/... 定尺寸。**

### 引用链（cc.c）
| 位置 | 证据 |
|---|---|
| cc.c:43 | `OB_MAX = 139264`，enum 编译期常量（同枚举内还有 SRC_MAX / TOK_MAX / DATA_MAX / SYM_MAX / STRUCT_MAX / REL_MAX / CALLMAX / IMG_MAX）。 |
| cc.c:188 | `static uint8_t g_ob_static[8192]` —— 回退静态缓冲，**仅 8 KiB**，尺寸不随 OB_MAX 变。 |
| cc.c:189 | `static uint32_t g_ob_cap = 8192`，运行时容量；cc_alloc 成功后被改写为申请值。 |
| cc.c:204–210 | `cc_alloc()`：`api->alloc(n)` 成功即 `*cap=n`；失败返回 `fallback` 并把 `*cap=fallback_cap`。 |
| cc.c:3464–3465 | `g_ob = cc_alloc(api, OB_MAX, g_ob_static, sizeof(g_ob_static), &g_ob_cap)` —— OB_MAX 是 heap 请求 n。 |
| cc.c:215–217 | `ob8` 越界判定对照 `g_ob_cap`（运行时容量），不是对照静态数组长度。 |

### 大工作集全部堆分配（无大静态数组）
- `g_src / g_pp / g_tok / g_sym / g_st / g_data` 均为指针（cc.c:233/238/249/883/894/980），在 ce_main 经 `cc_alloc` 申请（cc.c:3466–3489）。
- 静态回退小数组：`g_ob_static 8192`、`g_src_static 8192`、`g_pp_static 8192`、`g_tok_static 512`、`g_sym_static 64`、`g_data_static 8192`、`g_rel_static 64`、`g_call_static 64`、`g_st_static 4`（cc.c:188/232/237/248/882/893/900/908/979）。
- grep 排查：**无任何** `static …[OB_MAX|SRC_MAX|TOK_MAX|DATA_MAX|SYM_MAX|STRUCT_MAX|REL_MAX|CALLMAX|IMG_MAX]` 声明（命令：`grep -nE "static .*\\[(OB_MAX|SRC_MAX|…|IMG_MAX)" cc.c`，命中 0 条）。

### cc.c 不进 kernel.pe（布局层隔离）
- 编译链：`build.sh build_apps → build_ce.sh cc.c` 产 `extapp/bin/cc.ce`；`gen_builtin.py` 把 `.ce` 作为 blob 嵌入 `builtin_apps.c`（kernel .data/.rodata）。kernel 编译对象清单（build.sh 长列表）**不含** `extapp/cc.c`。
- `nm kernel.pe` 无 `g_ob / g_tok / g_src / iso_alias` 等 cc 全局符号（仅无关的 `g_symtab`）。
- `cc_self.c` 是独立引导编译器旧快照（OB_MAX 131,072），不在 apps.list 白名单、不参与本轮；抬池只动 `extapp/cc.c`，不改 `cc_self.c`。

### `_bss_end` 实测与抬后预期
- 现测 kernel.pe：`_bss_end = 0x01a2dbe8`（top 符号 `_cur`），距 arena 下沿 `0x2000000` 余量 **0x5d2418 ≈ 5.8 MiB**。
- **预期**：pool-only 一笔（仅 OB_MAX 常量变动，cc.ce blob 尺寸 Δcode≈0）不改变 kernel.pe `.bss` 段，`_bss_end` 保持 **0x01a2dbe8**；第二笔刀使 cc.ce blob 增大约 1.5 KiB，落在 kernel 数据段（非 bss），不触发 bss 上移断言。
- 「`.bss 禁放大数组」红线**未被触碰**：本刀不新增任何 bss 静态数组，只调 heap 申请尺寸常量。

## ④ `check_link_layout.py --strict` 区间断言逐条对照

脚本（`kernel_v25/tools/check_link_layout.py`）：arena 窗口 `ARENA_LO=0x2000000`、`ARENA_HI=0x2800000`（line 35–36）。

| 断言 | 判据 | 现状 | 抬池后预期 |
|---|---|---|---|
| KEY_TABLES 落入窗口 → FATAL | line 41–74 表（acl_tab/users/tasks/pipes/cur_task/gdt/idt/tss/bitmap/kdir/…/fat_cache…）；`intersects` 即 fatal，`--strict` rc=1（line 133–134、153–157） | 全部在下沿以下；现跑 `--strict` **rc=0**，无 RISK | 不变：抬 OB_MAX 不移动 kernel 这些表，预期仍 rc=0 |
| `_bss_end ≥ ARENA_LO` → WARN | line 127–128；`--strict` 不因 WARN 失败（WARN 仅 `--strict-warn` 才 rc=1，line 161–163） | `_bss_end 0x01a2dbe8 < 0x2000000`，无 warn | 不变：bss 尾不上移 |
| 其它 bss 符号落入窗口 → WARN | line 135–136、147–150 | 无 | 不变 |

- 现测基线命令：`python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict` → `layout OK`，**rc=0**。
- **回退条件**：若落地后 `--strict` 因 `.bss` 上移 / 关键表越窗 rc=1，整刀回退到 OB_MAX 139,264，不复试、不「先抬了再说」。

---

## 落地拆分计划（待窗口，归因干净）

1. **commit 1（pool，单独一笔）**：仅 `OB_MAX` 常量 139,264 → 143,360（推荐档）。容量变更单独提交、门禁单独归因，照 R36 抬池刀（`9a1ce664`）格式。
2. **commit 2（257 + iso646 合并，紧随其后）**：sizeof double/float 类型关键字（257）+ iso646 别名组（and_eq/or_eq/xor_eq/not_eq/bitand/bitor/xor/compl；and 已在）。两笔同一轮、同一窗口验完；**不许混在一个 commit**。
3. 252/253 仍后置：等 typedef 数组刀顺带带出 gen_expr 尺寸通道，不单开通用路径。

## 门禁清单（落地后，窗口 15 min 单隙、跑完 RELEASED、`QUEUE.md` 留痕）

- **A 段 宿主静态**：`--strict` rc=0；宿主固定点 CC2==CC3（新 md5/sha256 入账）；Δcode 实测全入账。
- **B 段 客态三件**：judge rc=0；客态 CC2==CC3 sha256；payload MATCH。客态须先从落地后 cc.c 重建 ISO（`cd kernel_v25 && sh build.sh iso`），payload 先本地 verify。
- **差分全量**：必须 **72 yes / 0 NO**，d48/d59/d62/d65 零回归。
- **套件双跑**：300 例 **285/15** 零回退，FAIL 集合不变。
- **iso646 两向证据**：带 `#include <iso646.h>` 能编；去 include 必须报「未声明」。
- 客态窗口落地后再排；QEMU 归 #PF 线协调，禁 `pkill -f qemu`，只可 `pkill -9 -x qemu-system-i386`。

## 口径红线（台账不许写「接近完成」）

- 现状 **72/0、285/15**；B5 **不 PASS**（差分/套件绿不等于 B5 通过）。
- 仍挂：typedef 数组 149；float / stdalign / stdnoreturn 三红；252/253 后置。
- 06:00 前只本地 commit，不 push；不碰 main、禁强推、不改写历史。

## 五、scratch 实测入账（宿主链，未入主树）

基线 d44：code 135,060 / data 89,551 / image 224,635，固定点 PASS。

| 原型 | 改动 | code | Δcode | data | image | code slack@143,360 | 固定点 |
|---|---|---:|---:|---:|---:|---:|---|
| scratch-pool.c | 仅 OB_MAX 139,264→143,360 | 135,060 | **0** | 89,551 | 224,635 | 8,300 | CC2==CC3 PASS |
| scratch-combo.c | pool + 257 关键字 + iso646 八别名 | 136,481 | **+1,421** | 89,601（+50） | 226,106 | **6,879** | CC2==CC3 PASS |

- pool 固定点指纹：md5 `e378b4009589fa16cd2fc6c978a67398`，sha256 `cbb4bd43…4c6675`（image 224,635）。
- combo 固定点指纹：md5 `9e70510c0bc04e2a77880424780d0c1c`，sha256 `bec44942…5ab610c`（image 226,106）；镜像 slack 262,144−226,106 = **36,038 B**。
- Δcode 拆分：257 单段 +877（R40 留档）、iso646 瘦变体 +544（R41 留档）；combo 实测 +1,421，与两段之和吻合，无交互放大。

### 差分探针（combo 宿主 cc_host，72 例）

- 全量 **72/72 rc=42**，d48/d59/d62/d65 零回归；与 d44 基线 72 yes/0 NO 一致。（combo 侧探针表见本轮 scratch 运行记录；落地时仍以 `tests/cc_diff_probes/diff.sh` 全量入账。）

### iso646 两向证据（combo，宿主链）

| 方向 | 探针 | cc_rc | 镜像 | 判定 |
|---|---|---:|---:|---|
| 带 `#include <iso646.h>` | t_with.c | 0 | 379 B | 能编 ✓ |
| 去 include | t_without.c | 0 | 379 B | **未报未声明，仍编过 ✗** |
| 257 `sizeof(double)+sizeof(float)` | t257.c | 0 | 92 B | 编译通过 ✓ |

- **阻断点**：cc 无宏展开（B3 第二批未做），iso646 别名在词法层 `iso_alias_op` **无条件激活**，不依赖 include；去掉 include 不会走到「未声明」路径。`include/cc_std/iso646.h` 现为空占位（无 #define、无声明）。
- 两向门要过，二选一：① 落地前补 include 门控（别名识别挂在「见过 iso646.h」状态上，需记录 include 集合）；② 放宽该方向口径，承认 first-cut 无条件别名、不要求「去 include 报未声明」。当前形态**不满足指令第 3 条两向要求**，commit-2 暂缓。
- 附带缺口：`or`/`not` 两别名基底 cc.c 尚未识别（R41 全变体才补），本轮 combo 仅含 `and` + 八新别名；补 `or`/`not` 的 Δcode 未实测。

### 待办（落地时）

- commit-1 pool：`--strict` 复跑 rc=0；宿主固定点新指纹入账；差分 72/0、套件 285/15 双跑；客态三件（judge rc=0 / CC2==CC3 sha256 / payload MATCH）须先重建 ISO。
- commit-2：先解 iso646 两向阻断，再补 or/not 与 Δcode 实测；252/253 仍后置。

