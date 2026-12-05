# 应用自定义 API（app-defined API）— 设计规格 v0.2

- 日期：2026-12-05（v0.1 立项同日加深）　状态：**规格阶段，未动 `src/`**（本轮只出规格与负例表，不写实现代码）
- 立项人：用户（原话："允许应用自定义一个 api"）；登记：`docs/developer/90-待办/全局待办总表.md` §20
- 关联：`include/ce_abi.h`（`catos_api_t` / `api_offset` 槽 / `CATOS_VS_TABLE`）、`include/dl.h` + `src/dl.c`（CSO 导出表、`dlopen/dlsym`）、`src/task.c`（loader 注入、退出回收）
- v0.2 变更：**逐条核对代码后修正 v0.1 的 5 处断言**（§1.2），新增 §2 架构定位（关键修正 C1）、§6 负例表 20 条、§7 与动态链接的边界、§8 硬判据；v0.1 被改段落留档见附录 A。

> 阅读约定：本文件所有 `file:line` 按 2026-12-05 `main` @ `e186ac1` 核对；改代码前须重新核行号（该仓改动频繁）。

## 1. 现状核对（每条都带出处）

### 1.1 事实表

| # | 事项 | 事实（file:line） | 对 v0.1 的影响 |
|---|---|---|---|
| F1 | `catos_api_t` 定义 | `include/ce_abi.h:113`–`345`：**100 个函数指针槽（注释 `/*0*/`…`/*99*/`）**，`sizeof = 400 B`，首字段即 `write`，**无 `size`、无 `abi_version`、无保留槽** | 与 v0.1 一致；补上"100 槽 / 400 B / 无保留位"三个具体数 |
| F2 | 用户态镜像结构体 | `include/ce.h:72` 起有**同构副本**（`ce.h` 与 `ce_abi.h` 可共存，靠 `#ifndef` 守卫，`ce.h:49` 注释即为此）；`.ce_api` 段约定见 `include/ce_abi.h:363-378` | **v0.1 漏了**：改表要同时改两处，且必须字段顺序逐位一致 |
| F3 | API 槽怎么填（loader 注入） | 运行期唯一写入点 `src/task.c:3975-3979`：`pa = task_virt_to_phys(&t->space, USER_IMAGE_BASE + api); *(uint32_t*)pa = VS_TABLE;`——**只写 4 字节指针**，不拷贝表；表实体在 vsyscall 页 `VS_TABLE = VSYSCALL_BASE + 0x800`（`task.c:839`、`task.c:830`，`VSYSCALL_BASE = USER_VSYSCALL = 0x2080000`） | 方向一致，但"注入"=**写一个指针**，不是"填结构体" |
| F4 | 哪些镜像有槽 | `api_offset` 仅 CE01 头有（`include/ce_abi.h:80`、`include/ce.h:59`）；ELF/PE 路径**不写槽**，直接走固定常量 `CATOS_VS_TABLE = 0x2080800`（`include/ce_abi.h:368`，`src/task.c:3974` 注释） | **v0.1 漏了**：新接口要同时给"CE 走 `CE_API()`"和"ELF/PE 走常量表"两条路 |
| F5 | 槽偏移合法性 | `src/task.c:3778`：`if (img < 4 \|\| api > img - 4) return -5;`（注释记着旧写法 `api+4` 在 `api=0xFFFFFFFC` 时回绕的老 bug） | 一致；说明"槽在镜像内"是硬约束，注册表不能借用槽空间 |
| F6 | `.so`（CSO）导出表 | 头 `cso_header_t` `include/dl.h:68-88`（v1 前 32 B / v2 共 64 B）；导出项 `cso_export_t { uint32_t name_off; uint32_t sym_off; }` **8 B**（`include/dl.h:96-98`）——**字段实名 `sym_off`，不是 v0.1 写的 `func_off`**；`sym_off` 是相对库 base 的偏移 | **修正 C4** |
| F7 | 导出表加载校验 | `src/dl.c:212-243`：`export_cnt > CSO_MAX_EXPORTS` 拒、`export_off+cnt*8 > fsize` 拒、`image_off < export_off+cnt*8` 拒；元数据拷进内核帧，`dlsym` 不读用户内存（`include/dl.h:30-32`） | 一致；"名字 blob 在内核帧"是现成安全基础 |
| F8 | `dlopen/dlsym/dlclose` | `dl_open(task*,path)` `src/dl.c:185`；`dl_sym(task*,h,name)` `src/dl.c:523`（`name_off < meta_bytes`、`sym_off` 从 base 起算，`dl.c:530-540`）；`dl_close` `src/dl.c:592`；跨 task 共享按**首簇**键 `dl_shared`（`include/dl.h:100-120`），RO 段 `[0,text_end)` 共享物理帧、`.data/.bss` 每 task 私有 | 一致；这正是"跨进程共享代码"的**现成合法通道**（§2） |
| F9 | task 退出回收 | `task_exit_current(int)` `src/task.c:596` → `task_cleanup(t)` `src/task.c:512`：`fcache_cleanup_task` → **`dl_close_all(t)`（`task.c:531`）** → `task_space_destroy` → VMA 释放 → `pipe_task_cleanup` → `fpu_task_cleanup` → `cvchan_task_cleanup` → **`decl_task_cleanup`（`task.c:546`）** → console 释放；随后 `state=T_ZOMBIE`、`maybe_autoreap`（`task.c:567`）。线程路径走 `thread_reap`（`task.c:3471`） | **v0.1 只说"回收 task 时注销"，没给落点**：钩子插在 `decl_task_cleanup` 之后同一临界区 |
| F10 | 权限位现成 | `t->caps` 由 `user_by_uid(uid)` 派生（`src/task.c:3994-3996`，未知 uid 得 0）；能力位 `include/user.h:21-38`（`CAP_NET/KILL/FSADMIN/AUDIO/USERADM/DEVICE/SYS/ALL`、`CAP_FORMAT/FSCK/RAWIO/HWINFO`） | 方向对，但须落在既有位段（建议 `0x0800`，紧跟 `CAP_HWINFO 0x0400`），不自造权限体系 |
| F11 | 错误码风格 | 无统一 errno 表：`catos_api_t` 直接写负数（`ce_abi.h:62` 注 "-22 EINVAL"），专用码用 header 宏，例 `E_DECL_BADREC (-39)`（`include/gui/decl.h:20`） | v0.1 的 `E_NOSPC/E_EXIST` 仓里**不存在**，须新建 `include/svc.h` 自定号段（§4.2） |
| F12 | 未定义 syscall 行为 | `src/task.c:2620`：`default: ret = (uint32_t)-8;`（**-8，不是 -ENOSYS**）；号段是 `src/task.c` 里的裸 `#define`（例 `SYS_LS_NEXT 1000`，`task.c:929`） | **新增 C5**：新应用在老内核上调 `SYS_SVC_*` 会拿 **-8**，必须视作"功能不存在" |

### 1.2 对 v0.1 的修正清单

- **C1（架构级，最重要）**：v0.1 §7 "`svc_call` 校验 `fn` 落在提供方代码段内 → 跳转"在**独立地址空间**模型下**不成立**。每个 CE 进程各有 `task_space`/CR3（`task_cleanup` 里 `task_space_destroy(&t->space)`；`task.c:3994` 起为每个 task 建独立空间），A 注册的函数指针是 **A 的 VA**；B 在自己 CR3 下跳到该 VA，页表项不存在 → `#PF`。内核替 B 切 CR3 到 A 的空间执行，则 A 的栈/堆不可重入，等于把两进程的栈混在一起。**结论：注册表不能承载"裸函数指针"，只能承载"哪个共享库的哪个导出"**（§2）。
- **C2**：`catos_api_t` 是**两份同构定义**（`ce_abi.h` + `ce.h`），任何字段增删必须两处同步；v0.1 §5 只提 `ce_abi.h`。
- **C3**：v0.1 §7 的"提供方 `exit` → 置 `DYING`、清零 `fn`"没有落点；实际钩子只有 `task_cleanup()`（`task.c:512`，在 `dl_close_all` 之后）与 `thread_reap()`（`task.c:3471`）两处，必须写明插在 `decl_task_cleanup(t)` 之后。
- **C4**：`cso_export_t` 第二字段实名 `sym_off`（`include/dl.h:97`），非 `func_off`；且是相对 base 的偏移，不是绝对地址。
- **C5**：未知 syscall 返回 **-8**（`src/task.c:2620`），不是 `-ENOSYS`；新号须在 `task.c` 与 `ce_abi.h` 两侧同步登记。

## 2. 架构定位：注册表是"目录"，代码共享仍归 CSO

一句话：**`svc_*` 不做代码搬运，只做"名字 → 库+导出+版本+权限"的运行期目录**。

| 机制 | 职责 | 不负责 |
|---|---|---|
| CSO（`.so`）：`dl_open`/`dl_sym`/`dl_close`（`src/dl.c:185/523/592`） | 把库 RO 段映射进**调用方**地址空间、解析导出偏移、管引用计数、`.data/.bss` 私有化 | 运行期发现、版本协商、权限、失效语义 |
| `svc_*` 注册表（本期新增） | 名字/版本/能力位/属主目录；`lookup` 内部调 `dl_open`+`dl_sym`，把"本空间可调地址"交调用方 | 复制代码、跨地址空间跳转、RPC 序列化 |

由此三条设计结论：

1. **注册项存"库路径 + 导出名"**，不存裸指针 → 免疫 C1 的 `#PF`，也免疫"提供方退出后指针悬垂"（调用方自己持 `dl` 引用，RO 帧由 `dl_shared` 引用计数撑着，`include/dl.h:100-120`）。
2. **`svc_call` 退化为薄封装**：`flags==ACTIVE` → `fn = dl_sym(...)` → 调 `fn`；不再自造 ref 计数（`dl` 引用已在 lookup 时建立）。少一层间接，就少一类悬垂。
3. **句柄仍要世代号**：防的是**槽位复用 ABA**（表是 64 槽静态数组），不是指针 ABA。

### 2.1 语义选择（需拍板，默认 S2）

提供方 A 退出后，B 手上已有句柄怎么办？

- **S1（代码随生死）**：A 退出即让 B 的映射失效，调用返回 `E_SVC_GONE`。要跨 task 强拆映射，会打断 B 正在执行的库函数，且与 `dl` 的 per-task 引用模型冲突。
- **S2（目录随生死，实现随引用）** ✅ 默认：A 退出 → 注册项置 `DYING` 并回收，新 `lookup` → `-63`；B **已持有**的句柄继续可调（B 空间里那份映射由 B 自己的 `dl` 引用撑着）。只有 A **显式 `svc_unregister`** 才"说停就停"，此后旧句柄 → `-66`。

S2 是 CSO 模型的自然结果、零额外风险；v0.1 验收第 3 条据此改写（§8 A3）。**若要 S1 语义，须单独立项**，不在 P1 顺带做。

## 3. 数据结构 v0.2（草案，不含实现）

```c
/* include/svc.h（新增） */
#define CE_SVC_MAX        64      /* 固定槽；满即 -61，不覆盖 */
#define CE_SVC_NAME_MAX   24      /* 含 NUL，最长 23 字符 */
#define CE_SVC_PATH_MAX   64
#define CE_SVC_EXPORT_MAX 32

enum { SVC_FREE = 0, SVC_ACTIVE = 1, SVC_DYING = 2 };

typedef struct {
    uint32_t gen;                 /* 世代号；槽复用时 +1，永不为 0 */
    uint8_t  flags;               /* SVC_FREE / ACTIVE / DYING */
    uint8_t  name_len;
    uint16_t _pad;
    char     name[CE_SVC_NAME_MAX];        /* "svc.op"：小写+数字+下划线，点分 */
    uint32_t version;             /* 主<<16 | 次 */
    uint32_t caps;                /* 调用方须持有的能力位（0 = 公开） */
    uint32_t owner_pid;           /* 注册者 tid；退出/注销即失效 */
    uint32_t cluster;             /* 库首簇（dl_shared 键，dl.h:100-120），快速同一性判断 */
    char     lib[CE_SVC_PATH_MAX];         /* 如 "/LIB/MATH.CSO" */
    char     export_name[CE_SVC_EXPORT_MAX];
} ce_svc_ent_t;                   /* ≈148 B × 64 ≈ 9.5 KiB bss */
```

- **bss 预算**：约 9.5 KiB，相对 `_bss_end` 可忽略；但要记进 T-2026-12-04-03 的静态表账（P1-a 已腾出 6.15 MiB，够用但不再浪费）。
- **句柄**：`h = 0x80000000u | (gen << 8) | idx`。最高位保证非 0 且不与 fd/pipe 句柄混淆；`gen≥1`；`idx<64`。校验顺序写死：高位 → `idx<CE_SVC_MAX` → `gen` 相等 → `flags!=FREE`，任一不符即 `-66`（`idx` 越界先报 `-62`，见 S18）。
- **名字规则（注册期硬校验）**：`[a-z0-9_]` 段 + `.` 分隔 + 纯 ASCII + 长度 1..23 + 无首尾点/连续点。不合规 `-67`，**不回退成大写或截断**（截断会让两个应用抢到同一个名字）。

## 4. 接口与错误码

### 4.1 四个入口（append-only，不动既有号）

| 用户态 | 内核侧 | 语义 |
|---|---|---|
| `svc_register(name, ver, caps, lib_path, export_name)` | `sys_svc_register` | 登记；`(name,ver)` 已 ACTIVE → `-60` |
| `svc_lookup(name, ver, &h)` | `sys_svc_lookup` | `ver=0` 取该名最高次版本；内部 `dl_open`+`dl_sym`；返回句柄 |
| `svc_call(h, a0..a3)` | 用户态薄封装（§2 结论 2） | 校验后 `fn(a0..a3)`；`-66` 不跳转 |
| `svc_unregister(h)` | `sys_svc_unregister` | 置 `DYING` → 回收槽（`gen+1`），`flags=SVC_FREE` |

系统调用号：**1001..1004**（`SYS_LS_NEXT` 已占 1000，`src/task.c:929`），`task.c` 与 `ce_abi.h` 双侧同步；CE 应用经 `catos_api_t` 追加槽访问（P1 只给 CE；ELF/PE 走 `CATOS_VS_TABLE` 常量偏移，F4，P2 补）。

### 4.2 错误码（新建 `include/svc.h`，与 `-39` 同类附录式号段）

| 码 | 值 | 含义 |
|---|---|---|
| `SVC_E_EXIST` | -60 | `(name,ver)` 已注册 |
| `SVC_E_NOSPC` | -61 | 64 槽满 |
| `SVC_E_INVAL` | -62 | 参数错/句柄伪造/库路径非法 |
| `SVC_E_NOENT` | -63 | 名字不存在或已回收 |
| `SVC_E_VER` | -64 | 主版本不匹配 |
| `SVC_E_PERM` | -65 | 无 `caps` 或无注册权 |
| `SVC_E_GONE` | -66 | 项 DYING / 句柄失效 |
| `SVC_E_NAME` | -67 | 名字不合规（超长/非 ASCII/字符集） |

**落地前必须复核**：`include/` 下 `-40..-79` 目前未见占用（`grep -rnE "\(-[4-7][0-9]\)" include/` 为空），但 `src/` 有裸负数（`-8/-12/-13/-22` 等），落地前须对 `src/` 全量再 grep 一次防撞号。

### 4.3 串口审计行（门禁据此断言，格式写死）

```
[svc] reg   name=math.add ver=1 pid=7 lib=/LIB/MATH.CSO
[svc] deny  name=math.add pid=9 why=caps
[svc] unreg name=math.add pid=7
[svc] gone  name=math.add h=0x80010003 pid=9
[svc] fail  op=reg name=math.add pid=7 rc=-60
```

要求：**每次失败必有一行 `fail`/`deny`**；注册/注销成功各一行；`lookup` 成功不打（防刷屏），只打失败。审计行上限每 task 8 行、全局 256 行，超出置抑制标记只打一行 `[svc] audit-suppressed`。

## 5. 生命周期矩阵

| 事件 | 注册项 | 调用方已持句柄 | 落点 |
|---|---|---|---|
| A 正常 `exit` | 置 `DYING` → 回收（`gen+1`） | S2：继续可调 | `task_cleanup()`，紧跟 `decl_task_cleanup(t)`（`task.c:546`） |
| A 被 `kill` | 同上 | 同上 | `task_exit_current`（`task.c:596`）唯一出口 |
| A 的线程退出 | 不回收（属主是**进程**不是线程） | 不变 | `thread_reap`（`task.c:3471`）显式跳过 |
| A 显式 `svc_unregister` | 立即回收 | 旧句柄 → `-66` | 注册表内部 |
| A `dlclose` 自己的库 | 不影响注册项（引用的是库文件） | 调用方各自 `dl` 引用仍在 | `dl_close`（`dl.c:592`） |
| 槽复用 | 新项 `gen+1` | 旧句柄 `gen` 不匹配 → `-66` | 注册时分配槽 |

## 6. 负例用例表（20 条）

格式对齐 `93-设计规格/ce负例用例表-2026-12-02.md`：单次 boot 内可判 PASS/FAIL，失败须能区分"返回错误码"与"内核崩"。

| # | 场景 | 构造方法 | 期望结果 | 串口审计行 | 进 14 门 |
|---|---|---|---|---|---|
| S1 | 同名同版本重复注册 | A 注册 `math.add@1` 两次 | 第 2 次 `-60`；表内仍 1 项，首个句柄可用 | `[svc] fail op=reg name=math.add pid=A rc=-60` | 是 |
| S2 | 同名不同主版本并存 | A 注册 `@1`，D 注册 `@2` | 均成功（2 项）；`lookup@1`→A、`lookup@2`→D | 两行 `reg` | 是 |
| S3 | 版本不匹配 | A 只有 `@1`，C 请求 `@2` | `-64`，不跳转、不崩 | `[svc] fail op=lookup name=math.add pid=C rc=-64` | 是 |
| S4 | 无权限调用 | `caps` 非 0 的项，由无该位应用调 | `-65`，不跳转 | `[svc] deny name=.. pid=.. why=caps` | 是 |
| S5 | 提供方退出后**新** lookup | A 注册后 `exit`，B 再 lookup | `-63`（S2 语义） | `[svc] unreg name=.. pid=A` | 是 |
| S6 | 提供方退出后**已持**句柄 | B 先 lookup，A 再 exit，B 调用 | S2：正常返回结果、无 #PF；A 显式 unregister 则 `-66` | exit 行 + 可选 `[svc] gone` | 是 |
| S7 | 槽位 ABA | B 持 h1 → A 注销 → 新项复用同槽 → B 用 h1 | `-66`（`gen` 不匹配），不调进新项 | `[svc] gone name=old h=h1 pid=B` | 是 |
| S8 | 容量满 | 占满 64 项后再注册 | `-61`；前 64 项仍可 lookup/call；注销 1 项后可再注册 | `[svc] fail op=reg name=.. pid=.. rc=-61` | 是 |
| S9 | 非法库/导出 | 注册不存在路径、库无该导出、坏 CSO | `-62`；已有项不受影响；无半写状态 | `[svc] fail op=reg name=.. rc=-62` | 是 |
| S10 | 注销中重入 | 提供方代码在 `svc_call` 内回调 `svc_unregister` 自身 | 允许，但只置 `DYING` 后返回；**不得**在 `svc_call` 栈上释放槽 | `[svc] unreg ...` | 否（P2） |
| S11 | 注册名超长 | 24 字符及以上（无 NUL 或全填） | `-67`；不截断、不越界写 | `[svc] fail op=reg pid=.. rc=-67` | 是 |
| S12 | 注册名非 ASCII / 非法字符 | 含中文、空格、大写、`//`、首尾点 | 全部 `-67` | `[svc] fail ... rc=-67` | 是 |
| S13 | 跨地址空间裸指针 | 绕过注册表，把 A 的 VA 当函数指针在 B 中调（**负例，不是功能**） | B `#PF` 被杀、shell 存活回提示符；**这正是不收裸指针的理由** | `[CE] exited pid=B code=..` | 否（`crash_attack.py` 旁证） |
| S14 | 并发注册同名 | 同 tick 两 task 抢同一 `(name,ver)` | 恰 1 成功、1 `-60`；无半写项（`flags`/`gen` 一致） | 1 `reg` + 1 `fail` | 是 |
| S15 | 注册失败静默 | 强制 `name` 校验失败，看返回值 | **必须非 0**；返回 0 且 lookup 不到 → 直接判 FAIL | 必须有 `fail` 行 | 是 |
| S16 | `ver=0` 取最高 | 注册 `@1`、`@1.3`、`@1.7`，`lookup(ver=0)` | 得 `@1.7`；最高项 DYING 则退次高；全 DYING → `-63` | 失败才有行 | 是 |
| S17 | 伪造句柄 | 传 `0x80000000`、`0xFFFFFFFF`、随机值 | `-62`/`-66`，不越界读表、不跳转 | 可选 `gone`/`fail` | 是 |
| S18 | 句柄 idx 越界 | `h=0x800100FF`（idx=255≥64） | `-62`；先查 `idx` 再查表（顺序写死） | `fail op=call rc=-62` | 是 |
| S19 | ring0 任务注册 | 内核线程调 `svc_register` | `-65`（只允许 ring3 且持 `CAP_SVC_REG`） | `[svc] deny ... why=ring0` | 否 |
| S20 | 调用方先 `dlclose` 再 `svc_call` | B 拿句柄后 `dlclose` 该库 | `-66`（本 task `dl` 引用已断）或内核侧重新 `dl_open`；**二选一写死**，不允许"碰运气映射仍在" | `[svc] gone ...` | 否（P2） |

判定输出三行：`CASE Sn` / `EXPECT <code>` / `GOT <code>`；崩溃以串口 `PANIC` 判 FAIL；**不许用超时当 PASS**（对齐负例表 §2）。

## 7. 与动态链接的边界（避免两套机制打架）

**分工一句话**：`.so` 是**代码怎么进地址空间**，`svc` 是**名字怎么在运行期被找到、被授权、被作废**。

| 维度 | 库导出（CSO + `dlsym`） | 运行期注册（`svc_*`） |
|---|---|---|
| 解析时机 | 编译/加载期（`dl_open` 读导出表，`dl.c:212-243`） | 运行期按名+版本 |
| 调用方需知道 | 库路径 + 导出名 | 只要名字 + 版本 |
| 版本协商 | 不做（`dlsym` 取第一个同名符号） | 做（`ver` 精确/取最高） |
| 权限 | 文件权限（能否打开） | `caps` 位 + 属主 |
| 失效语义 | `dlclose`/task 退出 → 引用归零 | `DYING` + 句柄世代号 |
| 适用场景 | 同一套代码多方复用、启动即绑定、性能敏感 | 插件/可选能力、多提供方竞争、按版本选实现、要审计 |

**共存最小示例**（P1 验收原型，两路径结果必须一致）：

```
/LIB/MATH.CSO        导出 math_add（cso_export_t.sym_off 指向其偏移）

A（提供方）  : svc_register("math.add", 0x00010000, 0, "/LIB/MATH.CSO", "math_add");   // @1.0
B（路径①）   : h = dl_open("/LIB/MATH.CSO"); f = dl_sym(h, "math_add"); r1 = f(2,3);
B（路径②）   : svc_lookup("math.add", 0, &sh); r2 = svc_call(sh, 2, 3);
判定         : r1 == r2 == 5；串口有 [svc] reg 一行；两路径映射同一 dl_shared 帧（cluster 相同）
```

两条路径在 B 空间里**是同一份映射**（`dl_shared` 以首簇为键，`include/dl.h:100-120`），所以"结果一致"不只是数值一致、物理帧也应一致——这条可用既有共享计数侧面验证，无需新探针。

## 8. 验收与硬判据

- **A1** A 注册 `math.add@1`，B 用 `dlsym` 与 `svc_lookup+svc_call` 两路径，结果一致（`5 == 5`），且为同一 `dl_shared` 帧。
- **A2** A 只有 `@1`，C 请求 `@2` → `-64`，无 `PANIC`。
- **A3**（按 S2 改）A 退出后：B **新 lookup** → `-63`；B **已持句柄** → 正常结果、无 #PF；A 显式 `svc_unregister` 后旧句柄 → `-66`。
- **A4** 无 `caps` 应用调用 → `-65` + 一行 `[svc] deny`。
- **A5** **门槛（不是加分项）**：`check_link_layout.py --strict` RC=0，且**全量 14 门**（`ce e3 vprobe pixel drag dedup kinds stack-stack stack-region stack-flip stack-ztwo stack-window stack-menu link`，`tools/gate_all.sh:183`）GREEN，payload 与 `--finalize` 比对；`--subset` 不算通过。
- **A6** §6 中标"进 14 门"的 15 条全部 PASS，且每条有对应串口行。

**分期与提交纪律**：

| 期 | 内容 | 碰 loader？ | 提交要求 |
|---|---|---|---|
| P1 | `register/lookup/unregister` + 表 + 世代句柄 + `task_cleanup` 钩子 | 否（只读 `dl` 接口） | 可与其它改动合并提交，但须单轮全量 14 门 |
| P2 | `svc_call` 封装 + `dl` 引用校验 + 审计行 + S10/S20 | 否 | 同上 |
| P3 | `catos_api_t` 加 `size`/`abi_version` 头（`ce_abi.h` **与** `ce.h` 两处，C2）+ loader 注入改读 size | **是** | **必须单轮独立 commit**：只含本轮 loader/ABI 改动，独立 build + `--strict` + 全量 14 门 + payload 比对，不与 GUI/内核其它改动混提 |
| P4 | `CAP_SVC_REG`（`user.h` 0x0800）+ 用户态确认流程 + S19 | 否 | 同上 |

## 9. 风险与红线

1. **不得收裸函数指针**（C1）：任何"注册时传 `void *fn`"的简化，跨进程调用必 `#PF`，且悬垂无解。
2. **不得在 `svc_call` 栈上释放槽**（S10）：`DYING` 只置位，回收统一在 `task_cleanup` 或下一次注册复用槽时做。
3. **不得静默降级**：注册失败必须非 0 返回 + 一行审计（参照 `fs_save` 丢 `fat_update_entry` rc 的教训）；`-8` 必须当"功能不存在"，不得当 0 处理（F12）。
4. **不得动 `catos_api_t` 既有 100 槽顺序/语义**；P3 加头只能追加在结构体最前，并同步两份定义（C2）。
5. **不得默认把 `CAP_SVC_REG` 给所有 uid**；P1 只允许 root/显式授权注册。
6. bss 增量（约 9.5 KiB）记进 T-2026-12-04-03 静态表账；P1 落地时复核 `--strict` 的 arena 窗口行未回退。

## 附录 A：v0.1 被改段落留档

v0.1 原文（2026-12-05，同日）中下列表述已被 §1.2/§2 取代，原文保留以便对照：

> - §1 现状表："`catos_api_t`（`ce_abi.h:113`）由 loader 注入 `__ce_api` 槽，**固定结构体**，无 `size`/`version`"——方向对，但"注入"实为写 4 B 指针（F3），且 ELF/PE 不走槽（F4）。
> - §1 现状表："`.so` 导出表：`export_cnt` + `{name_off, func_off}`"——实名 `sym_off`（C4）。
> - §7："提供方 `exit` → 内核在回收 task 时置 `DYING`、清零 `fn`"——落点为 `task_cleanup()` 的 `decl_task_cleanup` 之后（C3）。
> - §7："`svc_call` 路径：查表 → `flags==ACTIVE` → ref++ → 校验 `fn` 落在提供方代码段内 → 跳转 → ref--"——**在独立地址空间下不成立**（C1），改为 `dl_sym` + 薄封装（§2）。
> - §4/§8："`E_EXIST`/`E_NOSPC`/`E_SVC_GONE`"——仓里无此套宏，改为 `include/svc.h` 的 `SVC_E_*` 号段（§4.2）。
