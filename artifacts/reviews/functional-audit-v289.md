# CatOS v2.89 主线合并后 — 只读功能/正确性全量审查报告

- 审查对象：仓库 `/home/user/Doubao/chats/38453665424926722/CatOs`，HEAD `26b08d5e`（catos_version 2.89），基线 `66c366bb`。
- 合并范围：`wt/cc-m1b`（float/double x87 + stdnoreturn + 宿主/客态定点）、`wt/l3`（宿主汇编器 as386 + CE01 packager + 构建钩子）、`wt/v289`（开机动画/登录视觉精修 + 指针抑制）。
- 审查方式：只读。未改任何源码、未 commit/push、未起 QEMU、未触碰 `artifacts/gate/v289final`；宿主侧校验产物仅落在 `/tmp` 与本报告。
- 审查日期：2026-12-19（Asia/Shanghai）。

## 结论

**有条件通过**。未发现 P0（必修）阻断缺陷；宿主侧编译级 + 模拟器运行级门禁全部通过（cc 一致性套件 337/337、L3 宿主汇编/打包测试 40/40、cc 自举定点 CC2==CC3、9 个 cc_std 头语法自检干净）。遗留问题集中在：少量注释/常量与实现不一致、两个窄边界的 FP 初始化语义、测试判定的健壮性、指针抑制状态机在影子合成路径上的一个小缺口。客态（QEMU ring3）链路本轮未复跑，不在本报告验证范围内。

---

## 一、问题清单

### P0（必修）

无。

### P1（应修）

无阻断性 P1。下列两项边界语义建议在后续迭代收口（不阻塞 v2.89 发布）：

#### P1-1 全局 FP 数组用整型常量初始化时位型不正确
- 文件:行号：`kernel_v25/extapp/cc.c:4341-4356`（全局数组初始化 `else if (fp)` 分支）。
- 触发条件：全局 `double a[2] = { 1, 2 };` 或 `float b[3] = { 0, 1, 2 };` —— 元素为整型常量表达式（非 FP 字面量）。
- 证据：该分支 `else { int v = cexpr_value(); ... g_data[b2..b2+3] = v; }` 只写低 4 字节；fp==2 的高 4 字节依赖槽位预清零（`cc.c:4235`）为 0，并未做 int→double 转换。结果：1.0 被存成 0x0000000000000001（非规格化极小值 ~5e-324），而不是 1.0。局部数组路径 `init_elem`（`cc.c:3357-3372`）走的是 `e_fp_conv(0, fp)`，行为正确；两条路径不对称。
- 现状覆盖：一致性用例 336/337 均为 FP 字面量初始化，未覆盖该边界，故套件不会报警。
- 修复建议：在全局数组 fp 分支的整型常量路径上，按目标 fp 类型把 `v` 经 x87 转成 IEEE 位型（复用 `e_fp_conv` 的整数→FP 序列），或在解析期把整型常量折叠为 FP 常量；至少在文档/报错里显式声明该限制。

#### P1-2 全局标量 FP 用整型常量初始化被拒，与局部不一致
- 文件:行号：`kernel_v25/extapp/cc.c:4238-4240`。
- 触发条件：全局 `double g = 5;`（标量、非数组、非指针）。
- 证据：`fp_const_at` 只接受 FP token（可选前导 `-`），遇到整型字面量返回 0 → `err_set("bad floating initialiser")` 并 `return`。而局部 `double f = 9;`（用例 310）经 `init_elem` 接受并转换。全局/局部两套解析口径不一致。
- 修复建议：与 P1-1 一并收口；全局标量路径允许整型常量并按目标 FP 类型转换，或在语言面差距文档中登记该限制。

### P2（建议）

#### P2-1 资源预算块内多条注释为旧值，与实现/新预算不一致
- 文件:行号：`kernel_v25/extapp/cc.c:44-79`（enum 预算表）、`kernel_v25/extapp/cc.c:4595-4596`（ce_main 分配注释）。
- 证据：
  - `cc.c:47` 注释仍写 “sym_t 84 B”，实际 `sym_t` 为 88 B（`name[28]` + 12 int + `dim[3]` = 28+48+12=88），表内 `1,400 * 88 = 123,200` 已正确。
  - `cc.c:58-60` TOK_HEAP 注释仍提 “~34K tokens / 36,000 留 ~2K / 512-token 静态缓冲”，现状为 44,000 / 256 静态兜底。
  - `cc.c:77` SYM_MAX 注释仍写 “1,152 留 ~128 / 10,752 B”，现状 1,400 / 123,200 B。
  - `cc.c:4595-4596` 仍写 “nine requests total 1,770,304 B … 321,696 B to spare”，实测新合计 2,078,848 B，余量 13,152 B（计算复核见下）。
- 修复建议：同步注释数字；避免后续按旧余量做资源决策。

#### P2-2 枚举内 `IMG_MAX = 393216` 为死常量，被 `#define` 遮蔽
- 文件:行号：`kernel_v25/extapp/cc.c:84`（enum 成员）vs `kernel_v25/extapp/cc.c:4427`（`#define IMG_MAX (256*1024)`）。
- 证据：enum 成员 393,216（384 KiB）在源码中无任何引用；`build_image` 实际使用的是 4427 行宏定义的 256 KiB（262,144）。两处同名常量并存易误读。
- 修复建议：删除 enum 内的 `IMG_MAX = 393216`，仅保留宏定义；或改名区分。

#### P2-3 一致性套件 reject 判定：编译器崩溃会被计为“拒绝通过”
- 文件:行号：`tests/cc_conformance/run.py:147-150`。
- 触发条件：负向用例（`expect: reject`）编译器段错误/abort（returncode ≠ 0）。
- 证据：`ok = not res["pass"]`，而 `res["pass"] = returncode==0 and size>0`；非零退出一律算拒绝通过，无法区分“干净报错拒绝”与“崩溃退出”。宿主模拟器异常（`run_ce_sim` 返回 `None`）在正向用例上会判失败，但负向用例根本不跑 sim。
- 修复建议：reject 路径增加诊断特征校验（必须出现 `cc:` 报错行且退出码为编译器约定的错误码，而非信号/非零杂态）；或单独统计崩溃类拒绝。

#### P2-4 ce_sim 不校验 x87 栈平衡，下溢/泄漏只在个别指令上抛错
- 文件:行号：`tests/ce_sim.py`（`op_x87`，约 587-685 行）。
- 证据：模拟器维护 `self.st` 栈；`fxch`/DE 算术在栈深 <2 时抛 `CeError`，但 `fstp st0`（DF D8）、`fld/fstp m32/m64`、`fild/fistp` 不做栈深审计。代码生成若 x87 栈不平衡（泄漏一项或缺弹一项），模拟器不会在退出点检测到栈残差。
- 修复建议：run_program 收尾时断言 `len(self.st) == 0`；对未在子集内的 x87 操作码保持显式抛错。

#### P2-5 指针抑制在影子合成态缺少旧位置回拷，潜在幽灵箭头
- 文件:行号：`kernel_v25/src/be_vbe24.c:479-484`（suppressed 的 show 钩子）、`kernel_v25/src/be_vbe24.c:500-507`（`gfx24_pointer_suppress`）。
- 证据：对照 `v24_mouse_cursor_hide`（`be_vbe24.c:467-474`）：`mc_restore()` 之后若 `dst_is_shadow()` 还会 `vbe24_shadow_blit_rect(ox,oy,...)` 回拷旧矩形。抑制路径（show 内 `mc_suppressed` 分支与 `gfx24_pointer_suppress(on=1)`）只做 `mc_restore()` + `mc_visible=0`，跳过了影子回拷；若当前帧正处于影子沉降态，旧箭头矩形理论上可能残留一帧。
- 旁注：头文件 `gfx24.h:75-79` 注释称 “No-op on non-vbe24 back-ends”，但实现未按当前后端 `active` 做门禁；非 vbe24 后端激活时该函数仍改 vbe24 私有静态态（实际无副作用，但注释语义略宽于实现）。
- 修复建议：抑制擦除路径与 hide 路径对齐，补上影子回拷；或在头文件注释中如实写明“仅作用于 vbe24 后端状态”。

#### P2-6 三元 `cond ? int : double` 混合臂未做转换（已登记缺口，复核确认）
- 文件:行号：`kernel_v25/extapp/cc.c:2924-2936`。
- 证据：三元两侧 FP 类型不同（一侧 int、一侧 float/double）时，代码不生成臂间转换；结果类型取 `max(bfp, g_ex_fp)`。`cc.c:2933-2935` 代码注释与 M1b 落地文档 `docs/developer/93-设计规格/kernel/cc-M1b-浮点落地-2026-12-19.md:35` 均已登记为已知缺口。同类型/同 fp 三元正常（用例 320 通过）。
- 修复建议：保持登记缺口即可；后续收口时按常用算术转换在两臂插入 `e_fp_conv`。

### NIT（建议清理，不影响正确性）

- `kernel_v25/extapp/cc.c:2530`：`g_ex_fp = g_ex_fp;` 冗余自赋值（OP_NOT 分支），可删。
- `kernel_v25/extapp/cc.c:84` 死枚举 `IMG_MAX` 见 P2-2。
- `tools/l3/packce.c:65`：`if (api > (uint32_t)img - 4)`，当 `img==0` 时 `img-4` 下溢为 `0xFFFFFFFC`；当前调用方镜像非空，边界无害，建议改写成 `api + 4 > img` 避免下溢。
- `tools/l3/as386.c`：ESP/EBP 基址的 SIB/disp 形式、`[ebp+disp]` mod=00 保留编码在注释（`as386.c:329-330`）中声明为 MVP 不支持；样本与测试未触及，建议在工具 README 中保留该限制说明。
- `include/cc_std/float.h` 无包含守卫（文档已注明，cc 侧预处理现状）；重复包含依赖单次摄入约束。

---

## 二、已核对无问题的清单

### 2.1 cc.c M1b 浮点实现（对应审查清单第 1 项）

- **x87 codegen 指令序列**：复核 `e_fp_conv`（int↔float↔double、float/double→int 截断）、`e_fp_bin`（faddp/fsubp/fmulp/fdivp）、`e_fp_cmp`（fxch + fcomip + fstp）、`e_fp_step`（±1.0）、`e_test_cond`（按位掩码判零，-0.0 清符号位后判 0）。栈在每条算子后平衡；x87 栈顶临时值不污染 EAX/ECX 整数模型。
- **值模型与栈 ABI**：float 在 EAX（4 B）；double 在 EDX:EAX（低:高，8 B）；double 实参占两个 dword，低 dword 在前（`push eax; push edx`，`cc.c:1606-1610`）；返回值 EDX:EAX；局部 double 按 8 字节对齐（`local_new`，`cc.c:1841-1844`）。
- **转换方向**：浮点→整数临时切截断（向零），`fldcw` 修改后恢复原控制字；int→FP 走 `fild`。未发现舍入方向写反。
- **字面量纯 32 位软解析**：`fp_parse_double` 用 4×16 位 limb，全程不依赖宿主 FPU/64 位整数；59 位尾数 + guard bits，超阈值钳制 DBL_MAX，下溢 flush 0；`f64_to_f32` 含 subnormal/溢出/NaN/Inf；`f32_to_f64` 规格化。科学计数法（e/E）解析链路在词法层（`cc.c:641-652`）。
- **结构体/数组/指针/多级指针路径**：`gen_lvalue` 维护 `obj_fp/base_fp/pdepth`；结构成员 `m_fp[]` 经 `st_member` 回填；多级指针解引用在 `g_ex_pdepth>=2` 时按指针链推进，FP 槽位在最末级解出。用例 314/315/316/317/326/335/336/337 模拟器运行值全部匹配。
- **复合赋值/自增自减/三元/逻辑**：`+= -= *= /=` FP 复合赋值三条路径（`*id` 目标、`id` 目标、解引用目标）均先存旧值再 x87 计算回存；`++/--` FP 走 `e_fp_step`，ecx 地址在步进中保持；`&& || !` 对 FP 操作数先 `e_test_cond` 再 setcc；三元同型正常。
- **预处理器 hbuf NUL 修复**：`cc.c:1221` `hbuf[hn]=0`，修掉多次包含（无守卫头）时读旧栈数据；`pp_load_file` 上限 `sizeof(hbuf)-1`，写终止符不越界。
- **资源预算自洽性（复核计算）**：
  - 堆九项合计 = 196,608 + 237,568 + 237,568 + 44,000×24 + 163,840 + 1,400×88 + 16×1,956 + 2×2,048×4 + 2×2,048×4 = **2,078,848 B** ≤ 2,092,000 B，余量 **13,152 B**（与 `cc.c:66` 表一致）。
  - 自举镜像实测 **252,209 B** ≤ 256 KiB（262,144 B），余量 **9,935 B**（定点产物，见下）。
  - 兜底静态缓冲缩小后（`g_ob_static/g_pp_static/g_data_static` 4096、`g_tok_static` 256、`g_sym_static` 24），`cc_alloc` 失败路径按真实 `sizeof` 回填 `*cap`，派生元素数不为 0；未发现回退缓冲缩小后的越界路径。
- **stdnoreturn / float.h 真摄入与负向报错**：`stdnoreturn.h` 真宏 `#define noreturn _Noreturn`；`parse_type` 只接受 `_Noreturn`，裸 `noreturn` 未包含头时报 `unsupported type or qualifier noreturn`（用例 331 拒绝）。`float.h` 枚举常量 + IEEE 常量被全局初始化路径摄入（用例 325 通过）。负向 FP 取模/位运算显式报错（用例 332/333 拒绝）。

### 2.2 测试判定与 L3 工具链 / 构建钩子（对应审查清单第 2 项）

- **ce_sim.py x87 子集**：覆盖 D8/DA/DB/DC/DD/DE/DF/D9；`fxch/fchs/fld/fstp/fldcw/fnstcw/fild/fistp/faddp/fsubp/fmulp/fdivp/fcomip`；0x66 前缀 16 位 mov；`run_program` 退出回传 `eax`。M1b codegen 发出的操作码全部在子集内；未发现编译器会发出而模拟器不识别的指令。
- **run.py / gen_cases.py 判定**：正向用例有 `exit: N` 时经模拟器比对 `rc==want`；`expect: reject` 用例要求编译拒绝；模拟器异常返回 `None` 不被当成 0。37 个 M1b 用例（301-337）元数据与生成器一致（`gen_cases.py:1252-1269`）。判定假绿点见 P2-3/P2-4。
- **as386.c 两趟汇编**：pass1 按 `inst_len/data_len` 算符号偏移，pass2 发射，最后解析 fixup；rel32 = `target - (base + insn_off + insn_len)`，绝对重定位写 VMA。指令长度估算与编码长度逐条核对（mov/lea/push/pop/add/sub/imul/and/or/xor/cmp/neg/not/jmp/call/jcc/ret/db/dw/dd）一致；样本 `l3hello.s` 汇编 + 打包由 `l3_assembler_test.py` 40 项断言覆盖。
- **packce.c CE01 头**：20 字节头布局 `magic[4] / entry / bss_size / api_offset / image_size`，与 `kernel_v25/include/ce.h:85-91` 记录结构、`cc.c build_image` 头字段顺序一致；镜像 ≤ `CE_MAX_IMAGE 0x40000`、bss ≤ `CE_MAX_BSS 0x40000`、`api_offset+4 ≤ image` 校验在位。
- **build_l3.sh / build.sh 钩子 / gen_builtin.py**：`build_l3.sh` `set -e`，宿主 gcc 编译 as386/packce → 汇编样本 → 从 sym 文件取 `api_slot` 偏移 → 打包到 `kernel_v25/extapp/bin/l3hello.ce`；`build.sh:250` 钩子 `|| echo WARNING` 不中断内核构建；`gen_builtin.py:83` 将 `/bin/l3hello.ce` 列入 OPTIONAL，文件缺失仅打印 note 跳过，不导致嵌入失败。路径拼接（ROOT/extapp/bin）两侧一致。未发现注入副作用或路径穿越。

### 2.3 v2.89 GUI 精修（对应审查清单第 4 项）

- **BU_DIM / 卡片高 308**：`bootui.c:51` `BU_DIM=0x7E8AA0`（#7E8AA0）；卡片 `cardW=384, cardH=308`（`bootui.c:616-617`）。卡片内部子块 y 坐标未动：头像 24(72)、用户名 106、副标 140、口令框 164(38)、错误行 208、按钮 238(40)，按钮底边 278 < 308，底部留白 30 B；纵向夹紧 `cardY+cardH > H-32` 与 `cardY < clockY+70` 双保险在位（`bootui.c:619-621`）。
- **pointer_suppress 状态机**：`gfx24_pointer_suppress(1)` 擦除现存箭头并置 `mc_visible=0`；`(0)` 解除，下一帧 show 钩子按鼠标状态重绘。主流程 `bootui.c:843-846`：开机动画前抑制、`bu_boot_play` 结束后解除，进登录界面前恢复指针；探针路径 `bootui.c:900-904` 停帧期间保持隐藏，结束后解除。未发现抑制态泄漏到登录/桌面；重入/多次调用安全（二次 `on=1` 仅在 `mc_valid` 时 restore）。
- **底色一致性**：`BU_BG_TOP=BU_BG_BOT=0x1E1E26`（`bootui.c:44-45`），48 条色带 lerp 后全帧中性灰；与桌面 TOK_DARK bg 0x1E1E26 对齐，不再使用深蓝黑渐变。wizard-first 首帧背景走同一 `bu_bg` 容器，口径一致。

---

## 三、验证命令与结果（宿主侧，只读/构建类）

| 命令 | 结果 |
|---|---|
| `git log --oneline 66c366bb..HEAD` / `git diff --stat` | 15 commits，85 文件，+55,403 / −549；范围与任务清单一致。 |
| `python3 tests/cc_conformance/run.py` | **337 cases / 337 PASS / 0 FAIL**。34 个带 `exit: N` 的 FP/头文件用例模拟器 rc 全部等于期望值；4 个 reject 用例（056 const 变异、331 裸 noreturn、332 FP 取模、333 FP 位运算）干净拒绝并带 `cc:` 诊断。（运行后已将 `results.md` 与 `.err` 跟踪文件还原到基线，未留改动。） |
| `python3 tests/l3_assembler_test.py` | **40 PASS / 0 FAIL**：寄存器/立即数/内存编码、db/dw/dd、rel32、绝对标签、CE01 头布局、limits 校验、坏 api 偏移拒绝路径全部通过。 |
| `sh tools/check_cc_std.sh` | **PASS**：9 个 cc_std 头（float/iso646/limits/stdalign/stdarg/stdbool/stddef/stdint/stdnoreturn）gcc `-std=c89 -pedantic -fsyntax-only` 无 error。注：该脚本只证明宿主 gcc 语法干净，不等于 cc 摄入证明。 |
| `sh tools/verify_bootstrap.sh --host --out /tmp/audit-v289-fp` | **PASS 定点成立**：CC2==CC3，size=252,209 B，md5=`e61728c7c87b1a675d08abfa8a3e6383`，sha256=`42e260cc78e0a1d1ea4b2076bdc2d8b4e7339a07f790df53123b6f3fdab23957`，与 M1b 落地文档记录一致；source 209,758 B / 42,240 tokens，code 177,631 / data 74,554 B。 |
| 资源预算复核（计算器） | 堆合计 2,078,848 B（余量 13,152 B）；镜像余量 9,935 B；与 `cc.c` 预算表一致。 |

环境：Ubuntu 11.4.0 gcc 11.4.0，Python 3.12.11；未起 QEMU、未写 ISO、未动 `artifacts/gate/v289final`。

---

## 四、未覆盖范围（本轮明确未验证）

1. **客态 QEMU ring3 链路**：`tests/cc_float_guest_probe.py`（浮点用例预期 exit 94）、`tests/l3_guest_probe.py`（l3hello 横幅）、`tests/cc_bootstrap_driver.py` 客态定点均未在本轮执行；宿主定点与客态定点字节级一致的结论沿用 M1b 落地文档证据，本轮未复跑。
2. **完整内核构建 / 开机视觉**：未跑全量 `build.sh`、未引导内核、未做开机/登录截图；GUI 精修仅做静态代码核对，审美与像素级还原未经运行验证。
3. **FP 边界语义**：NaN/Inf 比较的 unordered 三分、浮点→无符号转换、结构体内 double 成员 4 字节对齐、FP include 守卫、混合类型三元（P2-6）属已登记缺口，本轮未在硬件/模拟器上专项构造用例。
4. **ce_sim 与真实 x87 差异**：模拟器按 IEEE double 求值，未模拟 x87 80 位内部精度、异常标记栈与保留操作码；FLT_EVAL_METHOD=2 仅在 `float.h` 如实声明，未做硬件对照。
5. **L3 自举工具移植（M4-3/M4-4）**：as386/packce 目前为宿主 gcc 构建；其在 cc 子集内自-host 的可移植性不在本批合并范围。
6. **其他既有 B3 语言面缺口**（long long、union/bitfield、函数指针、可变参、嵌套初始化列表等）：一致性套件中基线标签为 FAIL 的用例现状已能编译过，但运行语义未验证；本报告不对这些历史缺口的正确性背书。
