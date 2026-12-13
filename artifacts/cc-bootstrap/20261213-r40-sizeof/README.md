# R40 sizeof 刀 —— 超预算回退留档（未落地）

- 基线（R39 d44 落地后）：code **135,060** / data **89,551**，code slack 4,204 B（OB_MAX 139,264）。
- 目标：接通 `sizeof(expr)` / `sizeof(type)`，覆盖 conformance 252 / 253 / 257；预算 ~+426 B，硬停线 +600 B。

##  scratch 实现（未入主树）

- `is_type_kw_at` 补 `float`/`double` 类型关键字（257 `sizeof(double)` 走类型分支）。
- sizeof ID 符号分支：先吞名字，尾随 `[index]` 则 `gen_lvalue(vs,0)` 取元素尺寸 `g_lv_sz`（253 `sizeof(a[0])`）。
- （全变体另含）`&expr` 表达式分支：`gen_unary()` 后按指针宽 4（252 `sizeof(&a)`）。

## 码量实测（verify_bootstrap host 固定点链）

| 变体 | code | Δcode（对 135,060） | 判定 |
|---|---:|---:|---|
| 全变体（含 & 分支） | 136,149 | **+1,089** | 超 +600 停线 |
| 瘦变体（去 & 分支，本目录 scratch.c） | 136,030 | **+970** | 仍超 +600 停线 |

- 两变体宿主固定点 CC2==CC3 均 PASS；三探针 scratch 内 cc rc=0、非空镜像：
  - 252-sizeof-ptr：rc=0（全变体）；253-sizeof-array-elem：rc=0；257-sizeof-double：rc=0。
- **结论**：整刀超预算，按纪律回退；主树 cc.c 保持 135,060 未改，未提交代码。
- 待复盘：元素下标分支 + 类型关键字判定的自编译开销集中在哪一段；下一刀先拆段量 Δ，再决定是否只落 257（类型关键字，预期最便宜）。
- 客态：刀未落地，本轮未取 QEMU 隙；ENV-NOTRUN。C 段 15 门 + 红线仍挂。
