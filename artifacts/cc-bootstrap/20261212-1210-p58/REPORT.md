# p58 段错误根因复核 + 修复（T-2026-12-12-05）+ #52/#55 关闭复核

- 验证树：`/home/user/work/cc-p58`，临时分支 `p58/1212`，基线 detached `d839cd9`（未 push）
- 口径：纯宿主链，未起 QEMU；未动 `catos-merge` / `feat/cc-bootstrap2` / 主干 `catos-cc-boot`。

## 1. 复现（修复前）

探针 `p58.c`：

```c
int ce_main(int argc, char **argv) { char *p="ab"; return p[0]+p[1]; }
```

| 侧 | 结果 |
|---|---|
| gcc 原生参考 | rc **195**（'a' 97 + 'b' 98） |
| cc 编译 | 通过，code 90 B / data 3 B / image 117 B |
| `ce_native32 --exitval` | rc **139**（段错误） |

基线 `1436c83` / 合并树 `d839cd9` 同崩，属既存 bug，非本轮回归。

## 2. 三环定位（结论：错在“局部指针槽存槽宽度”环，不是地址/偏移环）

逐环排查：

1. **初始化（字面量该存数据段地址还是偏移）**——`gen_postfix` 的 `TK_STR` 分支经 `e_data_addr(o)` 发 `mov eax, imm32`，并登记进代码重定位表 `g_rel`；`fixup_code` 把它补成 `CE_LOAD_BASE + code + data_off` 绝对地址。旧镜像反汇编第 0x22 行：`b8 5a 00 00 02` = `mov eax, 0x0200005A`（`CE_LOAD_BASE=0x02000000` + code 90 + data_off 0），**地址计算正确，基址已加**。排除“只存偏移没加装载基址”的假设。
2. **从槽里装载指针**——`gen_load` 对 `SY_LVAR is_ptr` 走 `e_mov_eax_ebp(off)` 重载 4 字节槽，指令路径正确。
3. **下标解引用（先取址还是先取值）**——`p[0]` 先 `mov eax,[槽]` 取指针，再加索引、`movsx eax,[eax]` 解引用，顺序正确。

**真正出错点**：局部标量初始化的存槽宽度守卫（`kernel_v25/extapp/cc.c` 旧 2345 行）：

```c
if (!is_arr && sz == 1) e_st8_eax_ptr(); else e_st_eax_ptr();
```

守卫只看 `sz==1`，**漏看 `ptr`**。`char *p` 是指针槽（`ptr=1, sz=1, is_arr=0`），却选中字节存槽 `88 08`（`mov [eax],cl`），只写了低字节（cl=0x5A），高 3 字节留在未初始化的栈垃圾里。重载时 `mov eax,[ebp-0xc]` 读出“垃圾高 3 位 + 0x5A”的野指针，解引用即段错误。

### 旧/新镜像对照（p58 槽存储指令）

| 版本 | 槽存指令（文件偏移 0x2f） | 含义 | 结果 |
|---|---|---|---|
| 修复前 | `88 08` | `mov [eax],cl` 字节存，指针槽只写低字节 | 野指针，rc 139 |
| 修复后 | `89 08` | `mov [eax],ecx` 双字存，4 字节指针完整落槽 | rc 195 |

## 3. 修复与 Δcode

改动（`cc.c` 单行守卫补 `!ptr`）：

```c
if (!is_arr && !ptr && sz == 1) e_st8_eax_ptr(); else e_st_eax_ptr();
```

- 字节存槽仅用于“非数组、非指针、`sz==1`”的字符标量；指针槽恒 4 字节存。
- **Δcode +42 B**：129,967 → **130,009 / 131,072**（余 1,105 → **1,063 B**）；data 89,316 不变；tokens 30,008；源码 149,825。
- 远低于 200 B 动手阈值；未新增函数、未引入新类型节点。

## 4. 门禁（修复后，宿主链）

| 门 | 结果 | 证据 |
|---|---|---|
| conformance 两遍 | **75 PASS / 5 FAIL**，剥离时间戳逐字节一致；FAIL = 016/017/034/035/036 | `logs/conformance-pass1.md` / `pass2.md` |
| 自举固定点 | **CC2==CC3 PASS**，image **219,349 B**，md5 `d2fa6f42961484b1df1d80e23f742da7`，sha256 `50740de93a48225a3e6cd8698675674870a834ed9e4ae3eaad5e77205af2b533` | `fp/host-fixedpoint.txt` |
| repro | **P1–P9 GREEN**，P9 返回 **3**，P3 同源 PASS（`d2fa6f42…`） | `repro/repro.log` |
| 差分探针套件 | **64/68** 一致；剩余 4 例为既有限制：p36（3-D 嵌套花括号拒绝）、p40（字面量直接下标拒绝）、p47（fptr 数组声明符拒绝）、p60（`\x` 转义未解码）；p58 已翻绿 | 探针源见主干 `artifacts/cc-bootstrap/diff/probes/` |

字符标量 / unsigned char / 局部 char 数组回归点：`char c=65`→65、`unsigned char c=200`→200、`char s[]="ab"`→97，均与 gcc 一致。

## 5. #52 / #55 关闭复核（问题清单本体未改，结论供用户判定）

### #52 固定点未验证 → **可关**
- 证据：本树固定点 **CC2==CC3**，size/md5/sha256/逐字节全一致（`fp/host-fixedpoint.txt`，verdict PASS）。

### #55 CC2 自编译在 `line 31: SRC_MAX [token: id 'typedef']` 失败 → **不复现，可关**
- 复跑方式：stage2 由 `ce_native32` 运行 CC2.CE 自编当前 `cc.c`（`/CC.C` → `/BIN/CC3.CE`）。
- `fp/host-stage2.log` 前 8 行（前 40 行内无任何 error / `line 31` / `SRC_MAX` / `typedef` 诊断）：

```
CatOS cc -- tiny C compiler (target one)
--------------------------------------
heap: code 131072 src 172032 tok 32500 data 131072 sym 1024 st 16
source: /CC.C
  149825 bytes, 30008 tokens
  code 130009 B, data 89316 B
  image 219349 bytes
OK -> /BIN/CC3.CE
```

- `cc.c:31` 现为 `#include "ce_abi.h"`（`#ifdef CC_HOST` 块内）；旧的 `SRC_MAX`/`typedef` 解析诊断在现行解析器上不再触发。

## 6. 边界声明

- 未 push、未碰远端；未编辑 `docs/developer/90-待办/全局待办总表.md` 与问题清单；未起 qemu；guest 侧门禁仍 NOT RUN。
- 既有限制（int64、va_arg、位域掩码、浮点真值、p36/p40/p47/p60 四类解析/转义缺口）不在本修复范围。
