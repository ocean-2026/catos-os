# R39 fptr 链尾四段 —— ①②③ 宿主绿；④ d44 留档；B/C 客态门待 QEMU

- 分支 `p58/1212`；基线（R38 后）code **133,150** / data **89,477**，code slack **6,114 B**。
- 原型 `cand.c`（A+B，edx 保存版）；`aonly.c`（仅 A 声明符）；`.ce` 产物 gitignored。

## 1. 分段实测（native32 rc，gcc 对照）

| 段 | 探针 | 结果 | rc |
|---|---|---|---:|
| ① 成员 fptr 调用 | d22-struct-fptr-member | ✅ yes | **42** |
| ① 成员 fptr 调用 | d49-l1-member-call | ✅ yes | **42** |
| ② 成员 fptr 重赋值 | d50-l1-member-assign-other | ✅ yes | **42**（`b.fp=add; b.fp=mul;` 存值复用既有成员路径） |
| ③ `->` 调用 | d51-l1-arrow-call | ✅ yes | **42** |
| ④ 双指针下标 | d44-double-star-idx | ⛔ NO（留档下一轮） | rc=1，`expected ; [` `[` `]` |

差分全量 **71 yes / 1 NO**（仅 d44）；d48/d59/d62/d65 零回归。

## 2. 改动（两处，cc.c +44 行）

- **Patch A 声明符**（`parse_struct_def`）：`int (*fp)(int,int)` 识别 `(*name)(params)`：吞 `*`、取名、吞 `)`、按括号深度跳过形参表；登记 4-B 指针槽（mptr=1, msz=4）。
- **Patch B 成员/箭头尾调用**（`gen_postfix` 末）：lookahead 过 `.m`/`->m` 后缀确认尾随 `(`；`gen_lvalue(s,0)` 走成员链到槽地址，**edx 跨实参求值保存**（免栈槽配平），`push_args` 后弹回地址、`e_ld_eax_ptr` 取 fptr、`call eax`；`add esp,n*4` 清实参，无额外栈槽。

### 踩坑留档（勿重推）
- 第一版把槽地址压栈保存、实参后从 `[esp+n*4]` 取回 → native32 rc=139 段错误（栈槽/实参偏移配平出错）。
- 改 edx 空闲寄存器保存后 rc=42。**禁止**再走栈保存槽地址方案；push_args 会 clobber eax/ecx，edx 为当前空闲 scratch。
- 早期把尾调用判断放在 `gen_lvalue` 之后（cur=DOT），漏判；须先 lookahead 确认 `(.m|->m) (` 再进链。

## 3. 实测码量（宿主固定点链 CC2==CC3）

| 原型 | code | data | Δcode | Δdata | 固定点 |
|---|---:|---:|---:|---:|---|
| 基线 main | 133,150 | 89,477 | — | — | PASS |
| A-only（声明符） | 133,807 | 89,529 | +657 | +52 | PASS |
| A+B 落地版（edx） | **134,486** | **89,540** | **+1,336** | **+63** | PASS |

- 落地版固定点 md5 `90a05062c95108a399665f4f8d2d162f`，sha256 `0a3808bd…511406`，image 224,050 B，CC2==CC3 字节一致。
- 余量：code 余 **4,778 B**（≥400）；Δcode 1,336 < 3,000 闸。后续 sizeof ≈+426、typedef 250–450 额度预留。

## 4. 宿主门（A 段，已绿）

- 固定点 CC2==CC3 PASS（上）；repro **P1–P9 GREEN**，P3 CC2 自复现字节一致。
- conformance **285 PASS / 15 FAIL**（与 R38 基线同，零新增 FAIL）。
- 差分 71 yes / 1 NO（d44）；layout strict OK；035 rc=1、036 rc=2（未变）。

## 5. 客态门（B/C）—— ENV-NOTRUN 待 QEMU 隙

- B 客态固定点、C 全量 15 门 + payload：本轮未跑——QEMU BUSY（pf-ctrl pid 11819，端口 4720；GUI corner 11769 排队）。按纪律不抢占、不 `pkill -f qemu`，待单隙 ≤15 min 跑完即 RELEASED。
- 待补：客态 judge rc=0；allocprobe/heaptest 4/4；C 段 ce/e3/vprobe + pixel/drag/dedup/kinds/stack-*/link；payload MATCH；红线 029/030/070、pa3/pb7 复跑。
- 本轮 **未判客态 PASS**；B5 继续分表，不写 PASS。

## 6. ④ d44 缺口（下一轮）

`(*pp)[1]=8`：括号解引用 `(*id)` 特殊块（gen_postfix 1447–1510）返回普通右值/解引用值，未把尾随 `[1]` 下标链交还 gen_lvalue 的 LSB 循环。属指针链索引，与 fptr 调用不同 codegen。起手式：解引用块产出被指址后，把未消费的 `[i]` 后缀交给既有下标链（参考 d19-ptr-array-elem 工作路径），再走赋值存值。
