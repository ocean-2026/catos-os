# T-2026-12-12-05：局部 `char *p="str"` 间接下标运行时段错误（既存真 bug）

- 发现日期：2026-12-12
- 截止日期：2026-12-14（2 天 SLA，按既有规则）
- 类别：**真 bug（运行期崩溃）**，非本轮差分修复引入；修复前基线 `1436c83` 同崩
- 状态：未修，待深挖指针重载/解引用路径；code 余量有限，修前先估 Δcode

## 现象

探针 `p58`（`artifacts/cc-bootstrap/diff/probes/p58.c`）：

```c
int ce_main(int argc, char **argv) { char *p="ab"; return p[0]+p[1]; }
```

- gcc 原生参考：返回 **195**（'a' 97 + 'b' 98）。
- cc 编译：**通过**（`.ce` 正常产出，code 90 B / data 3 B）。
- `ce_native32 --exitval` 运行：**段错误，rc=139**。

编译期无诊断，崩溃发生在指针槽重载 + 下标解引用阶段。

## 最小复现步骤（宿主链，不起 QEMU）

```sh
cd /home/user/work/catos-cc-boot

# 1) 参考
gcc artifacts/cc-bootstrap/diff/ref_main.c \
    artifacts/cc-bootstrap/diff/probes/p58.c -o /tmp/ref_p58 && /tmp/ref_p58; echo "gcc=$?"
# 期望 gcc=195

# 2) cc 编译 + 原生运行
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c \
    kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o /tmp/cc_host
/tmp/cc_host artifacts/cc-bootstrap/diff/probes/p58.c /tmp/p58.ce
tests/ce_native32 --exitval /tmp/p58.ce; echo "cc=$?"
# 实测 cc=139（段错误）
```

对照：全局/静态指针数组 + 二次下标（conformance 072/073）路径可用；崩溃集中在**局部标量 char 指针 = 字符串字面量**这一形态。

## 可疑代码位置（行号以 HEAD `07601a9` 的 `kernel_v25/extapp/cc.c` 为准，根因待定位）

- `cc.c:1344–1354` — `gen_postfix`：`TK_STR` 分支经 `e_data_addr(o)` 把字符串数据段地址放进 eax。
- `cc.c:1148` — `gen_load`：局部 `SY_LVAR` 且 `is_ptr` 时 `e_mov_eax_ebp(s->off)` 重载指针槽。
- `cc.c:1267` / `cc.c:1319–1332` — 指针下标解引用：`e_ld_eax_ptr()` 路径（`mov eax,[eax]`）。
- `cc.c:2347–2356` — `gen_local_decl` 标量指针初始化 else 分支：`gen_assign_expr()` 求值 → 压栈 → `lea ebp,off` → 弹 ecx → 4 字节存槽。

排查方向（建议）：
1. 局部指针槽存的是否为正确的数据段重定位地址；重载后 eax 是否仍是该地址。
2. 下标链 `p[0]` 对 `SY_LVAR is_ptr` 是否多解引用/少解引用一层，导致跳到错误地址。
3. 字符串字面量在局部指针形态下的重定位表项（`g_drel` / `g_rel`）是否被正确回填。

## SLA 与约束

- 2026-12-14 前修复或给出“需抬预算/改语义”的结论；修前跑完整门禁（两遍 conformance 逐字节一致 + 固定点 CC2==CC3 + repro P1–P9 + 差分 63 例 Y 不回退）。
- 若修复 Δcode 超出现余量（当前余 1,105 B），先登记外推账单，不硬塞。
- 本轮未改动该路径；variadic / int64 / bitfield 边界不变。
