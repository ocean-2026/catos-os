# 应用自定义 API（app-defined API）— 设计规格 v0.1

- 日期：2026-12-05　状态：立项（未动代码）
- 立项人：用户；登记：`docs/developer/90-待办/全局待办总表.md` §20
- 关联：`include/ce_abi.h`（`catos_api_t`、`__ce_api` 槽）、`93-设计规格/kernel/dynamic-linking.md`（`.so` 导出表 + `dlopen/dlsym`）

## 1. 现状（不要凭记忆，改前先核）

| 层 | 现状 | 应用能否自定义 |
|---|---|---|
| 内核 API | `catos_api_t`（`ce_abi.h:113`）由 loader 注入 `__ce_api` 槽，**固定结构体**，无 `size`/`version` | 不能 |
| 注册机制 | 全仓 `svc_register`/`ipc_register`/`api_ext`/`api_version` **0 命中** | 不存在 |
| 应用清单 | 静态 `apps.list` | 不能 |
| 应用间复用 | `.so` 导出表：`export_cnt` + `{name_off, func_off}`，`dlopen/dlsym` 解析函数与变量 | 能，但仅**编译/加载期库导出** |

结论：**"应用自定义 API" 目前不存在**；`dlsym` 只是库符号解析，没有运行期发现、版本协商、权限与失效管理。

## 2. 目标与非目标

**目标**：应用 A 可把自己的一段功能注册为"带名字 + 版本 + 能力位"的接口，应用 B 在运行期按名字解析并调用；内核只登记、鉴权、管失效，不预知接口语义。

**非目标（本期明确不做）**：
- 不做跨机/网络上的服务发现；
- 不改既有 syscall 号段，不重排 `catos_api_t` 既有字段；
- 不做自动序列化/RPC（参数就是寄存器/栈上的普通调用约定，指针仍在同一地址空间内必须校验）。

## 3. 数据结构（草案）

```c
typedef struct {
    char     name[24];       /* NUL 结尾，ASCII，点分：svc.op */
    uint32_t version;        /* 主版本<<16 | 次版本 */
    uint32_t caps;           /* 调用方需持有的能力位掩码 */
    void    *fn;             /* 入口；本期内核只做"有效地址"校验，不做类型校验 */
    uint32_t owner_pid;      /* 注册者，退出即注销 */
    uint32_t refcnt;
    uint32_t flags;          /* ACTIVE / DYING */
} ce_svc_ent_t;
```

容量：固定 `CE_SVC_MAX`（建议 64），满则拒绝注册并返回 `E_NOSPC`，**不覆盖**已有项。

## 4. 接口（新增，不动旧号段）

| 调用 | 语义 | 失败返回 |
|---|---|---|
| `svc_register(name, ver, caps, fn)` | 登记；同名同版本已存在 → 拒绝 | `E_EXIST` / `E_NOSPC` / `E_INVAL` |
| `svc_lookup(name, ver, &h)` | 解析；`ver` 精确匹配，`ver=0` 取最高 | `E_NOENT` / `E_VER` / `E_PERM` |
| `svc_call(h, ...)` | 可选薄封装：查 `flags`、inc ref、跳转、dec ref | `E_SVC_GONE` / `E_PERM` |
| `svc_unregister(h)` | 主动注销；置 `DYING`，等 `refcnt==0` 再回收 | `E_NOENT` |

`E_SVC_GONE` 是硬要求：提供方退出后，任何仍持有句柄的调用必须**在内核侧**被拦下，不能跳进已释放地址。

## 5. ABI 演进

1. `catos_api_t` 头部加 `uint32_t size; uint32_t abi_version;`；加载器按 `size` 决定能读多少字段，老应用只读前缀，新内核不破坏老应用。
2. 新接口全部走独立注册表 + 独立调用号，**不挤进** `catos_api_t` 函数指针尾部（那会让 size 语义失效）。
3. 版本比较规则写死：主版本不同 → `E_VER`；次版本向后兼容，内核取最高可用。

## 6. 权限模型

- 注册权：默认只有 `CAP_SVC_REG`（系统应用/显式授权）可注册；普通应用注册需用户态确认（本期可先只允许系统应用，留 TODO）。
- 调用权：`caps` 非 0 时，调用方必须持有全部能力位，否则 `E_PERM` 并留一条串口审计行 `[svc] deny name=.. pid=..`。
- 审计：注册/注销/拒绝三类事件各一行串口，便于门禁断言。

## 7. 生命周期与安全

- 提供方 `exit` → 内核在回收 task 时置 `DYING`、清零 `fn`；
- `svc_call` 路径：查表 → `flags==ACTIVE` → ref++ → 校验 `fn` 落在提供方代码段内 → 跳转 → ref--；
- 句柄用**槽位号 + 世代号**（`h = gen<<8|idx`），防 ABA：槽位复用后代号变，老句柄自动失效。

## 8. 验收判据（先写再写码）

1. A 注册 `math.add@1`，B 分别用 `dlsym`（共享库）与 `svc_lookup+svc_call`（注册表）调用，结果一致；
2. A 注册 `@1`，C 请求 `@2` → `E_VER`，不崩；
3. A 退出后 B 再调 → `E_SVC_GONE`，无 #PF；
4. 无能力位应用调用 → `E_PERM` + 审计行；
5. `--strict` RC=0、全量 14 门 GREEN（本条是门槛，不是加分项）。

## 9. 分期

- P1：注册表 + lookup + 生命周期 + 世代句柄（内核侧，无调用封装）
- P2：`svc_call` 封装 + 代码段范围校验 + 审计行
- P3：`catos_api_t` 加 `size/abi_version` 头（要动 loader，需单独一轮全量回归）
- P4：权限位与用户态确认流程

## 10. 风险与红线

- 碰 loader/ABI：**必须单轮独立**，不与 GUI/内核其它改动混提；
- 不得为省事把 `fn` 直接交给调用方跳转而跳过 `flags` 检查——这正是悬垂指针的来源；
- 不允许"注册失败仍返回成功"的静默降级（参照 `fs_save` 丢 `fat_update_entry` rc 的教训）。
