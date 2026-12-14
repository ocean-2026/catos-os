# p32 待命落地包（函数指针数组 · 常量下标间接调用）

> **状态：待命，未落地主干。** 本包在 detached scratch worktree 内完整跑通全套门禁后封存为 `p32-landing.patch`，**只进 artifacts，不进主干 commit**。
>
> **合规警示：本包整刀 Δcode = +791 B，破现行「单刀 ≤350 B」保护线**（余量 525 B 过 ≥400 余量线，但单刀线未过）。是否 apply 取决于上级/用户对口径的修订或一次例外批准；本侧不自行破规则。

## 1. 基线

- 仓库：`/home/user/work/cc-p58`，分支 `p58/1212`
- 基线 commit：`7a977db`（H12 回退证据提交，主干当前 HEAD）
- 基线实测：code **129,756** B / 池 131,072 / 余 **1,316** B；data 89,346 B；image **219,126** B；固定点 md5 `d6b036141f6987e02bea9fbf5071fa70`；conformance **76 PASS / 4 FAIL**（016/017/035/036）；repro P1–P9 GREEN。

## 2. 改动点（`kernel_v25/extapp/cc.c`）

两处，均在 H12「既有直调路径扩展」结构内（不新增平行分支、不复用压参/清栈逻辑）：

| # | 位置（基线行号） | 函数 | 改动 |
|---|---|---|---|
| A | `cc.c:1253` | `gen_lvalue` | 帧窄化：基址路由在原 `SY_LVAR` lea 之后补一条 `else if (s->kind == SY_FPTR && s->off != 0) e_lea_eax_ebp(s->off);`，使本地 fptr 数组槽走 ebp 相对取址（`fa[0]=add` 写槽必需）。隔离实测仅 **+129 B**。 |
| B | `cc.c:1578–1602` | `gen_postfix` | 既有 SY_FPTR/指针直调分支内加「可选常量下标」：先探测 `[` + `TK_NUM` + `]` + `(`，命中则吞 `[ k ]`、`idx=ix->num`；`push_args()` 后按 `idx >= 0` 走 `e_mov_eax_ebp(s->off + idx*4)`，否则落原 `gen_lvalue(s,1)`，再接 `FF D0`（call eax）与 `e_add_esp(n*4)`。 |

支持形态：本地 fptr 数组、**整数常量**下标、紧跟 `(`（`fa[0](1,2)`、`fa[0]()`）。
**不支持**：变量下标 `fa[i]`、全局 fptr 数组下标；未扩成通用后链。

## 3. 实测增量（scratch 双改树，复现一致）

| 指标 | 基线 | 落改后 | Δ |
|---|---|---|---|
| code | 129,756 | **130,547** | **+791 B** |
| image | 219,126 | **219,917** | **+791 B** |
| data | 89,346 | 89,346 | 0 |
| tokens | 29,981 | 30,120 | +139 |
| 余（131,072 − code） | 1,316 | **525 B** | −791 |

增量拆分（H12 隔离实测）：帧窄化 A = **+129 B**；扩展本体 B = **+662 B**（130,547 − 129,885）。

## 4. 预期落完四项值

| 项 | 预期值 |
|---|---|
| code | **130,547 B** |
| 余量 | **525 B**（池 131,072） |
| conformance | **76 PASS / 4 FAIL**（016-long-long、017-unsigned-long-long、035-va-start、036-va-arg，与基线一致） |
| 固定点 md5 | **`9afaa94db5b63f73093c1c3b0dfc9b39`**（image 219,917 B；sha256 `e8444d83264da0d7dc145438529691cb2eb345f2a13edd07b98eae53c00e008b`） |

## 5. 验收命令（apply 后逐条跑）

```bash
# 0) 应用补丁（仅限批准落地后执行）
git apply artifacts/cc-bootstrap/20261212-h13-p32pkg/p32-landing.patch

# 1) 宿主固定点：CC2 == CC3，逐字节一致
sh tools/verify_bootstrap.sh --judge --out /tmp/p32-land-fp

# 2) conformance 双跑，剥离时间戳后逐字节一致；结果应为 76/4
python3 tests/cc_conformance/run.py
cp tests/cc_conformance/results.md /tmp/land-r1.md
python3 tests/cc_conformance/run.py
diff /tmp/land-r1.md tests/cc_conformance/results.md   # 应无差异

# 3) repro P1–P9
CC2=/tmp/p32-land-fp/CC2.CE sh tests/cc_bootstrap_repro/repro.sh

# 4) 目标探针运行值：pa=3，pb=7
#    030-fptr-assign rc=0；070-fptr-indirect-call rc=5；
#    029-fptr-call 未初始化指针，rc=139（基线行为，不得翻成别的错）
```

探针源码：

- pa（期望 rc=3）：
  ```c
  int add(int a, int b) { return a + b; }
  int ce_main(int argc, char **argv) {
      int (*fa[2])(int, int);
      fa[0] = add;
      return fa[0](1, 2);
  }
  ```
- pb（期望 rc=7）：
  ```c
  int seven(void) { return 7; }
  int ce_main(int argc, char **argv) {
      int (*fa[1])(void);
      fa[0] = seven;
      return fa[0]();
  }
  ```

## 6. 回滚命令

```bash
# 反向打补丁
git apply -R artifacts/cc-bootstrap/20261212-h13-p32pkg/p32-landing.patch

# 或直接还原文件到基线
git checkout 7a977db -- kernel_v25/extapp/cc.c
```

回退后应复现基线：code 129,756 / image 219,126 / md5 `d6b03614…`。

## 7. scratch 内已验记录（H13 封存时）

- 固定点：CC2==CC3，image 219,917，md5 `9afaa94db5b6…`，PASS。
- conformance：双跑逐字节一致，76/4（四条失败与基线同名）。
- repro：P1–P9 GREEN，P3 自举复现同一 md5。
- 红线运行值：029 rc=139（未初始化，基线保留）；030 rc=0；070 rc=5；P9（repro）=3。
- 目标探针：pa rc=3，pb rc=7。
