# #58 追查：`line 437: no such member [token: punct &]` 根因报告

- 时间：2026-12-10 14:30–14:40（UTC+8）
- 分支：`feat/cc-bootstrap2`
- 范围：只查因，未改 `kernel_v25/extapp/cc.c`；未 push；未起 QEMU。
- 输入镜像：`/home/user/work/.cc56/fp57/CC2_58.ce`（修 #56+#57 的 CC2，208,790 B）
- 输入源码：`/home/user/work/.cc56/fp57/src/CC.C`（135,936 B，28,246 tokens）

## 结论摘要

报错不是「成员确实不存在」，也不是 pp 缓冲复用冲掉了 token 文本。
真正触发语句是 **`CC.C` 第 449 行**（经预处理行号映射后对应 token 行 437）：

```c
/* CC.C:449  pp_mac_find() 内 */
if (name_eqn(g_mac[i].name, n, len)) return &g_mac[i];
```

根因：编译器在登记 typedef 匿名结构体时，用指针相减 `d - g_st` 求结构体表下标；
而 stage-1 代码生成对 `指针 - 指针` 直接发裸 `sub`，**没有按元素大小（`sizeof(stdef_t)=1952`）缩放**，
导致存进 alias / 符号的 `stidx` 是**字节偏移而不是数组下标**：

| 类型 | 正确下标 | 实际 stidx | 字节偏移 = k×1952 |
|---|---|---|---|
| `token_t`   | 0 | 0    | 0×1952 |
| `pp_macro_t` | 1 | 1952 | 1×1952 |
| `pp_cond_t`  | 2 | 3904 | 2×1952 |

成员访问时按 `g_st[1952]` 越界取表，读到垃圾 `nmemb=0`、空 tag，于是 `st_member` 返回 -1，
诊断为 `no such member`。第 0 个结构下标 0 与字节偏移 0 重合，所以只有第 2 个及以后的结构体暴露问题。

## 1. 复现

原生 32 位运行器（前置阶段产物 `tests/ce_native32`）：

```
./tests/ce_native32 /home/user/work/.cc56/fp57/CC2_58.ce /SRC/CC.C /BIN/CC3.CE \
    --file /home/user/work/.cc56/fp57/src/CC.C /SRC/CC.C
```

原始输出（`log-cc258-cc.txt`）：

```
  135936 bytes, 28246 tokens
cc: line 437: no such member [token: punct &]
  data 55138/131072 B
```

## 2. line 437 对应哪条语句（行号映射证据）

预处理 `pp_process` 对两种行不向输出回写：被 `#ifdef CC_HOST` 跳过的条件块行、`#define` 指令行；
token 的 `line` 按 pp 输出的换行计数。逐条统计 `CC.C` 第 449 行之前被丢弃的行：

- 条件块（`#ifdef CC_HOST … #endif`，子集路径未定义 `CC_HOST`）：30, 31, 32, 33, 34, 40 共 6 行；
- `#define` 指令：231, 424, 425, 426, 427, 428 共 6 行。

合计 12 行。`449 - 12 = 437`，与诊断行号精确吻合。
另一处 `g_mac[j].name` 在第 814 行，映射后为 802，**不是**本次报错位置。

探针在失败分支直接读到的上下文（`log-probe-cc.txt`）：

```
PR line=437 base=g_mac obj_st=1952 sst=1952 sarr=1 ssz=200 mn.len=4 mn=name tag= nmemb=0 list=
ST: [0=,n=6] [1=,n=4] [2=,n=2]
AL: [uint32_t,st=-1] [uint8_t,st=-1] [catos_api_t,st=-1]
    [token_t,sz=24,st=0] [pp_macro_t,sz=200,st=1952] [pp_cond_t,sz=8,st=3904]
```

- 基址符号 `g_mac`、成员名 `name`（len=4，`sp` 指向的文本有效）；
- `g_st[1]` 有 4 个成员、`g_st[2]` 有 2 个成员，**成员表本身是对的**；
- 错的只是 alias → 结构体表的下标链接（1952 / 3904 是字节偏移）。

## 3. 根因归类（三选一）

| 候选 | 结论 | 依据 |
|---|---|---|
| **(a) stidx 指错结构体** | **命中** | `stidx=1952/3904` 是字节偏移而非下标，`g_st[1952]` 越界读到空表，成员查找失败。 |
| (b) typedef / 匿名结构成员表错位 | 排除 | `ST[1].nmemb=4`（pp_macro_t：name/repl/fn/argc）、`ST[2].nmemb=2`（pp_cond_t：skip/taken）与源码一致；成员表内容、顺序、数量均未错位。 |
| (c) pp 缓冲区复用致 token->sp 失效 | 排除 | 探针读到成员名 `name`、`len=4`，`sp` 文本可读；token 信息完整，不存在缓冲复用/悬空。 |

补充：诊断末尾 `[token: punct &]` 里的 `&` 不是失败成员名——成员名 token 在分支内已被 `g_ti++` 消费，
诊断打印的是游标后一个 token（与线索 1 一致：括号里的 token 不是那个成员名）。

## 4. cc.c 源码缺陷 还是 stage-1 生成码缺陷

**判定：stage-1 生成码缺陷**（缺陷位置在 cc.c 的代码生成后端；被生成出来的 i386 机器码算错）。

依据：

1. **C 源码表达式本身是合法、正确的 C 指针算术**。两处求下标的写法（`kernel_v25/extapp/cc.c`）：
   - 1925 行（`parse_type`）：`*stidx = (int)(d - g_st);`
   - 2504 行（`parse_typedef`）：`int st = d ? (int)(d - g_st) : -1;`
   在标准 C 中指针相减按元素个数返回，这里语义无误，不是源码笔误。

2. **同一源码用宿主 gcc 编译，行为正确**。`host_probe`（gcc 编出的宿主编译器）编译 `CC.C`
   输出 208,790 B 镜像、`OK -> /tmp/cc-host.ce`（`log-host-cc.txt`）；其 `parse_typedef` 机器码由 gcc
   生成，指针相减按 `sizeof(stdef_t)` 正确缩放，alias 下标为 1、2，不报错。

3. **同一源码经子集编译器自举生成的 CE 镜像，机器码算错**。`gen_binary` 的 `OP_MINUS` 分支
   （`cc.c:1633`）对左右操作数一律发裸 `sub ecx,eax`，没有任何按 pointee 大小缩放/除步长的处理：
   ```c
   case OP_MINUS: ob8(0x29); ob8(0xC1); e_mov_eax_ecx(); break; /* sub ecx,eax */
   ```
   于是 `d - g_st` 被当成两个 dword 的裸差，得到字节偏移 1952/3904。该错误只在自举链路里暴露：
   编译器编译它自己的源码、而自己源码里恰好存在 `指针 - 指针` 表达式。

4. **成员表构建路径无错**：`parse_struct_def` 登记的成员数量、偏移、名称都正确（探针 ST 表可证），
   问题只出在「结构体定位下标」这一步的机器码上。

修复方向（本次未实施，仅记录）：
- 代码生成侧：`指针 - 指针` 按元素大小缩放（差 / pointee 步长）；或
- 源码侧绕开指针相减：登记结构体时直接把数组下标写进 `stdef_t` / alias，查找时用下标而非指针差。

## 5. 最小复现（≤10 行）

`scratch/repro.c`（先注册一个占位结构体，让被测结构体成为第 2 个，暴露非零偏移）：

```c
typedef struct { int x; } dummy_t;
typedef struct { char name[32]; int fn; } mac_t;
static mac_t g_mac[8];
int ce_main(void) {
    int i;
    for (i = 0; i < 2; i++)
        if (g_mac[i].name[0]) return i;
    return 0;
}
```

两侧结果：

| 运行器 / 编译器 | 结果 | 日志 |
|---|---|---|
| `CC2_58.ce`（子集自举镜像） | 失败：`line 7: no such member [token: kind 2]`，`obj_st=1952 mn=name nmemb=0` | `log-cc258-repro.txt` / `log-probe-repro.txt` |
| `host_probe`（gcc 宿主编译器） | 成功：`image 501 bytes, OK` | `log-host-repro.txt` |

探针镜像下 repro 的 alias 表：

```
ST: [0=,n=1] [1=,n=2]
AL: [dummy_t,sz=4,st=0] [mac_t,sz=36,st=1952]
```

`mac_t` 正确下标应为 1，实际存成 1×1952=1952，与 `CC.C` 上的现象一致。

## 6. 证据清单（本目录）

- `log-cc258-cc.txt` — `CC2_58.ce` 编译 `CC.C` 原始失败输出。
- `log-probe-cc.txt` — 探针镜像编译 `CC.C`：base / obj_st / alias 表 / struct 表。
- `log-cc258-repro.txt` — `CC2_58.ce` 编译最小复现。
- `log-probe-repro.txt` — 探针镜像编译最小复现：alias `st=1952`。
- `log-host-cc.txt` — gcc 宿主编译器编译 `CC.C` 成功对照。
- `log-host-repro.txt` — gcc 宿主编译器编译最小复现成功对照。
- `scratch/repro.c` — 最小复现源码。
- `scratch/cc_probe.c` — 探针版编译器源码（仅诊断用；抬高了 `SRC_MAX/TOK_MAX/TOK_HEAP` 以容纳探针文本，**不是修复**）。
- `scratch/patch_probe.py` — 探针注入脚本。

## 7. 约束遵守

- 未修改 `kernel_v25/extapp/cc.c`（`git diff` 为空，仅本目录 `artifacts/` 为未跟踪证据）。
- 未 push；未起 QEMU；未 pkill 进程。
- 探针只落在 `artifacts/cc-native/20261210-1430/scratch/` 临时副本内。
