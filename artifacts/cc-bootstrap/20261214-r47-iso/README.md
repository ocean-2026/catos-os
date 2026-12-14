# R47 136 KiB 树重建 ISO 三件取证（2026-12-14，`p58/1212`）

## 验的是哪棵树
- 树：**136 KiB（OB_MAX 139,264）+ N1 折叠 + combo 压缩**。
- 实测：code **137,170** / data **89,602** / image **227,483**。
- 池回退 `4ae1bd92`（revert 147,456 抬池）；combo 压缩 `e662cea5`（257 类型门 char 链 → name_eqn）。
- 144 KiB（147,456）越用户红线不批；R46 那套 `fad3eb67…` 三件**作废·池不合法**。

## 新 ISO 三件（两次 `build.sh iso` 同源）
| 项 | 值 |
|---|---|
| catos.iso sha256 | `d7bc76b78a4fc7410853596e947066e109e69c6967464273ab598ec57bbcc238` |
| catos.iso mtime / size | 2026-12-14 02:10:18 (+0800) / 12,695,552 B |
| ISO 内 `/bin/cc.ce` md5 | `6b24764c9f424d6e97ae122726d29888` |
| cc.ce size / iso 偏移 | 67,688 B / 12,129,088 |
| kernel.bin / ISO_BLOB sha256 | `fa4258c6305af0ac360d9571d042d0a338ab3983e09894b6db27f7a52c0b68dd` |
| ISO_BLOB offset / size | 10,725,376 / 1,928,308 B |
| payload | `MATCH`；两次构建 kernel.bin sha256 一致（同源证明） |

## 宿主门禁
- 固定点 CC2==CC3 PASS（host-fixedpoint.txt）。
- 差分 72 yes / 0 NO（diff.log）。
- 套件 286 PASS / 14 FAIL；257 仍 PASS。
- 布局 strict rc=0（`_bss_end 0x01a2ebe8`，arena `[0x02000000,0x02800000)`）。

## combo 压缩拆项真值（full 137,870 基线）
- 257 类型门 ≈ 877 B；别名识别链 ≈ 748 B；include 门控 ≈ 109 B。
- 257 门改 name_eqn 后 combo Δcode ≈ **+966（≤1,000）**；code slack **2,094**（≥2,060）。

## 两向探针
- 带 `<iso646.h>`：别名 `and` 解析 rc=0。
- 去头：`and` 报 `expected ;`、无镜像。
- `sizeof(double)`（257）返回 rc=0。

## stdalign 未落
- scratch Δcode +236；若落地 code 137,406、slack 1,858 <2,000 池底，故先不落、只保留 slack。

## 客态三件（ENV-NOTRUN，待窗）
- #PF 三条减法隔离 + 清零线 stepA 之后取 15 min 单隙；跑完 RELEASED、`QUEUE.md` 留痕。
- 待贴：judge rc / 客态 CC2==CC3 sha256 / payload MATCH；证据写明 136 KiB + 最终形态树。

## 余量
- code slack 2,094（139,264−137,170）；镜像 slack 34,661（262,144−227,483）；heap slack 555,712。
- 口径：**B5 不 PASS**；未收 typedef 149、float/stdnoreturn、252/253。06:00 前全本地不 push。
