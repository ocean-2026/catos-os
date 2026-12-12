### §52 union 类型（020–023）（2026-12-11 21:28，自举线宿主轮）

**根因**：`union` 不在类型关键字表里，`parse_type` 只认 `struct`，`parse_struct_def` 固定按
“成员顺序累加偏移”布局；局部/全局的 inline body 与 typedef 匿名 body 都没有入口。
四例分别死在顶层定义语句、局部 inline body、typedef、`{..} declarator` 四种形态上。

**改法**（`kernel_v25/extapp/cc.c`，+84/−37）：
`stdef_t` 增 `is_union`；`is_type_kw(_at)` 认 `union`；`parse_struct_def` 双入口，
union 成员 `m_off = 0`、`size = round_up(最宽成员, 该成员对齐)`；`parse_type` 的
`struct|union` 共用分支支持查表与 inline body；顶层分发先扫到匹配 `}` 再看后一个 token
是否为 `;` 来区分“定义语句 / 带声明符的声明”；`parse_typedef` 的 struct 分支并到 union。
诊断拼接补了缺失空格（`unsupported type or qualifier union`）。

**证据**：020–023 FAIL→PASS；全量 80 例连跑两遍均 **64/16**，逐条 diff 仅 020–023 变化、
无 PASS 回退；固定点 217,350 B md5 `7fa0e08f00041f60d869ba71499a8009`（旧 `bcf726e` 编新源码得
NEW2，自编同 md5，宿主 gcc 版同 md5）；`repro.sh` P1–P7 全绿。预算 145,981/172,032 B、
29,789/32,500 tokens（余 26,051 B / 2,711 tokens）；code 128,223、data 89,103、image 217,350。

**运行时真值**：021 局部 union `v.a=1` → 1、023 全局 union `g.a=1` → 1（`--exitval` 真跑）；
自建 `probe-union-layout` → 42，覆盖 `sizeof(union u)==4`、`sizeof(union big)==16`、
`v.a=0x01020304` 后 `v.b==4`、写 `v.b=7` 后 `v.a==0x01020307`、`&v.a==&v.b`。

**踩坑**：`parse_type` 的 union/struct 查表分支首版忘了先 `g_ti++` 消费关键字，把 `union`
自己当 tag，`sizeof(union u)` 报 `undefined struct`；编译级四例仍全 PASS，是布局探针抓到的。

**未支持（本批明确不做）**：union 内位域、匿名成员、union 跨函数传值；位域 024–027 仍 FAIL。

**下一批**：声明符 029/031/032（`(*fp)` 前缀调用、typedef 函数指针、函数指针数组），
token 只剩 2,711，若超 1,500 就先拆成 typedef/数组 与 调用 两小批。
