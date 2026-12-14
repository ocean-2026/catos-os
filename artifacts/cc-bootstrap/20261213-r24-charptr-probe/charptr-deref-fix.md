# R24 第三刀：char*/unsigned char* 解引用按尺寸/符号扩展（落地，宿主链）

- 起跑接续：2026-12-13 16:17 后；补丁落主 `kernel_v25/extapp/cc.c`，未起 QEMU、未 push。
- 前置：本目录 `R24-charptr-probe.md` 记录基线复核与缺口定位。

## 1. 缺陷与修法

**缺陷**：unary `*` 解引用恒发 4 字节载值 `e_ld_eax_ptr()`（旧 cc.c:1675），`char *` / `unsigned char *` pointee 不按 1 字节尺寸与符号扩展；pointee 尺寸/符号性在 `p+1` 算术节点后被右操作数清零，解引用节点拿不到。

**修法（5 处等价改动）**

1. 新增全局 `g_ex_uns`，与 `g_ex_psz` 并行发布 pointee 的 unsigned 标志。
2. `gen_lvalue`：指针左值把 `obj_uns` 发布到 `g_ex_uns`（非指针置 0）。
3. `gen_postfix` 入口随 `g_ex_psz` 一并复位 `g_ex_uns=0`。
4. `gen_binary`：入口捕获 `luns=g_ex_uns`；`OP_PLUS`（指针 + 整数）回传 `g_ex_psz=lpsz; g_ex_uns=luns;`，保持 pointee 描述。
5. unary `*`：`g_ex_psz==1` 时按 `g_ex_uns` 选 `e_ldzx_eax_ptr()`（零扩展）/ `e_ldsx_eax_ptr()`（符号扩展）；其余仍 `e_ld_eax_ptr()` 4 字节载值。

不改动 int*/struct*/fptr* 的载值路径（`g_ex_psz != 1` 走原 4 字节）。

## 2. 门槛实测（补丁后宿主链）

| 门 | 实测 | 基线/判据 | 结论 |
|---|---|---|---|
| conformance 双跑 | 80 例 **78 PASS / 2 FAIL**，两遍剥离时间戳逐字节一致；仅 035-va-start、036-va-arg FAIL | 78/2 不回退 | ✅ |
| 固定点 `--host` / `--judge` | CC2==CC3，image **219,774 B**，md5 `5759f710fba833a5530ae6afd437c547`，sha256 `9e73c85ea8b3e6446fc4968b9a9a5df8a421aa8249b635ec6e20f3da241ff8f8`；code **130,437** / data **89,313** | 固定点不退化 | ✅ PASS |
| repro P1–P9 | **GREEN**；P3 自复现 `5759f710…` 字节一致 | P1–P9 GREEN | ✅ |
| 红线 | 029=**139** / 030=**0** / 070=**5**；p32 pa=**3** / pb=**7** | 139/0/5；3/7 | ✅ 钉住 |
| 差分 | **67/72**；红仍为 d22/d44/d49/d50/d51，既有 5 红零回退 | 基线 63/68 | ✅ |

## 3. 预算账（硬门槛）

- code：130,180 → **130,437**，**Δcode +257 B**（≤615 单刀上限、≤492 实额）。
- 落地后 code 余量：131,072 − 130,437 = **635 B**（≥400）；真自举余量同口径 **635 B**（≥300）。
- data：89,309 → **89,313**（+4 B）；image 219,513 → **219,774**（+261 B）。

## 4. 探针登记

| 探针 | 语义 | 基线 cc | 补丁 cc | gcc | 判定 |
|---|---|---:|---:|---:|---|
| `d69-char-ptr-plain-add.c` | `char *p=s; p=p+1; if(*p!=98)` | 1 | **42** | 42 | ✅ 转绿 |
| `d70-char-ptr-add-deref.c` | `*(p+1)!=98` | 1 | **42** | 42 | ✅ 转绿 |
| `d71-uchar-ptr-deref.c` | `unsigned char *p=&s[1]; *p!=200`（邻字节 238 防 4 字节载值侥幸） | 1 | **42** | 42 | ✅ 新例转绿 |
| `d72-char-ptr-step.c` | `char *q=p+1; *q!=98` | — | **42** | 42 | ✅ 新例转绿 |

对照否决实验留档：强制无条件字节加载曾回归 d48/d59/d62/d65（见 `R24-charptr-probe.md` §3.3）；本补丁按尺寸/符号条件化，未触发该回归。

## 5. 未覆盖 / 遗留

- `unsigned char` 指针经多级指针（`unsigned char **`）解引用的符号性链路未专门探针；`g_ex_uns` 随多级指针传播路径待后续补例。
- 浮点、9 头真摄入、套件 ≥300、035/036 va_arg 真实取参仍未做。
- NOT RUN：guest 固定点、`check_link_layout.py --strict`、内核重链、全量 14 门（未起 QEMU；guest run24b 证据不自动继承）。
