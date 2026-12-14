# H5 报告：variadic A（034 省略号形参）落地（2026-12-12 22:0x）

结论：**落地保留**。`...` 形参在 `parse_func` 形参环开头识别，吞 3 个 token、不登记槽；未实现 `va_list`/`va_start`/`va_arg`（035/036 仍红属正常）。

## 1. 改动（kernel_v25/extapp/cc.c，+5 行）
- `parse_func` 形参环开头：若连续三个 `OP_DOT`（`...`），`g_ti += 3` 后 `break`，不为变参登记局部槽。
- 仅接受省略号**形参声明**；可变参数读取原语不在本包。

## 2. 实测真池（基线 A → H5）

| 项 | 基线 HEAD | H5 A(034) | Δ |
|---|---|---|---|
| code | 130,310 | **130,624** | **+314 B** |
| data | 89,377 | 89,377 | 0 |
| image | 219,711 | **220,025** | **+314 B** |
| tokens | 30,110 | 30,161 | +51 |
| 余量 | 762 B | **448 B** | -314 |

- 保留线：Δcode **314 ≤ 350** ✓；落完余量 **448 ≥ 400** ✓；今晚累计余量 448 ≥ 300 硬底 ✓。
- 与历史 A 包记录 +314 B 一致（pre-p47 基数上 code 129,922→130,236）。

## 3. 门禁
- **conformance**：**76 PASS / 4 FAIL**（基线 75/5）。034 翻绿；FAIL = 016-long-long、017-unsigned-long-long、035-va-start、036-va-arg。两遍剥离时间戳后逐字节一致。
  - 035 `undeclared name 'va_list'`；036 同 —— 预期仍红，未在本包范围。
- **固定点**：CC2 == CC3，image 220,025 B，md5 `4af9d8b39ea1d94b3dc55e5738a5c9c7`，sha256 `cee2b13b4653a3476594346a19ce58de3d6a620157cda5aef14c21f5a2ba01e7`，退出码 0。
- **repro P1–P9 GREEN**；P3 自举复现同一 md5 `4af9d8b39ea1…`。
- 目标探针：`int f(int x, ...){return x;} f(1)` → rc=1（返回 x=1，符合源码）。

## 4. 未做 / 后续
- 035/036（`va_list` 类型 + `va_start`/`va_arg`）属 variadic 全量包，历史全量 +1,259 B 超池 109 B，今晚不落；余量 448 B 也不足以承接。
- int64 016/017 维持延后。
- H6 验收窗：034 已 PASS、035/036 仍红为预期；固定点与 repro 本轮已过。

## 5. 提交
- 代码：`0337b9b` feat(cc) variadic A(034)。
- 证据产物：`artifacts/cc-bootstrap/20261212-h5-fp/`（CC2.CE/CC3.CE/host-fixedpoint.txt，已被 `-fp*` 忽略规则覆盖）。
