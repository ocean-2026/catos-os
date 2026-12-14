# R41 iso646 别名刀 —— 超 +400 硬上限回退留档（未落地，2026-12-14 00:1x）

- 基线（d44 落地）：code **135,060** / data **89,551**，code slack **4,204 B**（OB_MAX 139,264）。
- 目标：词法层接通 iso646 别名，只动 `iso_alias_op` 别名表，不改语法树、不碰 gen_expr。
  - 新增：`and_eq`→`&=`、`or_eq`→`|=`、`xor_eq`→`^=`、`not_eq`→`!=`、`bitand`→`&`、`bitor`→`|`、`xor`→`^`、`compl`→`~`；`and` 已在。
- 预算硬上限 **+400 B**；超线整刀回退留档，不动主干。

## 码量实测（verify_bootstrap host 固定点链，双跑稳定）

| 变体 | code | Δcode | data | Δdata | slack | 固定点 | 判定 |
|---|---:|---:|---:|---:|---:|---|---|
| 瘦变体（8 新别名，scratch.c） | 135,604 | **+544** | 89,601 | +50 | 3,660 B | CC2==CC3 PASS | 超 +400 上限 |
| 全变体（另补 or/not，scratch-full.c） | 135,740 | **+680** | 89,608 | +57 | 3,524 B | CC2==CC3 PASS | 超 +400 上限 |
| 表驱动（字符串表 + int 表） | — | — | — | — | — | stage1 rc=1 | 不可编译 |

- 瘦变体固定点：image 225,229 B，md5 `cb6f70630d44b5d3efd3c38f95577ab7`，sha256 `a7a93c21…6ae504e`（见 `host-fixedpoint.txt`，scratch 测量件，非落地产物）。
- 表驱动失败原因：cc 不支持 `static const int arr[]` 枚举初值（`bad array initialiser [token: id 'OP_ANDAND']`）；字符串表可解析，int 表不行。

## 结论与处置

- 即便只落 8 个新别名，Δcode **+544 B** 仍破 +400 硬上限；表驱动压缩路径被 cc 前端封死。
- **按纪律整刀回退，NOT RUN**：主树 `cc.c` 保持 135,060 未改、未提交代码；scratch 原型留档本目录。
- 未取得两向证据：带 `#include <iso646.h>` 能编、去 include 应报未声明——因刀未落地，本轮不产出；落地刀时补做两向探针。
- 客态：ENV-NOTRUN（QEMU 归 #PF 线，本代理只做宿主层）；未取 QEMU 隙，06:00 前只本地 commit 不 push。
- 差分/conformance：主树未动，沿用 d44 基线 72 yes / 0 NO、285/15；本轮未重跑（未落地补丁，不存在回退对象）。

## 后续候选（不下单开）

- 类型关键字/别名识别的自编译开销偏重，先收 code 池冗余、抬 slack 再议；或等 typedef 数组刀顺带带出尺寸通道。
- 257 单段（sizeof(double/float)）仍作备用刀，Δ+877，同样超线，未动主干。
