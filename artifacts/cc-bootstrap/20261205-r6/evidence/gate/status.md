# R6 门禁状态（本轮未重跑，继承 R5 裁决）

R6 时间盒内未完成 `build.sh iso` 与门禁分片重跑；下列裁决沿用 R5（10:02 构建）结果，**不报假绿**。

## 已 GREEN（10 门）
e3、vprobe、pixel、drag、dedup、kinds、stack-stack、stack-region、stack-flip、link（strict RC=0）

## 未跑（4 门，R6 任务④待补）
- `ce`
- `stack-ztwo`
- `stack-window`
- `stack-menu`

## T-2026-12-05-01 销项状态
**未销项。** 判据（堆 `[0x2100000,…)` 与栈 VMA 不重叠 + 14/14 GREEN）本轮未达成：
- 4 门未跑；
- 若下一刀按组合 C 抬堆到 1.25 MiB、抬栈顶到 0x2340000，堆/栈两段 VMA 与门禁都需按新布局重跑后再销项。

## conformance 套件（本轮未重跑，沿用 R5 results.md）
- 总数 73 / PASS 46 / FAIL 27。
- R6 未新增用例：真实缺口定位为“括号包裹的解引用左值 `(*id)++`/`(*id)=` 不被当左值”，待真支持后在 `gen_cases.py` 落 1–2 例（括号解引用自增/赋值、同名遮蔽按真实缺口写）。
