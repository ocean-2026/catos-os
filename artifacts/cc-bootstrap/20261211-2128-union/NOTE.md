# 21:28 自举线 · union 类（020–023）落地

- 工作树 `/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap2`，起点 `e4f9b49`
- 对比基线（上批固定点）：md5 `bcf726e1f6abc0a7f615960fdfc0cf6c`、214,924 B、源码 143,275 B / 29,337 tokens、conformance 60/20
- 本轮按上批清单只做 union，未扩范围：不碰 tag 解析规则之外的类型系统、不改 typedef 链、不做 union 内位域/匿名成员

## 1. 根因（改前）

`union` 既不是类型关键字（`is_type_kw`/`is_type_kw_at` 不认），`parse_type` 也只认 `struct`，
`parse_struct_def` 固定按“成员顺序累加偏移”布局。四例分别死在：

| 用例 | 改前诊断 | 卡点 |
|---|---|---|
| 020 `union u { int a; char b; };` | `unsupported type or qualifierunion` | 顶层不认 union 定义语句 |
| 021 局部 `union u {..} v;` | `undeclared name` | 局部声明里的 inline body 没人解析 |
| 022 `typedef union { int a; } u_t;` | `typedef type expected` | typedef 只接 struct |
| 023 全局 `union u { int a; } g;` | `unsupported type or qualifierunion` | 顶层 `{..} declarator` 形态没走通 |

## 2. 改了什么（`kernel_v25/extapp/cc.c`）

1. `stdef_t` 增 `is_union`（sizeof 1,952 → 1,956 B，`STRUCT_MAX*1956 = 31,296`，堆总 1,528,096 / 2,092,000，余 563,904）。
2. `is_type_kw` / `is_type_kw_at` 认 `union`（5 字符，与 `while`/`short` 同法按长度逐字判）。
3. `parse_struct_def`：`struct`/`union` 同入口；union 的每个成员 `m_off = 0`，
   跟踪 `usz`（最宽成员字节）与 `ual`（该成员对齐，上限 4），`size = round_up(usz, ual)`；
   struct 布局路径原样。
4. `parse_type`：`struct|union` 共用分支，支持
   - `union tag v`（查表，**注意** 这里必须先消费关键字再取 tag —— 首版漏了 `g_ti++`，
     导致 `sizeof(union u)` 把 `union` 当 tag、报 `undefined struct`，探针当场抓到）；
   - inline body `union u {..} v` / `union {..} v`（交给 `parse_struct_def`，前置声明打通互相递归）。
5. 顶层分发：`struct|union` 带 body 时，先向后扫到匹配 `}`，看下一个 token 是不是 `;`：
   是 → 定义语句；否 → 落回普通声明路径，由 `parse_type` 内联吃掉 body 再接声明符（023 靠这条）。
6. `parse_typedef` 的 `struct` 分支并到 `union`（022，匿名 body 直接走 `parse_struct_def`）。
7. 诊断拼接补分隔：`"unsupported type or qualifier "` 末尾加空格，四例现在读得通
   （`... qualifier union` / `... qualifier float` / `... qualifier noreturn`），P4 的
   `SRC_MAX` 串同样正常，无新拼接回归。

## 3. 判据结果

| 判据 | 结果 |
|---|---|
| 020/021/022/023 | FAIL → **PASS**（镜像 56 / 78 / 56 / 80 B） |
| 全量 80 例（连跑两遍） | **64 / 16**，两遍逐条一致（仅时间戳差）；逐条 diff 仅 020–023 变化，无 PASS 回退 |
| 固定点 | 旧 cc2（`bcf726e`）编新源码 → NEW2 **217,350 B** `7fa0e08f00041f60d869ba71499a8009`；NEW2 再编同 md5；宿主 gcc 版同 md5 |
| `repro.sh` | P1/P2/P3/P4/P5/P6/**P7** 全绿（P7 = union 布局探针 + 局部/全局 union 真值） |
| 预算 | 源码 **145,981 / 172,032**（余 26,051，本轮 +2,706 B）；tokens **29,789 / 32,500**（余 2,711，本轮 +452） |
| code / data / image | 128,223 / 131,072；89,103 / 131,072；217,350 / 262,144 |

## 4. 运行时真值（`ce_native32 --exitval`，非 QEMU）

| 对象 | 期望 | 实测 |
|---|---|---|
| 021 union 局部变量 `v.a=1; return v.a` | 1 | **1** |
| 023 union 全局变量 `g.a=1; return g.a` | 1 | **1** |
| probe-union-layout（自建） | 42 | **42** |

probe-union-layout 断言的语义点：`sizeof(union u)==4`、`sizeof(union big)==16`（`int a[4]` 赢 `char b`）、
`v.a=0x01020304` 后 `v.b==4`、写 `v.b=7` 后 `v.a==0x01020307`、`&v.a==&v.b`（偏移全 0）、`w.a[3]` 可写可读。
**NOT RUN**：union 内位域、匿名成员、`union` 跨函数传值——本批不在范围，仍按 FAIL/未支持对待。

## 5. 剩余 16 例归类（未改任何断言）

| 类 | 例数 | 用例 | 诊断 |
|---|---|---|---|
| int64 | 2 | 016/017 | `long long (64-bit) not supported yet` |
| bitfield | 4 | 024–027 | `expected ; in struct [token: punct :]`（024/027 与 025/026 的报错位置因 inline body 走 parse_type 而略变，仍 FAIL） |
| 声明符 | 3 | 029/031/032 | `expected ;` / `typedef name expected` / `function pointer: expected )` |
| variadic | 3 | 034/035/036 | `unsupported parameter type [token: .]` |
| 头文件 | 4 | 057/058/060/065 | `float` / `and` / `alignas` / `noreturn` 未识别（`#include` 仍跳过） |

## 6. 下一批建议

按既定清单走**声明符 029 / 031 / 032**：
- 029 `(*fp)(...)` 前缀调用、031 `typedef int (*cmp_t)(int,int)`、032 `int (*fps[2])(int,int)`；
- 都落在声明符解析层，不碰表达式类型系统；预计 +80 行以内、token 余量 2,711 够用；
- 判据照旧：全量两遍 + 逐条 diff、固定点、repro 增 P8（函数指针调用真值）、`--exitval` 真跑。
- 预算告警：token 只剩 2,711，若 029–032 吃掉 >1,500 就优先拆成“typedef/数组”与“(*fp) 调用”两小批。
