# R24 自举线：code 池回收扫描 + char* 解引用探针登记（宿主层，未起 QEMU）

- 起跑：2026-12-13 15:59:22（UTC+8）；分支 `p58/1212` @ `9591a85a`；工作树干净（仅未跟踪证据）。
- 本轮 cc.c **零改动**（md5 `26adc31580301a9f87faa36460052bf6` / 151,335 B 起跑复核一致）；只新增差分探针与本分析档。
- 隔离：宿主 shim 链，不起 QEMU、不依赖 ISO、不 push、未碰 main / catos-merge。

## 1. 基线四态复核（未改代码前实测，对齐冻结基线）

| 门 | 实测结果 | 基线口径 | 结论 |
|---|---|---|---|
| conformance 双跑 | 80 例 **78 PASS / 2 FAIL**，两遍剥离时间戳逐字节一致；仅 `035-va-start`、`036-va-arg` FAIL（`undeclared name va_list`） | 78/2 | ✅ 零回退 |
| 宿主固定点 `--host` / `--judge` | CC2==CC3，size **219,513**，md5 `a88492d55324adc08574ee36367ff81b`，sha256 `3d031154c7e9a72706962e37f16b2d9874f3b5c2f746916775f043545561b3cf`；code **130,180** / data **89,309** | 同基线 | ✅ PASS 不退化 |
| repro P1–P9 | **GREEN**（P1/P2/P3/P4/P5/P6/P7/P8/P9 全 PASS，P3 自复现 `a88492d5…`） | P1–P9 GREEN | ✅ |
| 红线 | 029=**139** / 030=**0** / 070=**5**；p32 探针 pa=**3** / pb=**7** | 139/0/5；3/7 | ✅ 钉住 |
| 差分探针 | 基线 **63/68**，红：d22、d44、d49、d50、d51 | 63/68 | ✅ 既有红无新增 |

证据：`../20261213-r24-baseline/fp/host-fixedpoint.txt`、`diff-baseline-63of68.txt`。

## 2. code 池回收静态扫描结论

- 全量扫描 cc.c：147 个 `static` 函数、`#define` 宏、顶层全局/静态变量，**无定义-only / 传递孤儿残留**（前两轮死码波次已摘净：R19-刀7 三组共 1,039 B、R19-刀9 复查无新增）。
- 已套路回收助手均已落地：`e_compound` / `e_bin_ecx` / `e_imul_ecx` / `e_store_sz` / `e_mov_eax_sp`·`e_mov_ecx_sp` / `peek_op` / `sym_lookup`（见交接 manifest 12 刀清单）。
- 现存裸 opcode 旁路仅 1 处（`call [eax+disp]` 非既有助手，不构成回收）。
- 历史勘察 S-a（三路解引用/复合路径合并）、S-b（按尺寸载值助手，带 `uns` 维度）、S-c（普通/复合 binop 表合并）仍属**语义风险候选**，需专窗跑两遍 conformance + 固定点 + P1–P9 全绿才能落地，本轮不动。
- 结论：**安全的静态死码/等价改写回收本轮已尽**；要再腾 code 余量，只能走 S-a/S-b/S-c 结构合并（需回归门）或先做语言面缺口的小补丁后统算预算。

## 3. char* 指针算术 / 解引用缺口（T-2026-12-13-01 遗留独立缺口）

### 3.1 新增探针（tests-only，自动进 `diff.sh` 的 `d*.c` glob）

| 探针 | 源码要点 | cc rc | gcc rc | 判定 |
|---|---|---:|---:|---|
| `d69-char-ptr-plain-add.c` | `char s[4]; char *p=s; p=p+1; if(*p!=98)…` | 1 | 42 | **NO（红，新登记）** |
| `d70-char-ptr-add-deref.c` | `char s[4]; char *p=s; if(*(p+1)!=98)…` | 1 | 42 | **NO（红，新登记）** |

登记后差分 **63/70**：既有 5 红（d22/d44/d49/d50/d51）原样保留，未回退；新增 d69/d70 两条红。

### 3.2 根因定位（scratch 插桩，宿主链）

- 现象拆分：
  - `char *p=s; return *p;` → rc=97（`'a'`，低字节碰巧正确）；
  - `char *p=s; p=p+1; return *p;` → rc=98（`'b'`，低字节碰巧正确）；
  - 但直接比较 `*p!=98` / `*(p+1)!=98` → rc=1；先落临时变量 `char x=*p; if(x!=98)` → rc=42（赋值截断掩盖了缺陷）。
- 根因：unary `*` 解引用恒发 **4 字节载值** `e_ld_eax_ptr()`（`mov eax,[eax]`，cc.c:1675），不按 pointee 尺寸选 1 字节 `movzx/movsx`。char pointee 4 字节载值把相邻字节带进 eax，与常量比较即错；`return *p` 只取低字节所以侥幸正确。
- 插桩（`CC_HOST` 调试，scratch `cand3.c`）：进入 `*` 节点时 `g_ex_psz=0`——指针 pointee 尺寸在 `p+1` 算术后已丢失；`gen_binary` 入口 `lpsz` 对 char* 本地也读到 0，说明尺寸传播链路在 lvalue → 算术 → 解引用之间断了。

### 3.3 否决 / 待定方案（scratch 实测，未进主干）

| 方案 | scratch code | 回归 | 结论 |
|---|---:|---|---|
| 强制字节加载（`e_ldsx_eax_ptr()` 无条件，cand2） | — | **回归 d48 / d59 / d62 / d65**（基线 42 → −11/1）；int* 解引用被错压成单字节 | ❌ 否决 |
| 条件化按 `g_ex_psz==1` 字节加载 + PLUS 回传 `lpsz`（cand） | 130,272，**Δcode +92 B**，data 89,309 不变 | 条件未命中（star 处 `g_ex_psz=0`），d69/d70 仍 rc=1；行为≈基线，属死分支 | ⚠️ 传播未打通，不落；Δ+92 仅为参考上界 |

### 3.4 下一轮待办（设计后再算预算）

1. 打通 pointee 尺寸传播：本地指针 lvalue publish 的 pointee 尺寸经 `+/-` 算术带到解引用节点；`uns`（unsigned char 零扩展）需一并透传，不能默认符号扩展。
2. 解引用按尺寸选 `e_ldzx/ldsx/ld_eax_ptr`；先在 scratch 跑全量 70 探针 + 两遍 conformance + 固定点 + P1–P9，确认 d48/d59/d62/d65 不回归、d69/d70 转 42，再估 Δcode 是否落在 ≤492 B 实额内。
3. 未决项：`unsigned char *` 指针解引用的零扩展路径，本轮无探针覆盖，落地前补一条差分探针。

## 4. 本轮门禁口径（cc.c 零改动）

- conformance / 固定点 / repro / 红线 / 差分均沿用 §1 基线实测；探针新增不进 conformance 套件、不影响固定点产物。
- guest 固定点、内核重链、`check_link_layout.py --strict`、全量 14 门：**NOT RUN**（本窗未起 QEMU；guest `.24` 实测证据见 `../20261213-guest-fixture/run24b/`，不自动继承到后续刀）。
- 未 push；未改 main；未碰 `/home/user/work/catos-merge` 与其它 agent 工作树。
