# 21:19 自举线 · multi-array 类（047/048）落地

- 工作树 `/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap2`，起点 `3bcffed`
- 零 QEMU、只本地 commit、未 push（当前 21:xx，未触 22:00–06:00 禁推窗口即已不 push）
- 选类理由：047 是形参 `t m[2][3]` 衰减、048 是三维声明，两者共用“维度表示”一处根因，
  不碰表达式类型系统（int64 仍无类型跟踪），比 union/bitfield 风险低

## 1. 根因（改前）

`sym_t` 只有 `arr_sz`(外维) + `arr_inner`(内维) 两格，代码里 2 维是硬编码特例：

| 用例 | 改前诊断 | 真实根因 |
|---|---|---|
| 047 `int f(int m[2][3])` | `line 6: expected ) [token: punct []` | 形参解析**根本不读 `[`**，声明的第二维无法表达“指向 int[3] 的指针” |
| 048 `int a[2][2][2]` | `line 7: expected ; [token: punct []` | 局部声明只吃两个 `[`，第三个 `[` 落到语句层 → `expected ;` |

上一轮 NOTE 里说“048 只需说清限制或补第三维”偏乐观：只补第三维仍会在 `gen_lvalue`
的行跨度链上到处打补丁，所以本轮换成通用维度表，一次把 2/3 维和形参衰减收进同一模型。

## 2. 改了什么（`kernel_v25/extapp/cc.c`，+113/−60）

1. `sym_t`：`arr_sz/arr_inner` → `ndim + dim[MAXDIM]`（MAXDIM=3，MAXSTRIDE=4）。
   `sizeof(sym_t)` 76 → 84 B，`SYM_MAX*84 = 86,016 B`，堆总计 1,528,032 / 2,092,000（余 563,968）。
2. 新增 `dimprod(d, from, n)`（不取 `&d[i]` —— 本方言没有一般 `&expr`）。
3. `gen_lvalue`：数组下标改成“跨步链” `strides[]/nst/stk`：
   - `int a[2][3]` → 步长 12,4；`int a[2][2][2]` → 16,8,4；
   - 形参 `int m[2][3]` 记成 `is_ptr=1, ndim=1, dim=[3]`（chain=2），首个 `[` 先取指针值、
     按 12 B 跨行，之后退化成普通 `int*`；
   - `is_arr && is_ptr`（指针数组 `char *t[]`）**保持原路径**，不进跨步链——首次改完
     073 `t[1][0]` 真值从 100 变成 122，正是这条分支被误接进 chain=2，已修。
4. 声明：局部/全局都改成循环吃 `[`，最多 3 维（第 4 维显式报 `too many array dimensions`）；
   指针数组多维显式拒绝（`array of pointers: only 1 dimension`），不静默错编。
5. 初始化列表：任意维平铺填充 `{1..8}` 上限按 `dimprod` 计；只有 2 维允许行嵌套，
   ≥3 维遇嵌套行显式报错（`nested initialiser: >2 dimensions unsupported`），不再静默错位。
6. `sizeof(array)` 改用 `dimprod`（2 维以前算的是 `arr_sz*sz`，052 只测 1 维没暴露）。

## 3. 判据结果

| 判据 | 结果 |
|---|---|
| 047-array-2d-param | FAIL → **PASS**（134 B 镜像） |
| 048-array-3d | FAIL → **PASS**（110 B 镜像） |
| 全量宿主 conformance | **80 例 / PASS 60 / FAIL 20**（58/22 → 60/20，逐条 diff 仅 47、48 变化，无 PASS 回退） |
| 固定点 | 旧 cc2（`d2903e2`，211,459 B）编新源码 → NEW2 214,924 B `bcf726e1f6abc0a7f615960fdfc0cf6c`；NEW2 再编 → 同 md5；宿主 gcc 版编同源码也是同一 md5（host/cc2 无分叉） |
| `repro.sh` | P1/P2/P3/P4/P5/**P6** 全绿（P6 = multi-array 编译 + 运行时 42） |
| 预算 | 源码 143,275 / 172,032（余 28,757）；tokens 29,337 / 32,500（余 3,163）；code 125,877/131,072；data 89,023/131,072；image 214,924/262,144 |

## 4. 运行时真值（本轮新增能力，非 QEMU）

给 `tests/ce_native32` 加了 **默认关闭** 的 `--exitval`：guest `ret` 回宿主时把 eax
当进程退出码。于是 `.ce` 可以直接读回 `ce_main` 的返回值，仍属宿主执行，不起 QEMU：

| 用例 | 期望 | 实测 |
|---|---|---|
| 040-brace-scalar | 5 | **5**（上一轮记 NOT RUN，本轮关闭） |
| 041-brace-nested-2d | 4 | **4**（同上） |
| 069/052/073/049/072/050/038/044 | 9/16/100/7/1/3/6/0 | 全中 |
| probe-047-rowstride（自建） | 42 | **42**（跨行写 9、行邻居 3 未破） |
| probe-048-3d（自建） | 42 | **42**（1/2/3/4 各就各位、tail 未踩、sizeof=32、平铺 init 行主序） |

探针放在本目录 `probes/`，另拷两份进 `tests/cc_bootstrap_repro/` 作 P6 固定点。

## 5. 剩余 20 例 FAIL 归类（未改任何断言）

| 类 | 例数 | 用例 | 诊断 | 共同根因 |
|---|---|---|---|---|
| 类型系统缺特性 | 10 | 016/017（int64）、020–023（union）、024–027（bitfield） | `long long not supported` / `union` 未识别 / `expected ; in struct` | cc 只有 sz==1/4 两档宽度、无成员位偏移概念 |
| 声明符语法 | 3 | 029/031/032（`(*fp)`、typedef 函数指针、函数指针数组） | `expected ;` / `typedef name expected` / `expected )` | 声明符解析只认 `(*name)(params)` 一个形状 |
| 可变参数 ABI | 3 | 034/035/036 | `unsupported parameter type [token: .]` | 无 `...` 与 va_list 栈偏移模型 |
| 头文件 | 4 | 057/058/060/065 | `float`/`and`/`alignas`/`noreturn` 未识别 | `#include` 仍是跳过行，头内类型/宏/关键字都没接 |

## 6. 下一批建议

1. **union（4 例，最小闭环概率最高）**：`stdef_t` 加 `is_union`，成员偏移全 0、size 取 max，
   `.`/`->` 走现有 `st_member` 即可；不改表达式类型系统。预计 +60 行。
2. **声明符 029/031/032（3 例）**：`(*fp)` 前缀 + typedef 函数指针 + 数组，纯解析层。
3. variadic 与 int64 仍不建议先动（都要碰传参/宽度，且要新增“表达式类型”信息）。

诊断小瑕疵（非 PASS 影响，未改）：错误消息拼接处 `unsupported type or qualifierunion`
少一个分隔（P4 打印成 `...qualifierSRC_MAX`），属 `sncpy(g_msg+slen(g_msg), ...)` 少了空格，
可随下批一并扫掉，别单独开轮。
