### §51 多维数组：统一维度表（047 形参衰减 / 048 三维）（2026-12-11 21:19，自举线宿主轮）

**根因**：`sym_t` 只有 `arr_sz`+`arr_inner` 两格，2 维是硬编码特例。
047 `int f(int m[2][3])` 的形参解析压根不读 `[`（`expected )`）；
048 `int a[2][2][2]` 的局部声明只吃两个 `[`，第三个掉到语句层（`expected ;`）。

**改法**（`kernel_v25/extapp/cc.c`，+113/−60）：`sym_t` 改为 `ndim + dim[MAXDIM]`（MAXDIM=3），
`gen_lvalue` 的下标从“2 维特例”改为跨步链 `strides[]`：`a[2][3]` → 12,4；
`a[2][2][2]` → 16,8,4；形参 `int m[2][3]` 记成 `is_ptr=1, ndim=1, dim=[3]`，首个 `[`
先取指针值再按 12 B 跨行，之后退化成普通 `int*`。指针数组（`char *t[]`）保持原路径。
声明层局部/全局统一循环吃 `[`（最多 3 维，第 4 维报错）；指针数组多维显式拒绝。
初始化列表任意维可平铺，仅 2 维允许行嵌套，≥3 维遇嵌套行显式报错。
`sizeof(array)` 改用维度乘积。

**证据**：047/048 FAIL→PASS；全量 80 例 58/22 → **60/20**，逐条 diff 仅这两条变化，无 PASS 回退；
固定点 214,924 B md5 `bcf726e1f6abc0a7f615960fdfc0cf6c`（旧 `d2903e2` 编新源码 → NEW2，
NEW2 自编同 md5，宿主 gcc 版编同源码也同 md5）；`repro.sh` P1–P6 全绿。
预算：143,275/172,032 B、29,337/32,500 tokens、code 125,877/131,072、data 89,023/131,072。

**运行时真值（新）**：`tests/ce_native32` 加默认关闭的 `--exitval`（guest ret 时把 eax 当宿主退出码），
仍不起 QEMU。040/041 由上一轮的 **NOT RUN** 转实测 5/4；自建 `probe-047-rowstride`、
`probe-048-3d` 均返回 42（跨行写、行邻居、tail 未踩、sizeof=32、平铺 init 行主序）。

**踩坑**：首版把 `is_arr && is_ptr`（指针数组）也接进了 chain=2，073 `t[1][0]` 真值 100→122；
补 `!s->is_arr` 条件后恢复。编译级 PASS 看不出来，是 `--exitval` 才抓到的。

**下一批**：union（020–023，`stdef_t` 加 is_union、成员偏移全 0、size 取 max）优先；
声明符 029/031/032 次之；int64/variadic 继续搁置。
诊断拼接少空格（`unsupported type or qualifierunion`）随下批顺手扫，不单开轮。
