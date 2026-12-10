# #56 落库 + 宿主 7 例复跑（2026-12-10 12:12–12:2x，feat/cc-bootstrap2，纯宿主）

本轮**未占 QEMU**，全部为 gcc 宿主构建 + `tests/ce_sim.py`。

## 一、落库动作（两个 commit）

| commit | 内容 |
|---|---|
| `0907e46` | `chore(cc)`: 把 main 的 **#53**（`gen_assign_expr` 里 `g_star_no_load = 0`）与 **#54**（call 结果 `->member` 的 `first_arrow`）同步进 `feat/cc-bootstrap2` 的 `kernel_v25/extapp/cc.c` |
| `c842602` | `fix(cc): #56 复用原型符号，消除先原型后定义的错跳` |

**为什么要先同步 #53/#54**（实测，不是推理）：分支 `cc.c` 停在 #53 之前，用它编出的 CC2 **两条路径都在启动时死**：

```
C1..C6 × cc2_branch.ce / cc2_branch_fix.ce
[ce_sim] ERROR: read32 outside user memory at 0x00000000 (esp=0x0227fd98, pc=0x02018eaf)
```
`pc=0x02018eaf` 正是 #53 的 `pp_putc` 折叠点（`if (*o>=cap)`→`if (o>=cap)`），说明"分支缺 #53 ⇒ CC2 连解析都进不去"，此时无法评估 #56。同步后（同一 ISO 级源码链）才跑通下面的 7 例。

## 二、7 例修前/修后（宿主 `ce_sim`，两种路径都给）

**路径 A：gcc 编出宿主编译器自身**（`pp.c` 重定位对照，`recon/pp_*.asm`）

| 编译器 | 产出的 `pp.ce` 里 `a()` 的 `call` 目标 |
|---|---|
| 修前（main cc.c / 分支 HEAD） | `200000e: call 0x2000005` ← 跳回 **a 自己**（b 的原型 addr=5） |
| 修后（main+#56 / 分支 `c842602`） | `200000e: call 0x2000020` ← **b 真入口** |

`ce_main` 调 `a` 在两版都是 `0x2000005`（a 无原型），说明修法只动"有原型"的那条路径，没有连坐。

**路径 B：CC2 镜像**（`cc2_main.ce` = 修前 207,402 B/`6dace84d…`；`cc2_feat.ce` = 修后 207,558 B/`cefa346a…`）

| 用例 | 修前 | 修后 |
|---|---|---|
| C1 `int f(void){return 1;}` | line 1: `expected ; after declaration [id 'f']` | **line 2: `no ce_main`** |
| C1B `int f(){return 1;}` | line 1 同上 `[id 'f']` | **line 2: `no ce_main`** |
| C2 `static int f(void){…}` | line 1 `[id 'int']` | **line 2: `no ce_main`** |
| C3 `typedef unsigned char u8; u8 g; f` | line 1: `expected ; [id 'char']` | **line 4: `no ce_main`** |
| C4 `static int f(int a,char **b)` | line 1 `[id 'int']` | **line 2: `no ce_main`** |
| C5 三 enum（含 33554432 / 139264） | line 2 `[id 'int']` | **line 3: `no ce_main`** |
| C6 三 typedef + enum | line 1: `expected ; [id 'int']` | line 4: `unsupported type or qualifier api_t [punct *]`（该用例用了 `api_t`，freestanding 无此 typedef ⇒ **正常诊断**，不是回归） |

⇒ **6/7 从"第 1 行语法错"变成"只报 `no ce_main`（语义要求）"**，第 7 例推进到真正的类型名解析处。
`cc2_feat.ce` 与前一轮独立构建的 `cc2_main_fix.ce` **md5 完全一致**（`cefa346a…`）⇒ 构建可复现。

## 三、CC3（`cc2==cc3` 固定点）状态

**未出结果。** 首次后台跑（默认 `ce_sim` 上限 300 万步，200 KB 源码撞上限），改 80M 步重跑时机器重启、`/tmp` 被清空，日志与镜像都没留存；本轮已用落库后的 `cc2_feat.ce` 重新起后台（上限 9000 万步），**开跑时间 12:16，本轮回复时仍在运行，无日志输出**。因此本轮不写"固定点推进"，只记**未判定**。

## 四、给门禁轮的验证需求（我不起 QEMU）

1. `cc.c` 已改 1 处（`kernel_v25/extapp/cc.c` 函数定义分支 4 行），**属源码语义改动**，按规则需 `check_link_layout.py --strict` RC=0 + **全量 14 门**（不许 `--subset`）。
2. 复跑 `sh tools/verify_bootstrap.sh --src kernel_v25/extapp/cc.c --out artifacts/cc-bootstrap/... --iso kernel_v25/catos.iso`（真实模式）：判据是 stage1 OK、`CC2.CE` 生成、**stage2 不再崩在 `0x02018ec7`**、`CC3.CE` 生成且与 `CC2.CE` size+md5 相等。
3. 预期 `CC2.CE` 尺寸会变（宿主侧对照 207,402 → 207,558，+156 B），**md5 必变**，属正常。
4. 若 stage2 仍崩，按 013 的结论优先查 `0x02018ec7` 那条（`parse_program` 的 `while (cur()->kind != TK_EOF && !g_err)`，属 #54 类多解一层）；#56 已排除"错跳"这一来源。

## 五、复现命令

```sh
# 修后宿主编译器
gcc -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include tests/host_shim.c \
    kernel_v25/extapp/cc.c -Wl,--allow-multiple-definition -o host_feat
./host_feat kernel_v25/extapp/cc.c cc2_feat.ce         # 207558 / cefa346a…
# 7 例
python3 tests/ce_sim.py cc2_feat.ce /SRC/C1.C /BIN/C1.CE --file cases/C1.c /SRC/C1.C
# 重定位
./host_feat cases/pp.c pp.ce && tail -c +21 pp.ce > pp.bin
objdump -D -b binary -m i386 --adjust-vma=0x2000000 pp.bin | grep call
```

## 产物

- `proposal/fix-56-landed.diff`、`cases/{C1..C6,pp}.c`、`recon/{pp-branch,pp-branch_fix,pp-main,pp-main_fix}.asm`、`recon/7cases-4images.tsv`、`recon/images.md5`、`recon/build_*.log`
