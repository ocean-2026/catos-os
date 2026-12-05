# R13 门禁状态（strict + 全量 14 门）

- 日期：2026-12-05
- 源码基线：`9e647be`（feat/cc-bootstrap）；本轮未改 `kernel_v25/src/**`（已 revert）
- strict：`check_link_layout.py --strict kernel.pe` **RC=0**
- 被 boot 载荷 sha256：`8d96c17a52881c17c13a6bed373be617dd034a877bc9c07fe4ffee513088faa6`
- 门禁汇总：`logs verified = 14/14`，`RESULT = GREEN`，link `RESULT=MATCH`

## 14 门原始结果（每门一行，摘自 raw/*.log）

| 门 | 原始结果 |
|----|---------|
| ce | `no-fatal-fault PASS`；`fsck_volume_regress: 10/10 PASS` |
| e3 | `PASS conc`；`steps=2 ok=2 fail=0` |
| vprobe | `PASS pw`；`steps=10 ok=10 fail=0` |
| pixel | `== 6/6 checks passed ==`；`RESULT=PASS` |
| drag | `deny PASS`；`drag PASS` |
| dedup | `PASS np=1 im=1 unknown=0 click_im=1`；`RESULT=PASS` |
| kinds | `KINDS ok n=6 miss=0 (want n=6)`；`RESULT=PASS` |
| stack-stack | `STACK_BUTTON result=GREEN` |
| stack-region | `REGION_CLOSE result=GREEN` |
| stack-flip | `RAISE_FLIP result=GREEN` |
| stack-ztwo | `ZORDER_TERM result=GREEN` |
| stack-window | `WINDOW_INK result=GREEN` |
| stack-menu | `MENU_SEL_ROW result=GREEN` |
| link | `RESULT=MATCH`（sha 与最终 kernel.bin 一致；仅有 arena-window 静态变量告警） |

## 备注

- 未使用 `--subset`，未只跑 `ce`；全量 14 门由 `tools/gate_all.sh` 一次跑完。
- `work tree = DIRTY` 仅含本轮自有测试脚本/证据 + 两处历史未提交残留（`dmg-evidence.txt`、`results.md`），均未纳入本轮提交。
