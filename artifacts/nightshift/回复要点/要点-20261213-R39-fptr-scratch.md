# R39 fptr 四段 scratch 要点（2026-12-13 22:1x，宿主链，未落地）

## 一句话
五探针 d22/d44/d49/d50/d51 仍未转 42；scratch 原型把声明符解析打通（①②③前置），但成员间接调用段错误 rc=139，**未落地主干**。

## 实测 Δcode（基线 133,150 / data 89,477，slack 6,114）
- A-only 声明符：code 133,807，**Δcode +657**，Δdata +52，固定点 PASS。
- A+B 尾调用：code 133,988，**Δcode +838**，Δdata +52；B 钩子 on-top **+181**；固定点 PASS，md5 `af847142…`，image 223,541。
- 分段：① 成员调用 d22/d49（A+B）；② 重赋值 d50（复用存值路径，on-top ≈0）；③ `->` d51（共用 B）；④ d44 未补丁、Δcode 0、缺口开。

## 卡在哪
- ①③：尾调用钩子在 `push_args` 前把 fptr 目标载入 eax；`push_args` 逐参 clobber eax，目标销毁 → `call eax` 跳垃圾 → SIGSEGV 139。
- 正确顺序：槽地址压栈保存 → push_args 实参 → 弹回槽地址 → `e_ld_eax_ptr` 取 fptr → `call eax`；栈槽严格平衡。另查结构局部栈帧预留。
- ④ d44：`(*pp)[1]` 括号解引用后尾随下标未接线，留档下一轮。

## 预算/纪律
- A+B +838 < 4,280（70% 闸）；落完余 5,276（≥400）；sizeof ≈+426、typedef 250–450 预留。
- 主树 cc.c 零改动；原型在 `artifacts/cc-bootstrap/20261213-r39-fptr-scratch/`。
- 落地前回归门：四探针转 42；d48/d59/d62/d65 零回归；conformance 双跑不回退；固定点 CC2==CC3；repro P1–P9 GREEN；红线 139/0/5、pa3/pb7 不变。
- 22:00–06:00 只本地 commit 不推；未碰 float 057、main，未强推。

## 下一刀起手
先解槽地址跨实参求值的保存/恢复 ABI，让 d22/d49/d51 native32 rc=42；再走通 d50 重赋值存值；绿后按 A/B/C 门禁分账。
